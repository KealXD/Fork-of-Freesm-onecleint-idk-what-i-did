// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Freesm Launcher - Minecraft Launcher
 *  Tests for the lobby view and party support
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

#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>
#include <QUrlQuery>

#include "brthrhd/CapeEditorDialog.h"
#include "brthrhd/NameColours.h"
#include "party/GameActivityMonitor.h"
#include "party/PartyTunnels.h"
#include "party/PartyTypes.h"
#include "settings/INISettingsObject.h"
#include "ui/lobby/LobbyBackground.h"
#include "ui/lobby/LobbySettings.h"

/** Minimal stand-in for the party server's WebSocket world relay: pairs the host and guest of a connection id. */
class FakeRelay : public QObject {
    Q_OBJECT
   public:
    FakeRelay() { connect(&server, &QTcpServer::newConnection, this, &FakeRelay::onConnection); }
    QTcpServer server;
    QStringList paths;
    bool refuse = false;

   private:
    struct Peer {
        QTcpSocket* socket = nullptr;
        QString conn;
        QString role;
        bool open = false;
        QByteArray buffer;
    };
    QList<Peer*> peers;
    QHash<QString, QList<QByteArray>> pending;  // conn -> messages sent before the other side arrived

    static QByteArray frame(quint8 opcode, const QByteArray& payload)
    {
        QByteArray f;
        f.append(char(0x80 | opcode));
        if (payload.size() < 126) {
            f.append(char(payload.size()));
        } else {
            f.append(char(126));
            f.append(char((payload.size() >> 8) & 0xFF));
            f.append(char(payload.size() & 0xFF));
        }
        return f + payload;
    }

    Peer* other(Peer* p)
    {
        for (auto q : peers)
            if (q != p && q->conn == p->conn && q->open)
                return q;
        return nullptr;
    }

    void onConnection()
    {
        while (auto socket = server.nextPendingConnection()) {
            auto peer = new Peer;
            peer->socket = socket;
            peers << peer;
            connect(socket, &QTcpSocket::readyRead, this, [this, peer] { onData(peer); });
        }
    }

    void onData(Peer* p)
    {
        p->buffer += p->socket->readAll();
        if (!p->open) {
            const auto end = p->buffer.indexOf("\r\n\r\n");
            if (end < 0)
                return;
            const auto head = QString::fromUtf8(p->buffer.left(end));
            p->buffer.remove(0, end + 4);
            const auto lines = head.split("\r\n");
            const QUrl url("http://x" + lines[0].split(' ').value(1));
            paths << url.toString(QUrl::RemoveScheme | QUrl::RemoveAuthority);
            if (refuse) {
                p->socket->write("HTTP/1.1 403 Forbidden\r\nContent-Length: 0\r\n\r\n");
                p->socket->disconnectFromHost();
                return;
            }
            QByteArray key;
            for (const auto& l : lines)
                if (l.toLower().startsWith("sec-websocket-key:"))
                    key = l.mid(18).trimmed().toUtf8();
            const auto accept = QCryptographicHash::hash(key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11", QCryptographicHash::Sha1).toBase64();
            p->socket->write("HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: " + accept +
                             "\r\n\r\n");
            p->conn = url.path().section('/', -1);
            p->role = QUrlQuery(url).queryItemValue("role");
            p->open = true;
            if (auto o = other(p)) {
                for (auto q : { p, o })
                    q->socket->write(frame(0x1, "paired"));
                for (const auto& m : pending.take(p->conn))
                    p->socket->write(frame(0x2, m));
            }
        }
        // client frames are masked
        while (p->buffer.size() >= 2) {
            const auto* d = reinterpret_cast<const uchar*>(p->buffer.constData());
            const quint8 opcode = d[0] & 0x0F;
            qsizetype len = d[1] & 0x7F, off = 2;
            if (len == 126) {
                if (p->buffer.size() < 4)
                    return;
                len = (d[2] << 8) | d[3];
                off = 4;
            }
            if (p->buffer.size() < off + 4 + len)
                return;
            const auto mask = p->buffer.mid(off, 4);
            auto payload = p->buffer.mid(off + 4, len);
            for (qsizetype i = 0; i < payload.size(); i++)
                payload[i] = char(payload[i] ^ mask[i % 4]);
            p->buffer.remove(0, off + 4 + len);
            if (opcode == 0x8) {
                p->socket->disconnectFromHost();
                if (auto o = other(p))
                    o->socket->disconnectFromHost();
                return;
            }
            if (opcode != 0x2)
                continue;
            if (auto o = other(p))
                o->socket->write(frame(0x2, payload));
            else
                pending[p->conn] << payload;
        }
    }
};

class LobbyPartyTest : public QObject {
    Q_OBJECT

   private slots:
    void parseLogLine_data()
    {
        QTest::addColumn<QString>("line");
        QTest::addColumn<int>("type");
        QTest::addColumn<QString>("host");
        QTest::addColumn<int>("port");
        using E = GameActivityMonitor::LogEvent;
        QTest::newRow("1.8.9 join") << "[12:00:01] [Client thread/INFO]: Connecting to mc.hypixel.net, 25565" << int(E::ServerJoin)
                                    << "mc.hypixel.net" << 25565;
        QTest::newRow("modern join") << "[12:00:01] [Render thread/INFO]: Connecting to play.example.net, 25577" << int(E::ServerJoin)
                                     << "play.example.net" << 25577;
        QTest::newRow("xml join")
            << "[12:00:01] [Render thread/INFO] [net.minecraft.client.gui.screens.ConnectScreen]: Connecting to 127.0.0.1, 41234"
            << int(E::ServerJoin) << "127.0.0.1" << 41234;
        QTest::newRow("1.12 lan") << "[12:01:00] [Server thread/INFO]: Started on 51234" << int(E::LanOpened) << "" << 51234;
        QTest::newRow("1.20 lan") << "[12:01:00] [Server thread/INFO]: Started serving on 33445" << int(E::LanOpened) << "" << 33445;
        QTest::newRow("xml lan")
            << "[12:01:00] [Server thread/INFO] [net.minecraft.server.network.ServerConnectionListener]: Started serving on 40000"
            << int(E::LanOpened) << "" << 40000;
        QTest::newRow("chat lan") << "[12:01:00] [Render thread/INFO]: [System] [CHAT] Local game hosted on port 45678" << int(E::LanOpened)
                                  << "" << 45678;
        QTest::newRow("singleplayer") << "[12:00:00] [Server thread/INFO]: Starting integrated minecraft server version 1.21.1"
                                      << int(E::Singleplayer) << "" << 0;
        QTest::newRow("stop") << "[12:09:00] [Server thread/INFO]: Stopping server" << int(E::ServerStopped) << "" << 0;
        QTest::newRow("stop sp") << "[12:09:00] [Server thread/INFO]: Stopping singleplayer server as player logged out"
                                 << int(E::ServerStopped) << "" << 0;
        QTest::newRow("1.8.9 chat lan") << "[12:01:00] [Client thread/INFO]: [CHAT] Local game hosted on port 50505" << int(E::LanOpened)
                                        << "" << 50505;
        QTest::newRow("chat spoof: lan") << "[12:00:00] [Render thread/INFO]: [CHAT] <Bob> Local game hosted on port 1234" << int(E::None)
                                         << "" << 0;
        QTest::newRow("chat spoof: server line")
            << "[12:00:00] [Render thread/INFO]: [CHAT] <Bob> [Server thread/INFO]: Started serving on 1234" << int(E::None) << "" << 0;
        QTest::newRow("chat spoof: join") << "[12:00:00] [Render thread/INFO]: [System] [CHAT] <Bob> Connecting to evil.example, 25565"
                                          << int(E::None) << "" << 0;
        QTest::newRow("1.20 lan, render thread") << "[12:00:00] [Render thread/INFO]: Started serving on 1234" << int(E::LanOpened) << "" << 1234;
        QTest::newRow("1.8.9 lan, client thread") << "[12:00:00] [Client thread/INFO]: Started on 4321" << int(E::LanOpened) << "" << 4321;
        QTest::newRow("other threads are not the game")
            << "[12:00:00] [Worker-Main-3/INFO]: Started serving on 1234" << int(E::None) << "" << 0;
        QTest::newRow("noise") << "[12:00:00] [main/INFO]: Loading Minecraft 1.21.1 with Fabric Loader 0.16.5" << int(E::None) << "" << 0;
    }

    void parseLogLine()
    {
        QFETCH(QString, line);
        QFETCH(int, type);
        QFETCH(QString, host);
        QFETCH(int, port);
        const auto event = GameActivityMonitor::parseLogLine(line);
        QCOMPARE(int(event.type), type);
        QCOMPARE(event.host, host);
        QCOMPARE(event.port, port);
    }

    void relayTunnelCarriesBytesBothWays()
    {
        // the "LAN world": an echo server on the host's machine
        QTcpServer lanWorld;
        QVERIFY(lanWorld.listen(QHostAddress::LocalHost, 0));
        connect(&lanWorld, &QTcpServer::newConnection, &lanWorld, [&lanWorld] {
            while (auto s = lanWorld.nextPendingConnection())
                connect(s, &QTcpSocket::readyRead, s, [s] { s->write("echo:" + s->readAll()); });
        });

        FakeRelay relay;
        QVERIFY(relay.server.listen(QHostAddress::LocalHost, 0));
        const quint16 relayPort = relay.server.serverPort();

        // the guest's game connects to a local listener; that accepted socket goes into the guest link
        QTcpServer gameListener;
        QVERIFY(gameListener.listen(QHostAddress::LocalHost, 0));
        QTcpSocket game;
        game.connectToHost(QHostAddress::LocalHost, gameListener.serverPort());
        QVERIFY(gameListener.waitForNewConnection(3000));
        QTcpSocket* accepted = gameListener.nextPendingConnection();
        QVERIFY(accepted);
        QTRY_VERIFY_WITH_TIMEOUT(game.state() == QAbstractSocket::ConnectedState, 3000);
        // the game talks first (handshake) before the relay is even reached: must be buffered, not lost
        game.write("hello");

        const auto url = [&](const QString& role) {
            return QUrl(QString("ws://127.0.0.1:%1/v1/relay/conn1?role=%2&secret=s3cret").arg(relayPort).arg(role));
        };
        auto guest = new RelayLink(RelayLink::Role::Guest, url("guest"), "test", accepted, 0, this);
        auto host = new RelayLink(RelayLink::Role::Host, url("host"), "test", nullptr, lanWorld.serverPort(), this);
        QSignalSpy guestFailed(guest, &RelayLink::failed);
        QSignalSpy hostFailed(host, &RelayLink::failed);
        guest->start();
        host->start();

        QByteArray received;
        connect(&game, &QTcpSocket::readyRead, this, [&] { received += game.readAll(); });
        QTRY_COMPARE_WITH_TIMEOUT(received, QByteArray("echo:hello"), 5000);
        game.write("second");
        QTRY_VERIFY_WITH_TIMEOUT(received.endsWith("echo:second"), 5000);
        QCOMPARE(guestFailed.count(), 0);
        QCOMPARE(hostFailed.count(), 0);
        QVERIFY(relay.paths.contains("/v1/relay/conn1?role=guest&secret=s3cret&v=2"));
        QVERIFY(relay.paths.contains("/v1/relay/conn1?role=host&secret=s3cret&v=2"));

        // closing the game closes the tunnel
        QSignalSpy closed(guest, &RelayLink::closed);
        game.disconnectFromHost();
        QTRY_VERIFY_WITH_TIMEOUT(closed.count() >= 1, 5000);
    }

    /** Runs only with PARTY_LIVE_GUEST_URL / PARTY_LIVE_HOST_URL set (relay URLs from a real party server). */
    void relayTunnelLive()
    {
        const auto guestUrl = qEnvironmentVariable("PARTY_LIVE_GUEST_URL");
        const auto hostUrl = qEnvironmentVariable("PARTY_LIVE_HOST_URL");
        if (guestUrl.isEmpty() || hostUrl.isEmpty())
            QSKIP("no live relay configured");
        QTcpServer lanWorld;
        QVERIFY(lanWorld.listen(QHostAddress::LocalHost, 0));
        connect(&lanWorld, &QTcpServer::newConnection, &lanWorld, [&lanWorld] {
            while (auto s = lanWorld.nextPendingConnection())
                connect(s, &QTcpSocket::readyRead, s, [s] { s->write(s->readAll()); });
        });
        QTcpServer gameListener;
        QVERIFY(gameListener.listen(QHostAddress::LocalHost, 0));
        QTcpSocket game;
        game.connectToHost(QHostAddress::LocalHost, gameListener.serverPort());
        QVERIFY(gameListener.waitForNewConnection(3000));
        auto guest = new RelayLink(RelayLink::Role::Guest, QUrl(guestUrl), "BRTHRHD-test", gameListener.nextPendingConnection(), 0, this);
        auto host = new RelayLink(RelayLink::Role::Host, QUrl(hostUrl), "BRTHRHD-test", nullptr, lanWorld.serverPort(), this);
        QSignalSpy guestFailed(guest, &RelayLink::failed);
        QSignalSpy hostFailed(host, &RelayLink::failed);
        guest->start();
        host->start();
        // 3 MB of game traffic both ways, in chunks like a real client
        QByteArray sent;
        for (int i = 0; i < 3 * 1024 * 1024; i++)
            sent.append(char((i * 31 + i / 7) & 0xFF));
        QByteArray received;
        connect(&game, &QTcpSocket::readyRead, this, [&] { received += game.readAll(); });
        QElapsedTimer t;
        t.start();
        for (qsizetype off = 0; off < sent.size(); off += 32768)
            game.write(sent.mid(off, 32768));
        QTRY_VERIFY_WITH_TIMEOUT(received.size() >= sent.size() || guestFailed.count() || hostFailed.count(), 60000);
        QCOMPARE(guestFailed.count(), 0);
        QCOMPARE(hostFailed.count(), 0);
        QVERIFY(received == sent);
        qInfo() << "live relay: 3 MB round trip in" << t.elapsed() << "ms";
        QSignalSpy closed(guest, &RelayLink::closed);
        game.disconnectFromHost();
        QTRY_VERIFY_WITH_TIMEOUT(closed.count() >= 1, 10000);
    }

    void relayRefusalIsReported()
    {
        FakeRelay relay;
        relay.refuse = true;
        QVERIFY(relay.server.listen(QHostAddress::LocalHost, 0));
        QTcpServer gameListener;
        QVERIFY(gameListener.listen(QHostAddress::LocalHost, 0));
        QTcpSocket game;
        game.connectToHost(QHostAddress::LocalHost, gameListener.serverPort());
        QVERIFY(gameListener.waitForNewConnection(3000));
        auto link = new RelayLink(RelayLink::Role::Guest,
                                  QUrl(QString("ws://127.0.0.1:%1/v1/relay/c?role=guest&secret=x").arg(relay.server.serverPort())), "test",
                                  gameListener.nextPendingConnection(), 0, this);
        QSignalSpy failed(link, &RelayLink::failed);
        link->start();
        QTRY_VERIFY_WITH_TIMEOUT(failed.count() == 1, 5000);
        QVERIFY(failed.first().first().toString().contains("403"));
    }

    void partyJsonParsing()
    {
        const QByteArray json =
            "{\"id\": \"p1\", \"leader\": \"elyby:aa\", \"max_size\": 8, \"settings\": {\"invite_policy\": \"leader\"},"
            " \"members\": ["
            "  {\"player\": \"elyby:aa\", \"provider\": \"elyby\", \"name\": \"Steve\", \"online\": true, \"joined_at\": \"2026-12-08T10:00:00.000Z\","
            "   \"state\": {\"location\": {\"kind\": \"server\", \"display\": \"mc.example.net\", \"server\": \"mc.example.net\"},"
            "               \"instance\": {\"name\": \"Pack\", \"mc_version\": \"1.21.1\", \"loader\": \"Fabric\"}, \"world\": {\"name\": \"Steve's world\"}}},"
            "  {\"player\": \"msa:bb\", \"provider\": \"msa\", \"name\": \"Alex\", \"online\": false, \"slim\": true, \"state\": null}"
            " ]}";
        const auto doc = QJsonDocument::fromJson(json);
        QVERIFY(doc.isObject());
        const auto party = PartyInfo::fromJson(doc.object());
        QVERIFY(party.isValid());
        QCOMPARE(party.members.size(), 2);
        QCOMPARE(party.leader()->name, QString("Steve"));
        QCOMPARE(party.onlineCount(), 1);
        QVERIFY(party.canInvite("elyby:aa"));
        QVERIFY(!party.canInvite("msa:bb"));
        const auto& steve = party.members[0];
        QVERIFY(steve.joinedAt.isValid());
        QVERIFY(steve.status.isPlaying());
        QVERIFY(steve.status.canJoinServer());
        QVERIFY(steve.status.canJoinWorld());
        QCOMPARE(steve.status.instance.describe(), QString("Pack (1.21.1 Fabric)"));
        QVERIFY(steve.status.describe().contains("Playing on mc.example.net"));
        const auto& alex = party.members[1];
        QVERIFY(alex.slim);
        QVERIFY(!alex.status.online);
        QVERIFY(!alex.status.canJoinServer());
        QCOMPARE(alex.status.describe(), QString("Offline"));
        QCOMPARE(alex.providerLabel(), QString("Microsoft"));
        QVERIFY(!PartyInfo::fromJson(QJsonValue()).isValid());

        const auto invite = PartyInvite::fromJson(QJsonDocument::fromJson(
            "{\"id\": \"i1\", \"party_id\": \"p1\", \"sender\": \"elyby:aa\", \"recipient\": \"msa:bb\", \"status\": \"pending\","
            " \"sender_player\": {\"id\": \"elyby:aa\", \"name\": \"Steve\"}, \"party_size\": 3, \"max_size\": 8,"
            " \"expires_at\": \"2026-12-08T10:10:00.000Z\"}").object());
        QCOMPARE(invite.sender.name, QString("Steve"));
        QCOMPARE(invite.recipient.id, QString("msa:bb"));
        QCOMPARE(invite.partySize, 3);
        QVERIFY(invite.expires.isValid());
    }

    void appearancePresetsRoundTrip()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        INISettingsObject settings({ dir.filePath("test.cfg") });
        LobbySettings::registerAll(&settings);

        // every built-in preset sets every appearance key
        int appearanceKeys = 0;
        for (const auto& k : LobbySettings::keys())
            appearanceKeys += k.appearance ? 1 : 0;
        const auto presets = LobbySettings::builtinPresets();
        QVERIFY(presets.size() >= 5);
        for (const auto& p : presets)
            QCOMPARE(p.values.size(), appearanceKeys);

        for (const auto& p : presets) {
            if (p.id != "daylight")
                continue;
            QCOMPARE(LobbySettings::importAppearance(&settings, p.values), appearanceKeys);
        }
        QCOMPARE(settings.get("LobbyColorScheme").toString(), QString("light"));
        QCOMPARE(settings.get("LobbyPanelOpacity").toInt(), 80);
        const auto exported = LobbySettings::exportAppearance(&settings);
        QCOMPARE(exported.value("LobbyAccentColor").toString(), QString("#2563eb"));

        // a preset made by hand with doubles from JSON keeps int settings as ints; unknown keys are ignored
        QJsonObject custom{ { "LobbyCornerRadius", 7.0 }, { "LobbyFontScale", 120 }, { "SomethingElse", "x" } };
        QCOMPARE(LobbySettings::importAppearance(&settings, custom), 2);
        QCOMPARE(settings.get("LobbyCornerRadius").typeId(), int(QMetaType::Int));
        QCOMPARE(settings.get("LobbyCornerRadius").toInt(), 7);

        LobbySettings::resetAppearance(&settings);
        QCOMPARE(settings.get("LobbyColorScheme").toString(), QString("dark"));
        const auto style = LobbyStyle::load(&settings);
        QVERIFY(style.dark);
        QVERIFY(style.styleSheet().contains("#lobbyLaunchButton"));
    }

    void blurSpreadsLight()
    {
        QImage img(64, 64, QImage::Format_ARGB32_Premultiplied);
        img.fill(Qt::black);
        img.setPixel(32, 32, qRgb(255, 255, 255));
        img.setPixel(33, 32, qRgb(255, 255, 255));
        img.setPixel(32, 33, qRgb(255, 255, 255));
        img.setPixel(33, 33, qRgb(255, 255, 255));
        const auto out = LobbyBackground::blurred(img, 6);
        QCOMPARE(out.size(), img.size());
        QVERIFY(qRed(out.pixel(36, 32)) > 0);    // light spread outwards
        QVERIFY(qRed(out.pixel(32, 32)) < 255);  // and the peak got softer
        QCOMPARE(qRed(out.pixel(2, 2)), 0);      // far away stays dark
    }

    /** An elytra is two boxes whose texture is mostly see-through: painted all over, they look like two thick blocks. */
    void drawnCapesHaveElytraWings()
    {
        for (const int k : { 1, 16 }) {
            QImage outside(10 * k, 16 * k, QImage::Format_ARGB32), inside(outside.size(), QImage::Format_ARGB32);
            outside.fill(Qt::red);
            inside.fill(Qt::blue);
            const QImage tex = CapeEditorDialog::compose(outside, inside, k);
            const auto at = [&](int x, int y) { return tex.pixelColor(x * k + k / 2, y * k + k / 2); };
            QCOMPARE(tex.size(), QSize(64 * k, 32 * k));
            QCOMPARE(at(5, 8), QColor(Qt::red));  // the cape itself
            QCOMPARE(at(16, 8), QColor(Qt::blue));
            for (int y = 2; y < 22; ++y)
                for (int x = 24; x < 34; ++x)
                    QCOMPARE(at(x, y).alpha(), 0);  // the side against the player
            QCOMPARE(at(40, 10), QColor(Qt::red));  // the wing, wearing the outside
            QCOMPARE(at(36, 21).alpha(), 0);        // its cut away corner
            QCOMPARE(at(45, 3).alpha(), 0);
            QCOMPARE(at(35, 5).alpha(), 255);  // and its edge, a little darker
            QVERIFY(at(35, 5).red() < 255);
        }
    }

    /** The cosmetics mod reads the same texts and must come to the same colours. */
    void nameColours()
    {
        using namespace NameColours;
        for (const QString text : { "", "rainbow", "rainbow~", "ff8800", "ff0000-0000ff", "ff0000-00ff00-0000ff~" })
            QCOMPARE(parse(text).toString(), text);
        for (const QString text : { "red", "ff8800-", "~", "FF8800", "ff0000-00ff00-0000ff-ffffff", "ff8800\n" })
            QVERIFY(parse(text).plain());
        QCOMPARE(parse("ff8800~").toString(), QString("ff8800"));  // one colour has nowhere to move
        QCOMPARE(letters(parse(""), 2), QList<QColor>({ Qt::white, Qt::white }));
        QCOMPARE(letters(parse("ff0000-0000ff"), 3), QList<QColor>({ QColor("#ff0000"), QColor("#800080"), QColor("#0000ff") }));
        QCOMPARE(letters(parse("ff0000-00ff00-0000ff"), 3), QList<QColor>({ QColor("#ff0000"), QColor("#00ff00"), QColor("#0000ff") }));
        QCOMPARE(letters(parse("ff0000-0000ff"), 1), QList<QColor>({ QColor("#ff0000") }));
        // moving ones come round to where they began
        const auto moving = parse("ff0000-0000ff~");
        QCOMPARE(letters(moving, 5, 0), letters(moving, 5, 3000));
        QCOMPARE(letters(moving, 2, 1500), QList<QColor>({ QColor("#0000ff"), QColor("#ff0000") }));
        QCOMPARE(letters(parse("rainbow"), 1).first(), QColor("#ff5959"));
    }
};

QTEST_GUILESS_MAIN(LobbyPartyTest)

#include "LobbyParty_test.moc"
