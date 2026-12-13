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

#include <QByteArray>
#include <QElapsedTimer>
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QUrl>

class QTcpServer;
class QTcpSocket;
class QTimer;
class PartyClient;
class PartySocket;

/**
 * One TCP connection carried to a friend's world.
 * Guest side: the game connected to our local listener; we try the host directly, else go through the relay.
 * Host side: the party server told us someone joins; we connect the relay to the local LAN world.
 * The relay is a WebSocket on the party server that pipes binary messages to the other launcher.
 */
class RelayLink : public QObject {
    Q_OBJECT
   public:
    enum class Role { Host, Guest };

    RelayLink(Role role, const QUrl& relayUrl, const QByteArray& userAgent, QTcpSocket* gameSocket, quint16 lanPort, QObject* parent);
    /** Guest side: routes straight to the host to try before the relay. */
    void setDirectRoutes(const QList<QPair<QString, quint16>>& routes) { m_direct = routes; }
    void start();

   signals:
    void closed();
    void failed(const QString& reason);
    /** The guest reached the host without the relay. */
    void wentDirect(const QString& host);

   private:
    void tryNextDirect();
    void connectRelay();
    void onPeerReady();
    void onLocalReadyRead();
    void onPeerDirectReadyRead();
    void onLocalBytesWritten();
    qint64 peerBacklog() const;
    // relay link
    void onPaired(bool resumable);
    void onRelayClosed(int code, const QString& reason);
    void onRelayBinary(const QByteArray& data);
    void onAck(qint64 pos);
    void onResume(qint64 pos);
    void sendAck();
    void forgetUpTo(qint64 pos);
    void flushResumable();
    void onLocalConnected();
    void writeToPeer(const QByteArray& data);
    void writeToLocal(const QByteArray& data);
    void shutdown();

    Role m_role;
    QUrl m_relayUrl;
    QByteArray m_userAgent;
    quint16 m_lanPort;
    PartySocket* m_ws = nullptr;
    QTcpSocket* m_directSocket = nullptr;  // guest: straight to the host's world
    QTcpSocket* m_local = nullptr;
    bool m_peerReady = false;
    bool m_localReady = false;
    bool m_closing = false;
    bool m_isDirect = false;
    QByteArray m_pendingToPeer;
    QByteArray m_pendingToLocal;
    QList<QPair<QString, quint16>> m_direct;
    int m_directIndex = -1;
    QTimer* m_attempt = nullptr;

    // resumable relay link (both launchers and the relay support it): every relay message carries its stream position
    bool m_v2 = false;
    bool m_wsLive = false;   // relay socket open and paired
    bool m_resumed = false;  // the other side told us where to continue from
    qint64 m_recvPos = 0;    // bytes of the other side's stream we have passed to the game
    qint64 m_ackSent = 0;
    QByteArray m_unacked;  // our stream from m_unackedBase on, kept until the other side confirms it
    qint64 m_unackedBase = 0;
    qint64 m_sendPos = 0;  // how far of it went out on the current relay connection
    QElapsedTimer m_dropClock;  // running while we reconnect
    QElapsedTimer m_heard;
    QTimer* m_ackTimer = nullptr;
    QTimer* m_liveness = nullptr;
};

/** Manages the world tunnels of this launcher (both as a host and as a guest). */
class PartyTunnels : public QObject {
    Q_OBJECT
   public:
    explicit PartyTunnels(PartyClient* client);
    ~PartyTunnels() override;

    // ---- host side
    void setHostedLanPort(int port);
    int hostedLanPort() const { return m_lanPort; }
    void acceptHostConnection(const QString& connId, const QString& secret, const QString& guestName);

    // ---- guest side
    /** Opens (or reuses) a local listener that forwards to the given host's world. Returns 0 on failure. */
    quint16 openGuestTunnel(const QString& hostId, const QString& hostName);
    void closeGuestTunnels();

    int activeLinks() const { return m_activeLinks; }

   signals:
    void tunnelMessage(const QString& message);
    void activeLinksChanged(int count);

   private:
    void trackLink(RelayLink* link);

    PartyClient* m_client;
    int m_lanPort = 0;
    int m_activeLinks = 0;
    QHash<QString, QPointer<QTcpServer>> m_guestServers;  // hostId -> listener
};
