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

#include <QFrame>
#include <QList>
#include <QString>

#include "party/PartyTypes.h"

class QImage;
class QLabel;
class QWidget;
class QPushButton;
struct LobbyStyle;

namespace LobbyUtils {

struct ServerEntry {
    QString name;
    QString address;
    QString instanceId;  // for recent servers: the instance it was last played with
    qint64 lastJoined = 0;
    bool featured = false;
};

QString relativeTime(qint64 msecsSinceEpoch);
QList<ServerEntry> recentServers();
QList<ServerEntry> featuredServers();
void saveFeaturedServers(const QList<ServerEntry>& servers);
void forgetRecentServer(const QString& address);

/** Best local instance for what a friend/party leader plays: same name, else same version + loader, else same version. */
QString findMatchingInstance(const PartyInstanceInfo& info);

void applyStyle(QWidget* root, const LobbyStyle& style);
QFrame* card(QWidget* parent);
QLabel* label(const QString& text, const char* role, QWidget* parent);
QPushButton* button(const QString& text, QWidget* parent, const char* property = nullptr);
void repolish(QWidget* widget);

/** Left and right swapped; QImage::flipped() needs Qt 6.9, and Qt 6.8 is enough to build the launcher. */
QImage flipped(const QImage& image);

}  // namespace LobbyUtils
