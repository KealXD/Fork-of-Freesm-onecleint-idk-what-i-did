// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

#include "ModPlan.h"
#include "launch/LaunchStep.h"

class MinecraftInstance;

/**
 * Emotecraft (the emote wheel), which comes with the launcher and goes into every instance there is a version for, with the
 * library it needs. mods/emotes has the jars. Someone's own Emotecraft is left alone, and so is turning it off.
 */
namespace Emotes {
/** The bundled jars for this Minecraft version (see emotes.json), or empty. */
QJsonObject entryFor(const QString& mcVersion);
/** What our jar of that mod is called in the mods folder. */
QString jarName(const QString& modId);

/** Emotecraft's settings for someone who has none yet: its wheel starts out empty, this puts some of its own emotes on it. */
QByteArray starterConfig();

struct Installed {
    QString file;
    ModJar jar;
};
struct Plan {
    QStringList add;      // ids of the bundled mods that have to be there; ours of the others go
    QStringList turnOff;  // jars that ours take the place of
    QString leftOut;      // why it can't be used, "" when it can
    bool own = false;     // they have an Emotecraft of their own
};
/** `installed` is what's in the mods folder without our jars. An empty loader version isn't checked. */
Plan plan(const QJsonObject& entry, const QList<Installed>& installed, const QString& loaderVersion, bool quilt);
}  // namespace Emotes

/** Launch step: puts Emotecraft in the mods folder. Goes after InstallVConfig, which sees to Fabric API. */
class InstallEmotes : public LaunchStep {
    Q_OBJECT
   public:
    explicit InstallEmotes(LaunchTask* parent, MinecraftInstance* instance) : LaunchStep(parent), m_instance(instance) {}
    void executeTask() override;
    bool canAbort() const override { return false; }

   private:
    QString install();
    MinecraftInstance* m_instance;
};
