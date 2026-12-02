// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Freesm Launcher - Minecraft Launcher
 *  Lobby view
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

#include <QImage>
#include <QPixmap>
#include <QString>

#include "ui/lobby/LobbySettings.h"

class QPainter;

/** Renders (and caches) the lobby background for a given size and style. */
class LobbyBackground {
   public:
    void setStyle(const LobbyStyle& style);
    /** Path of the image used by the "instance" mode (latest screenshot of the selected instance). */
    void setInstanceImage(const QString& path);
    void paint(QPainter& painter, const QRect& rect);

    static void paintProcedural(QPainter& painter, const QRect& rect, const QColor& accent, bool dark);
    static QImage blurred(const QImage& image, int radius);
    static QString latestScreenshot(const QString& gameRoot);

   private:
    QPixmap render(const QSize& size);
    QImage sourceImage();

    LobbyStyle m_style;
    QString m_instanceImage;
    QPixmap m_cache;
    QString m_cacheKey;
    QString m_loadedPath;
    QImage m_loadedImage;
};
