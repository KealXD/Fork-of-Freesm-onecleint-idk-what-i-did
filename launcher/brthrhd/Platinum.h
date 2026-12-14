// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  The client's look: the standard red star, or the Tungsten (blue seal) or Platinum (V emblem) look,
 *  picked in Settings -> Lobby & Party -> Appearance.
 */

#pragma once

#include <QIcon>
#include <QImage>
#include <QPixmap>
#include <QString>

namespace Platinum {

/** The looks, standard first. */
enum class Tier { Standard = 0, Tungsten = 1, Platinum = 2 };

/** Setting BrthrhdLook: "standard" (default), "tungsten" or "platinum". */
Tier tier();

/** The client logo for the current look: red star normally, the blue seal for Tungsten, the V emblem for Platinum. */
QIcon logo();
QPixmap emblem(int size, Tier tier);
/** Full artwork for the loading screen. */
QImage splashArt(Tier tier);

/** Applies the window icon for the current look (call after the look changes). */
void applyWindowIcon();

}  // namespace Platinum
