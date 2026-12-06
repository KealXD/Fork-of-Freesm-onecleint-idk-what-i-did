// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  Instance cards shared by the instance picker and the lobby Library
 */

#pragma once

#include <QString>

#include "ui/lobby/LobbySettings.h"

class BaseInstance;
class QListWidgetItem;
class QObject;
class QStyledItemDelegate;

namespace InstanceCards {
enum Roles { IdRole = 0x0100 + 1, VersionRole, PlayedRole, LastLaunchRole, GroupRole, RunningRole, CurrentRole };

/** Paints list items as rounded cards: icon, name, version line, last played (or "Running"). */
QStyledItemDelegate* delegate(const LobbyStyle& style, QObject* parent, bool large = false);
/** Fills a list item with the instance's data for the card delegate. */
void fill(QListWidgetItem* item, BaseInstance* instance, const QString& group);
}  // namespace InstanceCards
