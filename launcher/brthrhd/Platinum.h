// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  Platinum Chip Protocol: the password-unlocked edition of the client
 */

#pragma once

#include <QIcon>
#include <QImage>
#include <QPixmap>
#include <QString>

namespace Platinum {

/** Settings: BrthrhdPlatinum (bool), BrthrhdLobbySkin (path), BrthrhdLobbySkinSlim (bool), BrthrhdSplash (bool). */
bool active();
/** Checks the access code and turns the protocol on. Returns false for a wrong code. */
bool unlock(const QString& code);
/** True when the code is right; changes nothing. */
bool checkCode(const QString& code);
void deactivate();

/** The client logo for the current mode: the red star normally, the V emblem in Platinum. */
QIcon logo();
QPixmap emblem(int size, bool platinum);
/** Full artwork for the loading screen. */
QImage splashArt(bool platinum);

/** Applies the window icon for the current mode (call after the mode changes). */
void applyWindowIcon();

}  // namespace Platinum
