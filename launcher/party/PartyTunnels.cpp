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
#include <QUrlQuery>
#include <QtEndian>

#include "party/PartyClient.h"
#include "party/PartySocket.h"

namespace {
constexpr int kMaxPending = 4 * 1024 * 1024;  // never buffer more than this while one side is still connecting
// Flow control. Without it a world that sends faster than the connection carries (chunk loading over a slow upload) piles
// up in our send queue: every packet then arrives later and later until the game times out. We read the next bytes only
// once the queue is short, so the game's own TCP connection slows the world down instead, like a normal server.
constexpr qint64 kHighWater = 256 * 1024;
constexpr qint64 kChunk = 32 * 1024;  // one relay message: keeps each frame small, so a big burst doesn't hold up the next packet
// Resumable relay links: a dropped relay connection is reopened for this long before the game connection is given up.
constexpr qint64 kResumeWindowMs = 20000;
constexpr qint64 kMaxUnacked = 8 * 1024 * 1024;  // sent but not yet confirmed; past this we stop reading from the game
constexpr qint64 kAckEvery = 64 * 1024;
constexpr int kSilentMs = 25000;  // no word from the relay for this long: the connection is dead even if TCP didn't notice

QByteArray withPosition(qint64 pos, const QByteArray& data)
{
    QByteArray out(8, Qt::Uninitialized);
    qToBigEndian<qint64>(pos, reinterpret_cast<uchar*>(out.data()));
    return out + data;
}
}

// ------------------------------------------------------------------------------------------------ RelayLink

RelayLink::RelayLink(Role role, const QUrl& relayUrl, const QByteArray& userAgent, QTcpSocket* gameSocket, quint16 lanPort, QObject* parent)
    : QObject(parent), m_role(role), m_relayUrl(relayUrl), m_userAgent(userAgent), m_lanPort(lanPort), m_local(gameSocket)
{
    m_attempt = new QTimer(this);
    m_attempt->setSingleShot(true);
    connect(m_attempt, &QTimer::timeout, this, &RelayLink::tryNextDirect);

    m_ackTimer = new QTimer(this);
    m_ackTimer->setInterval(500);
    connect(m_ackTimer, &QTimer::timeout, this, &RelayLink::sendAck);
    m_liveness = new QTimer(this);
    m_liveness->setInterval(5000);
    connect(m_liveness, &QTimer::timeout, this, [this] {
        if (!m_ws || !m_wsLive)
            return;
        if (m_heard.elapsed() > kSilentMs) {
            qWarning() << "[party] relay went silent, reconnecting";
            m_ws->abort();
            return;
        }
        m_ws->sendText("ping");  // the relay answers "pong" (keeps NAT and proxies from dropping a quiet link)
    });

    if (m_local) {
        // guest side: the game is already connected to us
        m_local->setParent(this);
        m_local->setReadBufferSize(kHighWater);
        m_localReady = true;
        connect(m_local, &QTcpSocket::bytesWritten, this, &RelayLink::onLocalBytesWritten);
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
        m_directSocket->setReadBufferSize(kHighWater);
        connect(m_directSocket, &QTcpSocket::readyRead, this, &RelayLink::onPeerDirectReadyRead);
        connect(m_directSocket, &QTcpSocket::bytesWritten, this, &RelayLink::onLocalReadyRead);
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
    QUrl url = m_relayUrl;
    QUrlQuery query(url);
    query.addQueryItem("v", "2");  // we can resume a dropped link (older relays and launchers ignore this)
    url.setQuery(query);
    auto ws = new PartySocket(this);
    m_ws = ws;
    connect(ws, &PartySocket::textReceived, this, [this, ws](const QString& text) {
        if (ws != m_ws)
            return;
        m_heard.restart();
        if (text == "paired" || text == "paired v2")
            onPaired(text == "paired v2");
        else if (text.startsWith("ack "))
            onAck(text.mid(4).toLongLong());
        else if (text.startsWith("resume "))
            onResume(text.mid(7).toLongLong());
    });
    connect(ws, &PartySocket::binaryReceived, this, [this, ws](const QByteArray& data) {
        if (ws == m_ws)
            onRelayBinary(data);
    });
    // the relay took some of our queue: read more from the game
    connect(ws, &PartySocket::bytesWritten, this, [this, ws] {
        if (ws == m_ws)
            onLocalReadyRead();
    });
    connect(ws, &PartySocket::closed, this, [this, ws](int code, const QString& reason) {
        if (ws != m_ws)
            return;
        onRelayClosed(code, reason);
    });
    ws->open(url, {}, m_userAgent);
}

void RelayLink::onPaired(bool resumable)
{
    m_wsLive = true;
    m_heard.restart();
    m_liveness->start();
    if (!m_peerReady) {
        m_v2 = resumable;
        if (m_v2) {
            // what the game sent while we waited is the start of the stream
            m_unacked = m_pendingToPeer;
            m_pendingToPeer.clear();
            m_ackTimer->start();
        }
    } else if (m_dropClock.isValid()) {
        qDebug() << "[party] relay link back after" << m_dropClock.elapsed() << "ms";
        m_dropClock.invalidate();
    }
    if (m_v2) {
        // tell the other side where we are; it does the same, then each sends what the other missed
        m_resumed = false;
        m_ws->sendText(QString("resume %1").arg(m_recvPos));
    }
    onPeerReady();
}

void RelayLink::onRelayClosed(int code, const QString& reason)
{
    m_ws->deleteLater();
    m_ws = nullptr;
    m_wsLive = false;
    m_liveness->stop();
    if (m_closing)
        return;
    // A resumable link that dropped (rather than being closed on purpose) is reopened; the game just sees a short pause.
    if (m_v2 && m_peerReady && code != 1000) {
        if (!m_dropClock.isValid()) {
            qWarning() << "[party] relay link dropped:" << code << reason << "- reconnecting";
            m_dropClock.start();
        }
        if (m_dropClock.elapsed() < kResumeWindowMs) {
            QTimer::singleShot(m_dropClock.elapsed() < 2000 ? 300 : 1500, this, &RelayLink::connectRelay);
            return;
        }
        emit failed(tr("Lost the connection to the party relay."));
        shutdown();
        return;
    }
    // a host slot nobody used (the guest went straight to us) just times out: not worth a message
    if (!m_peerReady && m_role == Role::Guest)
        emit failed(tr("Could not reach the party relay: %1").arg(reason.isEmpty() ? QString::number(code) : reason));
    shutdown();
}

void RelayLink::onRelayBinary(const QByteArray& data)
{
    m_heard.restart();
    if (!m_v2) {
        writeToLocal(data);
        return;
    }
    if (data.size() < 8)
        return;
    const qint64 pos = qFromBigEndian<qint64>(reinterpret_cast<const uchar*>(data.constData()));
    const qint64 len = data.size() - 8;
    // a gap (sent before a drop and lost) or a repeat: the resume exchange sorts out the gap, repeats are skipped
    if (pos > m_recvPos || pos + len <= m_recvPos)
        return;
    const auto payload = data.mid(8 + (m_recvPos - pos));
    m_recvPos += payload.size();
    writeToLocal(payload);
    if (m_recvPos - m_ackSent >= kAckEvery)
        sendAck();
}

void RelayLink::sendAck()
{
    if (m_ws && m_wsLive && m_recvPos > m_ackSent) {
        m_ws->sendText(QString("ack %1").arg(m_recvPos));
        m_ackSent = m_recvPos;
    }
}

void RelayLink::forgetUpTo(qint64 pos)
{
    if (pos > m_unackedBase && pos <= m_unackedBase + m_unacked.size()) {
        m_unacked.remove(0, pos - m_unackedBase);
        m_unackedBase = pos;
    }
}

void RelayLink::onAck(qint64 pos)
{
    forgetUpTo(pos);
    onLocalReadyRead();
}

void RelayLink::onResume(qint64 pos)
{
    if (pos < m_unackedBase || pos > m_unackedBase + m_unacked.size()) {
        qWarning() << "[party] relay resume at" << pos << "but we hold" << m_unackedBase << "to" << m_unackedBase + m_unacked.size();
        emit failed(tr("Lost the connection to the party relay."));
        shutdown();
        return;
    }
    forgetUpTo(pos);
    m_sendPos = pos;
    m_resumed = true;
    flushResumable();
    onLocalReadyRead();
}

void RelayLink::flushResumable()
{
    if (!m_ws || !m_wsLive || !m_resumed)
        return;
    const qint64 end = m_unackedBase + m_unacked.size();
    while (m_sendPos < end) {
        const auto chunk = m_unacked.mid(m_sendPos - m_unackedBase, kChunk);
        m_ws->sendBinary(withPosition(m_sendPos, chunk));
        m_sendPos += chunk.size();
    }
}

void RelayLink::onPeerReady()
{
    if (m_peerReady)
        return;
    m_peerReady = true;
    if (m_role == Role::Host && !m_local) {
        m_local = new QTcpSocket(this);
        m_local->setSocketOption(QAbstractSocket::LowDelayOption, 1);
        m_local->setReadBufferSize(kHighWater);
        connect(m_local, &QTcpSocket::connected, this, &RelayLink::onLocalConnected);
        connect(m_local, &QTcpSocket::bytesWritten, this, &RelayLink::onLocalBytesWritten);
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
    onLocalReadyRead();
}

void RelayLink::onLocalConnected()
{
    m_localReady = true;
    if (!m_pendingToLocal.isEmpty()) {
        m_local->write(m_pendingToLocal);
        m_pendingToLocal.clear();
    }
}

qint64 RelayLink::peerBacklog() const
{
    if (!m_peerReady)
        return m_pendingToPeer.size();
    if (m_isDirect && m_directSocket)
        return m_directSocket->bytesToWrite();
    if (m_v2) {
        // reconnecting, or too much still unconfirmed: hold the game until the link catches up
        if (!m_ws || !m_wsLive || !m_resumed || m_unacked.size() >= kMaxUnacked)
            return kHighWater;
        return m_ws->bytesToWrite() + (m_unackedBase + m_unacked.size() - m_sendPos);
    }
    return m_ws ? m_ws->bytesToWrite() : 0;
}

void RelayLink::onLocalReadyRead()
{
    if (!m_local || m_closing)
        return;
    while (m_local->bytesAvailable() > 0 && peerBacklog() < kHighWater) {
        const auto data = m_local->read(kChunk);
        if (data.isEmpty())
            break;
        writeToPeer(data);
    }
}

void RelayLink::onPeerDirectReadyRead()
{
    if (!m_directSocket || m_closing)
        return;
    while (m_directSocket->bytesAvailable() > 0 && !(m_local && m_local->bytesToWrite() >= kHighWater))
        writeToLocal(m_directSocket->read(kChunk));
}

void RelayLink::onLocalBytesWritten()
{
    if (!m_local || m_local->bytesToWrite() >= kHighWater / 2)
        return;
    // the game caught up: take more from the other side
    if (m_ws)
        m_ws->setReadPaused(false);
    if (m_isDirect)
        onPeerDirectReadyRead();
}

void RelayLink::writeToPeer(const QByteArray& data)
{
    if (data.isEmpty())
        return;
    if (m_peerReady) {
        if (m_isDirect && m_directSocket) {
            m_directSocket->write(data);
        } else if (m_v2) {
            m_unacked += data;
            flushResumable();
        } else if (m_ws)
            for (qsizetype i = 0; i < data.size(); i += kChunk)
                m_ws->sendBinary(data.mid(i, kChunk));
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
        // the game reads slower than the relay sends: stop reading the relay until it catches up
        if (m_ws && m_local->bytesToWrite() >= kHighWater)
            m_ws->setReadPaused(true);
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
    m_ackTimer->stop();
    m_liveness->stop();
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
