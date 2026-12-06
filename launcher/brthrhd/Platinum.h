// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  Special Access Protocols: the code-unlocked editions of the client
 *    Tungsten Cube Protocol  - Skin Studio
 *    Platinum Chip Protocol  - everything (Skin Studio, Mod Config Studio, Platinum interface)
 */

#pragma once

#include <QIcon>
#include <QImage>
#include <QPixmap>
#include <QString>

namespace Platinum {

/** Edition levels, lowest first. */
enum class Tier { Standard = 0, Tungsten = 1, Platinum = 2 };

/** Settings: BrthrhdPlatinum (bool), BrthrhdTungsten (bool), BrthrhdLobbySkin (path), BrthrhdLobbySkinSlim (bool), BrthrhdSplash (bool). */
Tier tier();
/** Platinum Chip Protocol engaged. */
bool active();
/** Tungsten Cube Protocol engaged on its own (false when Platinum is on, which includes it). */
bool tungstenActive();
/** Skin Studio is available (Tungsten or Platinum). */
bool skinStudioUnlocked();

/** True when the code is right; changes nothing. */
bool checkCode(const QString& code);
bool checkTungstenCode(const QString& code);
/** Checks the access code and turns the protocol on. Returns false for a wrong code. */
bool unlock(const QString& code);
bool unlockTungsten(const QString& code);
/** Platinum off (drops back to Tungsten if that was engaged before). */
void deactivate();
void deactivateTungsten();

/** The client logo for the current mode: red star normally, the blue seal in Tungsten, the V emblem in Platinum. */
QIcon logo();
QPixmap emblem(int size, Tier tier);
QPixmap emblem(int size, bool platinum);
/** Full artwork for the loading screen. */
QImage splashArt(Tier tier);

/** Applies the window icon for the current mode (call after the mode changes). */
void applyWindowIcon();

}  // namespace Platinum
