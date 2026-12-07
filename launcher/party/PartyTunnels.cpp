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

#include "PartyTunnels.h"

#include <QHostAddress>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>

#include "party/PartyClient.h"

namespace {
constexpr int kMaxPending = 4 * 1024 * 1024;  // never buffer more than this while one side is still connecting
}

// ------------------------------------------------------------------------------------------------ RelayLink

RelayLink::RelayLink(Role role,
                     const QString& connId,
                     const QString& token,
                     const QString& relayHost,
                     quint16 relayPort,
                     QTcpSocket* gameSocket,
                     quint16 lanPort,
                     QObject* parent)
    : QObject(parent)
    , m_role(role)
    , m_connId(connId)
    , m_token(token)
    , m_relayHost(relayHost)
    , m_relayPort(relayPort)
    , m_lanPort(lanPort)
    , m_local(gameSocket)
{
    m_relay = new QTcpSocket(this);
    m_relay->setSocketOption(QAbstractSocket::LowDelayOption, 1);
    connect(m_relay, &QTcpSocket::connected, this, &RelayLink::onRelayConnected);
    connect(m_relay, &QTcpSocket::readyRead, this, &RelayLink::onRelayReadyRead);
    connect(m_relay, &QTcpSocket::disconnected, this, &RelayLink::shutdown);
    connect(m_relay, &QTcpSocket::errorOccurred, this, [this](QAbstractSocket::SocketError error) {
        if (m_tryingDirect) {
            tryNextDirect();
            return;
        }
        // the server drops an unused host slot when the guest went direct: not an error worth a message
        if (!m_relayReady && !(m_role == Role::Host && error == QAbstractSocket::RemoteHostClosedError))
            emit failed(tr("Could not reach the party relay: %1").arg(m_relay->errorString()));
        shutdown();
    });
    m_attempt = new QTimer(this);
    m_attempt->setSingleShot(true);
    connect(m_attempt, &QTimer::timeout, this, [this] {
        if (m_tryingDirect)
            tryNextDirect();
    });

    if (m_local) {
        // guest side: the game is already connected to us
        m_local->setParent(this);
        m_localReady = true;
        connect(m_local, &QTcpSocket::readyRead, this, &RelayLink::onLocalReadyRead);
        connect(m_local, &QTcpSocket::disconnected, this, &RelayLink::shutdown);
        connect(m_local, &QTcpSocket::errorOccurred, this, [this](QAbstractSocket::SocketError) { shutdown(); });
    }
}

void RelayLink::start()
{
    if (m_role == Role::Guest && !m_direct.isEmpty())
        tryNextDirect();
    else
        connectRelay();
    // whatever the game sent before we were created is still waiting in the socket buffer
    if (m_local && m_local->bytesAvailable() > 0)
        onLocalReadyRead();
    QTimer::singleShot(20000, this, [this] {
        if (!m_relayReady) {
            emit failed(tr("The party relay did not answer in time."));
            shutdown();
        }
    });
}

void RelayLink::connectRelay()
{
    m_relay->connectToHost(m_relayHost, m_relayPort);
}

void RelayLink::tryNextDirect()
{
    m_attempt->stop();
    if (m_tryingDirect)
        m_relay->abort();
    ++m_directIndex;
    if (m_directIndex >= m_direct.size()) {
        m_tryingDirect = false;
        connectRelay();
        return;
    }
    m_tryingDirect = true;
    const auto [host, port] = m_direct.at(m_directIndex);
    m_relay->connectToHost(host, port);
    m_attempt->start(1500);
}

void RelayLink::onRelayConnected()
{
    if (m_tryingDirect) {
        // straight to the host's LAN world: no relay header, the game talks to it right away
        m_attempt->stop();
        m_tryingDirect = false;
        m_isDirect = true;
        m_relayReady = true;
        qDebug() << "[party] joined" << m_direct.at(m_directIndex).first << "directly, skipping the relay";
        if (!m_pendingToRelay.isEmpty()) {
            m_relay->write(m_pendingToRelay);
            m_pendingToRelay.clear();
        }
        emit wentDirect(m_direct.at(m_directIndex).first);
        return;
    }
    m_relay->write(QString("MCPARTY1 %1 %2\n").arg(m_connId, m_token).toUtf8());
}

void RelayLink::onRelayReadyRead()
{
    if (m_relayReady) {
        writeToLocal(m_relay->readAll());
        return;
    }
    m_header += m_relay->readAll();
    const auto newline = m_header.indexOf('\n');
    if (newline < 0) {
        if (m_header.size() > 256)
            shutdown();
        return;
    }
    const auto line = m_header.left(newline).trimmed();
    const auto rest = m_header.mid(newline + 1);
    m_header.clear();
    if (line != "OK") {
        emit failed(tr("The party relay refused the connection (%1).").arg(QString::fromUtf8(line)));
        shutdown();
        return;
    }
    m_relayReady = true;
    if (!rest.isEmpty())
        writeToLocal(rest);

    if (m_role == Role::Host) {
        m_local = new QTcpSocket(this);
        m_local->setSocketOption(QAbstractSocket::LowDelayOption, 1);
        connect(m_local, &QTcpSocket::connected, this, &RelayLink::onLocalConnected);
        connect(m_local, &QTcpSocket::readyRead, this, &RelayLink::onLocalReadyRead);
        connect(m_local, &QTcpSocket::disconnected, this, &RelayLink::shutdown);
        connect(m_local, &QTcpSocket::errorOccurred, this, [this](QAbstractSocket::SocketError) {
            if (!m_localReady)
                emit failed(tr("Your LAN world is not reachable on port %1 any more.").arg(m_lanPort));
            shutdown();
        });
        m_local->connectToHost(QHostAddress::LocalHost, m_lanPort);
    } else if (!m_pendingToRelay.isEmpty()) {
        m_relay->write(m_pendingToRelay);
        m_pendingToRelay.clear();
    }
}

void RelayLink::onLocalConnected()
{
    m_localReady = true;
    if (!m_pendingToLocal.isEmpty()) {
        m_local->write(m_pendingToLocal);
        m_pendingToLocal.clear();
    }
}

void RelayLink::onLocalReadyRead()
{
    writeToRelay(m_local->readAll());
}

void RelayLink::writeToRelay(const QByteArray& data)
{
    if (data.isEmpty())
        return;
    if (m_relayReady) {
        m_relay->write(data);
        return;
    }
    m_pendingToRelay += data;
    if (m_pendingToRelay.size() > kMaxPending)
        shutdown();
}

void RelayLink::writeToLocal(const QByteArray& data)
{
    if (data.isEmpty())
        return;
    if (m_local && m_localReady) {
        m_local->write(data);
        return;
    }
    m_pendingToLocal += data;
    if (m_pendingToLocal.size() > kMaxPending)
        shutdown();
}

void RelayLink::shutdown()
{
    if (m_closing)
        return;
    m_closing = true;
    // flush what we can, then close both directions
    if (m_relay->state() == QAbstractSocket::ConnectedState)
        m_relay->disconnectFromHost();
    else
        m_relay->abort();
    if (m_local) {
        if (m_local->state() == QAbstractSocket::ConnectedState)
            m_local->disconnectFromHost();
        else
            m_local->abort();
    }
    emit closed();
    QTimer::singleShot(5000, this, &QObject::deleteLater);
}

// ------------------------------------------------------------------------------------------------ PartyTunnels

PartyTunnels::PartyTunnels(PartyClient* client) : QObject(client), m_client(client) {}

PartyTunnels::~PartyTunnels()
{
    closeGuestTunnels();
}

void PartyTunnels::trackLink(RelayLink* link)
{
    m_activeLinks++;
    emit activeLinksChanged(m_activeLinks);
    connect(link, &RelayLink::closed, this, [this] {
        m_activeLinks = qMax(0, m_activeLinks - 1);
        emit activeLinksChanged(m_activeLinks);
    });
    connect(link, &RelayLink::failed, this, &PartyTunnels::tunnelMessage);
}

void PartyTunnels::setHostedLanPort(int port)
{
    m_lanPort = (port > 0 && port < 65536) ? port : 0;
}

void PartyTunnels::acceptHostConnection(const QString& connId, const QString& token, const QString& guestName)
{
    if (m_lanPort <= 0) {
        qWarning() << "[party] world connection from" << guestName << "but no LAN world is open";
        return;
    }
    if (m_client->relayHost().isEmpty() || m_client->relayPort() == 0) {
        emit tunnelMessage(tr("%1 tried to join your world, but the party server has no relay.").arg(guestName));
        return;
    }
    qDebug() << "[party] tunnelling" << guestName << "into the LAN world on port" << m_lanPort;
    auto link = new RelayLink(RelayLink::Role::Host, connId, token, m_client->relayHost(), m_client->relayPort(), nullptr,
                              static_cast<quint16>(m_lanPort), this);
    trackLink(link);
    link->start();
}

quint16 PartyTunnels::openGuestTunnel(const QString& hostId, const QString& hostName)
{
    if (auto existing = m_guestServers.value(hostId); existing && existing->isListening())
        return existing->serverPort();

    auto server = new QTcpServer(this);
    if (!server->listen(QHostAddress::LocalHost, 0)) {
        emit tunnelMessage(tr("Could not open a local port for %1's world: %2").arg(hostName, server->errorString()));
        server->deleteLater();
        return 0;
    }
    m_guestServers.insert(hostId, server);
    connect(server, &QTcpServer::newConnection, this, [this, server, hostId, hostName] {
        while (server->hasPendingConnections()) {
            QPointer<QTcpSocket> socket = server->nextPendingConnection();
            socket->setSocketOption(QAbstractSocket::LowDelayOption, 1);
            m_client->requestWorldConnection(
                hostId, [this, socket, hostName](bool ok, const QString& connId, const QString& token, const QString& error,
                                                 const QList<PartyClient::DirectRoute>& direct) {
                    if (!socket)
                        return;
                    if (!ok) {
                        emit tunnelMessage(tr("Could not join %1's world: %2").arg(hostName, error));
                        socket->abort();
                        socket->deleteLater();
                        return;
                    }
                    auto link =
                        new RelayLink(RelayLink::Role::Guest, connId, token, m_client->relayHost(), m_client->relayPort(), socket, 0, this);
                    QList<QPair<QString, quint16>> routes;
                    for (const auto& r : direct)
                        routes.append({ r.host, r.port });
                    link->setDirectRoutes(routes);
                    connect(link, &RelayLink::wentDirect, this, [this, connId] { m_client->reportDirectJoin(connId); });
                    trackLink(link);
                    link->start();
                });
        }
    });
    qDebug() << "[party] guest tunnel for" << hostName << "listening on 127.0.0.1:" << server->serverPort();
    return server->serverPort();
}

void PartyTunnels::closeGuestTunnels()
{
    for (auto& server : m_guestServers) {
        if (server) {
            server->close();
            server->deleteLater();
        }
    }
    m_guestServers.clear();
}
