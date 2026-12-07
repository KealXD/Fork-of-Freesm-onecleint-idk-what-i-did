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
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QString>

class QTcpServer;
class QTcpSocket;
class PartyClient;

/**
 * One TCP connection carried through the party relay.
 * Guest side: the game connected to our local listener, we forward it to the relay.
 * Host side: the relay told us someone joins, we connect it to the local LAN world.
 */
class RelayLink : public QObject {
    Q_OBJECT
   public:
    enum class Role { Host, Guest };

    RelayLink(Role role,
              const QString& connId,
              const QString& token,
              const QString& relayHost,
              quint16 relayPort,
              QTcpSocket* gameSocket,
              quint16 lanPort,
              QObject* parent);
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
    void onRelayConnected();
    void onRelayReadyRead();
    void onLocalReadyRead();
    void onLocalConnected();
    void writeToRelay(const QByteArray& data);
    void writeToLocal(const QByteArray& data);
    void shutdown();

    Role m_role;
    QString m_connId;
    QString m_token;
    QString m_relayHost;
    quint16 m_relayPort;
    quint16 m_lanPort;
    QTcpSocket* m_relay = nullptr;
    QTcpSocket* m_local = nullptr;
    bool m_relayReady = false;
    bool m_localReady = false;
    bool m_closing = false;
    QByteArray m_header;
    QByteArray m_pendingToRelay;
    QByteArray m_pendingToLocal;
    QList<QPair<QString, quint16>> m_direct;
    int m_directIndex = -1;
    bool m_tryingDirect = false;
    bool m_isDirect = false;
    class QTimer* m_attempt = nullptr;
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
    void acceptHostConnection(const QString& connId, const QString& token, const QString& guestName);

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
