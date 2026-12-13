// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  V Config: the in-game settings menu that ships with the launcher (a modified OneConfig, mods/v-config).
 *
 *  The mod jars ship inside the launcher (resources/brthrhd/vconfig.qrc, built by mods/v-config/build.sh). Before a
 *  Fabric or Quilt game starts, the right jar goes into the mods folder as v-config.jar, together with the libraries it
 *  needs (Fabric API, Fabric Language Kotlin, PolyCompose), which come from Modrinth when the instance doesn't have them.
 *  V Config keeps OneConfig's mod id, so mods made for OneConfig use it, and a separate OneConfig jar is turned off.
 */

#pragma once

#include <QJsonObject>
#include <QList>
#include <QPointer>
#include <QString>
#include <QStringList>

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

}  // namespace VConfig

/**
 * Launch step: puts V Config and its libraries into the instance. Never fails the launch: when something is missing and
 * can't be fetched, V Config is left out this time (a game with a mod whose libraries are missing wouldn't start).
 */
class InstallVConfig : public LaunchStep {
    Q_OBJECT
   public:
    explicit InstallVConfig(LaunchTask* parent, MinecraftInstance* instance) : LaunchStep(parent), m_instance(instance) {}
    void executeTask() override;
    bool canAbort() const override { return false; }

   private:
    struct Need {
        QString modId;      // e.g. "polycompose"
        QString project;    // Modrinth project id
        QString range;      // what V Config asks for
        QString name;       // for the log
        QString oldFile;    // a jar of it that's too old (turned off once the new one is in)
    };

    void nextNeed();
    void fetched(const Need& need, const QJsonObject& version);
    void finish(bool depsOk);
    QNetworkReply* get(const QString& url);
    void say(const QString& line, bool warning = false);

    MinecraftInstance* m_instance;
    QJsonObject m_entry;
    QString m_mcVersion;
    QString m_modsDir;
    QStringList m_loaders;  // Modrinth loader names to ask for
    QStringList m_otherOneConfigs;
    QList<Need> m_needs;
    QStringList m_failed;
};
