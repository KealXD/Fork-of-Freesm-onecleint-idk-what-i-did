// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  Tests for V Config: version ranges, and which bundled jar each Minecraft version gets
 */

#include <QFile>
#include <QTest>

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
        QTest::newRow("too old") << "3.1.4" << ">=3.1.5" << false;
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
};

QTEST_GUILESS_MAIN(VConfigTest)

#include "VConfig_test.moc"
