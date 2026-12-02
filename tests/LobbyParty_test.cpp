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

#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>

#include "party/GameActivityMonitor.h"
#include "party/PartyTunnels.h"
#include "party/PartyTypes.h"
#include "settings/INISettingsObject.h"
#include "ui/lobby/LobbyBackground.h"
#include "ui/lobby/LobbySettings.h"

/** Minimal stand-in for the party server's TCP relay: pairs the two sides of a connection id. */
class FakeRelay : public QObject {
    Q_OBJECT
   public:
    FakeRelay() { connect(&server, &QTcpServer::newConnection, this, &FakeRelay::onConnection); }
    QTcpServer server;
    QHash<QString, QTcpSocket*> waiting;
    QStringList headers;

   private:
    void onConnection()
    {
        while (auto socket = server.nextPendingConnection()) {
            connect(socket, &QTcpSocket::readyRead, this, [this, socket] {
                if (socket->property("paired").toBool())
                    return;
                if (!socket->canReadLine())
                    return;
                const auto header = QString::fromUtf8(socket->readLine()).trimmed();
                headers << header;
                const auto parts = header.split(' ');
                if (parts.size() != 3 || parts[0] != "MCPARTY1") {
                    socket->write("ERR\n");
                    socket->disconnectFromHost();
                    return;
                }
                auto other = waiting.take(parts[1]);
                if (!other) {
                    waiting.insert(parts[1], socket);
                    return;
                }
                for (auto s : { socket, other }) {
                    s->setProperty("paired", true);
                    s->write("OK\n");
                }
                auto pipe = [](QTcpSocket* from, QTcpSocket* to) {
                    connect(from, &QTcpSocket::readyRead, to, [from, to] { to->write(from->readAll()); });
                };
                pipe(socket, other);
                pipe(other, socket);
                // anything that arrived together with the header
                if (socket->bytesAvailable())
                    other->write(socket->readAll());
                if (other->bytesAvailable())
                    socket->write(other->readAll());
            });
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
        QTest::newRow("client thread is not the lan server")
            << "[12:00:00] [Render thread/INFO]: Started serving on 1234" << int(E::None) << "" << 0;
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

        auto guest = new RelayLink(RelayLink::Role::Guest, "conn1", "guestToken", "127.0.0.1", relayPort, accepted, 0, this);
        auto host =
            new RelayLink(RelayLink::Role::Host, "conn1", "hostToken", "127.0.0.1", relayPort, nullptr, lanWorld.serverPort(), this);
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
        QVERIFY(relay.headers.contains("MCPARTY1 conn1 guestToken"));
        QVERIFY(relay.headers.contains("MCPARTY1 conn1 hostToken"));

        // closing the game closes the tunnel
        QSignalSpy closed(guest, &RelayLink::closed);
        game.disconnectFromHost();
        QTRY_VERIFY_WITH_TIMEOUT(closed.count() >= 1, 5000);
    }

    void relayRefusalIsReported()
    {
        QTcpServer refusing;
        QVERIFY(refusing.listen(QHostAddress::LocalHost, 0));
        connect(&refusing, &QTcpServer::newConnection, &refusing, [&refusing] {
            while (auto s = refusing.nextPendingConnection())
                connect(s, &QTcpSocket::readyRead, s, [s] {
                    s->readAll();
                    s->write("ERR denied\n");
                });
        });
        auto link = new RelayLink(RelayLink::Role::Host, "c", "t", "127.0.0.1", refusing.serverPort(), nullptr, 1, this);
        QSignalSpy failed(link, &RelayLink::failed);
        link->start();
        QTRY_VERIFY_WITH_TIMEOUT(failed.count() == 1, 5000);
        QVERIFY(failed.first().first().toString().contains("ERR denied"));
    }

    void partyJsonParsing()
    {
        const QByteArray json =
            "{\"id\": \"p1\", \"code\": \"ABC234\", \"leaderId\": \"elyby:aa\", \"open\": false, \"maxSize\": 8,"
            " \"target\": {\"instance\": {\"name\": \"Pack\", \"mcVersion\": \"1.21.1\", \"loader\": \"Fabric\"}, \"server\": "
            "\"mc.example.net\"},"
            " \"members\": ["
            "  {\"id\": \"elyby:aa\", \"provider\": \"elyby\", \"name\": \"Steve\", \"online\": true, \"leader\": true,"
            "   \"status\": {\"state\": \"playing\", \"instance\": {\"name\": \"Pack\", \"mcVersion\": \"1.21.1\", \"loader\": \"Fabric\"},"
            "                \"server\": \"mc.example.net\", \"world\": {\"name\": \"Steve's world\"}}},"
            "  {\"id\": \"msa:bb\", \"provider\": \"msa\", \"name\": \"Alex\", \"online\": false, \"skinModel\": \"slim\", \"status\": "
            "null}"
            " ]}";
        const auto doc = QJsonDocument::fromJson(json);
        QVERIFY(doc.isObject());
        const auto party = PartyInfo::fromJson(doc.object());
        QVERIFY(party.isValid());
        QCOMPARE(party.code, QString("ABC234"));
        QCOMPARE(party.members.size(), 2);
        QCOMPARE(party.leader()->name, QString("Steve"));
        QCOMPARE(party.targetInstance.describe(), QString("Pack (1.21.1 Fabric)"));
        const auto& steve = party.members[0];
        QVERIFY(steve.status.isPlaying());
        QVERIFY(steve.status.canJoinServer());
        QVERIFY(steve.status.canJoinWorld());
        QVERIFY(steve.status.describe().contains("mc.example.net"));
        const auto& alex = party.members[1];
        QVERIFY(alex.slim);
        QVERIFY(!alex.status.online);
        QVERIFY(!alex.status.canJoinServer());
        QCOMPARE(alex.providerLabel(), QString("Microsoft"));
        QVERIFY(!PartyInfo::fromJson(QJsonValue()).isValid());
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
};

QTEST_GUILESS_MAIN(LobbyPartyTest)

#include "LobbyParty_test.moc"
