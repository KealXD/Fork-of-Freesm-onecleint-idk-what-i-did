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

#pragma once

#include <QByteArray>
#include <QObject>
#include <QUrl>

class QSslSocket;
class QTimer;

/**
 * Just enough of RFC 6455 for the party server: client side, ws:// and wss://, text and binary
 * messages, ping/pong and close. Written on QSslSocket so the launcher needs no extra Qt module.
 */
class PartySocket : public QObject {
    Q_OBJECT
   public:
    explicit PartySocket(QObject* parent = nullptr);
    ~PartySocket() override;

    /** Accepts ws://, wss://, http:// and https:// URLs. */
    void open(const QUrl& url, const QByteArray& bearerToken = {}, const QByteArray& userAgent = {});
    void sendText(const QString& text);
    void sendBinary(const QByteArray& data);
    void close(quint16 code = 1000, const QString& reason = {});
    /** Drops the connection without a closing handshake. */
    void abort();

    bool isOpen() const { return m_state == State::Open; }
    /** Bytes written to the socket that the OS has not taken yet. */
    qint64 bytesToWrite() const;
    /** Stops reading from the network until resumed (used for back-pressure). */
    void setReadPaused(bool paused);

   signals:
    void opened();
    void textReceived(const QString& text);
    void binaryReceived(const QByteArray& data);
    /** Emitted once, whether the connection closed cleanly (code from the peer) or failed (1006). */
    void closed(int code, const QString& reason);
    void bytesWritten();

   private:
    enum class State { Idle, Connecting, Handshake, Open, Closing, Closed };

    void onConnected();
    void onReadyRead();
    void processHandshake();
    void processFrames();
    void sendFrame(quint8 opcode, const QByteArray& payload);
    void finish(int code, const QString& reason);

    QSslSocket* m_socket = nullptr;
    QTimer* m_timeout = nullptr;
    State m_state = State::Idle;
    QUrl m_url;
    QByteArray m_token;
    QByteArray m_userAgent;
    QByteArray m_key;
    QByteArray m_buffer;
    QByteArray m_message;  // fragments of the message being received
    quint8 m_messageOpcode = 0;
    bool m_paused = false;
};
