// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  Cosmetics: capes, hats, wings and cyberware worn in game through the bundled BRTHRHD Cosmetics mod.
 *
 *  The catalogue, art and both mod jars ship inside the launcher (resources/brthrhd/cosmetics.qrc, built from
 *  mods/brthrhd-cosmetics). Picks are kept in the launcher settings, saved on the party server under the
 *  player's verified account UUID (so other BRTHRHD players see them), and handed to the game through
 *  config/brthrhd-cosmetics.json when an instance launches.
 */

#pragma once

#include <QImage>
#include <QJsonObject>
#include <QList>
#include <QString>

#include "launch/LaunchStep.h"

class MinecraftInstance;

namespace Cosmetics {

enum class Slot { Cape, Head, Back, Arms, Legs };
/** Every slot, in display order. */
inline constexpr Slot kSlots[] = { Slot::Cape, Slot::Head, Slot::Back, Slot::Arms, Slot::Legs };

struct Item {
    Slot slot = Slot::Cape;
    QString id;
    QString name;
};

struct Selection {
    QString cape;
    QString head;
    QString back;
    QString arms;
    QString legs;
    bool operator==(const Selection& o) const
    {
        return cape == o.cape && head == o.head && back == o.back && arms == o.arms && legs == o.legs;
    }
    bool isEmpty() const { return cape.isEmpty() && head.isEmpty() && back.isEmpty() && arms.isEmpty() && legs.isEmpty(); }
    QJsonObject toJson() const;
    QString& operator[](Slot slot);
    QString operator[](Slot slot) const;
};

/** Everything in the catalogue, in display order. */
const QList<Item>& catalogue();
QList<Item> items(Slot slot);
QString slotName(Slot slot);


/** Settings: CosmeticCape, CosmeticHead, CosmeticBack, CosmeticArms, CosmeticLegs, CosmeticsInGame, CosmeticsShowOthers, CosmeticsSprintSmear,
 * CosmeticsSmearStyle, CosmeticsSmearFastOnly. */
Selection current();
void setCurrent(const Selection& selection);
bool inGameEnabled();

/** Drawn and imported capes: 64x32 up to 4096x2048 ("4K"), and a PNG of at most 12 MB. */
constexpr int kMaxCapeWidth = 4096;
constexpr int kMaxCapeBytes = 12 * 1024 * 1024;

/** The mod jar for this Minecraft version (a resource path), or empty when the version isn't supported. */
// capes players draw themselves: id "c_" + the start of the PNG's SHA-256, stored in <data>/cosmetics/capes
bool isCustomCape(const QString& id);
QStringList customCapes();  // newest first
QString customCapeFile(const QString& id);
/** Saves the image as a cape (64x32, or any 2:1 size up to 512x256) and returns its id, or "" on failure. */
QString saveCustomCape(const QImage& image);
void deleteCustomCape(const QString& id);
/** The cape's texture for previews: a resource for catalogue capes, a file for drawn ones. */
QString capeTexturePath(const QString& id);
/** Keeps another player's drawn cape (as the server sent it) so the lobby can show it. */
bool saveRemoteCape(const QString& id, const QByteArray& png);

/** What the mod reported about the last game in this instance (config/brthrhd-cosmetics-status.json), or {}. */
QJsonObject lastGameStatus(MinecraftInstance* instance);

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
/**
 * Picks up changes made in game (the V Config page writes config/brthrhd-cosmetics-ingame.json): saves them as the
 * launcher's settings and rewrites the running games' config. Returns true when something changed.
 */
bool collectInGameChanges();
/**
 * Hands a friend's message to every running game that has the BRTHRHD Cosmetics mod, which shows it as a toast
 * (config/brthrhd-messages.json in the instance). Returns how many games got it.
 */
int deliverToGames(qint64 id, const QString& from, const QString& text);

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
