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

#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QSet>
#include <QPointer>
#include <QStringList>
#include <QTimer>
#include <QUrl>
#include <functional>

#include "brthrhd/Cosmetics.h"
#include "minecraft/auth/MinecraftAccount.h"
#include "party/PartyTypes.h"

class QNetworkReply;
class QNetworkRequest;
class GameActivityMonitor;
class PartySocket;
class PartyTunnels;

/**
 * Client for the BRTHRHD party server (party-server/ in the repository, runs free on Cloudflare Workers).
 *
 * The party side follows OneClient's party system (Polyfrost/OneLauncher, GPL-3.0): REST calls under
 * /v1/party and live packets (PartyUpdated, PartyMemberStateChanged, PartyLeft, PartyInviteReceived,
 * PartyInviteUpdated, ...) over a WebSocket. Identity is proven with the standard Minecraft session handshake
 * against the account's own auth service (Ely.by or Microsoft), so the party server never sees tokens.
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
        std::function<void(bool ok, const QString& connId, const QString& secret, const QString& error, const QList<DirectRoute>& direct)>;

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
    /** Pending invites sent to us. */
    const QList<PartyInvite>& invites() const { return m_invites; }
    /** Pending invites our party has sent. */
    const QList<PartyInvite>& sentInvites() const { return m_sentInvites; }
    const QList<PartyChatMessage>& chatLog() const { return m_chat; }
    /** Messages with a friend that are loaded so far, oldest first. */
    QList<FriendMessage> messagesWith(const QString& friendId) const { return m_messages.value(friendId); }
    /** Whether older messages with that friend are still on the server. */
    bool moreMessagesWith(const QString& friendId) const { return m_moreMessages.value(friendId); }
    /** Unread messages from all friends. */
    int unreadMessages() const;
    bool isHostingWorld() const { return m_hostingWorld; }
    QString hostedWorldName() const { return m_hostedWorldName; }
    /** Looks a person up in the party and the friend list. */
    const PartyPerson* findPerson(const QString& id) const;
    bool isFriend(const QString& id) const;

    /** The badge other players see next to your name in game, and your name's colours. The V and the colours need premium, which a code activates. */
    struct Badge {
        bool known = false;  // the server has told (older ones don't have badges)
        bool premium = false;
        QString style = QStringLiteral("star");  // or "v"
        bool stars = true;                       // the ring around the V
        QString nametag;                         // the name's colours, see NameColours
        QString picture() const { return style == "v" ? (stars ? "v_stars" : "v") : "star"; }
    };
    const Badge& badge() const { return m_badge; }
    void setBadge(const QString& style, bool stars, const QString& nametag, ReplyCallback callback);
    void activatePremium(const QString& code, ReplyCallback callback);

    GameActivityMonitor* activity() const { return m_activity; }
    PartyTunnels* tunnels() const { return m_tunnels; }
    /** WebSocket URL of a world relay connection. */
    QUrl relayUrl(const QString& connId, const QString& role, const QString& secret) const;
    QByteArray userAgent() const;

   public slots:
    /** Called once at startup: connects when a server is configured and auto-connect is on. */
    void start();
    void connectToServer();
    void disconnectFromServer();

    void addFriend(const QString& name);
    void acceptFriend(const QString& id);
    /** Declines an incoming request or withdraws one we sent. */
    void declineFriend(const QString& id);
    void removeFriend(const QString& id);

    void createParty();
    void invite(const QString& playerId);
    /** leaveCurrent: leave the party we are in to join theirs. */
    void acceptInvite(const QString& inviteId, bool leaveCurrent = false);
    void declineInvite(const QString& inviteId);
    void cancelInvite(const QString& inviteId);
    void leaveParty();
    void disbandParty();
    void kickMember(const QString& id);
    void promoteMember(const QString& id);
    void setLeaderOnlyInvites(bool leaderOnly);
    void sendChat(const QString& text);
    /** Private messages: send one, load the latest (or older) history, mark a conversation as read. */
    void sendMessage(const QString& friendId, const QString& text);
    void loadMessages(const QString& friendId, bool older = false);
    void markMessagesRead(const QString& friendId);
    void announceLaunch(const PartyInstanceInfo& instance, const QString& server);

    void requestWorldConnection(const QString& hostId, ConnectCallback callback);
    /** Saves the picked cosmetics on the party server, so other BRTHRHD players see them in game. */
    void pushCosmetics();
    /** Whether cosmetics picked in the launcher reach other players (a verified sign-in is needed). */
    bool cosmeticsSyncable() const { return isConnected() && (m_me.verified || m_allowOffline); }
    /** What another player wears, by Minecraft UUID: what is known so far; asks the server now and then. */
    Cosmetics::Selection memberCosmetics(const QString& uuid);

   signals:
    void stateChanged();
    void meChanged();
    void badgeChanged();
    void friendsChanged();
    void partyChanged();
    void invitesChanged();
    void chatReceived(const PartyChatMessage& message);
    /** A friend sent us a message (live; not our own messages). */
    void friendMessageReceived(const FriendMessage& message, const PartyPerson& from);
    /** The loaded messages with a friend changed (new, sent or history loaded). */
    void messagesChanged(const QString& friendId);
    /**
     * Something worth a toast. text is the headline; data may hold "body" (a second line), "from" (a player)
     * and "inviteId". kind: party_invite, friend_request, party_join, party_leave, party_leader, ...
     */
    void notice(const QString& text, const QString& kind, const QJsonObject& data);
    void partyLaunchRequested(const PartyLaunchRequest& request);
    void hostedWorldChanged();
    /** Cosmetics were changed in a running game (V Config) and are now the launcher's settings. */
    void cosmeticsChangedInGame();
    /** New answers for memberCosmetics(). */
    void memberCosmeticsChanged();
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
    /** For a server that can't ask Mojang: fetches what Mojang signs about the account, and signs the challenge. */
    void prove(quint64 gen, const QString& challengeId, const QString& serverId, bool allowRefresh);
    void proofFailed(quint64 gen, int status, bool allowRefresh);
    void verify(quint64 gen, const QString& challengeId, const QJsonObject& proof = {});
    void onAuthenticated(quint64 gen, const QJsonObject& reply);
    void openSocket(quint64 gen);
    void handlePacket(const QJsonObject& packet);
    void applyFriends(const QJsonObject& obj);
    void applyParty(const QJsonValue& value, bool announce);
    void updatePerson(const PartyPerson& person);
    void say(const QString& title, const QString& body = {}, const QString& kind = QStringLiteral("info"), QJsonObject data = {});

    void sendPresenceNow();
    void onLanWorldOpened(const QString& instanceId, int port);
    void onLanWorldClosed(const QString& instanceId);

    QNetworkRequest makeRequest(const QString& path, bool auth) const;
    void call(const QByteArray& verb, const QString& path, const QJsonObject& body, bool auth, ReplyCallback callback);
    void command(const QByteArray& verb, const QString& path, const QJsonObject& body = {}, ReplyCallback callback = {});
    QString nameOf(const QString& id) const;

    State m_state = State::Disconnected;
    QString m_lastError;
    QUrl m_base;
    QString m_serverName;
    QJsonArray m_providers;
    bool m_allowOffline = false;
    QSet<QString> m_uploadedCapes;
    Badge m_badge;
    quint64 m_badgeSave = 0;  // the newest change sent
    void applyBadge(const QJsonObject& badge);
    void fetchMemberCosmetics();
    /** Gets running games what they need for quickhacks, now and then a new one. */
    void refreshGameTicket(bool now);
    qint64 m_gameTicketAt = 0;
    QTimer m_gameTicketTimer;
    QHash<QString, Cosmetics::Selection> m_memberCosmetics;  // by dashless uuid
    QHash<QString, qint64> m_memberCosmeticsAsked;
    QStringList m_memberCosmeticsWanted;  // drawn capes the server already has (this session)

    MinecraftAccountPtr m_account;
    QString m_providerId;
    QStringList m_joinUrls;
    bool m_byCertificate = false;
    QJsonObject m_certificate;    // the Microsoft account's, from Mojang
    QString m_certificateOf;      // whose it is
    QString m_token;
    quint64 m_generation = 0;
    bool m_wantConnected = false;
    int m_reconnectAttempts = 0;
    QTimer m_reconnectTimer;
    QTimer m_presenceTimer;
    QTimer m_pingTimer;
    QTimer m_inGameCosmeticsTimer;
    PartySocket* m_socket = nullptr;
    QString m_expectLeave;  // the reason of a PartyLeft we caused ourselves ("left", "disbanded")

    PartyPerson m_me;
    QList<PartyPerson> m_friends;
    QList<PartyPerson> m_incoming;
    QList<PartyPerson> m_outgoing;
    PartyInfo m_party;
    QList<PartyInvite> m_invites;
    QList<PartyInvite> m_sentInvites;
    QList<PartyChatMessage> m_chat;
    QHash<QString, QList<FriendMessage>> m_messages;  // by friend id
    QHash<QString, bool> m_moreMessages;
    void addMessage(const QString& friendId, const FriendMessage& message);
    void setUnread(const QString& friendId, int unread);
    bool m_hostingWorld = false;
    QString m_hostedWorldName;
    QJsonObject m_lastPresence;

    GameActivityMonitor* m_activity = nullptr;
    PartyTunnels* m_tunnels = nullptr;
    class PartyUpnp* m_upnp = nullptr;
};
