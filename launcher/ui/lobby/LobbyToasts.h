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

#include <QList>
#include <QPair>
#include <QPixmap>
#include <QWidget>
#include <functional>

class QVBoxLayout;

/** Small notification cards stacked in the top right corner of the lobby. */
class LobbyToasts : public QWidget {
    Q_OBJECT
   public:
    using Action = QPair<QString, std::function<void()>>;

    explicit LobbyToasts(QWidget* parent);
    /** key lets a toast be dismissed later (e.g. "invite:<id>" once the invite was answered elsewhere) */
    void showToast(const QString& text,
                   const QList<Action>& actions = {},
                   const QPixmap& icon = {},
                   const QString& key = {},
                   int timeoutMs = 6000);
    void dismissIf(const std::function<bool(const QString& key)>& predicate);
    /** keep clear of a panel docked on the right */
    void setRightInset(int inset);
    void reposition();

   protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

   private:
    QVBoxLayout* m_layout;
    int m_rightInset = 0;
};
