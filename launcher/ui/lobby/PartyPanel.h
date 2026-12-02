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
#include <QTimer>

#include "party/PartyTypes.h"
#include "ui/lobby/LobbySettings.h"

class PartyClient;
class QLabel;
class QLineEdit;
class QPushButton;
class QStackedWidget;
class QTextBrowser;
class QVBoxLayout;

/** The social column of the lobby: party, friends, requests and party chat. */
class PartyPanel : public QFrame {
    Q_OBJECT
   public:
    PartyPanel(PartyClient* client, QWidget* parent = nullptr);

    void setLobbyStyle(const LobbyStyle& style);
    void addSystemMessage(const QString& text);

   signals:
    void joinServerRequested(const PartyPerson& person);
    void joinWorldRequested(const PartyPerson& person);
    void openSettingsRequested();
    void toastRequested(const QString& text);

   private:
    void rebuildAll();
    void rebuildStatus();
    void rebuildParty();
    void rebuildFriends();
    void rebuildRequests();
    void appendChat(const PartyChatMessage& message);
    void showTab(int index);
    void showInviteMenu();
    void askJoinCode();

    QWidget* personRow(const PartyPerson& person, bool inPartyList);
    QPixmap avatar(const PartyPerson& person, int size) const;
    static void clearLayout(QVBoxLayout* layout);

    PartyClient* m_client;
    LobbyStyle m_style;
    QTimer m_rebuildTimer;

    QLabel* m_statusDot = nullptr;
    QLabel* m_statusText = nullptr;
    QPushButton* m_reconnect = nullptr;
    QPushButton* m_settings = nullptr;

    QFrame* m_setupBox = nullptr;
    QLabel* m_setupText = nullptr;

    QFrame* m_partyBox = nullptr;
    QLabel* m_partyTitle = nullptr;
    QPushButton* m_codeButton = nullptr;
    QPushButton* m_openToggle = nullptr;
    QLabel* m_targetLabel = nullptr;
    QVBoxLayout* m_members = nullptr;
    QVBoxLayout* m_invites = nullptr;
    QWidget* m_noPartyButtons = nullptr;
    QWidget* m_partyButtons = nullptr;
    QPushButton* m_readyButton = nullptr;

    QPushButton* m_tabButtons[3] = { nullptr, nullptr, nullptr };
    QStackedWidget* m_tabs = nullptr;
    QLineEdit* m_addFriend = nullptr;
    QVBoxLayout* m_friends = nullptr;
    QLabel* m_friendsEmpty = nullptr;
    QVBoxLayout* m_requests = nullptr;
    QTextBrowser* m_chat = nullptr;
    QLineEdit* m_chatInput = nullptr;
};
