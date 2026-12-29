// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  V Config: the in-game settings menu that ships with the launcher (a modified OneConfig, mods/v-config).
 *
 *  The mod jars ship inside the launcher (resources/brthrhd/vconfig.qrc, built by mods/v-config/build.sh). Before a
 *  Fabric or Quilt game starts, the right jar goes into the mods folder as v-config.jar, together with the libraries it
 *  needs (Fabric API, Fabric Language Kotlin, PolyCompose), which come from Modrinth when the instance doesn't have them.
 *  V Config keeps OneConfig's mod id, so mods made for OneConfig use it, and a separate OneConfig jar is turned off.
 *
 *  Such a mod can need a newer OneConfig than the V Config in this launcher, and Fabric then refuses to start the game.
 *  Modrinth doesn't say so: only the mod's own fabric.mod.json does. So Optimise and Extras read it after downloading a
 *  mod, and the launch step reads it for every mod that uses OneConfig, however it got into the mods folder.
 */

#pragma once

#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QList>
#include <QMultiHash>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <functional>

#include "launch/LaunchStep.h"

class BaseInstance;
class MinecraftInstance;
class QNetworkReply;

namespace VConfig {

/** The Modrinth project of the original OneConfig, which V Config stands in for. */
inline constexpr const char* kOneConfigProject = "AibBIVmj";
/** What V Config is saved as in the mods folder. */
inline constexpr const char* kJarName = "v-config.jar";

/** The bundled jar's entry in the manifest for this Minecraft version, or {} when there is none. */
QJsonObject entryFor(const QString& mcVersion);
/** True for a Fabric or Quilt instance whose Minecraft version has a V Config build. */
bool covers(BaseInstance* instance);
QString supportedVersionsText();

/** Does `version` satisfy a Fabric-style range like ">=1.21.11 <=1.21.11" or "*"? Build metadata (+...) is ignored. */
bool satisfies(const QString& version, const QString& range);
/** The same for a "depends" value of fabric.mod.json: one range, or a list of which any will do. */
bool satisfies(const QString& version, const QJsonValue& ranges);
/** ">=1.13.0", or "<1.0 or >=1.13.0" for a list */
QString rangeText(const QJsonValue& ranges);

/** Is this one of the mod ids V Config goes by? */
bool isOneConfig(const QString& modId);

/** The version of the bundled V Config, which is the version of OneConfig it stands in for. */
QString bundledVersion();

/** What a jar's fabric.mod.json says about it. No id when the jar has none. */
struct ModMeta {
    QString id;
    QString name;
    QString version;
    QJsonObject depends;
};
ModMeta readMeta(const QString& jarPath);
ModMeta readMeta(const QByteArray& jar);
/** The same from the contents of a fabric.mod.json */
ModMeta metaFrom(const QJsonObject& fabricModJson);

/**
 * Why Fabric wouldn't start the game with this mod and this version of V Config, or "" when it would. `breaks` are the
 * mods (id -> range) that V Config itself says it doesn't work with.
 */
QString whyNot(const ModMeta& mod, const QString& vConfigVersion, const QJsonObject& breaks);
/** The same for the bundled V Config of this Minecraft version. */
QString whyNot(const ModMeta& mod, const QString& mcVersion);

/** How many older versions of a mod are tried before giving up on finding one that works with V Config */
inline constexpr int kMaxOlderVersions = 12;
/** Modrinth versions in the order to pick from: releases, newest first, then betas, then alphas */
QList<QJsonObject> preferredOrder(const QJsonArray& versions);

/** Renames a jar to .disabled, as the mod list does, so that the game doesn't load it */
bool turnOff(const QString& file);

}  // namespace VConfig

/**
 * Launch step: puts V Config and its libraries into the instance. Never fails the launch: when something is missing and
 * can't be fetched, V Config is left out this time (a game with a mod whose libraries are missing wouldn't start).
 *
 * A mod that needs another OneConfig than the bundled V Config is swapped for its newest version that works with it, or
 * turned off when there is none, and the libraries are kept new enough for the mods that use OneConfig too.
 * So is Player Animation Library for Emotecraft, which Extras adds.
 */
class InstallVConfig : public LaunchStep {
    Q_OBJECT
   public:
    explicit InstallVConfig(LaunchTask* parent, MinecraftInstance* instance) : LaunchStep(parent), m_instance(instance) {}
    void executeTask() override;
    bool canAbort() const override { return false; }

   private:
    /** A mod that Fabric wouldn't start with the bundled V Config */
    struct Misfit {
        QString file;
        VConfig::ModMeta mod;
        QString why;
    };
    struct Need {
        QString modId;             // e.g. "polycompose"
        QString project;           // Modrinth project id
        QString name;              // for the log
        QJsonValue ownRange;       // what V Config asks for
        QList<QJsonValue> ranges;  // what V Config and the mods that use it ask for
        QStringList askedBy;       // the mods that need a newer one than is installed
        QString oldFile;           // a jar of it that's too old (turned off once the new one is in)
        bool ownOk = false;        // the installed one is good enough for V Config itself
    };
    struct Library {
        QString file;
        QString version;
    };
    using Downloaded = std::function<void(const QString& fileName, const QByteArray& data)>;

    void scanMods();
    void nextMisfit();
    void tryReplacement(const Misfit& misfit, QList<QJsonObject> versions);
    void turnOffMisfit(const Misfit& misfit);
    void collectNeeds();
    void nextNeed();
    void needDone(const Need& need, bool ok);
    void finish(bool depsOk);
    QNetworkReply* get(const QString& url);
    void getVersions(const QString& project, const std::function<void(const QList<QJsonObject>&)>& done);
    /** Fetches a Modrinth version's jar (from the cache when it's there); `data` is empty when that fails. */
    void download(const QString& name, const QJsonObject& version, const Downloaded& done);
    void say(const QString& line, bool warning = false);
    /** For changes to the person's own mods: in the log and as a desktop notification */
    void tell(const QString& line);

    MinecraftInstance* m_instance;
    QJsonObject m_entry;
    QString m_mcVersion;
    QString m_modsDir;
    bool m_quilt = false;
    QStringList m_loaders;  // Modrinth loader names to ask for
    QStringList m_otherOneConfigs;
    QMultiHash<QString, Library> m_installed;  // enabled jars by mod id
    QList<VConfig::ModMeta> m_users;           // the mods that use OneConfig or one of the libraries and stay enabled
    QList<Misfit> m_misfits;
    QList<Need> m_needs;
    QStringList m_failed;
};
