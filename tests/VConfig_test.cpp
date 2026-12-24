// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  Tests for V Config: version ranges, which bundled jar each Minecraft version gets, and which mods it's new enough for
 */

#include <QFile>
#include <QJsonArray>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>

#include "archive/ArchiveWriter.h"
#include "brthrhd/VConfig.h"

class VConfigTest : public QObject {
    Q_OBJECT

   private slots:
    void initTestCase() { Q_INIT_RESOURCE(vconfig); }

    void ranges_data()
    {
        QTest::addColumn<QString>("version");
        QTest::addColumn<QString>("range");
        QTest::addColumn<bool>("ok");
        QTest::newRow("any") << "1.0" << "*" << true;
        QTest::newRow("exact") << "1.21.11" << ">=1.21.11 <=1.21.11" << true;
        QTest::newRow("not 1.21.1") << "1.21.1" << ">=1.21.11 <=1.21.11" << false;
        QTest::newRow("26.1.2 in") << "26.1.2" << ">=26.1 <=26.1.2" << true;
        QTest::newRow("26.1.3 out") << "26.1.3" << ">=26.1 <=26.1.2" << false;
        QTest::newRow("26.2.x line") << "26.2.1" << "26.2.x" << true;
        QTest::newRow("26.2.x base") << "26.2" << "26.2.x" << true;
        QTest::newRow("26.2.x other") << "26.20" << "26.2.x" << false;
        QTest::newRow("tilde") << "26.4.1" << "~26.4" << true;
        QTest::newRow("tilde other") << "26.5" << "~26.4" << false;
        QTest::newRow("loader new") << "0.20.1" << ">=0.19.5" << true;
        QTest::newRow("loader old") << "0.18.4" << ">=0.19.5" << false;
        QTest::newRow("kotlin build metadata") << "1.14.4+kotlin.2.5.0" << ">=1.14.4+kotlin.2.5.0" << true;
        QTest::newRow("kotlin older") << "1.13.6+kotlin.2.2.21" << ">=1.14.4+kotlin.2.5.0" << false;
        QTest::newRow("modrinth v prefix") << "v3.1.6" << ">=3.1.5" << true;
        QTest::newRow("tilde later patch") << "1.11.3" << "~1.11.2" << true;
        QTest::newRow("tilde earlier patch") << "1.11.1" << "~1.11.2" << false;
        QTest::newRow("tilde next minor") << "1.12.1" << "~1.11.2" << false;
        QTest::newRow("caret later minor") << "1.12.1" << "^1.11.3" << true;
        QTest::newRow("caret earlier") << "1.11.2" << "^1.11.3" << false;
        QTest::newRow("caret next major") << "2.0.0" << "^1.11.3" << false;
        QTest::newRow("two digit minor") << "1.12.1" << ">=1.9.0" << true;
        QTest::newRow("star line") << "26.2.1" << "26.2.*" << true;
        QTest::newRow("too old") << "3.1.4" << ">=3.1.5" << false;
        QTest::newRow("beta library") << "1.3.1+mc.26.x" << ">=1.3.0" << true;
        QTest::newRow("too old release") << "1.2.10+mc.26.2" << ">=1.3.0" << false;
        QTest::newRow("x in build metadata") << "1.3.1+mc.26.x" << ">=1.3.0+mc.26.x" << true;
        QTest::newRow("missing zero") << "1.3" << ">=1.3.0" << true;
        QTest::newRow("pre-release isn't there yet") << "1.3.0-beta.2" << ">=1.3.0" << false;
        QTest::newRow("pre-releases allowed") << "1.3.0-beta.2" << ">=1.3.0-" << true;
        QTest::newRow("release after pre-releases") << "1.3.0" << ">=1.3.0-" << true;
        QTest::newRow("tilde with pre-releases") << "26.2" << "~26.2-" << true;
        QTest::newRow("pre-release numbers") << "1.3.0-beta.10" << ">=1.3.0-beta.9" << true;
    }
    void ranges()
    {
        QFETCH(QString, version);
        QFETCH(QString, range);
        QFETCH(bool, ok);
        QCOMPARE(VConfig::satisfies(version, range), ok);
    }

    void bundledJars_data()
    {
        QTest::addColumn<QString>("mc");
        QTest::addColumn<QString>("file");
        QTest::newRow("1.21.1") << "1.21.1" << "v-config-mc1.21.1.jar";
        QTest::newRow("1.21.11") << "1.21.11" << "v-config-mc1.21.11.jar";
        QTest::newRow("26.1.2") << "26.1.2" << "v-config-mc26.1.jar";
        QTest::newRow("26.2") << "26.2" << "v-config-mc26.2.jar";
        QTest::newRow("26.3.1") << "26.3.1" << "v-config-mc26.3.jar";
        QTest::newRow("26.4") << "26.4" << "v-config-mc26.4.jar";
        QTest::newRow("1.21.4 none") << "1.21.4" << "";
        QTest::newRow("1.20.1 none") << "1.20.1" << "";
    }
    void bundledJars()
    {
        QFETCH(QString, mc);
        QFETCH(QString, file);
        const auto entry = VConfig::entryFor(mc);
        QCOMPARE(entry.value("file").toString(), file);
        if (!file.isEmpty()) {
            QVERIFY(QFile::exists(":/brthrhd/vconfig/" + file));
            QVERIFY(entry.value("depends").toObject().contains("polycompose"));
        }
    }

    void rangeLists()
    {
        const QJsonArray either{ "<1.0", ">=1.12.0" };
        QVERIFY(VConfig::satisfies("1.12.1", QJsonValue(either)));
        QVERIFY(!VConfig::satisfies("1.11.2", QJsonValue(either)));
        QVERIFY(VConfig::satisfies("1.11.2", QJsonValue(">=1.11.2")));
    }

    /** VanillaHUD as published: 3.5.24 works with OneConfig 1.11.2, 3.5.25 and later don't */
    void tooOldForAMod_data()
    {
        QTest::addColumn<QString>("vConfig");
        QTest::addColumn<QString>("id");
        QTest::addColumn<QString>("range");
        QTest::addColumn<QString>("modVersion");
        QTest::addColumn<bool>("ok");
        QTest::newRow("3.5.26 on 1.11.2") << "1.11.2" << "oneconfigv1" << ">=1.11.3" << "3.5.26" << false;
        QTest::newRow("3.5.24 on 1.11.2") << "1.11.2" << "oneconfigv1" << ">=1.11.2" << "3.5.24" << true;
        QTest::newRow("3.5.26 on 1.12.1") << "1.12.1" << "oneconfigv1" << ">=1.11.3" << "3.5.26" << true;
        QTest::newRow("by its other id") << "1.11.2" << "oneconfig" << ">=1.11.3" << "3.5.26" << false;
        QTest::newRow("any version") << "1.11.2" << "oneconfig" << "*" << "3.5.26" << true;
        QTest::newRow("doesn't use it") << "1.11.2" << "sodium" << ">=99" << "3.5.26" << true;
        QTest::newRow("V Config breaks it") << "1.11.2" << "oneconfigv1" << ">=1.8.0" << "3.5.10" << false;
    }
    void tooOldForAMod()
    {
        QFETCH(QString, vConfig);
        QFETCH(QString, id);
        QFETCH(QString, range);
        QFETCH(QString, modVersion);
        QFETCH(bool, ok);
        const VConfig::ModMeta mod{ "vanillahud", "VanillaHUD", modVersion, { { id, range } } };
        const QString why = VConfig::whyNot(mod, vConfig, { { "vanillahud", "<3.5.11" } });
        QCOMPARE(why.isEmpty(), ok);
        if (!ok)
            QVERIFY2(why.contains(vConfig), qPrintable(why));
    }

    void readsMetadata()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("mod.jar");
        MMCZip::ArchiveWriter out(path);
        QVERIFY(out.open());
        QVERIFY(out.addFile("a.txt", QByteArray("x")));
        QVERIFY(out.addFile("fabric.mod.json",
                            QByteArray(R"({"schemaVersion":1,"id":"m","version":"1.0","depends":{"oneconfig":[">=9","<0.1"]}})")));
        QVERIFY(out.close());
        QFile f(path);
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QByteArray bytes = f.readAll();
        for (const auto& meta : { VConfig::readMeta(path), VConfig::readMeta(bytes) }) {
            QCOMPARE(meta.id, QString("m"));
            QCOMPARE(meta.name, QString("m"));
            QCOMPARE(meta.version, QString("1.0"));
            QVERIFY(VConfig::whyNot(meta, "1.12.1", {}).contains(">=9"));
        }
        QVERIFY(VConfig::readMeta(QByteArray("not a jar")).id.isEmpty());
    }

    void releasesComeFirst()
    {
        auto v = [](const char* number, const char* type) { return QJsonObject{ { "version_number", number }, { "version_type", type } }; };
        const auto order = VConfig::preferredOrder({ v("4-beta", "beta"), v("3", "release"), v("3-alpha", "alpha"), v("2", "release") });
        QStringList numbers;
        for (const auto& o : order)
            numbers << o.value("version_number").toString();
        QCOMPARE(numbers, QStringList({ "3", "2", "4-beta", "3-alpha" }));
    }
};

QTEST_GUILESS_MAIN(VConfigTest)

#include "VConfig_test.moc"
