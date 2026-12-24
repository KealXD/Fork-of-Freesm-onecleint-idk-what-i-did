// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  Tests for which versions of mods and libraries Extras and Optimise put together
 */

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>

#include "archive/ArchiveWriter.h"
#include "brthrhd/ModPlan.h"

namespace {

struct Release {
    QString number;
    QString type;
    QJsonObject depends = {};
    QStringList requires_ = {};  // Modrinth projects
    QString modVersion = {};     // when it isn't the number
    QHash<QString, QString> nested = {};
};

/** Stands in for Modrinth. A project's id doubles as its mod id. */
struct Modrinth {
    QHash<QString, QList<Release>> projects;
    QSet<QString> offline = {};  // versions or projects that can't be fetched
    QStringList downloads = {};
    QStringList lookups = {};

    QList<QJsonObject> versions(const QString& project) const
    {
        QJsonArray out;
        for (const auto& r : projects.value(project)) {
            QJsonArray dependencies;
            for (const auto& p : r.requires_)
                dependencies << QJsonObject{ { "project_id", p }, { "dependency_type", "required" } };
            out << QJsonObject{ { "id", project + "/" + r.number }, { "project_id", project },  { "name", project + " " + r.number },
                                { "version_number", r.number },     { "version_type", r.type }, { "dependencies", dependencies } };
        }
        return VConfig::preferredOrder(out);
    }

    static ModJar jar(const QString& id, const Release& r)
    {
        const QString version = r.modVersion.isEmpty() ? r.number : r.modVersion;
        return { { id, id, version, r.depends }, { { id, version } }, r.nested };
    }

    void want(ModPlan& plan, const QString& project) { plan.want(project, project, versions(project)); }

    /** Does what the dialog does; returns what gets installed, as "project version" */
    QStringList run(ModPlan& plan)
    {
        for (int i = 0; i < 1000; ++i) {
            const auto step = plan.next();
            if (step.kind == ModPlan::Step::Kind::Done) {
                QStringList out;
                for (const auto& p : plan.picks())
                    out << p.project + " " + p.version.value("version_number").toString();
                return out;
            }
            if (step.kind == ModPlan::Step::Kind::LookUp) {
                lookups << step.project;
                if (offline.contains(step.project))
                    plan.setLookupFailed(step.project);
                else
                    plan.setVersions(step.project, versions(step.project));
                continue;
            }
            const QString id = step.version.value("id").toString();
            downloads << id;
            if (offline.contains(id)) {
                plan.setDownloadFailed(step.project);
                continue;
            }
            for (const auto& r : projects.value(step.project))
                if (r.number == step.version.value("version_number").toString())
                    plan.setJar(step.project, step.version, jar(step.project, r));
        }
        return { "never done" };
    }
};

ModPlan::Installed installed(const QString& id, const Release& r, bool onModrinth = true)
{
    return { "/mods/" + id + ".jar", onModrinth ? id : QString(), onModrinth ? r.number : QString(), Modrinth::jar(id, r) };
}

/** Player Animation Library for 26.2 as it was on 2026-12-24 */
const QList<Release> kAnimation{ { "1.3.1+mc.26.x", "beta" },
                                 { "1.3.0+mc.26.x", "beta" },
                                 { "1.2.10", "release", {}, {}, "1.2.10+mc.26.2" },
                                 { "1.2.9", "release", {}, {}, "1.2.9+mc.26.2" } };

}  // namespace

class ModPlanTest : public QObject {
    Q_OBJECT

   private slots:
    /** Emotecraft 3.6.0 needs a newer Player Animation Library than its newest release */
    void betaWhenNoReleaseFits()
    {
        Modrinth m{ { { "emotecraft", { { "3.6.0-b.build.182", "beta", { { "animation", ">=1.3.0" } }, { "animation" } } } },
                      { "animation", kAnimation } } };
        ModPlan plan;
        m.want(plan, "emotecraft");
        QCOMPARE(m.run(plan), QStringList({ "emotecraft 3.6.0-b.build.182", "animation 1.3.1+mc.26.x" }));
        QCOMPARE(plan.leftOut(), QStringList());
        QCOMPARE(plan.notes().size(), 1);
        QVERIFY2(plan.notes().first().contains("emotecraft needs >=1.3.0"), qPrintable(plan.notes().first()));
        // the older release isn't even tried
        QVERIFY(!m.downloads.contains("animation/1.2.9"));
    }

    void releaseWhenOneFits()
    {
        Modrinth m{ { { "emotecraft", { { "3.4.0", "beta", { { "animation", ">=1.2.6+mc.26.2" } }, { "animation" } } } },
                      { "animation", kAnimation } } };
        ModPlan plan;
        m.want(plan, "emotecraft");
        QCOMPARE(m.run(plan), QStringList({ "emotecraft 3.4.0", "animation 1.2.10" }));
        QCOMPARE(plan.notes(), QStringList());
    }

    void fitsEveryMod()
    {
        Modrinth m{ { { "a", { { "1", "release", { { "lib", ">=1.3.0" } }, { "lib" } } } },
                      { "b", { { "1", "release", { { "lib", "<1.3.1" } }, { "lib" } } } },
                      { "lib", { { "1.3.2", "release" }, { "1.3.1", "beta" }, { "1.3.0", "beta" }, { "1.2.0", "release" } } } } };
        ModPlan plan;
        m.want(plan, "a");
        m.want(plan, "b");
        QCOMPARE(m.run(plan), QStringList({ "a 1", "b 1", "lib 1.3.0" }));
    }

    /** With many releases the beta is far down the list */
    void betaAfterManyReleases()
    {
        QList<Release> lib{ { "2.0.0", "beta" } };
        for (int i = 30; i > 0; --i)
            lib << Release{ QString("1.%1.0").arg(i), "release" };
        Modrinth m{ { { "a", { { "1", "release", { { "lib", ">=2.0.0" } }, { "lib" } } } }, { "lib", lib } } };
        ModPlan plan;
        m.want(plan, "a");
        QCOMPARE(m.run(plan), QStringList({ "a 1", "lib 2.0.0" }));
        QCOMPARE(m.downloads.size(), 3);
    }

    /** The older mod works with the library's release, which is then used again */
    void olderModWhenNoLibraryFits()
    {
        Modrinth m{ { { "a",
                        { { "3", "release", { { "lib", ">=9" } }, { "lib" } },
                          { "2", "release", { { "lib", ">=8" } }, { "lib" } },
                          { "1", "release", { { "lib", ">=1" } }, { "lib" } } } },
                      { "lib", { { "1.3", "beta" }, { "1.2", "release" } } } } };
        ModPlan plan;
        m.want(plan, "a");
        QCOMPARE(m.run(plan), QStringList({ "a 1", "lib 1.2" }));
        QCOMPARE(plan.leftOut(), QStringList());
        QCOMPARE(plan.notes().size(), 1);
        QVERIFY2(plan.notes().first().contains("a 1 was used instead of 3 (it needs lib >=9"), qPrintable(plan.notes().first()));
    }

    void leftOutWhenNothingFits()
    {
        Modrinth m{ { { "a", { { "3", "release", { { "lib", ">=9" } }, { "lib" } } } },
                      { "b", { { "1", "release", { { "other", "*" } }, { "other" } } } },
                      { "lib", { { "1.2", "release" } } },
                      { "other", { { "5", "release" } } } } };
        ModPlan plan;
        m.want(plan, "a");
        m.want(plan, "b");
        QCOMPARE(m.run(plan), QStringList({ "b 1", "other 5" }));  // and not the library that only it needed
        QCOMPARE(plan.leftOut().size(), 1);
        QVERIFY2(plan.leftOut().first().contains("a 3 (it needs lib >=9"), qPrintable(plan.leftOut().first()));
    }

    /** Each is fine alone, so the first one keeps what it needs */
    void twoModsThatDontGoTogether()
    {
        Modrinth m{ { { "a", { { "1", "release", { { "lib", ">=2" } }, { "lib" } } } },
                      { "b", { { "2", "release", { { "lib", "<2" } }, { "lib" } }, { "1", "release", { { "lib", "*" } }, { "lib" } } } },
                      { "lib", { { "2.0", "release" }, { "1.0", "release" } } } } };
        ModPlan plan;
        m.want(plan, "a");
        m.want(plan, "b");
        QCOMPARE(m.run(plan), QStringList({ "a 1", "b 1", "lib 2.0" }));
        QVERIFY2(plan.notes().first().contains("it needs lib <2, but a needs >=2"), qPrintable(plan.notes().first()));
    }

    void installedLibraryStaysWhenItFits()
    {
        Modrinth m{ { { "a", { { "1", "release", { { "lib", ">=1.0" } }, { "lib" } } } }, { "lib", { { "2.0", "release" } } } } };
        ModPlan plan;
        plan.setInstalled({ installed("lib", { "1.0", "release" }) });
        plan.setPresent({ "lib" });
        m.want(plan, "a");
        QCOMPARE(m.run(plan), QStringList({ "a 1" }));
        QCOMPARE(m.lookups, QStringList());
    }

    /** ... and otherwise it's replaced, with one that the installed mods can use too */
    void installedLibraryTooOld()
    {
        Modrinth m{ { { "a", { { "1", "release", { { "lib", ">=2.0" } }, { "lib" } } } },
                      { "lib", { { "3.0", "release" }, { "2.1", "release" }, { "2.0", "release" }, { "1.0", "release" } } } } };
        ModPlan plan;
        plan.setInstalled({ installed("lib", { "1.0", "release" }), installed("old", { "1", "release", { { "lib", "<3" } } }),
                            installed("broken", { "1", "release", { { "lib", ">=7" } } }) });
        plan.setPresent({ "lib", "old", "broken" });
        m.want(plan, "a");
        QCOMPARE(m.run(plan), QStringList({ "a 1", "lib 2.1" }));
        QCOMPARE(plan.picks().last().replaces, QString("/mods/lib.jar"));
        QVERIFY2(plan.notes().first().contains("lib was updated from 1.0 to 2.1, since a needs >=2.0"), qPrintable(plan.notes().first()));
    }

    void installedLibraryThatCantBeReplaced()
    {
        Modrinth m{ { { "a",
                        { { "2", "release", { { "lib", ">=2.0" } }, { "lib" } }, { "1", "release", { { "lib", ">=1.0" } }, { "lib" } } } },
                      { "lib", { { "2.0", "release" } } } } };
        for (const bool byHand : { true, false }) {
            ModPlan plan;
            plan.setInstalled({ installed("lib", { "1.0", "release" }, !byHand) });
            plan.setPresent({ "lib" });
            m.offline = { byHand ? "" : "lib" };
            m.want(plan, "a");
            QCOMPARE(m.run(plan), QStringList({ "a 1" }));
            QVERIFY2(plan.notes().first().contains("it needs lib >=2.0"), qPrintable(plan.notes().first()));
        }
    }

    /** "mc26.2-0.9" isn't the mod's version, so the jar has to tell */
    void versionNumbersThatSayNothing()
    {
        Modrinth m{ { { "a", { { "1", "release", { { "lib", ">=0.9" } }, { "lib" } } } },
                      { "lib",
                        { { "mc26.2-0.10", "beta", {}, {}, "0.10" },
                          { "mc26.2-0.9", "beta", {}, {}, "0.9" },
                          { "mc26.2-0.8", "release", {}, {}, "0.8" },
                          { "mc26.2-0.7", "release", {}, {}, "0.7" } } } } };
        ModPlan plan;
        m.want(plan, "a");
        QCOMPARE(m.run(plan), QStringList({ "a 1", "lib mc26.2-0.10" }));
    }

    /** Mods can ask for one of the modules inside Fabric API */
    void modulesInsideALibrary()
    {
        Modrinth m{ { { "a", { { "1", "release", { { "rendering", ">=12.5" } }, {} } } },
                      { "api", { { "0.161", "release", {}, {}, {}, { { "rendering", "25.3" } } } } } } };
        ModPlan plan;
        plan.setInstalled({ installed("api", { "0.100", "release", {}, {}, {}, { { "rendering", "11.0" } } }) });
        plan.setPresent({ "api" });
        m.want(plan, "a");
        QCOMPARE(m.run(plan), QStringList({ "a 1", "api 0.161" }));
    }

    void librariesNeedLibraries()
    {
        Modrinth m{ { { "a", { { "1", "release", { { "ui", ">=2" } }, { "ui" } } } },
                      { "ui",
                        { { "3", "beta", { { "kotlin", ">=9" } }, { "kotlin" } },
                          { "2", "beta", { { "kotlin", ">=1.5" } }, { "kotlin" } },
                          { "1", "release", {}, { "kotlin" } } } },
                      { "kotlin", { { "1.5", "beta" }, { "1.4", "release" } } } } };
        ModPlan plan;
        m.want(plan, "a");
        QCOMPARE(m.run(plan), QStringList({ "a 1", "ui 2", "kotlin 1.5" }));
    }

    void whatCantBeFetched_data()
    {
        QTest::addColumn<QString>("offline");
        QTest::newRow("the mod") << "a/1";
        QTest::newRow("its library") << "lib/1";
        QTest::newRow("its library's versions") << "lib";
    }
    void whatCantBeFetched()
    {
        QFETCH(QString, offline);
        Modrinth m{
            { { "a", { { "1", "release", {}, { "lib" } } } }, { "b", { { "1", "release" } } }, { "lib", { { "1", "release" } } } }
        };
        m.offline = { offline };
        ModPlan plan;
        m.want(plan, "a");
        m.want(plan, "b");
        QCOMPARE(m.run(plan), QStringList({ "b 1" }));
        QCOMPARE(plan.leftOut().size(), 1);
        QVERIFY2(plan.leftOut().first().startsWith("a "), qPrintable(plan.leftOut().first()));
    }

    /** Modrinth can list a library that has nothing for this version; that didn't stop a mod before either */
    void libraryWithoutVersions()
    {
        Modrinth m{ { { "a", { { "1", "release", {}, { "lib" } } } } } };
        ModPlan plan;
        m.want(plan, "a");
        QCOMPARE(m.run(plan), QStringList({ "a 1" }));
        QCOMPARE(plan.leftOut().size(), 1);
    }

    /** CrashPatch 2.3.3 on 26.4: its jar needs notenoughcrashes, which has nothing for that version. The game wouldn't start. */
    void neededLibraryWithoutVersions()
    {
        const Release newest{ "2", "release", { { "crashes", ">=4.5.1" }, { "oneconfigv1", "*" } }, { "lib" } };
        Modrinth m{ { { "a", { newest } }, { "b", { { "1", "release" } } } } };
        ModPlan plan;
        plan.addFixed({ "oneconfig", "V Config", "1.12.1", {} });
        m.want(plan, "a");
        m.want(plan, "b");
        QCOMPARE(m.run(plan), QStringList({ "b 1" }));
        QCOMPARE(plan.leftOut().size(), 1);
        QVERIFY2(plan.leftOut().first().contains("needs crashes"), qPrintable(plan.leftOut().first()));

        // an older version that doesn't need it is used, and what comes with V Config isn't missing
        Modrinth older{ { { "a", { newest, { "1", "release", { { "oneconfigv1", "*" } }, { "lib" } } } } } };
        ModPlan second;
        second.addFixed({ "oneconfig", "V Config", "1.12.1", {} });
        older.want(second, "a");
        QCOMPARE(older.run(second), QStringList({ "a 1" }));

        // somebody else can bring it too
        ModPlan third;
        third.setInstalled({ installed("crashes", { "4.6", "release" }, false) });
        third.addFixed({ "oneconfig", "V Config", "1.12.1", {} });
        m.want(third, "a");
        QCOMPARE(m.run(third), QStringList({ "a 2" }));
    }

    /** V Config stands in for OneConfig: mods have to work with it, and libraries have to be new enough for it */
    void withVConfig()
    {
        Modrinth m{ { { "hud",
                        { { "2", "release", { { "oneconfig", ">=1.13" }, { "compose", "*" } }, { "oneconfig", "compose" } },
                          { "1", "release", { { "oneconfig", ">=1.12" }, { "compose", "<3.3" } }, { "oneconfig", "compose" } } } },
                      { "compose", { { "3.3", "release" }, { "3.1", "release" }, { "3.2", "beta" } } } } };
        ModPlan plan;
        plan.setPresent({ "oneconfig" });
        plan.addFixed({ "oneconfig", "V Config", "1.12.1", { { "compose", ">=3.2" } } });
        plan.setCheck([](const VConfig::ModMeta& mod) { return VConfig::whyNot(mod, "1.12.1", {}); });
        m.want(plan, "hud");
        QCOMPARE(m.run(plan), QStringList({ "hud 1", "compose 3.2" }));
        QVERIFY2(plan.notes().first().contains("V Config is 1.12.1"), qPrintable(plan.notes().first()));
    }

    void readsJars()
    {
        QTemporaryDir dir;
        auto make = [&dir](const QString& name, const QHash<QString, QByteArray>& files) {
            MMCZip::ArchiveWriter out(dir.filePath(name));
            bool ok = out.open();
            for (auto it = files.begin(); it != files.end(); ++it)
                ok = out.addFile(it.key(), it.value()) && ok;
            ok = out.close() && ok;
            QFile f(dir.filePath(name));
            return ok && f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
        };
        const auto module = make("module.jar", { { "fabric.mod.json", R"({"id":"rendering","version":"25.3","provides":["render"]})" } });
        const auto api = make("api.jar", { { "META-INF/jars/module.jar", module },
                                           { "META-INF/jars/unlisted.jar", "not a jar" },
                                           { "fabric.mod.json", R"({"id":"api","name":"The API","version":"0.161","provides":["old-api"],
                                               "depends":{"java":">=25"},"jars":[{"file":"META-INF/jars/module.jar"}]})" } });
        for (const auto& jar : { ModJar::read(dir.filePath("api.jar")), ModJar::read(api) }) {
            QCOMPARE(jar.mod.name, QString("The API"));
            QCOMPARE(jar.mod.depends.value("java").toString(), QString(">=25"));
            QCOMPARE(jar.own, (QHash<QString, QString>{ { "api", "0.161" }, { "old-api", "0.161" } }));
            QCOMPARE(jar.nested, (QHash<QString, QString>{ { "rendering", "25.3" }, { "render", "25.3" } }));
        }
        QVERIFY(ModJar::read(QByteArray("not a jar")).own.isEmpty());
    }
};

QTEST_GUILESS_MAIN(ModPlanTest)

#include "ModPlan_test.moc"
