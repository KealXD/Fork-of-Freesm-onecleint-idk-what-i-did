// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Freesm Launcher - Minecraft Launcher
 *  Lobby / party support
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, version 3.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#include "PartyClient.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>

#include "Application.h"
#include "BaseInstance.h"
#include "InstanceList.h"
#include "minecraft/auth/AccountList.h"
#include "party/GameActivityMonitor.h"
#include "party/PartyTunnels.h"
#include "party/PartyUpnp.h"

#include <QNetworkInterface>
#include "settings/Setting.h"
#include "settings/SettingsObject.h"
#include "tasks/Task.h"

namespace {
constexpr int kMaxChatLog = 200;
constexpr qsizetype kMaxEventBuffer = 1024 * 1024;

QJsonValue parseJsonValue(const QByteArray& data)
{
    // QJsonDocument only takes objects/arrays; wrap so "null" and scalars work too
    auto doc = QJsonDocument::fromJson("[" + data + "]");
    if (!doc.isArray() || doc.array().isEmpty())
        return QJsonValue::Undefined;
    return doc.array().first();
}

QString normalizedRoot(QString url)
{
    while (url.endsWith('/'))
        url.chop(1);
    return url.toLower();
}
}  // namespace

PartyClient::PartyClient(QObject* parent) : QObject(parent)
{
    qRegisterMetaType<PartyPerson>();
    qRegisterMetaType<PartyChatMessage>();
    qRegisterMetaType<PartyLaunchRequest>();

    m_activity = new GameActivityMonitor(this);
    m_tunnels = new PartyTunnels(this);

    m_reconnectTimer.setSingleShot(true);
    connect(&m_reconnectTimer, &QTimer::timeout, this, &PartyClient::connectToServer);
    m_presenceTimer.setSingleShot(true);
    m_presenceTimer.setInterval(400);
    connect(&m_presenceTimer, &QTimer::timeout, this, &PartyClient::sendPresenceNow);

    connect(m_activity, &GameActivityMonitor::activityChanged, this, [this] { m_presenceTimer.start(); });
    connect(m_activity, &GameActivityMonitor::lanWorldOpened, this, &PartyClient::onLanWorldOpened);
    connect(m_activity, &GameActivityMonitor::lanWorldClosed, this, &PartyClient::onLanWorldClosed);
    connect(m_tunnels, &PartyTunnels::tunnelMessage, this, [this](const QString& message) { emit notice(message, "tunnel", {}); });
    m_upnp = new PartyUpnp(this);
    connect(m_upnp, &PartyUpnp::mapped, this, [this](quint16 port) {
        qDebug() << "[party] UPnP mapped the LAN world to external port" << port;
        publishHostedWorld();
    });
    connect(m_upnp, &PartyUpnp::failed, this, [this](const QString& reason) {
        if (m_hostingWorld)
            emit notice(tr("Direct connections are off for this world (%1). Friends still join through the party relay.").arg(reason), "world",
                        {});
    });

    connect(APPLICATION->settings(), &SettingsObject::SettingChanged, this, [this](const Setting& setting, QVariant) {
        const auto id = setting.id();
        if (id == "PartyServerUrl") {
            if (configuredUrl().isValid() && !configuredUrl().host().isEmpty())
                reconnectSoon();
            else
                disconnectFromServer();
        } else if (id == "PartyShareServer") {
            m_presenceTimer.start();
        } else if (id == "PartyDirectWorlds") {
            if (APPLICATION->settings()->get("PartyDirectWorlds").toBool() && m_tunnels->hostedLanPort() > 0)
                m_upnp->map(static_cast<quint16>(m_tunnels->hostedLanPort()));
            else
                m_upnp->unmap();
            if (m_hostingWorld)
                publishHostedWorld();
        } else if (id == "PartyWorldAccess" && m_hostingWorld) {
            publishHostedWorld();
        }
    });
    connect(APPLICATION->accounts(), &AccountList::defaultAccountChanged, this, [this] {
        if (m_wantConnected)
            reconnectSoon();
    });
}

PartyClient::~PartyClient()
{
    ++m_generation;
    if (m_eventReply)
        m_eventReply->abort();
}

// ------------------------------------------------------------------------------------------------ state

QUrl PartyClient::configuredUrl()
{
    auto text = APPLICATION->settings()->get("PartyServerUrl").toString().trimmed();
    if (text.isEmpty())
        return {};
    if (!text.contains("://"))
        text.prepend("https://");
    return QUrl(text, QUrl::StrictMode);
}

QString PartyClient::statusText() const
{
    switch (m_state) {
        case State::NotConfigured:
            return tr("No party server set up");
        case State::Disconnected:
            return tr("Offline");
        case State::Connecting:
            return tr("Connecting…");
        case State::Connected:
            return tr("Online as %1").arg(m_me.name);
        case State::Error:
            return m_lastError;
    }
    return {};
}

bool PartyClient::isLeader() const
{
    return inParty() && m_party.leaderId == m_me.id;
}

const PartyPerson* PartyClient::findPerson(const QString& id) const
{
    if (auto m = m_party.member(id))
        return m;
    for (const auto& f : m_friends) {
        if (f.id == id)
            return &f;
    }
    return nullptr;
}

bool PartyClient::isFriend(const QString& id) const
{
    for (const auto& f : m_friends) {
        if (f.id == id)
            return true;
    }
    return false;
}

QString PartyClient::relayHost() const
{
    return m_relayHostOverride.isEmpty() ? m_base.host() : m_relayHostOverride;
}

void PartyClient::setState(State state, const QString& error)
{
    m_state = state;
    m_lastError = error;
    emit stateChanged();
}

void PartyClient::fail(const QString& message, bool retry)
{
    qWarning() << "[party]" << message;
    resetConnection();
    clearData();
    setState(State::Error, message);
    if (retry)
        scheduleReconnect();
}

void PartyClient::resetConnection()
{
    ++m_generation;
    m_token.clear();
    if (m_eventReply) {
        auto reply = m_eventReply;
        m_eventReply.clear();
        reply->abort();
    }
    m_eventBuffer.clear();
}

void PartyClient::clearData()
{
    const bool hadData = m_me.isValid() || !m_friends.isEmpty() || m_party.isValid() || !m_invites.isEmpty();
    m_me = {};
    m_friends.clear();
    m_incoming.clear();
    m_outgoing.clear();
    m_party = {};
    m_invites.clear();
    m_hostingWorld = false;
    if (hadData) {
        emit meChanged();
        emit friendsChanged();
        emit partyChanged();
        emit invitesChanged();
        emit hostedWorldChanged();
    }
}

void PartyClient::scheduleReconnect()
{
    if (!m_wantConnected)
        return;
    const int delay = qMin(30000, 2000 * (1 << qMin(m_reconnectAttempts, 4)));
    m_reconnectAttempts++;
    m_reconnectTimer.start(delay);
}

void PartyClient::reconnectSoon()
{
    m_wantConnected = true;
    m_reconnectAttempts = 0;
    m_reconnectTimer.start(300);
}

void PartyClient::start()
{
    const auto url = configuredUrl();
    if (!url.isValid() || url.host().isEmpty()) {
        setState(State::NotConfigured);
        return;
    }
    if (APPLICATION->settings()->get("PartyAutoConnect").toBool())
        connectToServer();
    else
        setState(State::Disconnected);
}

void PartyClient::connectToServer()
{
    m_reconnectTimer.stop();
    m_wantConnected = true;
    resetConnection();

    const auto url = configuredUrl();
    if (!url.isValid() || url.host().isEmpty()) {
        clearData();
        setState(State::NotConfigured);
        return;
    }
    m_base = url;
    m_account = APPLICATION->accounts()->defaultAccount();
    if (!m_account) {
        clearData();
        setState(State::Error, tr("Pick an account (top right) to use parties."));
        return;
    }
    setState(State::Connecting);

    const auto gen = m_generation;
    call("GET", "/api/v1/info", {}, false, [this, gen](bool ok, const QJsonObject& reply, const QString& error) {
        if (gen != m_generation)
            return;
        if (!ok) {
            fail(tr("Party server unreachable: %1").arg(error), true);
            return;
        }
        m_serverName = reply.value("name").toString();
        m_providers = reply.value("providers").toArray();
        m_allowOffline = reply.value("allowOffline").toBool();
        const auto relay = reply.value("relay").toObject();
        m_relayEnabled = relay.value("enabled").toBool();
        m_relayHostOverride = relay.value("host").toString();
        m_relayPort = static_cast<quint16>(relay.value("port").toInt());
        authenticate(gen);
    });
}

void PartyClient::disconnectFromServer()
{
    m_wantConnected = false;
    m_reconnectTimer.stop();
    if (!m_token.isEmpty())
        call("POST", "/api/v1/auth/logout", {}, true, {});
    resetConnection();
    clearData();
    const auto url = configuredUrl();
    setState(url.isValid() && !url.host().isEmpty() ? State::Disconnected : State::NotConfigured);
}

// ------------------------------------------------------------------------------------------------ authentication

bool PartyClient::resolveProvider(QString& providerId, QStringList& joinUrls, QString& error) const
{
    auto serverAccepts = [this](const QString& id) {
        for (const auto& p : m_providers) {
            if (p.toObject().value("id").toString() == id)
                return true;
        }
        return false;
    };
    switch (m_account->accountType()) {
        case AccountType::Elyby:
            providerId = "elyby";
            // the same sessions the game uses through authlib-injector, plus the classic endpoint as a fallback
            joinUrls = { "https://account.ely.by/api/authlib-injector/sessionserver/session/minecraft/join",
                         "https://authserver.ely.by/session/join" };
            break;
        case AccountType::MSA:
            providerId = "msa";
            joinUrls = { "https://sessionserver.mojang.com/session/minecraft/join" };
            break;
        case AccountType::Custom: {
            const auto root = normalizedRoot(m_account->accountData()->authUrl);
            for (const auto& p : m_providers) {
                auto obj = p.toObject();
                if (!obj.value("authlibInjector").toString().isEmpty() && normalizedRoot(obj.value("authlibInjector").toString()) == root) {
                    providerId = obj.value("id").toString();
                    break;
                }
            }
            if (providerId.isEmpty()) {
                error = tr("This party server doesn't accept accounts from %1.").arg(m_account->accountData()->authUrl);
                return false;
            }
            auto base = m_account->accountData()->authUrl;
            while (base.endsWith('/'))
                base.chop(1);
            joinUrls = { base + "/sessionserver/session/minecraft/join" };
            break;
        }
        default:
            error = tr("This account type can't be used for parties.");
            return false;
    }
    if (!serverAccepts(providerId)) {
        error = tr("This party server doesn't accept %1 accounts.")
                    .arg(providerId == "msa" ? QStringLiteral("Microsoft") : QStringLiteral("Ely.by"));
        return false;
    }
    return true;
}

void PartyClient::authenticate(quint64 gen)
{
    if (m_account->accountType() == AccountType::Offline) {
        if (!m_allowOffline) {
            fail(tr("This party server doesn't accept offline accounts. Switch to your Ely.by account."), false);
            return;
        }
        call("POST", "/api/v1/auth/offline", QJsonObject{ { "username", m_account->profileName() } }, false,
             [this, gen](bool ok, const QJsonObject& reply, const QString& error) {
                 if (gen != m_generation)
                     return;
                 if (!ok) {
                     fail(error, false);
                     return;
                 }
                 onAuthenticated(gen, reply);
             });
        return;
    }
    if (!m_account->hasProfile()) {
        fail(tr("This account has no Minecraft profile."), false);
        return;
    }
    QString error;
    if (!resolveProvider(m_providerId, m_joinUrls, error)) {
        fail(error, false);
        return;
    }
    requestChallenge(gen, true);
}

void PartyClient::requestChallenge(quint64 gen, bool allowRefresh)
{
    call("POST", "/api/v1/auth/challenge", {}, false, [this, gen, allowRefresh](bool ok, const QJsonObject& reply, const QString& error) {
        if (gen != m_generation)
            return;
        if (!ok) {
            fail(tr("Party server error: %1").arg(error), true);
            return;
        }
        sessionJoin(gen, 0, reply.value("challengeId").toString(), reply.value("serverId").toString(), allowRefresh, 0);
    });
}

void PartyClient::sessionJoin(quint64 gen,
                              int urlIndex,
                              const QString& challengeId,
                              const QString& serverId,
                              bool allowRefresh,
                              int lastStatus)
{
    if (urlIndex >= m_joinUrls.size()) {
        if (allowRefresh && (lastStatus == 401 || lastStatus == 403)) {
            // the stored token is probably stale: refresh the account once and try again
            refreshAccountThen(gen, [this, gen] { requestChallenge(gen, false); });
            return;
        }
        fail(tr("Your account could not be verified (HTTP %1). Try logging in to it again in Settings → Accounts.").arg(lastStatus),
             lastStatus == 0 || lastStatus >= 500);
        return;
    }
    QString profileId = m_account->profileId();
    profileId.remove('-');
    const QJsonObject body{ { "accessToken", m_account->accessToken() }, { "selectedProfile", profileId }, { "serverId", serverId } };
    QNetworkRequest request{ QUrl(m_joinUrls.at(urlIndex)) };
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    request.setHeader(QNetworkRequest::UserAgentHeader, APPLICATION->getUserAgent());
    request.setTransferTimeout(15000);
    auto reply = APPLICATION->network()->post(request, QJsonDocument(body).toJson(QJsonDocument::Compact));
    connect(reply, &QNetworkReply::finished, this, [=, this] {
        reply->deleteLater();
        if (gen != m_generation)
            return;
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (reply->error() == QNetworkReply::NoError && (status == 200 || status == 204)) {
            verify(gen, challengeId);
            return;
        }
        qDebug() << "[party] session join via" << m_joinUrls.at(urlIndex) << "failed with" << status << reply->errorString();
        sessionJoin(gen, urlIndex + 1, challengeId, serverId, allowRefresh, status ? status : lastStatus);
    });
}

void PartyClient::refreshAccountThen(quint64 gen, std::function<void()> next)
{
    auto task = m_account->refresh();
    if (!task) {
        fail(tr("Your account needs to be logged in again (Settings → Accounts)."), false);
        return;
    }
    setState(State::Connecting);
    connect(task.get(), &Task::succeeded, this, [this, gen, next] {
        if (gen == m_generation)
            next();
    });
    connect(task.get(), &Task::failed, this, [this, gen](const QString& reason) {
        if (gen == m_generation)
            fail(tr("Your account needs to be logged in again: %1").arg(reason), false);
    });
    if (!task->isRunning())
        task->start();
}

void PartyClient::verify(quint64 gen, const QString& challengeId)
{
    const QJsonObject body{ { "challengeId", challengeId }, { "provider", m_providerId }, { "username", m_account->profileName() } };
    call("POST", "/api/v1/auth/verify", body, false, [this, gen](bool ok, const QJsonObject& reply, const QString& error) {
        if (gen != m_generation)
            return;
        if (!ok) {
            fail(error, reply.value("error").toString() == "internal");
            return;
        }
        onAuthenticated(gen, reply);
    });
}

void PartyClient::onAuthenticated(quint64 gen, const QJsonObject& reply)
{
    m_token = reply.value("token").toString();
    m_me = PartyPerson::fromJson(reply.value("me"));
    emit meChanged();
    openEventStream(gen);
}

// ------------------------------------------------------------------------------------------------ event stream

void PartyClient::openEventStream(quint64 gen)
{
    auto request = makeRequest("/api/v1/events", true);
    request.setRawHeader("Accept", "text/event-stream");
    request.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
    // the server sends a heartbeat every 15 s, so a silent stream for 45 s means it is gone
    request.setTransferTimeout(45000);
    m_eventBuffer.clear();
    auto reply = APPLICATION->network()->get(request);
    m_eventReply = reply;
    connect(reply, &QNetworkReply::readyRead, this, [this, reply, gen] {
        if (gen == m_generation)
            onEventData(reply);
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, gen] {
        reply->deleteLater();
        if (gen != m_generation)
            return;
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (status == 401) {
            fail(tr("Party session expired, signing in again…"), true);
            m_reconnectTimer.start(500);
            return;
        }
        fail(tr("Lost connection to the party server."), true);
    });
}

void PartyClient::onEventData(QNetworkReply* reply)
{
    m_eventBuffer += reply->readAll();
    m_eventBuffer.replace("\r\n", "\n");
    for (;;) {
        const auto end = m_eventBuffer.indexOf("\n\n");
        if (end < 0)
            break;
        const QByteArray block = m_eventBuffer.left(end);
        m_eventBuffer.remove(0, end + 2);
        QString event = QStringLiteral("message");
        QByteArray data;
        for (const auto& line : block.split('\n')) {
            if (line.startsWith(':'))
                continue;
            if (line.startsWith("event:")) {
                event = QString::fromUtf8(line.mid(6).trimmed());
            } else if (line.startsWith("data:")) {
                if (!data.isEmpty())
                    data += '\n';
                data += line.mid(5).trimmed();
            }
        }
        if (!data.isEmpty())
            handleEvent(event, parseJsonValue(data));
    }
    if (m_eventBuffer.size() > kMaxEventBuffer) {
        qWarning() << "[party] event stream buffer overflow";
        reply->abort();
    }
}

void PartyClient::handleEvent(const QString& event, const QJsonValue& data)
{
    if (event == "snapshot") {
        auto obj = data.toObject();
        m_me = PartyPerson::fromJson(obj.value("me"));
        applyFriends(obj);
        applyParty(obj.value("party"));
        applyInvites(obj.value("invites"));
        m_reconnectAttempts = 0;
        setState(State::Connected);
        emit meChanged();
        sendPresenceNow();
        if (m_tunnels->hostedLanPort() > 0)
            publishHostedWorld();
    } else if (event == "friends") {
        applyFriends(data.toObject());
    } else if (event == "party") {
        applyParty(data);
    } else if (event == "invites") {
        applyInvites(data);
    } else if (event == "chat") {
        auto obj = data.toObject();
        PartyChatMessage msg;
        msg.from = PartyPerson::fromJson(obj.value("from"));
        msg.text = obj.value("text").toString();
        msg.time = QDateTime::fromMSecsSinceEpoch(static_cast<qint64>(obj.value("ts").toDouble()));
        m_chat.append(msg);
        while (m_chat.size() > kMaxChatLog)
            m_chat.removeFirst();
        emit chatReceived(msg);
    } else if (event == "notice") {
        auto obj = data.toObject();
        emit notice(obj.value("text").toString(), obj.value("kind").toString(), obj);
    } else if (event == "party_launch") {
        auto obj = data.toObject();
        PartyLaunchRequest req;
        req.by = PartyPerson::fromJson(obj.value("by"));
        req.instance = PartyInstanceInfo::fromJson(obj.value("instance"));
        req.server = obj.value("server").toString();
        auto world = obj.value("world").toObject();
        req.worldHostId = world.value("hostId").toString();
        req.worldName = world.value("name").toString();
        emit partyLaunchRequested(req);
    } else if (event == "world_connect") {
        auto obj = data.toObject();
        auto relay = obj.value("relay").toObject();
        if (relay.contains("port") && relay.value("port").toInt() > 0)
            m_relayPort = static_cast<quint16>(relay.value("port").toInt());
        m_tunnels->acceptHostConnection(obj.value("connId").toString(), obj.value("token").toString(),
                                        PartyPerson::fromJson(obj.value("guest")).name);
        emit notice(tr("%1 is joining your world.").arg(PartyPerson::fromJson(obj.value("guest")).name), "world_join", {});
    }
}

void PartyClient::applyFriends(const QJsonObject& obj)
{
    m_friends.clear();
    m_incoming.clear();
    m_outgoing.clear();
    for (const auto& v : obj.value("friends").toArray())
        m_friends.append(PartyPerson::fromJson(v));
    for (const auto& v : obj.value("incoming").toArray())
        m_incoming.append(PartyPerson::fromJson(v));
    for (const auto& v : obj.value("outgoing").toArray())
        m_outgoing.append(PartyPerson::fromJson(v));
    emit friendsChanged();
}

void PartyClient::applyParty(const QJsonValue& value)
{
    const bool wasInParty = m_party.isValid();
    m_party = PartyInfo::fromJson(value);
    if (wasInParty && !m_party.isValid())
        m_chat.clear();
    emit partyChanged();
}

void PartyClient::applyInvites(const QJsonValue& value)
{
    m_invites.clear();
    for (const auto& v : value.toArray())
        m_invites.append(PartyInvite::fromJson(v));
    emit invitesChanged();
}

// ------------------------------------------------------------------------------------------------ presence & worlds

void PartyClient::sendPresenceNow()
{
    if (!isConnected())
        return;
    const auto activity = m_activity->current();
    QJsonObject body;
    body["state"] = activity.running ? "playing" : "online";
    if (activity.running)
        body["instance"] = activity.instance.toJson();
    if (!activity.server.isEmpty())
        body["server"] = activity.server;
    body["shareServer"] = APPLICATION->settings()->get("PartyShareServer").toBool();
    call("POST", "/api/v1/presence", body, true, {});
}

void PartyClient::onLanWorldOpened(const QString& instanceId, int port)
{
    if (APPLICATION->settings()->get("PartyWorldAccess").toString() == "nobody")
        return;
    m_tunnels->setHostedLanPort(port);
    auto instance = APPLICATION->instances()->getInstanceById(instanceId);
    m_hostedWorldName = instance ? instance->name() : tr("LAN world");
    publishHostedWorld();
    if (APPLICATION->settings()->get("PartyDirectWorlds").toBool())
        m_upnp->map(static_cast<quint16>(port));
}

void PartyClient::onLanWorldClosed(const QString&)
{
    m_tunnels->setHostedLanPort(0);
    m_upnp->unmap();
    if (!m_hostingWorld)
        return;
    m_hostingWorld = false;
    emit hostedWorldChanged();
    if (isConnected())
        call("POST", "/api/v1/world/stop", {}, true, {});
}

void PartyClient::publishHostedWorld()
{
    if (!isConnected() || m_tunnels->hostedLanPort() <= 0)
        return;
    if (!relayEnabled()) {
        emit notice(tr("This party server has world hosting turned off."), "world", {});
        return;
    }
    const auto access = APPLICATION->settings()->get("PartyWorldAccess").toString();
    if (access == "nobody") {
        onLanWorldClosed({});
        return;
    }
    QJsonObject body{ { "name", m_hostedWorldName }, { "access", access }, { "port", m_tunnels->hostedLanPort() } };
    // where guests on the same network can reach the world directly (the server only hands these to guests
    // behind the same public address), and the router port when direct connections are switched on
    QJsonArray lan;
    for (const auto& iface : QNetworkInterface::allInterfaces()) {
        const auto flags = iface.flags();
        if (!(flags & QNetworkInterface::IsUp) || !(flags & QNetworkInterface::IsRunning) || (flags & QNetworkInterface::IsLoopBack) ||
            iface.type() == QNetworkInterface::Virtual)
            continue;
        for (const auto& e : iface.addressEntries()) {
            const auto ip = e.ip();
            if (ip.protocol() == QAbstractSocket::IPv4Protocol && ip.isPrivateUse() && lan.size() < 4)
                lan.append(ip.toString());
        }
    }
    body.insert("lan", lan);
    if (APPLICATION->settings()->get("PartyDirectWorlds").toBool() && m_upnp->isMapped())
        body.insert("directPort", m_upnp->externalPort());
    call("POST", "/api/v1/world/host", body, true, [this, access](bool ok, const QJsonObject&, const QString& error) {
        if (!ok) {
            emit commandFailed(tr("Could not share your world: %1").arg(error));
            return;
        }
        const bool wasHosting = m_hostingWorld;
        m_hostingWorld = true;
        emit hostedWorldChanged();
        if (!wasHosting) {
            emit notice(access == "party" ? tr("Your LAN world is open to your party — no port forwarding needed.")
                                          : tr("Your LAN world is open to your friends and party — no port forwarding needed."),
                        "world", {});
        }
    });
}

void PartyClient::requestWorldConnection(const QString& hostId, ConnectCallback callback)
{
    if (!isConnected()) {
        callback(false, {}, {}, tr("not connected to the party server"), {});
        return;
    }
    call("POST", "/api/v1/world/connect", QJsonObject{ { "hostId", hostId } }, true,
         [this, callback](bool ok, const QJsonObject& reply, const QString& error) {
             if (!ok) {
                 callback(false, {}, {}, error, {});
                 return;
             }
             QList<DirectRoute> direct;
             for (const auto& v : reply.value("direct").toArray()) {
                 const auto o = v.toObject();
                 const int port = o.value("port").toInt();
                 if (!o.value("host").toString().isEmpty() && port > 0 && port < 65536)
                     direct.append({ o.value("host").toString(), static_cast<quint16>(port), o.value("kind").toString() });
             }
             auto relay = reply.value("relay").toObject();
             if (relay.value("port").toInt() > 0)
                 m_relayPort = static_cast<quint16>(relay.value("port").toInt());
             if (!relay.value("host").toString().isEmpty())
                 m_relayHostOverride = relay.value("host").toString();
             callback(true, reply.value("connId").toString(), reply.value("token").toString(), {}, direct);
         });
}

void PartyClient::reportDirectJoin(const QString& connId)
{
    if (isConnected())
        call("POST", "/api/v1/world/direct", QJsonObject{ { "connId", connId } }, true, {});
}

// ------------------------------------------------------------------------------------------------ commands

void PartyClient::addFriend(const QString& name)
{
    command("/api/v1/friends/request", { { "name", name.trimmed() } }, [this](bool ok, const QJsonObject& reply, const QString&) {
        if (!ok)
            return;
        const auto who = PartyPerson::fromJson(reply.value("user")).name;
        if (reply.value("status").toString() == "friends")
            emit notice(tr("You and %1 are now friends.").arg(who), "friend_accepted", {});
        else
            emit notice(tr("Friend request sent to %1.").arg(who), "friend_sent", {});
    });
}

void PartyClient::acceptFriend(const QString& id)
{
    command("/api/v1/friends/accept", { { "id", id } });
}

void PartyClient::declineFriend(const QString& id)
{
    command("/api/v1/friends/decline", { { "id", id } });
}

void PartyClient::removeFriend(const QString& id)
{
    command("/api/v1/friends/remove", { { "id", id } });
}

void PartyClient::createParty()
{
    command("/api/v1/party/create", {});
}

void PartyClient::inviteById(const QString& id)
{
    command("/api/v1/party/invite", { { "id", id } }, [this](bool ok, const QJsonObject& reply, const QString&) {
        if (!ok)
            return;
        const auto to = PartyPerson::fromJson(reply.value("invite").toObject().value("to")).name;
        emit notice(
            reply.value("online").toBool() ? tr("Invited %1.").arg(to) : tr("Invited %1 — they'll see it when they come online.").arg(to),
            "invite_sent", {});
    });
}

void PartyClient::inviteByName(const QString& name)
{
    command("/api/v1/party/invite", { { "name", name.trimmed() } }, [this](bool ok, const QJsonObject& reply, const QString&) {
        if (!ok)
            return;
        const auto to = PartyPerson::fromJson(reply.value("invite").toObject().value("to")).name;
        emit notice(tr("Invited %1.").arg(to), "invite_sent", {});
    });
}

void PartyClient::acceptInvite(const QString& inviteId)
{
    command("/api/v1/party/accept", { { "inviteId", inviteId } });
}

void PartyClient::declineInvite(const QString& inviteId)
{
    command("/api/v1/party/decline", { { "inviteId", inviteId } });
}

void PartyClient::joinParty(const QString& code)
{
    command("/api/v1/party/join", { { "code", code.trimmed().toUpper() } });
}

void PartyClient::leaveParty()
{
    command("/api/v1/party/leave", {});
}

void PartyClient::kickMember(const QString& id)
{
    command("/api/v1/party/kick", { { "id", id } });
}

void PartyClient::promoteMember(const QString& id)
{
    command("/api/v1/party/promote", { { "id", id } });
}

void PartyClient::setPartyOpen(bool open)
{
    command("/api/v1/party/settings", { { "open", open } });
}

void PartyClient::setReady(bool ready)
{
    command("/api/v1/party/ready", { { "ready", ready } });
}

void PartyClient::sendChat(const QString& text)
{
    if (text.trimmed().isEmpty())
        return;
    command("/api/v1/party/chat", { { "text", text } });
}

void PartyClient::announceLaunch(const PartyInstanceInfo& instance, const QString& server)
{
    QJsonObject body{ { "instance", instance.toJson() } };
    if (!server.isEmpty())
        body["server"] = server;
    command("/api/v1/party/launch", body, [this](bool ok, const QJsonObject& reply, const QString&) {
        if (ok && reply.value("notified").toInt() > 0)
            emit notice(tr("Your party has been asked to join you."), "launch_sent", {});
    });
}

// ------------------------------------------------------------------------------------------------ HTTP helpers

QNetworkRequest PartyClient::makeRequest(const QString& path, bool auth) const
{
    auto base = m_base.toString(QUrl::StripTrailingSlash);
    QNetworkRequest request{ QUrl(base + path) };
    request.setHeader(QNetworkRequest::UserAgentHeader, APPLICATION->getUserAgent());
    request.setRawHeader("Accept", "application/json");
    if (auth && !m_token.isEmpty())
        request.setRawHeader("Authorization", "Bearer " + m_token.toUtf8());
    return request;
}

void PartyClient::call(const QByteArray& verb, const QString& path, const QJsonObject& body, bool auth, ReplyCallback callback)
{
    auto request = makeRequest(path, auth);
    request.setTransferTimeout(20000);
    QNetworkReply* reply = nullptr;
    if (verb == "GET") {
        reply = APPLICATION->network()->get(request);
    } else {
        request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
        reply = APPLICATION->network()->post(request, QJsonDocument(body).toJson(QJsonDocument::Compact));
    }
    connect(reply, &QNetworkReply::finished, this, [reply, callback] {
        reply->deleteLater();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const auto data = reply->readAll();
        const auto obj = QJsonDocument::fromJson(data).object();
        if (reply->error() == QNetworkReply::NoError && status >= 200 && status < 300) {
            if (callback)
                callback(true, obj, {});
            return;
        }
        QString error = obj.value("message").toString();
        if (error.isEmpty())
            error = status ? tr("HTTP error %1").arg(status) : reply->errorString();
        if (callback)
            callback(false, obj, error);
    });
}

void PartyClient::command(const QString& path, const QJsonObject& body, ReplyCallback callback)
{
    if (!isConnected() || m_token.isEmpty()) {
        emit commandFailed(tr("You're not connected to the party server."));
        return;
    }
    call("POST", path, body, true, [this, callback](bool ok, const QJsonObject& reply, const QString& error) {
        if (!ok) {
            if (reply.value("error").toString() == "unauthorized")
                reconnectSoon();
            emit commandFailed(error);
        }
        if (callback)
            callback(ok, reply, error);
    });
}
