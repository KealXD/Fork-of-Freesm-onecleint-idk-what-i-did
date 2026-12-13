// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  Lobby / party support
 *
 *  Layout and wording of the party tab follow OneClient's lobby panel
 *  (Polyfrost/OneLauncher, packages/oneclient_app/src/components/lobby, GPL-3.0).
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

/** The social column of the lobby: the party, friends and party chat. */
class PartyPanel : public QFrame {
    Q_OBJECT
   public:
    PartyPanel(PartyClient* client, QWidget* parent = nullptr);

    void setLobbyStyle(const LobbyStyle& style);
    void addSystemMessage(const QString& text);
    /** Opens the "Invite players" window (also used by toasts and the party pill). */
    void showInviteDialog();
    /** Accepts an invite, asking first when that means leaving the current party. */
    void acceptInvite(const QString& inviteId);
    /** Opens the private conversation with a friend. */
    void openConversation(const QString& friendId);
    /** Whether that conversation is on screen right now (so its messages need no notification). */
    bool isReading(const QString& friendId) const;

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
    void appendChat(const PartyChatMessage& message);
    void renderConversation();
    void refreshConversationHeader();
    void refreshTabBadges();
    void showTab(int index);

    QWidget* sectionHeader(const QString& title, const QString& count = {});
    QWidget* memberRow(const PartyPerson& member);
    QWidget* friendRow(const PartyPerson& person);
    QWidget* inviteSlot();
    QWidget* simpleRow(const PartyPerson& person, const QString& sub, const QList<QWidget*>& trailing);
    QPixmap avatar(const PartyPerson& person, int size) const;
    QWidget* joinButton(const PartyPerson& person, QWidget* parent);
    bool confirm(const QString& title, const QString& body, const QString& action, bool destructive = false);
    QString leaveBody() const;
    static void clearLayout(QVBoxLayout* layout);

    PartyClient* m_client;
    LobbyStyle m_style;
    QTimer m_rebuildTimer;
    QTimer m_clockTimer;

    QLabel* m_statusDot = nullptr;
    QLabel* m_statusText = nullptr;
    QPushButton* m_reconnect = nullptr;
    QPushButton* m_settings = nullptr;

    QFrame* m_setupBox = nullptr;
    QLabel* m_setupText = nullptr;
    QPushButton* m_setupButton = nullptr;

    QPushButton* m_tabButtons[3] = {};
    QWidget* m_tabBar = nullptr;
    QStackedWidget* m_tabs = nullptr;

    QVBoxLayout* m_partyList = nullptr;
    QWidget* m_partyFooter = nullptr;
    QPushButton* m_inviteButton = nullptr;
    QPushButton* m_leaveButton = nullptr;
    QPushButton* m_disbandButton = nullptr;
    QLabel* m_inviteHint = nullptr;

    QLineEdit* m_addFriend = nullptr;
    QVBoxLayout* m_friendList = nullptr;

    QTextBrowser* m_chat = nullptr;
    QLineEdit* m_chatInput = nullptr;

    // a private conversation with one friend (an extra page, opened from the Friends tab)
    QString m_friendsTabLabel;
    QString m_convWith;
    QWidget* m_convPage = nullptr;
    QLabel* m_convFace = nullptr;
    QLabel* m_convName = nullptr;
    QLabel* m_convStatus = nullptr;
    QTextBrowser* m_convView = nullptr;
    QLineEdit* m_convInput = nullptr;
};
