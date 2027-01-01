// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  Lobby / party support
 *
 *  The party flow (create, invite, accept, leader, kick, leave, disband) and its wording follow OneClient's
 *  open-source party system: Polyfrost/OneLauncher, packages/oneclient_polyplus and oneclient_app (GPL-3.0).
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

#include "MojangProof.h"

#include <QJsonArray>
#include <QFile>
#include <QFileInfo>
#include <QDateTime>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkInterface>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUrlQuery>

#include "Application.h"
#include "BaseInstance.h"
#include "BuildConfig.h"
#include "InstanceList.h"
#include "minecraft/auth/AccountList.h"
#include "brthrhd/Cosmetics.h"
#include "party/GameActivityMonitor.h"
#include "party/PartySocket.h"
#include "party/PartyTunnels.h"
#include "party/PartyUpnp.h"
#include "settings/Setting.h"
#include "settings/SettingsObject.h"
#include "tasks/Task.h"

namespace {
constexpr int kMaxChatLog = 200;
constexpr int kPingIntervalMs = 30000;
}  // namespace

PartyClient::PartyClient(QObject* parent) : QObject(parent)
{
    qRegisterMetaType<PartyPerson>();
    qRegisterMetaType<PartyChatMessage>();
    qRegisterMetaType<FriendMessage>();
    qRegisterMetaType<PartyLaunchRequest>();

    m_activity = new GameActivityMonitor(this);
    m_tunnels = new PartyTunnels(this);

    m_reconnectTimer.setSingleShot(true);
    connect(&m_reconnectTimer, &QTimer::timeout, this, &PartyClient::connectToServer);
    m_presenceTimer.setSingleShot(true);
    m_presenceTimer.setInterval(400);
    connect(&m_presenceTimer, &QTimer::timeout, this, &PartyClient::sendPresenceNow);
    m_pingTimer.setInterval(kPingIntervalMs);
    connect(&m_pingTimer, &QTimer::timeout, this, [this] {
        if (m_socket && m_socket->isOpen())
            m_socket->sendText(QStringLiteral("ping"));
    });

    // picks and settings changed in game (V Config's BRTHRHD Cosmetics page)
    m_inGameCosmeticsTimer.setInterval(1500);
    connect(&m_inGameCosmeticsTimer, &QTimer::timeout, this, [this] {
        if (Cosmetics::collectInGameChanges()) {
            pushCosmetics();
            emit cosmeticsChangedInGame();
        }
    });
    m_inGameCosmeticsTimer.start();
    m_gameTicketTimer.setInterval(30 * 60 * 1000);
    connect(&m_gameTicketTimer, &QTimer::timeout, this, [this] { refreshGameTicket(false); });
    m_gameTicketTimer.start();

    connect(m_activity, &GameActivityMonitor::activityChanged, this, [this] { m_presenceTimer.start(); });
    connect(m_activity, &GameActivityMonitor::lanWorldOpened, this, &PartyClient::onLanWorldOpened);
    connect(m_activity, &GameActivityMonitor::lanWorldClosed, this, &PartyClient::onLanWorldClosed);
    connect(m_tunnels, &PartyTunnels::tunnelMessage, this, [this](const QString& message) { say(message, {}, "tunnel"); });
    m_upnp = new PartyUpnp(this);
    connect(m_upnp, &PartyUpnp::mapped, this, [this](quint16 port) {
        qDebug() << "[party] UPnP mapped the LAN world to external port" << port;
        m_presenceTimer.start();
    });
    connect(m_upnp, &PartyUpnp::failed, this, [this](const QString& reason) {
        if (m_hostingWorld)
            say(tr("Direct connections are off for this world"), tr("%1. Friends still join through the party relay.").arg(reason), "world");
    });

    connect(APPLICATION->settings(), &SettingsObject::SettingChanged, this, [this](const Setting& setting, QVariant) {
        const auto id = setting.id();
        if (id == "PartyServerUrl") {
            if (configuredUrl().isValid() && !configuredUrl().host().isEmpty())
                reconnectSoon();
            else
                disconnectFromServer();
        } else if (id == "PartyShareServer" || id == "PartyWorldAccess") {
            if (id == "PartyWorldAccess" && APPLICATION->settings()->get("PartyWorldAccess").toString() == "nobody")
                onLanWorldClosed({});
            m_presenceTimer.start();
        } else if (id == "BadgesShow") {
            Cosmetics::refreshRunningGames();
        } else if (id == "PartyDirectWorlds") {
            if (APPLICATION->settings()->get("PartyDirectWorlds").toBool() && m_tunnels->hostedLanPort() > 0)
                m_upnp->map(static_cast<quint16>(m_tunnels->hostedLanPort()));
            else
                m_upnp->unmap();
            m_presenceTimer.start();
        }
    });
    connect(APPLICATION->accounts(), &AccountList::defaultAccountChanged, this, [this] {
        Cosmetics::setGameTicket({});  // it was the other account's
        if (m_wantConnected)
            reconnectSoon();
    });
}

PartyClient::~PartyClient()
{
    ++m_generation;
    if (m_socket)
        m_socket->disconnect(this);
}

// ------------------------------------------------------------------------------------------------ state

QUrl PartyClient::configuredUrl()
{
    auto text = APPLICATION->settings()->get("PartyServerUrl").toString().trimmed();
    if (text.isEmpty())
        text = BuildConfig.PARTY_SERVER_URL.trimmed();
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

QString PartyClient::nameOf(const QString& id) const
{
    if (id == m_me.id)
        return m_me.name;
    if (auto p = findPerson(id))
        return p->name;
    return tr("Someone");
}

QByteArray PartyClient::userAgent() const
{
    return APPLICATION->getUserAgent().toUtf8();
}

QUrl PartyClient::relayUrl(const QString& connId, const QString& role, const QString& secret) const
{
    QUrl url = m_base;
    url.setScheme(m_base.scheme() == "http" ? "ws" : "wss");
    url.setPath(m_base.path(QUrl::FullyDecoded).chopped(m_base.path().endsWith('/') ? 1 : 0) + "/v1/relay/" + connId);
    QUrlQuery query;
    query.addQueryItem("role", role);
    query.addQueryItem("secret", secret);
    url.setQuery(query);
    return url;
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
    m_pingTimer.stop();
    if (m_socket) {
        auto socket = m_socket;
        m_socket = nullptr;
        socket->disconnect(this);
        socket->close();
        QTimer::singleShot(5000, socket, &QObject::deleteLater);
    }
}

void PartyClient::clearData()
{
    const bool hadData = m_me.isValid() || !m_friends.isEmpty() || m_party.isValid() || !m_invites.isEmpty() || !m_sentInvites.isEmpty();
    m_me = {};
    m_badge = {};
    m_friends.clear();
    m_incoming.clear();
    m_outgoing.clear();
    m_party = {};
    m_invites.clear();
    m_sentInvites.clear();
    m_messages.clear();
    m_moreMessages.clear();
    m_lastPresence = {};
    if (hadData) {
        emit meChanged();
        emit friendsChanged();
        emit partyChanged();
        emit invitesChanged();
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
    call("GET", "/v1/info", {}, false, [this, gen](bool ok, const QJsonObject& reply, const QString& error) {
        if (gen != m_generation)
            return;
        if (!ok) {
            fail(tr("Party server unreachable: %1").arg(error), true);
            return;
        }
        if (reply.value("service").toString() != "brthrhd-party" || reply.value("version").toInt() < 2) {
            fail(tr("That party server is too old for this launcher. Use the default server (leave the address empty)."), false);
            return;
        }
        m_serverName = reply.value("name").toString();
        m_providers = reply.value("providers").toArray();
        m_allowOffline = reply.value("allow_offline").toBool();
        authenticate(gen);
    });
}

void PartyClient::disconnectFromServer()
{
    m_wantConnected = false;
    m_reconnectTimer.stop();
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
            fail(tr("Parties need an Ely.by or Microsoft account. Offline accounts can't be verified, so they can't join parties. Add or select one with the account button (top right)."), false);
            return;
        }
        call("POST", "/v1/auth/offline", QJsonObject{ { "username", m_account->profileName() } }, false,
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
    m_byCertificate = false;
    for (const auto& p : m_providers) {
        if (p.toObject().value("id").toString() == m_providerId)
            m_byCertificate = p.toObject().value("proof").toString() == MojangProof::KIND;
    }
    requestChallenge(gen, true);
}

void PartyClient::requestChallenge(quint64 gen, bool allowRefresh)
{
    call("POST", "/v1/auth/challenge", QJsonObject{ { "provider", m_providerId } }, false, [this, gen, allowRefresh](bool ok, const QJsonObject& reply, const QString& error) {
        if (gen != m_generation)
            return;
        if (!ok) {
            fail(tr("Party server error: %1").arg(error), true);
            return;
        }
        const auto challengeId = reply.value("challenge_id").toString(), serverId = reply.value("server_id").toString();
        if (m_byCertificate)
            prove(gen, challengeId, serverId, allowRefresh);
        else
            sessionJoin(gen, 0, challengeId, serverId, allowRefresh, 0);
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
        proofFailed(gen, lastStatus, allowRefresh);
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

void PartyClient::proofFailed(quint64 gen, int status, bool allowRefresh)
{
    if (allowRefresh && (status == 401 || status == 403)) {
        // the stored token is probably stale: refresh the account once and try again
        refreshAccountThen(gen, [this, gen] { requestChallenge(gen, false); });
        return;
    }
    fail(tr("Your account could not be verified (HTTP %1). Try logging in to it again in Settings → Accounts.").arg(status),
         status == 0 || status == 429 || status >= 500);
}

void PartyClient::prove(quint64 gen, const QString& challengeId, const QString& serverId, bool allowRefresh)
{
    const QString uuid = m_account->profileId().remove('-').toLower();
    auto prepare = [](const QString& url) {
        QNetworkRequest request{ QUrl(url) };
        request.setHeader(QNetworkRequest::UserAgentHeader, APPLICATION->getUserAgent());
        request.setTransferTimeout(15000);
        return request;
    };
    auto answerOf = [](QNetworkReply* reply) {
        return reply->error() == QNetworkReply::NoError ? QJsonDocument::fromJson(reply->readAll()).object() : QJsonObject();
    };
    auto statusOf = [](QNetworkReply* reply) { return reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(); };

    // the certificate lasts two days, and Mojang doesn't like to be asked for it often
    if (m_certificateOf != uuid || !MojangProof::isGood(m_certificate)) {
        auto request = prepare("https://api.minecraftservices.com/player/certificates");
        request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
        request.setRawHeader("Authorization", "Bearer " + m_account->accessToken().toUtf8());
        auto reply = APPLICATION->network()->post(request, QByteArray());
        connect(reply, &QNetworkReply::finished, this, [=, this] {
            reply->deleteLater();
            if (gen != m_generation)
                return;
            const auto certificate = answerOf(reply);
            if (!MojangProof::isGood(certificate)) {
                qWarning() << "[party] no player certificate:" << statusOf(reply) << reply->errorString();
                proofFailed(gen, statusOf(reply), allowRefresh);
                return;
            }
            m_certificate = certificate;
            m_certificateOf = uuid;
            prove(gen, challengeId, serverId, allowRefresh);
        });
        return;
    }
    auto reply = APPLICATION->network()->get(
        prepare("https://sessionserver.mojang.com/session/minecraft/profile/" + uuid + "?unsigned=false"));
    connect(reply, &QNetworkReply::finished, this, [=, this] {
        reply->deleteLater();
        if (gen != m_generation)
            return;
        const auto proof = MojangProof::make(m_certificate, answerOf(reply), uuid, m_base, serverId);
        if (proof.isEmpty()) {
            qWarning() << "[party] no signed profile:" << statusOf(reply) << reply->errorString();
            proofFailed(gen, statusOf(reply), allowRefresh);
            return;
        }
        verify(gen, challengeId, proof);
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

void PartyClient::verify(quint64 gen, const QString& challengeId, const QJsonObject& proof)
{
    QJsonObject body{ { "challenge_id", challengeId }, { "username", m_account->profileName() } };
    if (!proof.isEmpty())
        body["proof"] = proof;
    call("POST", "/v1/auth/verify", body, false, [this, gen](bool ok, const QJsonObject& reply, const QString& error) {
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
    m_me = PartyPerson::fromJson(reply.value("player"));
    emit meChanged();
    openSocket(gen);
}

// ------------------------------------------------------------------------------------------------ live connection

void PartyClient::openSocket(quint64 gen)
{
    m_socket = new PartySocket(this);
    QUrl url = m_base;
    url.setScheme(m_base.scheme() == "http" ? "ws" : "wss");
    url.setPath(m_base.path(QUrl::FullyDecoded).chopped(m_base.path().endsWith('/') ? 1 : 0) + "/v1/ws");
    connect(m_socket, &PartySocket::textReceived, this, [this, gen](const QString& text) {
        if (gen != m_generation || text == "pong")
            return;
        const auto doc = QJsonDocument::fromJson(text.toUtf8());
        if (doc.isObject())
            handlePacket(doc.object());
    });
    connect(m_socket, &PartySocket::closed, this, [this, gen](int code, const QString& reason) {
        if (gen != m_generation)
            return;
        qDebug() << "[party] connection closed" << code << reason;
        if (code == 4001) {
            // our sign-in expired: get a new one right away
            fail(tr("Party session expired, signing in again…"), true);
            m_reconnectTimer.start(500);
            return;
        }
        fail(tr("Lost connection to the party server."), true);
    });
    m_socket->open(url, m_token.toUtf8(), userAgent());
    m_pingTimer.start();
}

void PartyClient::say(const QString& title, const QString& body, const QString& kind, QJsonObject data)
{
    if (!body.isEmpty())
        data.insert("body", body);
    emit notice(title, kind, data);
}

void PartyClient::updatePerson(const PartyPerson& person)
{
    bool changed = false;
    for (auto& f : m_friends) {
        if (f.id == person.id) {
            const int unread = f.unread;  // state updates don't carry the unread count
            f = person;
            f.unread = unread;
            changed = true;
        }
    }
    if (changed)
        emit friendsChanged();
    for (auto& m : m_party.members) {
        if (m.id == person.id) {
            const auto joined = m.joinedAt;
            m = person;
            m.joinedAt = joined;
            emit partyChanged();
        }
    }
    if (person.id == m_me.id) {
        m_me = person;
        emit meChanged();
    }
}

void PartyClient::handlePacket(const QJsonObject& packet)
{
    const auto type = packet.value("type").toString();
    if (type == "Hello") {
        m_me = PartyPerson::fromJson(packet.value("me"));
        applyFriends(packet.value("friends").toObject());
        const bool hadParty = m_party.isValid();
        applyParty(packet.value("party"), false);
        if (hadParty && !m_party.isValid())
            say(tr("You're no longer in your party"), tr("It may have expired or closed while you were offline."), "party_lost");
        const auto invites = packet.value("invites").toObject();
        m_invites.clear();
        for (const auto& v : invites.value("incoming").toArray())
            m_invites.append(PartyInvite::fromJson(v));
        m_sentInvites.clear();
        for (const auto& v : invites.value("outgoing").toArray())
            m_sentInvites.append(PartyInvite::fromJson(v));
        emit invitesChanged();
        m_reconnectAttempts = 0;
        m_lastPresence = {};
        setState(State::Connected);
        pushCosmetics();
        refreshGameTicket(true);
        applyBadge(packet.value("badge").toObject());
        emit meChanged();
        sendPresenceNow();
    } else if (type == "PartyUpdated") {
        applyParty(packet.value("party"), true);
    } else if (type == "PartyMemberStateChanged") {
        if (packet.value("party_id").toString() != m_party.id)
            return;
        const auto id = packet.value("player").toString();
        for (auto& m : m_party.members) {
            if (m.id == id)
                m.status = PartyStatus::fromJson(packet.value("online").toBool(), packet.value("state"));
        }
        emit partyChanged();
    } else if (type == "PartyLeft") {
        const auto reason = packet.value("reason").toString();
        const bool wasLeader = isLeader();
        const auto leaderName = m_party.leader() ? m_party.leader()->name : QString();
        m_party = {};
        m_sentInvites.clear();
        m_chat.clear();
        emit partyChanged();
        emit invitesChanged();
        if (reason == "kicked") {
            say(tr("You were removed from the party"), tr("You can rejoin if you're invited again."), "party_kicked");
        } else if (reason == "disbanded") {
            if (m_expectLeave == "disbanded" || wasLeader)
                say(tr("Party disbanded"), tr("All members have been removed."), "party_disbanded");
            else
                say(tr("The party was disbanded"), tr("The leader closed it. Start your own anytime."), "party_disbanded");
        } else if (reason == "left") {
            if (m_expectLeave == "left")
                say(tr("You left the party"), tr("You can create or join another party anytime."), "party_left");
        } else {
            say(tr("You're no longer in your party"), tr("It may have expired or closed while you were offline."), "party_lost");
        }
        Q_UNUSED(leaderName)
        m_expectLeave.clear();
    } else if (type == "PartyInviteReceived") {
        const auto inv = PartyInvite::fromJson(packet.value("invite"));
        m_invites.removeIf([&](const PartyInvite& i) { return i.id == inv.id; });
        m_invites.append(inv);
        emit invitesChanged();
        QJsonObject data{ { "inviteId", inv.id }, { "from", packet.value("invite").toObject().value("sender_player") } };
        say(tr("%1 invited you to their party").arg(inv.sender.name), tr("Open the Party tab to accept or decline."), "party_invite", data);
    } else if (type == "PartyInviteSent") {
        const auto inv = PartyInvite::fromJson(packet.value("invite"));
        m_sentInvites.removeIf([&](const PartyInvite& i) { return i.id == inv.id; });
        m_sentInvites.append(inv);
        emit invitesChanged();
    } else if (type == "PartyInviteUpdated") {
        const auto id = packet.value("invite_id").toString();
        const auto status = packet.value("status").toString();
        for (const auto& inv : m_sentInvites) {
            if (inv.id == id && status == "declined" && inv.sender.id == m_me.id)
                say(tr("%1 declined your invite").arg(inv.recipient.name), {}, "invite_declined");
        }
        const auto before = m_invites.size() + m_sentInvites.size();
        if (status != "pending") {
            m_invites.removeIf([&](const PartyInvite& i) { return i.id == id; });
            m_sentInvites.removeIf([&](const PartyInvite& i) { return i.id == id; });
        }
        if (before != m_invites.size() + m_sentInvites.size())
            emit invitesChanged();
    } else if (type == "FriendsUpdated") {
        applyFriends(packet.value("friends").toObject());
    } else if (type == "FriendRequestReceived") {
        const auto from = PartyPerson::fromJson(packet.value("player"));
        say(tr("%1 sent you a friend request").arg(from.name), {}, "friend_request", { { "from", packet.value("player") } });
    } else if (type == "FriendAdded") {
        const auto who = PartyPerson::fromJson(packet.value("player"));
        say(tr("You and %1 are now friends").arg(who.name), tr("Invite them to a party anytime."), "friend_accepted",
            { { "from", packet.value("player") } });
    } else if (type == "FriendStateChanged") {
        updatePerson(PartyPerson::fromJson(packet.value("player")));
    } else if (type == "FriendRemoved") {
        const auto id = packet.value("player").toString();
        if (m_friends.removeIf([&](const PartyPerson& p) { return p.id == id; }))
            emit friendsChanged();
    } else if (type == "PartyChat") {
        PartyChatMessage msg;
        msg.from = PartyPerson::fromJson(packet.value("from"));
        msg.text = packet.value("text").toString();
        msg.time = QDateTime::fromString(packet.value("at").toString(), Qt::ISODateWithMs).toLocalTime();
        if (!msg.time.isValid())
            msg.time = QDateTime::currentDateTime();
        m_chat.append(msg);
        while (m_chat.size() > kMaxChatLog)
            m_chat.removeFirst();
        emit chatReceived(msg);
    } else if (type == "FriendMessage") {
        const auto msg = FriendMessage::fromJson(packet.value("message"));
        const bool mine = msg.from == m_me.id;
        const QString other = mine ? msg.to : msg.from;
        addMessage(other, msg);
        if (!mine) {
            if (auto f = findPerson(other))
                setUnread(other, f->unread + 1);
            auto from = PartyPerson::fromJson(packet.value("from"));
            if (auto f = findPerson(other))
                from = *f;
            emit friendMessageReceived(msg, from);
        }
    } else if (type == "FriendMessagesRead") {
        setUnread(packet.value("player").toString(), 0);
    } else if (type == "PartyLaunch") {
        PartyLaunchRequest req;
        req.by = PartyPerson::fromJson(packet.value("by"));
        req.instance = PartyInstanceInfo::fromJson(packet.value("instance"));
        req.server = packet.value("server").toString();
        req.worldHostId = packet.value("world_host").toString();
        if (!req.worldHostId.isEmpty()) {
            if (auto host = m_party.member(req.worldHostId))
                req.worldName = host->status.worldName;
        }
        emit partyLaunchRequested(req);
    } else if (type == "WorldConnect") {
        const auto guest = PartyPerson::fromJson(packet.value("guest"));
        m_tunnels->acceptHostConnection(packet.value("conn").toString(), packet.value("secret").toString(), guest.name);
        say(tr("%1 is joining your world").arg(guest.name), {}, "world_join", { { "from", packet.value("guest") } });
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

void PartyClient::applyParty(const QJsonValue& value, bool announce)
{
    const auto before = m_party;
    m_party = PartyInfo::fromJson(value);
    if (announce && before.isValid() && m_party.isValid() && before.id == m_party.id) {
        // what changed, for the chat log and toasts
        for (const auto& m : m_party.members) {
            if (!before.member(m.id) && m.id != m_me.id)
                say(tr("%1 joined the party").arg(m.name), {}, "party_join");
        }
        for (const auto& m : before.members) {
            if (!m_party.member(m.id) && m.id != m_me.id)
                say(tr("%1 left the party").arg(m.name), {}, "party_leave");
        }
        if (before.leaderId != m_party.leaderId) {
            const auto name = m_party.leaderId == m_me.id ? tr("You") : nameOf(m_party.leaderId);
            if (m_party.leaderId == m_me.id)
                say(tr("You're now the party leader"), tr("You can now invite, kick and manage the party."), "party_leader");
            else
                say(tr("%1 is now the leader").arg(name), tr("They can now manage the party."), "party_leader");
        }
    }
    if (!m_party.isValid())
        m_chat.clear();
    emit partyChanged();
}

// ------------------------------------------------------------------------------------------------ presence & worlds

void PartyClient::sendPresenceNow()
{
    if (!isConnected())
        return;
    const auto activity = m_activity->current();
    QJsonObject location;
    if (!activity.running) {
        location["kind"] = "launcher";
    } else if (activity.lanPort > 0 && m_hostingWorld) {
        location["kind"] = "hosted_world";
    } else if (!activity.server.isEmpty() && !activity.viaTunnel) {
        location["kind"] = "server";
        if (APPLICATION->settings()->get("PartyShareServer").toBool()) {
            location["server"] = activity.server;
            location["display"] = activity.server.section(':', 0, 0);
        }
    } else if (activity.singleplayer || activity.viaTunnel) {
        location["kind"] = "singleplayer";
    } else {
        location["kind"] = "menu";
    }
    QJsonObject body{ { "location", location } };
    if (activity.running)
        body["instance"] = activity.instance.toJson();
    if (m_hostingWorld && m_tunnels->hostedLanPort() > 0) {
        QJsonObject world{ { "name", m_hostedWorldName },
                           { "lan_port", m_tunnels->hostedLanPort() },
                           { "access", APPLICATION->settings()->get("PartyWorldAccess").toString() } };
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
        world["lan"] = lan;
        if (APPLICATION->settings()->get("PartyDirectWorlds").toBool() && m_upnp->isMapped())
            world["public_port"] = m_upnp->externalPort();
        body["world"] = world;
    }
    body["share_server"] = APPLICATION->settings()->get("PartyShareServer").toBool();
    if (body == m_lastPresence)
        return;
    m_lastPresence = body;
    call("PUT", "/v1/presence", body, true, {});
}

void PartyClient::refreshGameTicket(bool now)
{
    // it is good for 48 hours
    constexpr qint64 kFresh = 12 * 3600 * 1000;
    if (!isConnected() || (!now && QDateTime::currentMSecsSinceEpoch() - m_gameTicketAt < kFresh))
        return;
    if (!cosmeticsSyncable()) {
        Cosmetics::setGameTicket({});
        return;
    }
    call("POST", "/v1/game/ticket", {}, true, [this](bool ok, const QJsonObject& reply, const QString&) {
        if (!ok)
            return;
        m_gameTicketAt = QDateTime::currentMSecsSinceEpoch();
        Cosmetics::setGameTicket(reply.value("ticket").toString());
    });
}

void PartyClient::applyBadge(const QJsonObject& badge)
{
    m_badge = {};
    if (!badge.isEmpty()) {
        m_badge.known = true;
        m_badge.premium = badge.value("premium").toBool();
        m_badge.style = badge.value("style").toString() == "v" ? "v" : "star";
        m_badge.stars = badge.value("stars").toBool(true);
        m_badge.nametag = badge.value("nametag").toString();
        // others only get to see it when it's certain who you are
        Cosmetics::setOwnBadge(m_me.uuid, cosmeticsSyncable() ? m_badge.picture() : QString(), m_badge.nametag);
    }
    emit badgeChanged();
}

void PartyClient::setBadge(const QString& style, bool stars, const QString& nametag, ReplyCallback callback)
{
    call("PUT", "/v1/badge", { { "style", style }, { "stars", stars }, { "nametag", nametag } }, true,
         [this, callback, gen = m_generation, save = ++m_badgeSave](bool ok, const QJsonObject& reply, const QString& error) {
             // an answer that a newer change has overtaken would only undo that one on screen
             if (save != m_badgeSave)
                 return;
             if (ok && gen == m_generation)
                 applyBadge(reply.value("badge").toObject());
             callback(ok, reply, error);
         });
}

void PartyClient::activatePremium(const QString& code, ReplyCallback callback)
{
    call("POST", "/v1/badge/activate", { { "code", code } }, true, [this, callback, gen = m_generation](bool ok, const QJsonObject& reply, const QString& error) {
        if (ok && gen == m_generation)  // still the same account
            applyBadge(reply.value("badge").toObject());
        callback(ok, reply, error);
    });
}

void PartyClient::pushCosmetics()
{
    // in game players are known by their account UUID, which only a verified sign-in proves
    if (!isConnected() || (!m_me.verified && !m_allowOffline))
        return;
    const auto sel = Cosmetics::current();
    // the afterimage style is the wearer's: everyone sees your trail the way you picked it
    QJsonObject body = sel.toJson();
    body["smear"] = APPLICATION->settings()->get("CosmeticsSmearStyle").toString() == "surge" ? "surge" : "classic";
    body["smear_fast"] = APPLICATION->settings()->get("CosmeticsSmearFastOnly").toBool();
    auto save = [this, body] { call("PUT", "/v1/cosmetics/me", body, true, [](bool, const QJsonObject&, const QString&) {}); };
    if (!Cosmetics::isCustomCape(sel.cape) || m_uploadedCapes.contains(sel.cape)) {
        save();
        return;
    }
    // a drawn cape: the server needs the picture before anyone can wear it
    QFile f(Cosmetics::customCapeFile(sel.cape));
    if (!f.open(QIODevice::ReadOnly))
        return;
    auto request = makeRequest("/v1/cosmetics/capes", true);
    request.setTransferTimeout(120000);  // a 4K cape can be several MB
    request.setHeader(QNetworkRequest::ContentTypeHeader, "image/png");
    auto reply = APPLICATION->network()->sendCustomRequest(request, "PUT", f.readAll());
    connect(reply, &QNetworkReply::finished, this, [this, reply, id = sel.cape, save] {
        reply->deleteLater();
        const auto obj = QJsonDocument::fromJson(reply->readAll()).object();
        if (reply->error() != QNetworkReply::NoError || obj.value("id").toString() != id) {
            qWarning() << "Couldn't upload cape" << id << reply->errorString() << obj.value("message").toString();
            return;
        }
        m_uploadedCapes.insert(id);
        save();
    });
}

Cosmetics::Selection PartyClient::memberCosmetics(const QString& uuidIn)
{
    const QString uuid = QString(uuidIn).remove('-').toLower();
    if (uuid.size() != 32 || m_base.isEmpty())
        return {};
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (now - m_memberCosmeticsAsked.value(uuid, 0) > 60000 && !m_memberCosmeticsWanted.contains(uuid)) {
        m_memberCosmeticsAsked.insert(uuid, now);
        m_memberCosmeticsWanted << uuid;
        if (m_memberCosmeticsWanted.size() == 1)
            QTimer::singleShot(200, this, &PartyClient::fetchMemberCosmetics);
    }
    return m_memberCosmetics.value(uuid);
}

void PartyClient::fetchMemberCosmetics()
{
    const QStringList uuids = m_memberCosmeticsWanted.mid(0, 50);
    m_memberCosmeticsWanted.clear();
    if (uuids.isEmpty())
        return;
    auto request = makeRequest("/v1/cosmetics?uuids=" + uuids.join(','), false);
    request.setTransferTimeout(20000);
    auto reply = APPLICATION->network()->get(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply, uuids] {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError)
            return;
        const auto all = QJsonDocument::fromJson(reply->readAll()).object().value("cosmetics").toObject();
        bool changed = false;
        for (const auto& uuid : uuids) {
            const auto o = all.value(uuid).toObject();
            Cosmetics::Selection sel{ o.value("cape").toString(), o.value("head").toString(), o.value("back").toString(),
                                      o.value("arms").toString(), o.value("legs").toString(), {} };
            // someone's drawn cape: fetch the picture once
            if (Cosmetics::isCustomCape(sel.cape) && !QFileInfo::exists(Cosmetics::capeTexturePath(sel.cape))) {
                const QString id = sel.cape;
                auto capeRequest = makeRequest("/v1/cosmetics/capes/" + id + ".png", false);
                capeRequest.setTransferTimeout(120000);
                auto get = APPLICATION->network()->get(capeRequest);
                connect(get, &QNetworkReply::finished, this, [this, get, id] {
                    get->deleteLater();
                    const QByteArray png = get->readAll();
                    if (get->error() == QNetworkReply::NoError && Cosmetics::saveRemoteCape(id, png))
                        emit memberCosmeticsChanged();
                });
            }
            if (!(m_memberCosmetics.value(uuid) == sel)) {
                m_memberCosmetics.insert(uuid, sel);
                changed = true;
            }
        }
        if (changed)
            emit memberCosmeticsChanged();
    });
}

void PartyClient::onLanWorldOpened(const QString& instanceId, int port)
{
    if (APPLICATION->settings()->get("PartyWorldAccess").toString() == "nobody")
        return;
    m_tunnels->setHostedLanPort(port);
    auto instance = APPLICATION->instances()->getInstanceById(instanceId);
    m_hostedWorldName = instance ? instance->name() : tr("LAN world");
    const bool was = m_hostingWorld;
    m_hostingWorld = true;
    emit hostedWorldChanged();
    if (APPLICATION->settings()->get("PartyDirectWorlds").toBool())
        m_upnp->map(static_cast<quint16>(port));
    m_presenceTimer.start();
    if (!was && isConnected()) {
        say(APPLICATION->settings()->get("PartyWorldAccess").toString() == "party" ? tr("Your world is open to your party")
                                                                                  : tr("Your world is open to your friends and party"),
            tr("No port forwarding needed."), "world");
    }
}

void PartyClient::onLanWorldClosed(const QString&)
{
    m_tunnels->setHostedLanPort(0);
    m_upnp->unmap();
    if (!m_hostingWorld)
        return;
    m_hostingWorld = false;
    emit hostedWorldChanged();
    m_presenceTimer.start();
}

void PartyClient::requestWorldConnection(const QString& hostId, ConnectCallback callback)
{
    if (!isConnected()) {
        callback(false, {}, {}, tr("not connected to the party server"), {});
        return;
    }
    call("POST", "/v1/worlds/" + QUrl::toPercentEncoding(hostId) + "/connect", {}, true,
         [callback](bool ok, const QJsonObject& reply, const QString& error) {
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
             callback(true, reply.value("conn").toString(), reply.value("secret").toString(), {}, direct);
         });
}

// ------------------------------------------------------------------------------------------------ commands

namespace {
QString enc(const QString& id)
{
    return QString::fromUtf8(QUrl::toPercentEncoding(id));
}
}  // namespace

void PartyClient::addFriend(const QString& name)
{
    command("POST", "/v1/friends/requests", { { "name", name.trimmed() } }, [this](bool ok, const QJsonObject& reply, const QString&) {
        if (!ok)
            return;
        const auto who = PartyPerson::fromJson(reply.value("player")).name;
        if (reply.value("status").toString() == "accepted")
            say(tr("You and %1 are now friends").arg(who), tr("Invite them to a party anytime."), "friend_accepted");
        else
            say(tr("Friend request sent to %1").arg(who), tr("They'll see it next time they're online."), "friend_sent");
    });
}

void PartyClient::acceptFriend(const QString& id)
{
    command("POST", "/v1/friends/requests/" + enc(id) + "/accept");
}

void PartyClient::declineFriend(const QString& id)
{
    command("DELETE", "/v1/friends/requests/" + enc(id));
}

void PartyClient::removeFriend(const QString& id)
{
    command("DELETE", "/v1/friends/" + enc(id));
}

void PartyClient::createParty()
{
    command("POST", "/v1/party", {}, [this](bool ok, const QJsonObject& reply, const QString&) {
        if (!ok)
            return;
        applyParty(reply, false);
        say(tr("Party created"), tr("Invite your friends!"), "party_created");
    });
}

void PartyClient::invite(const QString& playerId)
{
    const auto name = nameOf(playerId);
    command("POST", "/v1/party/invites", { { "player", playerId } }, [this, name](bool ok, const QJsonObject& reply, const QString&) {
        if (!ok)
            return;
        const auto inv = PartyInvite::fromJson(reply);
        if (!m_party.isValid())
            call("GET", "/v1/party", {}, true, [this](bool ok2, const QJsonObject& party, const QString&) {
                if (ok2 && !party.isEmpty())
                    applyParty(party, false);
            });
        m_sentInvites.removeIf([&](const PartyInvite& i) { return i.id == inv.id; });
        m_sentInvites.append(inv);
        emit invitesChanged();
        say(tr("Invite sent to %1").arg(name), tr("Waiting for them to respond."), "invite_sent");
    });
}

void PartyClient::acceptInvite(const QString& inviteId, bool leaveCurrent)
{
    QString leader;
    for (const auto& inv : m_invites) {
        if (inv.id == inviteId)
            leader = inv.sender.name;
    }
    if (leaveCurrent && inParty())
        m_expectLeave = "left";
    command("POST", "/v1/party/invites/" + enc(inviteId) + "/accept", { { "leave_current", leaveCurrent } },
            [this, inviteId, leader](bool ok, const QJsonObject& reply, const QString&) {
                if (!ok)
                    return;
                m_expectLeave.clear();
                m_invites.removeIf([&](const PartyInvite& i) { return i.id == inviteId; });
                emit invitesChanged();
                applyParty(reply, false);
                const auto host = m_party.leader() ? m_party.leader()->name : leader;
                say(tr("Joined %1's party").arg(host), tr("Have fun playing together!"), "party_joined");
            });
}

void PartyClient::declineInvite(const QString& inviteId)
{
    command("POST", "/v1/party/invites/" + enc(inviteId) + "/decline", {}, [this, inviteId](bool ok, const QJsonObject&, const QString&) {
        if (ok && m_invites.removeIf([&](const PartyInvite& i) { return i.id == inviteId; }))
            emit invitesChanged();
    });
}

void PartyClient::cancelInvite(const QString& inviteId)
{
    QString name;
    for (const auto& inv : m_sentInvites) {
        if (inv.id == inviteId)
            name = inv.recipient.name;
    }
    command("DELETE", "/v1/party/invites/" + enc(inviteId), {}, [this, inviteId, name](bool ok, const QJsonObject&, const QString&) {
        if (!ok)
            return;
        if (m_sentInvites.removeIf([&](const PartyInvite& i) { return i.id == inviteId; }))
            emit invitesChanged();
        say(tr("Invite to %1 cancelled").arg(name), tr("They can no longer join with this invite."), "invite_cancelled");
    });
}

void PartyClient::leaveParty()
{
    m_expectLeave = "left";
    command("POST", "/v1/party/leave");
}

void PartyClient::disbandParty()
{
    m_expectLeave = "disbanded";
    command("DELETE", "/v1/party");
}

void PartyClient::kickMember(const QString& id)
{
    const auto name = nameOf(id);
    command("DELETE", "/v1/party/members/" + enc(id), {}, [this, name](bool ok, const QJsonObject&, const QString&) {
        if (ok)
            say(tr("%1 was removed from the party").arg(name), tr("You can invite them again anytime."), "party_kick");
    });
}

void PartyClient::promoteMember(const QString& id)
{
    command("POST", "/v1/party/leader", { { "player", id } });
}

void PartyClient::setLeaderOnlyInvites(bool leaderOnly)
{
    command("PATCH", "/v1/party/settings", { { "invite_policy", leaderOnly ? "leader" : "members" } },
            [this](bool ok, const QJsonObject& reply, const QString&) {
                if (ok)
                    applyParty(reply, false);
            });
}

void PartyClient::sendChat(const QString& text)
{
    if (text.trimmed().isEmpty())
        return;
    command("POST", "/v1/party/chat", { { "text", text.trimmed() } });
}

int PartyClient::unreadMessages() const
{
    int n = 0;
    for (const auto& f : m_friends)
        n += f.unread;
    return n;
}

void PartyClient::addMessage(const QString& friendId, const FriendMessage& message)
{
    auto& list = m_messages[friendId];
    for (const auto& m : list)
        if (m.id == message.id)
            return;
    list.append(message);
    std::sort(list.begin(), list.end(), [](const FriendMessage& a, const FriendMessage& b) { return a.id < b.id; });
    emit messagesChanged(friendId);
}

void PartyClient::setUnread(const QString& friendId, int unread)
{
    for (auto& f : m_friends) {
        if (f.id == friendId && f.unread != unread) {
            f.unread = unread;
            emit friendsChanged();
        }
    }
}

void PartyClient::sendMessage(const QString& friendId, const QString& text)
{
    const auto t = text.trimmed();
    if (t.isEmpty())
        return;
    command("POST", "/v1/friends/" + QUrl::toPercentEncoding(friendId) + "/messages", { { "text", t } },
            [this, friendId](bool ok, const QJsonObject& reply, const QString&) {
                if (ok)
                    addMessage(friendId, FriendMessage::fromJson(reply.value("message")));
            });
}

void PartyClient::loadMessages(const QString& friendId, bool older)
{
    QString path = "/v1/friends/" + QUrl::toPercentEncoding(friendId) + "/messages";
    const auto have = m_messages.value(friendId);
    if (older && !have.isEmpty())
        path += "?before=" + QString::number(have.first().id);
    command("GET", path, {}, [this, friendId](bool ok, const QJsonObject& reply, const QString&) {
        if (!ok)
            return;
        auto& list = m_messages[friendId];
        for (const auto& v : reply.value("messages").toArray()) {
            const auto m = FriendMessage::fromJson(v);
            if (std::none_of(list.begin(), list.end(), [&](const FriendMessage& x) { return x.id == m.id; }))
                list.append(m);
        }
        std::sort(list.begin(), list.end(), [](const FriendMessage& a, const FriendMessage& b) { return a.id < b.id; });
        m_moreMessages[friendId] = reply.value("more").toBool();
        emit messagesChanged(friendId);
    });
}

void PartyClient::markMessagesRead(const QString& friendId)
{
    const auto f = findPerson(friendId);
    if (!f || f->unread == 0)
        return;
    setUnread(friendId, 0);
    command("POST", "/v1/friends/" + QUrl::toPercentEncoding(friendId) + "/messages/read");
}

void PartyClient::announceLaunch(const PartyInstanceInfo& instance, const QString& server)
{
    QJsonObject body{ { "instance", instance.toJson() } };
    if (!server.isEmpty())
        body["server"] = server;
    command("POST", "/v1/party/launch", body, [this](bool ok, const QJsonObject&, const QString&) {
        if (ok)
            say(tr("Your party has been asked to join you"), {}, "launch_sent");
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
    } else if (verb == "DELETE") {
        reply = APPLICATION->network()->deleteResource(request);
    } else {
        request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
        reply = APPLICATION->network()->sendCustomRequest(request, verb, QJsonDocument(body).toJson(QJsonDocument::Compact));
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

void PartyClient::command(const QByteArray& verb, const QString& path, const QJsonObject& body, ReplyCallback callback)
{
    if (!isConnected() || m_token.isEmpty()) {
        emit commandFailed(tr("You're not connected to the party server."));
        return;
    }
    call(verb, path, body, true, [this, callback](bool ok, const QJsonObject& reply, const QString& error) {
        if (!ok) {
            m_expectLeave.clear();
            if (reply.value("error").toString() == "unauthorized")
                reconnectSoon();
            emit commandFailed(error);
        }
        if (callback)
            callback(ok, reply, error);
    });
}
