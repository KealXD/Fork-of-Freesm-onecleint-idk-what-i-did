// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  Which versions of a set of mods and their libraries go together.
 *
 *  Modrinth says which libraries a mod needs, but not how new they have to be: only the "depends" in the mod's own
 *  fabric.mod.json does, and Fabric refuses to start the game when one doesn't fit. So a library gets the newest version
 *  that fits every mod (a release if one does, else a beta), an installed one that's too old is replaced, and a mod that
 *  no library version fits is swapped for an older version or left out.
 *
 *  No network or files in here: next() says what to fetch, and the answer goes back in with a set…() call.
 */

#pragma once

#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>
#include <functional>

#include "VConfig.h"

/** What a mod jar is, needs and brings along */
struct ModJar {
    VConfig::ModMeta mod;
    QHash<QString, QString> own;     // the ids it goes by (its own and "provides") -> version
    QHash<QString, QString> nested;  // the mods inside it, like the modules of Fabric API

    static ModJar read(const QString& jarPath);
    static ModJar read(const QByteArray& jar);
};

class ModPlan {
   public:
    struct Installed {
        QString file;
        QString project;        // Modrinth project id, "" when it isn't from there
        QString versionNumber;  // what Modrinth calls this version
        ModJar jar;
    };
    struct Step {
        enum class Kind { LookUp, Download, Done } kind = Kind::Done;
        QString project;
        QJsonObject version;  // Download: the Modrinth version to get
    };
    struct Pick {
        QString project;
        QJsonObject version;
        QString replaces;  // the installed jar it takes the place of
        bool wanted = false;
    };

    /** The enabled jars in the mods folder */
    void setInstalled(const QList<Installed>& installed) { m_installed = installed; }
    /** Projects that never have to be fetched: what's installed, and OneConfig where V Config stands in for it */
    void setPresent(const QSet<QString>& projects) { m_present = projects; }
    /** A mod that will be there too and whose needs count */
    void addFixed(const VConfig::ModMeta& mod) { m_fixed << mod; }
    /** Another reason a mod can't be used, or "" */
    void setCheck(const std::function<QString(const VConfig::ModMeta&)>& check) { m_check = check; }
    /** A mod to install. `versions` as in VConfig::preferredOrder. */
    void want(const QString& project, const QString& title, const QList<QJsonObject>& versions);

    Step next();
    /** Answers to LookUp and Download */
    void setVersions(const QString& project, const QList<QJsonObject>& versions);
    void setLookupFailed(const QString& project);
    void setJar(const QString& project, const QJsonObject& version, const ModJar& jar);
    void setDownloadFailed(const QString& project);

    // once next() says Done
    QList<Pick> picks() const;
    /** What was picked otherwise than expected, and why */
    QStringList notes() const;
    /** What isn't installed, and why */
    QStringList leftOut() const;
    int fetched() const;
    int total() const;

   private:
    struct Entry {
        QString project;
        QString title;
        bool wanted = false;
        QList<QJsonObject> versions;
        QHash<QString, ModJar> jars;  // by version id
        QSet<int> rejected;
        int current = -1;    // index in versions; -1: none (or, for an installed one, that it stays)
        int installed = -1;  // index in m_installed
        QString broken;      // couldn't be fetched
        QString passedOver;  // the version that was picked first
        QString why;         // and what was wrong with it
        QString because;     // for a library: who needed this version
    };
    struct Need {
        QString by;       // mod name
        QString project;  // "" for one that's already there
        QString id;
        QJsonValue range;
    };
    struct Supplier {
        QString project;
        QString name;
        QString version;
    };

    /** Of a project that's known to be in m_entries; not a copy, as operator[] would give here */
    const Entry& entry(const QString& project) const { return *m_entries.constFind(project); }
    QString nameOf(const Entry& e) const;
    const ModJar* jarOf(const Entry& e) const;
    bool superseded(int installed) const;
    QList<Supplier> suppliers(const QString& id, bool installedOnly = false) const;
    static bool fits(const QList<Supplier>& suppliers, const QJsonValue& range);
    /** Will it be there without us, with V Config? */
    bool comesWithFixed(const QString& id) const;
    /** A library Modrinth lists for the picked version that has nothing for this Minecraft version, or "" */
    QString libraryWithoutVersions(const Entry& e) const;
    QList<Need> needsOn(const Entry& library) const;
    bool versionFits(const Entry& e, int index, const Need& need) const;
    int newestFor(const Entry& e, const QList<Need>& needs) const;
    int firstLeft(const Entry& e) const;
    void reject(Entry& e, const QString& why);
    /** Finds the libraries that are needed. True when `step` has something to do first. */
    bool reach(Step& step, bool& changed);
    /** Finds one thing that doesn't fit and deals with it. True when it did. */
    bool settle(Step& step);

    QList<Installed> m_installed;
    QSet<QString> m_present;
    QList<VConfig::ModMeta> m_fixed;
    std::function<QString(const VConfig::ModMeta&)> m_check;
    QHash<QString, Entry> m_entries;
    QStringList m_wanted;
    QStringList m_reached;  // what's going to be installed: the wanted mods first, then their libraries
    int m_changes = 0;      // library changes since a version was last ruled out
};
