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

#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QStringList>
#include <QTimer>
#include <QUrl>
#include <functional>

#include "minecraft/auth/MinecraftAccount.h"
#include "party/PartyTypes.h"

class QNetworkReply;
class QNetworkRequest;
class GameActivityMonitor;
class PartyTunnels;

/**
 * Client for the party server (see party-server/ in the repository).
 *
 * Identity is proven with the standard Minecraft session handshake against the account's own
 * auth service (Ely.by, Microsoft or an authlib-injector server), so the party server never sees tokens.
 * Commands are small JSON POSTs; updates arrive through a server-sent event stream.
 */
class PartyClient : public QObject {
    Q_OBJECT
   public:
    enum class State { NotConfigured, Disconnected, Connecting, Connected, Error };

    using ReplyCallback = std::function<void(bool ok, const QJsonObject& reply, const QString& error)>;
    struct DirectRoute {
        QString host;
        quint16 port = 0;
        QString kind;  // "lan" or "public"
    };
    using ConnectCallback =
        std::function<void(bool ok, const QString& connId, const QString& token, const QString& error, const QList<DirectRoute>& direct)>;

    explicit PartyClient(QObject* parent = nullptr);
    ~PartyClient() override;

    State state() const { return m_state; }
    bool isConnected() const { return m_state == State::Connected; }
    QString statusText() const;
    QString lastError() const { return m_lastError; }
    QString serverName() const { return m_serverName; }
    static QUrl configuredUrl();

    const PartyPerson& me() const { return m_me; }
    const QList<PartyPerson>& friends() const { return m_friends; }
    const QList<PartyPerson>& incomingRequests() const { return m_incoming; }
    const QList<PartyPerson>& outgoingRequests() const { return m_outgoing; }
    const PartyInfo& party() const { return m_party; }
    bool inParty() const { return m_party.isValid(); }
    bool isLeader() const;
    const QList<PartyInvite>& invites() const { return m_invites; }
    const QList<PartyChatMessage>& chatLog() const { return m_chat; }
    bool isHostingWorld() const { return m_hostingWorld; }
    QString hostedWorldName() const { return m_hostedWorldName; }
    /** Looks a person up in the party and the friend list. */
    const PartyPerson* findPerson(const QString& id) const;
    bool isFriend(const QString& id) const;

    GameActivityMonitor* activity() const { return m_activity; }
    PartyTunnels* tunnels() const { return m_tunnels; }
    QString relayHost() const;
    quint16 relayPort() const { return m_relayPort; }
    bool relayEnabled() const { return m_relayEnabled && m_relayPort != 0; }

   public slots:
    /** Called once at startup: connects when a server is configured and auto-connect is on. */
    void start();
    void connectToServer();
    void disconnectFromServer();

    void addFriend(const QString& name);
    void acceptFriend(const QString& id);
    void declineFriend(const QString& id);
    void removeFriend(const QString& id);

    void createParty();
    void inviteById(const QString& id);
    void inviteByName(const QString& name);
    void acceptInvite(const QString& inviteId);
    void declineInvite(const QString& inviteId);
    void joinParty(const QString& code);
    void leaveParty();
    void kickMember(const QString& id);
    void promoteMember(const QString& id);
    void setPartyOpen(bool open);
    void setReady(bool ready);
    void sendChat(const QString& text);
    void announceLaunch(const PartyInstanceInfo& instance, const QString& server);

    void requestWorldConnection(const QString& hostId, ConnectCallback callback);
    /** Tells the server a guest reached the host directly, so the unused relay slot is dropped. */
    void reportDirectJoin(const QString& connId);

   signals:
    void stateChanged();
    void meChanged();
    void friendsChanged();
    void partyChanged();
    void invitesChanged();
    void chatReceived(const PartyChatMessage& message);
    /** Something worth a toast. kind is the server's notice kind ("party_invite", "friend_request", ...) or a local one. */
    void notice(const QString& text, const QString& kind, const QJsonObject& data);
    void partyLaunchRequested(const PartyLaunchRequest& request);
    void hostedWorldChanged();
    void commandFailed(const QString& message);

   private:
    void setState(State state, const QString& error = {});
    void fail(const QString& message, bool retry);
    void resetConnection();
    void clearData();
    void scheduleReconnect();
    void reconnectSoon();

    bool resolveProvider(QString& providerId, QStringList& joinUrls, QString& error) const;
    void authenticate(quint64 gen);
    void requestChallenge(quint64 gen, bool allowRefresh);
    void sessionJoin(quint64 gen, int urlIndex, const QString& challengeId, const QString& serverId, bool allowRefresh, int lastStatus);
    void refreshAccountThen(quint64 gen, std::function<void()> next);
    void verify(quint64 gen, const QString& challengeId);
    void onAuthenticated(quint64 gen, const QJsonObject& reply);
    void openEventStream(quint64 gen);
    void onEventData(QNetworkReply* reply);
    void handleEvent(const QString& event, const QJsonValue& data);
    void applyFriends(const QJsonObject& obj);
    void applyParty(const QJsonValue& value);
    void applyInvites(const QJsonValue& value);

    void sendPresenceNow();
    void onLanWorldOpened(const QString& instanceId, int port);
    void onLanWorldClosed(const QString& instanceId);
    void publishHostedWorld();

    QNetworkRequest makeRequest(const QString& path, bool auth) const;
    void call(const QByteArray& verb, const QString& path, const QJsonObject& body, bool auth, ReplyCallback callback);
    void command(const QString& path, const QJsonObject& body, ReplyCallback callback = {});

    State m_state = State::Disconnected;
    QString m_lastError;
    QUrl m_base;
    QString m_serverName;
    QJsonArray m_providers;
    bool m_allowOffline = false;
    bool m_relayEnabled = false;
    QString m_relayHostOverride;
    quint16 m_relayPort = 0;

    MinecraftAccountPtr m_account;
    QString m_providerId;
    QStringList m_joinUrls;
    QString m_token;
    quint64 m_generation = 0;
    bool m_wantConnected = false;
    int m_reconnectAttempts = 0;
    QTimer m_reconnectTimer;
    QTimer m_presenceTimer;
    QPointer<QNetworkReply> m_eventReply;
    QByteArray m_eventBuffer;

    PartyPerson m_me;
    QList<PartyPerson> m_friends;
    QList<PartyPerson> m_incoming;
    QList<PartyPerson> m_outgoing;
    PartyInfo m_party;
    QList<PartyInvite> m_invites;
    QList<PartyChatMessage> m_chat;
    bool m_hostingWorld = false;
    QString m_hostedWorldName;

    GameActivityMonitor* m_activity = nullptr;
    PartyTunnels* m_tunnels = nullptr;
    class PartyUpnp* m_upnp = nullptr;
};
