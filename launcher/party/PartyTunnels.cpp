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
#include "party/PartySocket.h"

namespace {
constexpr int kMaxPending = 4 * 1024 * 1024;  // never buffer more than this while one side is still connecting
}

// ------------------------------------------------------------------------------------------------ RelayLink

RelayLink::RelayLink(Role role, const QUrl& relayUrl, const QByteArray& userAgent, QTcpSocket* gameSocket, quint16 lanPort, QObject* parent)
    : QObject(parent), m_role(role), m_relayUrl(relayUrl), m_userAgent(userAgent), m_lanPort(lanPort), m_local(gameSocket)
{
    m_attempt = new QTimer(this);
    m_attempt->setSingleShot(true);
    connect(m_attempt, &QTimer::timeout, this, &RelayLink::tryNextDirect);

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
    QTimer::singleShot(m_role == Role::Host ? 70000 : 25000, this, [this] {
        if (!m_peerReady && !m_closing) {
            if (m_role == Role::Guest)
                emit failed(tr("The party relay did not answer in time."));
            shutdown();
        }
    });
}

void RelayLink::tryNextDirect()
{
    m_attempt->stop();
    if (m_directSocket) {
        m_directSocket->disconnect(this);
        m_directSocket->abort();
        m_directSocket->deleteLater();
        m_directSocket = nullptr;
    }
    ++m_directIndex;
    if (m_directIndex >= m_direct.size()) {
        connectRelay();
        return;
    }
    const auto [host, port] = m_direct.at(m_directIndex);
    m_directSocket = new QTcpSocket(this);
    m_directSocket->setSocketOption(QAbstractSocket::LowDelayOption, 1);
    connect(m_directSocket, &QTcpSocket::connected, this, [this] {
        // straight to the host's LAN world: the game talks to it right away
        m_attempt->stop();
        m_isDirect = true;
        qDebug() << "[party] joined" << m_direct.at(m_directIndex).first << "directly, skipping the relay";
        connect(m_directSocket, &QTcpSocket::readyRead, this, [this] { writeToLocal(m_directSocket->readAll()); });
        connect(m_directSocket, &QTcpSocket::disconnected, this, &RelayLink::shutdown);
        emit wentDirect(m_direct.at(m_directIndex).first);
        onPeerReady();
    });
    connect(m_directSocket, &QTcpSocket::errorOccurred, this, [this](QAbstractSocket::SocketError) {
        if (m_isDirect)
            shutdown();
        else
            QTimer::singleShot(0, this, &RelayLink::tryNextDirect);
    });
    m_directSocket->connectToHost(host, port);
    m_attempt->start(1500);
}

void RelayLink::connectRelay()
{
    if (m_ws || m_closing)
        return;
    m_ws = new PartySocket(this);
    connect(m_ws, &PartySocket::textReceived, this, [this](const QString& text) {
        if (text == "paired")
            onPeerReady();
    });
    connect(m_ws, &PartySocket::binaryReceived, this, &RelayLink::writeToLocal);
    connect(m_ws, &PartySocket::closed, this, [this](int code, const QString& reason) {
        // a host slot nobody used (the guest went straight to us) just times out: not worth a message
        if (!m_peerReady && !m_closing && m_role == Role::Guest)
            emit failed(tr("Could not reach the party relay: %1").arg(reason.isEmpty() ? QString::number(code) : reason));
        shutdown();
    });
    connect(m_ws, &PartySocket::opened, this, [this] {
        // The guest may send right away: the relay keeps it until the host arrives.
        if (m_role == Role::Guest)
            onPeerReady();
    });
    m_ws->open(m_relayUrl, {}, m_userAgent);
}

void RelayLink::onPeerReady()
{
    if (m_peerReady)
        return;
    m_peerReady = true;
    if (m_role == Role::Host && !m_local) {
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
    }
    if (!m_pendingToPeer.isEmpty()) {
        const auto data = m_pendingToPeer;
        m_pendingToPeer.clear();
        writeToPeer(data);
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
    writeToPeer(m_local->readAll());
}

void RelayLink::writeToPeer(const QByteArray& data)
{
    if (data.isEmpty())
        return;
    if (m_peerReady) {
        if (m_isDirect && m_directSocket)
            m_directSocket->write(data);
        else if (m_ws)
            m_ws->sendBinary(data);
        return;
    }
    m_pendingToPeer += data;
    if (m_pendingToPeer.size() > kMaxPending)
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
    m_attempt->stop();
    if (m_ws)
        m_ws->close();
    if (m_directSocket) {
        if (m_directSocket->state() == QAbstractSocket::ConnectedState)
            m_directSocket->disconnectFromHost();
        else
            m_directSocket->abort();
    }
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

void PartyTunnels::acceptHostConnection(const QString& connId, const QString& secret, const QString& guestName)
{
    if (m_lanPort <= 0) {
        qWarning() << "[party] world connection from" << guestName << "but no LAN world is open";
        return;
    }
    qDebug() << "[party] tunnelling" << guestName << "into the LAN world on port" << m_lanPort;
    auto link = new RelayLink(RelayLink::Role::Host, m_client->relayUrl(connId, "host", secret), m_client->userAgent(), nullptr,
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
                hostId, [this, socket, hostName](bool ok, const QString& connId, const QString& secret, const QString& error,
                                                 const QList<PartyClient::DirectRoute>& direct) {
                    if (!socket)
                        return;
                    if (!ok) {
                        emit tunnelMessage(tr("Could not join %1's world: %2").arg(hostName, error));
                        socket->abort();
                        socket->deleteLater();
                        return;
                    }
                    auto link = new RelayLink(RelayLink::Role::Guest, m_client->relayUrl(connId, "guest", secret), m_client->userAgent(),
                                              socket, 0, this);
                    QList<QPair<QString, quint16>> routes;
                    for (const auto& r : direct)
                        routes.append({ r.host, r.port });
                    link->setDirectRoutes(routes);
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
