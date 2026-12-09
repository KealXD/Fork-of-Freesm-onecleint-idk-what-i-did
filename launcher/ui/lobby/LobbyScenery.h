// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  Lobby view: painted scenery backgrounds
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, version 3.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#pragma once

#include <QPixmap>
#include <QString>
#include <QStringList>

class QPainter;
class QRect;

/**
 * Preset backgrounds for the lobby stage: blocky landscapes painted in code, so they are sharp at any
 * window size and need no image files. The horizon sits a little below the middle, where the
 * players stand.
 */
namespace LobbyScenery {
/** Background mode ids, in menu order. */
QStringList ids();
QString title(const QString& id);
bool isScenery(const QString& id);
void paint(QPainter& painter, const QRect& rect, const QString& id);
/** A small preview for menus. */
QPixmap thumbnail(const QString& id, const QSize& size);
}  // namespace LobbyScenery
