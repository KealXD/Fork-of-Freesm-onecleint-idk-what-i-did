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

#include <QDialog>

#include "ui/lobby/LobbySettings.h"

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QListWidgetItem;
class QPushButton;

/** "What do you want to play?" - shown when the lobby's launch button is pressed. */
class InstancePickerDialog : public QDialog {
    Q_OBJECT
   public:
    struct Choice {
        QString instanceId;
        QString server;
        bool withParty = false;
    };

    explicit InstancePickerDialog(const LobbyStyle& style, QWidget* parent = nullptr);

    void setHeading(const QString& title, const QString& subtitle);
    void setSelectedInstance(const QString& instanceId);
    void setServer(const QString& server);
    void setServerChoiceVisible(bool visible);
    void setPartyOption(bool visible, bool checked, int members);
    void setLaunchText(const QString& text);

    Choice choice() const;

   private:
    void populate();
    void applyFilter();
    void updateLaunchButton();

    LobbyStyle m_style;
    QLabel* m_title = nullptr;
    QLabel* m_subtitle = nullptr;
    QLineEdit* m_search = nullptr;
    QComboBox* m_group = nullptr;
    QComboBox* m_sort = nullptr;
    QListWidget* m_list = nullptr;
    QLabel* m_serverLabel = nullptr;
    QComboBox* m_server = nullptr;
    QCheckBox* m_party = nullptr;
    QPushButton* m_launch = nullptr;
};
