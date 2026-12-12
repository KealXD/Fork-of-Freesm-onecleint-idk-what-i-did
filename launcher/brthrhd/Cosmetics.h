// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  Cosmetics: capes, hats and wings worn in game through the bundled BRTHRHD Cosmetics mod.
 *
 *  The catalogue, art and both mod jars ship inside the launcher (resources/brthrhd/cosmetics.qrc, built from
 *  mods/brthrhd-cosmetics). Picks are kept in the launcher settings, saved on the party server under the
 *  player's verified account UUID (so other BRTHRHD players see them), and handed to the game through
 *  config/brthrhd-cosmetics.json when an instance launches.
 */

#pragma once

#include <QJsonObject>
#include <QList>
#include <QString>

#include "launch/LaunchStep.h"

class MinecraftInstance;

namespace Cosmetics {

enum class Slot { Cape, Head, Back };

struct Item {
    Slot slot = Slot::Cape;
    QString id;
    QString name;
};

struct Selection {
    QString cape;
    QString head;
    QString back;
    bool operator==(const Selection& o) const { return cape == o.cape && head == o.head && back == o.back; }
    bool isEmpty() const { return cape.isEmpty() && head.isEmpty() && back.isEmpty(); }
    QJsonObject toJson() const;
    QString& operator[](Slot slot);
    QString operator[](Slot slot) const;
};

/** Everything in the catalogue, in display order. */
const QList<Item>& catalogue();
QList<Item> items(Slot slot);
QString slotName(Slot slot);

/** Tungsten and Platinum capes belong to those editions. */
bool isLocked(const Item& item);
QString lockReason(const Item& item);

/** Settings: CosmeticCape, CosmeticHead, CosmeticBack, CosmeticsInGame, CosmeticsShowOthers. */
Selection current();
void setCurrent(const Selection& selection);
bool inGameEnabled();

/** The mod jar for this Minecraft version (a resource path), or empty when the version isn't supported. */
QString modJarFor(const QString& mcVersion);
QString supportedVersionsText();

/** The wearables spec (parsed once from the resources). */
const QJsonObject& spec();

/**
 * Puts the mod into a Fabric or Quilt instance (or takes our copy out again when cosmetics are off or the
 * version isn't supported) and writes its config. Returns a line for the launch log, empty when nothing applies.
 */
QString prepareInstance(MinecraftInstance* instance);
/** Rewrites the mod's config in games that are running now (picks, "show others"). */
void refreshRunningGames();

}  // namespace Cosmetics

/** Launch step: Cosmetics::prepareInstance before the game starts. */
class InstallCosmetics : public LaunchStep {
    Q_OBJECT
   public:
    explicit InstallCosmetics(LaunchTask* parent, MinecraftInstance* instance) : LaunchStep(parent), m_instance(instance) {}
    void executeTask() override;
    bool canAbort() const override { return false; }

   private:
    MinecraftInstance* m_instance;
};
