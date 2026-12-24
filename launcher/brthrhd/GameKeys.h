// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  Keys by the names Minecraft saves them under ("key.keyboard.h", "key.mouse.4"), for binds set in the launcher.
 */

#pragma once

#include <QString>

class QKeyEvent;

namespace GameKeys {

/** Empty for a key Minecraft has no name for. */
QString nameOf(const QKeyEvent& event);
/** Empty for the left button, which nobody wants to lose. */
QString nameOf(Qt::MouseButton button);
/** What a key is called on screen: "H", "Left Alt", "Mouse 4". */
QString label(const QString& name);
bool isValid(const QString& name);

}  // namespace GameKeys
