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

#include <QJsonObject>
#include <QList>
#include <QPair>
#include <QPointer>
#include <QSet>
#include <QTimer>
#include <QWidget>

#include "party/PartyTypes.h"
#include "ui/lobby/LobbyBackground.h"
#include "ui/lobby/LobbySettings.h"

class BaseInstance;
class LobbySidebar;
class LobbyToasts;
class PartyClient;
class PartyPanel;
class LobbyScene;
class QHBoxLayout;
class PlatinumPage;
class LibraryPage;
class QStackedWidget;
class QAction;
class QHBoxLayout;
class QLabel;
class QPushButton;
class QScrollArea;
class QToolButton;
class QVBoxLayout;
class BrowsePage;
class CosmeticsPage;
class InstanceTask;

/** Launcher actions the lobby exposes (owned by the main window). */
struct LobbyActions {
    /** (sidebar section id, action) in display order */
    QList<QPair<QString, QAction*>> sidebar;
    QAction* addInstance = nullptr;
    QAction* editInstance = nullptr;
    QAction* instanceFolder = nullptr;
    QAction* killInstance = nullptr;
    QAction* manageAccounts = nullptr;
    QAction* moreNews = nullptr;
    QAction* settings = nullptr;
    QAction* browseModpacks = nullptr;
    QAction* importInstance = nullptr;
    QAction* classicView = nullptr;
};

/**
 * The lobby: a game-menu style home screen shown before the game starts.
 * Player preview, a big Play button that asks which instance to launch, quick play servers,
 * every launcher option in a side menu, and the party / friends column.
 */
class LobbyWidget : public QWidget {
    Q_OBJECT
   public:
    LobbyWidget(const LobbyActions& actions, QWidget* parent = nullptr);
    ~LobbyWidget() override;

    void setCurrentInstance(BaseInstance* instance);
    void setNewsHeadline(const QString& text, bool available);

   signals:
    void selectInstanceRequested(const QString& id);
    void showLibraryRequested();
    /** Run an instance creation task (a modpack installed from Browse). */
    void instanceTaskRequested(InstanceTask* task);

   public slots:
    void launchPressed();
    void reloadStyle();

   protected:
    void paintEvent(QPaintEvent* event) override;

   private:
    void buildTopBar(QVBoxLayout* root);
    void buildCenter();
    void buildSidebar();
    void applyLayoutSettings();
    void refreshAccount();
    void refreshInstanceCard();
    void openOptimise();
    void openExtras();
    void refreshQuickPlay();
    void refreshGreeting();
    void refreshLaunchButton();
    void showLaunchMenu();
    void openInstancePage(const QString& page);
    void refreshBranding();
    enum class Tab { Lobby, Library, Browse, Cosmetics, Platinum };
    void showTab(Tab tab);

    /** Opens the picker. Returns false when cancelled. */
    bool pickAndLaunch(const QString& title,
                       const QString& subtitle,
                       const QString& preselect,
                       const QString& server,
                       bool serverEditable,
                       const QString& worldHostId = {},
                       const QString& worldHostName = {});
    void launchInstance(const QString& instanceId, const QString& server, bool withParty);
    void quickPlay(const QString& address, const QString& instanceId);
    void addFeaturedServer(const QString& address = {});
    void joinFriendServer(const PartyPerson& person);
    void joinFriendWorld(const PartyPerson& person);
    void onPartyLaunch(const PartyLaunchRequest& request);
    void onFriendMessage(const FriendMessage& message, const PartyPerson& from);
    void onPartyNotice(const QString& text, const QString& kind, const QJsonObject& data);
    void onPartyChanged();
    /** Puts you, and your party when you are in one, on the lobby stage. */
    void refreshScene();
    void toast(const QString& text);

    LobbyActions m_actions;
    LobbyStyle m_style;
    LobbyBackground m_background;
    QTimer m_styleTimer;
    QPointer<BaseInstance> m_instance;
    PartyClient* m_party = nullptr;
    QSet<QString> m_hostingMembers;

    // top bar
    QLabel* m_brand = nullptr;
    QLabel* m_logo = nullptr;
    QPushButton* m_navPlatinum = nullptr;
    QPushButton* m_navSkins = nullptr;
    QPushButton* m_navMods = nullptr;
    QStackedWidget* m_centerStack = nullptr;
    PlatinumPage* m_platinumPage = nullptr;
    LibraryPage* m_libraryPage = nullptr;
    QPushButton* m_navLobby = nullptr;
    QPushButton* m_navLibrary = nullptr;
    QPushButton* m_navBrowse = nullptr;
    QPushButton* m_navCosmetics = nullptr;
    BrowsePage* m_browsePage = nullptr;
    CosmeticsPage* m_cosmeticsPage = nullptr;
    QPushButton* m_partyPill = nullptr;
    QToolButton* m_accountButton = nullptr;
    QPushButton* m_newsButton = nullptr;

    // body
    QHBoxLayout* m_body = nullptr;
    LobbySidebar* m_sidebar = nullptr;
    QWidget* m_center = nullptr;
    PartyPanel* m_partyPanel = nullptr;
    LobbyToasts* m_toasts = nullptr;

    // center
    QLabel* m_greeting = nullptr;
    QLabel* m_subtitle = nullptr;
    LobbyScene* m_player = nullptr;
    QHBoxLayout* m_hero = nullptr;
    QImage m_mySkin;
    bool m_mySlim = false;
    QWidget* m_instanceCard = nullptr;
    QLabel* m_instanceIcon = nullptr;
    QLabel* m_instanceName = nullptr;
    QLabel* m_instanceVersion = nullptr;
    QLabel* m_instanceStats = nullptr;
    QPushButton* m_changeInstance = nullptr;
    QPushButton* m_editInstance = nullptr;
    QPushButton* m_optimiseInstance = nullptr;
    QAction* m_optimiseAction = nullptr;
    QPushButton* m_launchButton = nullptr;
    QPushButton* m_launchMenuButton = nullptr;
    QWidget* m_quickPlayBox = nullptr;
    QHBoxLayout* m_quickPlayRow = nullptr;
    QList<QAction*> m_contentActions;
};
