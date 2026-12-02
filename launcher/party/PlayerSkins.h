// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Freesm Launcher - Minecraft Launcher
 *  Lobby / party support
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

#include <QColor>
#include <QHash>
#include <QImage>
#include <QObject>
#include <QPixmap>
#include <QSet>
#include <QUrl>

/**
 * Downloads and caches player skins (ely.by skin system, texture URLs from verified profiles)
 * and renders faces for avatars. Everything is kept in memory for the session.
 */
class PlayerSkins : public QObject {
    Q_OBJECT
   public:
    static PlayerSkins* instance();

    /** Returns the cached skin or a null image; a download is started and skinReady() emitted when done. */
    QImage skin(const QString& name, const QString& provider, const QString& skinUrl);
    /** Face (with hat layer) at the given size. Falls back to a generated face while loading. */
    QPixmap face(const QString& name, const QString& provider, const QString& skinUrl, int size);

    static QPixmap faceFromSkin(const QImage& skin, int size);
    /** An original, generated character skin used when the player has none. */
    static QImage defaultSkin(const QColor& shirt);
    static QUrl skinUrlFor(const QString& name, const QString& provider, const QString& skinUrl);

   signals:
    void skinReady(const QString& key);

   private:
    explicit PlayerSkins(QObject* parent);
    static QString keyFor(const QString& name, const QString& provider, const QString& skinUrl);
    void fetch(const QString& key, const QUrl& url);

    QHash<QString, QImage> m_skins;
    QSet<QString> m_pending;
    QSet<QString> m_failed;
};
