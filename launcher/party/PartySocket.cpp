// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  Party support: a small WebSocket client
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

#include "PartySocket.h"

#include <QCryptographicHash>
#include <QRandomGenerator>
#include <QScopeGuard>
#include <QSslSocket>
#include <QTimer>
#include <QtEndian>

namespace {
constexpr qsizetype kMaxMessage = 32 * 1024 * 1024;
constexpr int kHandshakeTimeoutMs = 20000;
const QByteArray kGuid = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";

enum Opcode : quint8 { Continuation = 0x0, Text = 0x1, Binary = 0x2, Close = 0x8, Ping = 0x9, Pong = 0xA };
}  // namespace

PartySocket::PartySocket(QObject* parent) : QObject(parent)
{
    m_timeout = new QTimer(this);
    m_timeout->setSingleShot(true);
    connect(m_timeout, &QTimer::timeout, this, [this] {
        if (m_state == State::Closing)
            abort();
        else
            finish(1006, tr("timed out"));
    });
}

PartySocket::~PartySocket()
{
    if (m_socket) {
        m_socket->disconnect(this);
        m_socket->abort();
    }
}

void PartySocket::open(const QUrl& url, const QByteArray& bearerToken, const QByteArray& userAgent)
{
    if (m_socket) {
        m_socket->disconnect(this);
        m_socket->abort();
        m_socket->deleteLater();
    }
    m_url = url;
    m_token = bearerToken;
    m_userAgent = userAgent;
    m_buffer.clear();
    m_message.clear();
    m_state = State::Connecting;

    const auto scheme = url.scheme().toLower();
    const bool secure = scheme == "wss" || scheme == "https";
    m_socket = new QSslSocket(this);
    m_socket->setSocketOption(QAbstractSocket::LowDelayOption, 1);
    m_socket->setSocketOption(QAbstractSocket::KeepAliveOption, 1);
    // while reads are paused (a world tunnel whose game is behind), let TCP slow the sender instead of queueing here
    m_socket->setReadBufferSize(1024 * 1024);
    connect(m_socket, secure ? &QSslSocket::encrypted : &QSslSocket::connected, this, &PartySocket::onConnected);
    connect(m_socket, &QSslSocket::readyRead, this, &PartySocket::onReadyRead);
    connect(m_socket, &QSslSocket::bytesWritten, this, &PartySocket::bytesWritten);
    connect(m_socket, &QSslSocket::disconnected, this, [this] { finish(m_state == State::Closing ? 1000 : 1006, tr("connection closed")); });
    connect(m_socket, &QSslSocket::errorOccurred, this, [this](QAbstractSocket::SocketError) {
        finish(m_state == State::Closing ? 1000 : 1006, m_socket ? m_socket->errorString() : QString());
    });
    connect(m_socket, &QSslSocket::sslErrors, this, [](const QList<QSslError>& errors) {
        if (!errors.isEmpty())
            qWarning() << "[party] TLS error:" << errors.first().errorString();
    });

    const int port = url.port(secure ? 443 : 80);
    m_timeout->start(kHandshakeTimeoutMs);
    if (secure)
        m_socket->connectToHostEncrypted(url.host(), static_cast<quint16>(port));
    else
        m_socket->connectToHost(url.host(), static_cast<quint16>(port));
}

void PartySocket::onConnected()
{
    m_state = State::Handshake;
    QByteArray nonce(16, Qt::Uninitialized);
    for (auto& c : nonce)
        c = static_cast<char>(QRandomGenerator::global()->bounded(256));
    m_key = nonce.toBase64();

    const auto secure = m_url.scheme().toLower() == "wss" || m_url.scheme().toLower() == "https";
    QByteArray host = m_url.host().toUtf8();
    if (m_url.port() > 0 && m_url.port() != (secure ? 443 : 80))
        host += ':' + QByteArray::number(m_url.port());
    QByteArray target = m_url.path(QUrl::FullyEncoded).toUtf8();
    if (target.isEmpty())
        target = "/";
    if (m_url.hasQuery())
        target += '?' + m_url.query(QUrl::FullyEncoded).toUtf8();

    QByteArray request = "GET " + target + " HTTP/1.1\r\n";
    request += "Host: " + host + "\r\n";
    request += "Upgrade: websocket\r\nConnection: Upgrade\r\n";
    request += "Sec-WebSocket-Version: 13\r\n";
    request += "Sec-WebSocket-Key: " + m_key + "\r\n";
    if (!m_userAgent.isEmpty())
        request += "User-Agent: " + m_userAgent + "\r\n";
    if (!m_token.isEmpty())
        request += "Authorization: Bearer " + m_token + "\r\n";
    request += "\r\n";
    m_socket->write(request);
}

void PartySocket::onReadyRead()
{
    if (m_paused || !m_socket)
        return;
    m_buffer += m_socket->readAll();
    if (m_state == State::Handshake)
        processHandshake();
    if (m_state == State::Open || m_state == State::Closing)
        processFrames();
}

void PartySocket::setReadPaused(bool paused)
{
    if (m_paused == paused)
        return;
    m_paused = paused;
    if (!paused && m_socket)
        QTimer::singleShot(0, this, &PartySocket::onReadyRead);
}

void PartySocket::processHandshake()
{
    const auto end = m_buffer.indexOf("\r\n\r\n");
    if (end < 0) {
        if (m_buffer.size() > 16384)
            finish(1006, tr("bad handshake"));
        return;
    }
    const auto head = m_buffer.left(end);
    m_buffer.remove(0, end + 4);
    const auto lines = head.split('\n');
    const auto status = lines.value(0).trimmed();
    if (!status.startsWith("HTTP/1.1 101")) {
        const auto code = status.split(' ').value(1).toInt();
        finish(code == 401 ? 4001 : 1006, code ? tr("server answered HTTP %1").arg(code) : tr("bad handshake"));
        return;
    }
    QByteArray accept;
    for (const auto& raw : lines.mid(1)) {
        const auto line = raw.trimmed();
        const auto colon = line.indexOf(':');
        if (colon > 0 && line.left(colon).trimmed().toLower() == "sec-websocket-accept")
            accept = line.mid(colon + 1).trimmed();
    }
    const auto expected = QCryptographicHash::hash(m_key + kGuid, QCryptographicHash::Sha1).toBase64();
    if (accept != expected) {
        finish(1006, tr("bad handshake"));
        return;
    }
    m_timeout->stop();
    m_state = State::Open;
    emit opened();
}

void PartySocket::processFrames()
{
    // read position in m_buffer: consumed bytes are dropped once at the end, not after every frame
    // (a burst of thousands of small frames would otherwise copy the rest of the buffer each time)
    qsizetype pos = 0;
    const auto consume = qScopeGuard([&] {
        if (pos > 0)
            m_buffer.remove(0, qMin(pos, m_buffer.size()));
    });
    while (m_state == State::Open || m_state == State::Closing) {
        const qsizetype avail = m_buffer.size() - pos;
        if (avail < 2)
            return;
        const auto* p = reinterpret_cast<const uchar*>(m_buffer.constData()) + pos;
        const bool fin = p[0] & 0x80;
        const quint8 opcode = p[0] & 0x0F;
        const bool masked = p[1] & 0x80;
        quint64 len = p[1] & 0x7F;
        qsizetype offset = 2;
        if (len == 126) {
            if (avail < 4)
                return;
            len = qFromBigEndian<quint16>(p + 2);
            offset = 4;
        } else if (len == 127) {
            if (avail < 10)
                return;
            len = qFromBigEndian<quint64>(p + 2);
            offset = 10;
        }
        if (len > static_cast<quint64>(kMaxMessage)) {
            finish(1009, tr("message too large"));
            return;
        }
        QByteArray mask;
        if (masked) {
            if (avail < offset + 4)
                return;
            mask = m_buffer.mid(pos + offset, 4);
            offset += 4;
        }
        if (avail < offset + static_cast<qsizetype>(len))
            return;
        QByteArray payload = m_buffer.mid(pos + offset, static_cast<qsizetype>(len));
        pos += offset + static_cast<qsizetype>(len);
        if (masked) {
            for (qsizetype i = 0; i < payload.size(); ++i)
                payload[i] = static_cast<char>(payload[i] ^ mask[i % 4]);
        }

        switch (opcode) {
            case Ping:
                sendFrame(Pong, payload);
                break;
            case Pong:
                break;
            case Close: {
                int code = 1005;
                QString reason;
                if (payload.size() >= 2) {
                    code = qFromBigEndian<quint16>(reinterpret_cast<const uchar*>(payload.constData()));
                    reason = QString::fromUtf8(payload.mid(2));
                }
                if (m_state == State::Open) {
                    sendFrame(Close, payload.left(2));
                }
                m_state = State::Closing;
                if (m_socket)
                    m_socket->disconnectFromHost();
                finish(code, reason);
                return;
            }
            case Text:
            case Binary:
            case Continuation: {
                if (opcode != Continuation) {
                    m_message.clear();
                    m_messageOpcode = opcode;
                }
                m_message += payload;
                if (m_message.size() > kMaxMessage) {
                    finish(1009, tr("message too large"));
                    return;
                }
                if (fin) {
                    const auto message = m_message;
                    m_message.clear();
                    if (m_messageOpcode == Text)
                        emit textReceived(QString::fromUtf8(message));
                    else
                        emit binaryReceived(message);
                }
                break;
            }
            default:
                finish(1002, tr("protocol error"));
                return;
        }
        if (m_paused)
            return;
    }
}

void PartySocket::sendFrame(quint8 opcode, const QByteArray& payload)
{
    if (!m_socket || (m_state != State::Open && !(m_state == State::Closing && (opcode == Close || opcode == Pong))))
        return;
    QByteArray frame;
    frame.reserve(payload.size() + 14);
    frame.append(static_cast<char>(0x80 | opcode));
    const auto len = static_cast<quint64>(payload.size());
    if (len < 126) {
        frame.append(static_cast<char>(0x80 | len));
    } else if (len <= 0xFFFF) {
        frame.append(static_cast<char>(0x80 | 126));
        uchar b[2];
        qToBigEndian<quint16>(static_cast<quint16>(len), b);
        frame.append(reinterpret_cast<const char*>(b), 2);
    } else {
        frame.append(static_cast<char>(0x80 | 127));
        uchar b[8];
        qToBigEndian<quint64>(len, b);
        frame.append(reinterpret_cast<const char*>(b), 8);
    }
    const quint32 maskValue = QRandomGenerator::global()->generate();
    uchar mask[4];
    qToBigEndian<quint32>(maskValue, mask);
    frame.append(reinterpret_cast<const char*>(mask), 4);
    const auto start = frame.size();
    frame.append(payload);
    auto* data = reinterpret_cast<uchar*>(frame.data()) + start;
    for (qsizetype i = 0; i < payload.size(); ++i)
        data[i] ^= mask[i & 3];
    m_socket->write(frame);
}

void PartySocket::sendText(const QString& text)
{
    sendFrame(Text, text.toUtf8());
}

void PartySocket::sendBinary(const QByteArray& data)
{
    sendFrame(Binary, data);
}

qint64 PartySocket::bytesToWrite() const
{
    return m_socket ? m_socket->bytesToWrite() : 0;
}

void PartySocket::close(quint16 code, const QString& reason)
{
    if (m_state == State::Open) {
        QByteArray payload(2, Qt::Uninitialized);
        qToBigEndian<quint16>(code, reinterpret_cast<uchar*>(payload.data()));
        payload += reason.toUtf8().left(120);
        sendFrame(Close, payload);
        m_state = State::Closing;
        m_timeout->start(3000);
        return;
    }
    if (m_state == State::Connecting || m_state == State::Handshake)
        abort();
}

void PartySocket::abort()
{
    if (m_state == State::Closed || m_state == State::Idle)
        return;
    if (m_socket)
        m_socket->abort();
    finish(1006, tr("aborted"));
}

void PartySocket::finish(int code, const QString& reason)
{
    if (m_state == State::Closed || m_state == State::Idle)
        return;
    m_state = State::Closed;
    m_timeout->stop();
    if (m_socket) {
        m_socket->disconnect(this);
        m_socket->abort();
        m_socket->deleteLater();
        m_socket = nullptr;
    }
    emit closed(code, reason);
}
