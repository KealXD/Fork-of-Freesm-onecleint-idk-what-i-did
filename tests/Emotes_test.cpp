// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  Tests for the bundled Emotecraft: which jars each Minecraft version gets, and when it stays out of the way
 */

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QTest>

#include "archive/ArchiveReader.h"
#include "brthrhd/Emotes.h"

using namespace Emotes;

class EmotesTest : public QObject {
    Q_OBJECT

    static Installed mod(const QString& id, const QString& version, const QHash<QString, QString>& nested = {})
    {
        Installed i{ "/mods/" + id + ".jar", {} };
        i.jar.own.insert(id, version);
        i.jar.nested = nested;
        return i;
    }
    /** Fabric API with every module the bundled mods ask for */
    static Installed api(const QString& rendering = "99.0.0")
    {
        QHash<QString, QString> modules;
        for (const char* mc : { "1.21.11", "26.4" })
            for (const auto& j : entryFor(mc).value("jars").toArray())
                for (const auto& id : j.toObject().value("depends").toObject().keys())
                    if (id.startsWith("fabric-"))
                        modules.insert(id, id == "fabric-rendering-v1" ? rendering : "9.0.0");
        return mod("fabric-api", "0.169.4+26.4", modules);
    }

   private slots:
    void initTestCase() { Q_INIT_RESOURCE(emotes); }

    void everySupportedVersion()
    {
        for (const char* mc : { "1.21.1", "1.21.11", "26.1", "26.1.2", "26.2", "26.3", "26.4", "26.4.1" }) {
            const auto entry = entryFor(mc);
            QVERIFY2(!entry.isEmpty(), mc);
            for (const auto& j : entry.value("jars").toArray()) {
                QFile f(":/brthrhd/emotes/" + j.toObject().value("file").toString());
                QVERIFY2(f.open(QIODevice::ReadOnly), mc);
                const auto jar = ModJar::read(f.readAll());
                QCOMPARE(jar.mod.id, j.toObject().value("id").toString());
                QCOMPARE(jar.mod.version, j.toObject().value("version").toString());
                QCOMPARE(jar.mod.depends, j.toObject().value("depends").toObject());
            }
            const auto p = plan(entry, { api() }, "0.20.1", false);
            QCOMPARE(p.leftOut, QString());
            QCOMPARE(p.add.first(), QString("emotecraft"));
            QCOMPARE(p.add.size(), entry.value("jars").toArray().size());
        }
        for (const char* mc : { "", "1.8.9", "1.21", "1.21.10", "26.5" })
            QVERIFY2(entryFor(mc).isEmpty(), mc);
    }

    void starterWheelIsInEveryVersion()
    {
        const auto wheel = QJsonDocument::fromJson(starterConfig()).object().value("fastmenu").toObject().value("0").toObject();
        QCOMPARE(wheel.size(), 8);
        for (const char* mc : { "1.21.1", "1.21.11", "26.4" }) {
            QTemporaryDir dir;
            const QString path = dir.filePath("emotecraft.jar");
            QVERIFY(QFile::copy(":/brthrhd/emotes/" + entryFor(mc).value("jars").toArray().first().toObject().value("file").toString(), path));
            QByteArray all;
            MMCZip::ArchiveReader zip(path);
            QVERIFY(zip.parse([&all](MMCZip::ArchiveReader::File* f, bool&) {
                if (f->filename().startsWith("assets/emotecraft/emotes/"))
                    all += f->readAll();
                else
                    f->skip();
                return true;
            }));
            for (const auto& id : wheel)
                QVERIFY2(all.contains(id.toString().toUtf8()), qPrintable(id.toString() + " in " + mc));
        }
    }

    void theirOwn()
    {
        const auto p = plan(entryFor("26.4"), { api(), mod("emotecraft", "3.5.0") }, "0.20.1", false);
        QVERIFY(p.own);
        QVERIFY(p.add.isEmpty() && p.turnOff.isEmpty());
    }

    void library()
    {
        // a good one does, an old one makes way, and one inside another mod isn't in the way
        auto p = plan(entryFor("26.4"), { api(), mod("player_animation_library", "1.4.0+mc.26.x") }, "0.20.1", false);
        QCOMPARE(p.add, QStringList{ "emotecraft" });
        QVERIFY(p.turnOff.isEmpty() && p.leftOut.isEmpty());
        p = plan(entryFor("26.4"), { api(), mod("player_animation_library", "1.2.10+mc.26.2") }, "0.20.1", false);
        QCOMPARE(p.add.size(), 2);
        QCOMPARE(p.turnOff, QStringList{ "/mods/player_animation_library.jar" });
        p = plan(entryFor("26.4"), { api(), mod("other", "1", { { "player_animation_library", "1.2.10" } }) }, "0.20.1", false);
        QCOMPARE(p.add.size(), 2);
        QVERIFY(p.turnOff.isEmpty());
    }

    void leftOutWhenTheGameWouldNotStart()
    {
        const auto entry = entryFor("26.4");
        QVERIFY(!plan(entry, {}, "0.20.1", false).leftOut.isEmpty());
        QVERIFY(!plan(entry, { api("1.0.0") }, "0.20.1", false).leftOut.isEmpty());
        QVERIFY(!plan(entry, { api() }, "0.18.4", false).leftOut.isEmpty());
        QVERIFY(plan(entry, { api() }, "0.18.4", true).leftOut.isEmpty());  // Quilt has numbers of its own
        const auto p = plan(entry, { api(), mod("bendable_cuboids", "1.0.0"), mod("player_animation_library", "1.0.0") }, "0.20.1", false);
        QVERIFY(!p.leftOut.isEmpty());
        QVERIFY(p.add.isEmpty() && p.turnOff.isEmpty());
        QVERIFY(plan(entry, { api(), mod("bendable_cuboids", "2.1.0") }, "0.20.1", false).leftOut.isEmpty());
    }
};

QTEST_GUILESS_MAIN(EmotesTest)

#include "Emotes_test.moc"
