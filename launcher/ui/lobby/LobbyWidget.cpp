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

#include "LobbyWidget.h"

#include <QAction>
#include <QActionGroup>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QToolButton>
#include <QVBoxLayout>

#include "Application.h"
#include "BaseInstance.h"
#include "BuildConfig.h"
#include "InstanceList.h"
#include "LaunchMode.h"
#include "MMCTime.h"
#include "icons/IconList.h"
#include "minecraft/auth/AccountList.h"
#include "minecraft/auth/MinecraftAccount.h"
#include "minecraft/launch/MinecraftTarget.h"
#include "party/GameActivityMonitor.h"
#include "party/PartyClient.h"
#include "party/PartyTunnels.h"
#include "party/PlayerSkins.h"
#include "settings/Setting.h"
#include "settings/SettingsObject.h"
#include "ui/lobby/InstancePickerDialog.h"
#include "ui/lobby/LobbySidebar.h"
#include "ui/lobby/LobbyToasts.h"
#include "ui/lobby/LobbyUtils.h"
#include "ui/lobby/PartyPanel.h"
#include "ui/lobby/LobbyScene.h"
#include "ui/lobby/PlatinumPage.h"
#include "ui/lobby/BrowsePage.h"
#include "brthrhd/Cosmetics.h"
#include "ui/lobby/CosmeticsPage.h"
#include "ui/lobby/LibraryPage.h"
#include "brthrhd/Platinum.h"
#include "brthrhd/SkinStudioDialog.h"
#include "brthrhd/LaunchSequence.h"
#include "brthrhd/SystemNotify.h"
#include "brthrhd/OptimiseDialog.h"
#include <QStackedWidget>

namespace {
QScrollArea* transparentScroll(QWidget* parent)
{
    auto scroll = new QScrollArea(parent);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->viewport()->setAutoFillBackground(false);
    return scroll;
}
}  // namespace

LobbyWidget::LobbyWidget(const LobbyActions& actions, QWidget* parent) : QWidget(parent), m_actions(actions)
{
    m_party = APPLICATION->party();
    m_style = LobbyStyle::load(APPLICATION->settings());
    m_background.setStyle(m_style);

    auto root = new QVBoxLayout(this);
    root->setContentsMargins(16, 12, 16, 14);
    root->setSpacing(12);
    buildTopBar(root);

    m_body = new QHBoxLayout();
    m_body->setSpacing(14);
    root->addLayout(m_body, 1);

    m_sidebar = new LobbySidebar(this);
    buildSidebar();
    buildCenter();
    m_centerStack = new QStackedWidget(this);
    m_centerStack->addWidget(m_center);
    m_platinumPage = new PlatinumPage(m_centerStack);
    m_centerStack->addWidget(m_platinumPage);
    m_libraryPage = new LibraryPage(m_centerStack);
    m_centerStack->addWidget(m_libraryPage);
    m_browsePage = new BrowsePage(m_centerStack);
    m_centerStack->addWidget(m_browsePage);
    m_browsePage->setMoreSourcesAction(m_actions.browseModpacks);
    connect(m_browsePage, &BrowsePage::toast, this, &LobbyWidget::toast);
    m_cosmeticsPage = new CosmeticsPage(m_party, m_centerStack);
    m_centerStack->addWidget(m_cosmeticsPage);
    connect(m_cosmeticsPage, &CosmeticsPage::extrasRequested, this, &LobbyWidget::openExtras);
    connect(m_cosmeticsPage, &CosmeticsPage::selectionChanged, this, &LobbyWidget::refreshScene);
    connect(m_browsePage, &BrowsePage::instanceTaskRequested, this, &LobbyWidget::instanceTaskRequested);
    {
        QList<QAction*> instanceActions;
        for (const auto& [section, action] : m_actions.sidebar)
            if (section == "instance")
                instanceActions.append(action);
        auto optimise = new QAction(QIcon::fromTheme("performance"), tr("Optimise…"), this);
        m_optimiseAction = optimise;
        optimise->setToolTip(tr("Install performance mods and tune Java for this instance"));
        connect(optimise, &QAction::triggered, this, &LobbyWidget::openOptimise);
        instanceActions.prepend(optimise);
        m_libraryPage->setInstanceActions(instanceActions);
        // the Library's "Browse" button opens the Browse tab rather than the classic new-instance window
        auto browse = new QAction(tr("Browse"), this);
        browse->setToolTip(tr("Find modpacks, mods, resource packs and shaders"));
        connect(browse, &QAction::triggered, this, [this] { showTab(Tab::Browse); });
        m_libraryPage->setHeaderActions(m_actions.addInstance, m_actions.importInstance, browse, m_actions.classicView);
    }
    connect(m_libraryPage, &LibraryPage::selectInstanceRequested, this, &LobbyWidget::selectInstanceRequested);
    connect(m_libraryPage, &LibraryPage::launchRequested, this, [this](const QString& id) {
        const bool withParty = m_party->isLeader() && m_party->party().members.size() > 1;
        launchInstance(id, QString(), withParty);
    });
    m_partyPanel = new PartyPanel(m_party, this);
    m_toasts = new LobbyToasts(this);

    connect(m_sidebar, &LobbySidebar::compactToggled, this,
            [](bool compact) { APPLICATION->settings()->set("LobbySidebarCompact", compact); });
    connect(m_partyPanel, &PartyPanel::joinServerRequested, this, &LobbyWidget::joinFriendServer);
    connect(m_partyPanel, &PartyPanel::joinWorldRequested, this, &LobbyWidget::joinFriendWorld);
    connect(m_partyPanel, &PartyPanel::openSettingsRequested, this, [this] { APPLICATION->ShowGlobalSettings(this, "lobby-settings"); });
    connect(m_partyPanel, &PartyPanel::toastRequested, this, &LobbyWidget::toast);
    connect(m_platinumPage, &PlatinumPage::toast, this, &LobbyWidget::toast);

    connect(m_party, &PartyClient::partyLaunchRequested, this, &LobbyWidget::onPartyLaunch);
    connect(m_party, &PartyClient::notice, this, &LobbyWidget::onPartyNotice);
    connect(m_party, &PartyClient::friendMessageReceived, this, &LobbyWidget::onFriendMessage);
    connect(m_party, &PartyClient::commandFailed, this, &LobbyWidget::toast);
    connect(m_party, &PartyClient::partyChanged, this, &LobbyWidget::onPartyChanged);
    connect(m_party, &PartyClient::memberCosmeticsChanged, this, &LobbyWidget::refreshScene);
    connect(m_party, &PartyClient::stateChanged, this, &LobbyWidget::refreshScene);
    connect(PlayerSkins::instance(), &PlayerSkins::skinReady, this, [this] {
        if (m_party->inParty())
            refreshScene();
    });
    connect(m_party, &PartyClient::friendsChanged, this, &LobbyWidget::refreshGreeting);
    connect(m_party, &PartyClient::stateChanged, this, &LobbyWidget::refreshGreeting);
    connect(m_party, &PartyClient::hostedWorldChanged, this, &LobbyWidget::refreshGreeting);
    // drop toasts for invites / requests that were answered from the panel (or expired)
    connect(m_party, &PartyClient::invitesChanged, this, [this] {
        QSet<QString> open;
        for (const auto& inv : m_party->invites())
            open.insert("invite:" + inv.id);
        m_toasts->dismissIf([&open](const QString& key) { return key.startsWith("invite:") && !open.contains(key); });
    });
    connect(m_party, &PartyClient::friendsChanged, this, [this] {
        QSet<QString> open;
        for (const auto& p : m_party->incomingRequests())
            open.insert("friend:" + p.id);
        m_toasts->dismissIf([&open](const QString& key) { return key.startsWith("friend:") && !open.contains(key); });
    });

    connect(APPLICATION->accounts(), &AccountList::defaultAccountChanged, this, &LobbyWidget::refreshAccount);
    connect(APPLICATION->accounts(), &AccountList::listChanged, this, &LobbyWidget::refreshAccount);
    connect(PlayerSkins::instance(), &PlayerSkins::skinReady, this, &LobbyWidget::refreshAccount);
    connect(APPLICATION->instances(), &InstanceList::dataChanged, this, [this] {
        refreshInstanceCard();
        refreshLaunchButton();
    });

    // restyle live when any lobby setting changes (e.g. from the settings page)
    m_styleTimer.setSingleShot(true);
    m_styleTimer.setInterval(30);
    connect(&m_styleTimer, &QTimer::timeout, this, &LobbyWidget::reloadStyle);
    connect(APPLICATION->settings(), &SettingsObject::SettingChanged, this, [this](const Setting& setting, QVariant) {
        const auto id = setting.id();
        if (id == "LobbyRecentServers" || id == "LobbyFeaturedServers")
            refreshQuickPlay();
        else if (id.startsWith("Lobby") || id == "PartyShowToasts" || id == "BrthrhdPlatinum" || id == "BrthrhdTungsten")
            m_styleTimer.start();
        else if (id.startsWith("BrthrhdLobbySkin"))
            refreshAccount();
        if (id == "BrthrhdPlatinum" || id == "BrthrhdTungsten")
            m_platinumPage->refresh();
    });
    connect(APPLICATION->settings(), &SettingsObject::settingReset, this, [this](const Setting&) { m_styleTimer.start(); });

    reloadStyle();
    refreshAccount();
    refreshInstanceCard();
    refreshQuickPlay();
    refreshGreeting();
}

LobbyWidget::~LobbyWidget() = default;

// ------------------------------------------------------------------------------------------------ construction

void LobbyWidget::buildTopBar(QVBoxLayout* root)
{
    auto bar = new QHBoxLayout();
    bar->setSpacing(8);

    m_logo = new QLabel(this);
    m_brand = LobbyUtils::label(BuildConfig.LAUNCHER_DISPLAYNAME, "subtitle", this);
    auto versionLabel = LobbyUtils::label(BuildConfig.BRTHRHD_VERSION, "muted", this);
    versionLabel->setToolTip(tr("Build %1").arg(BuildConfig.BRTHRHD_BUILD));
    versionLabel->setStyleSheet("font-size: 11px;");
    auto brandCol = new QVBoxLayout();
    brandCol->setSpacing(0);
    brandCol->addWidget(m_brand);
    brandCol->addWidget(versionLabel);
    bar->addWidget(m_logo);
    bar->addLayout(brandCol);
    bar->addSpacing(18);

    m_navLobby = LobbyUtils::button(tr("Lobby"), this, "lobbyNav");
    m_navLobby->setCheckable(true);
    m_navLobby->setChecked(true);
    m_navLibrary = LobbyUtils::button(tr("Library"), this, "lobbyNav");
    m_navLibrary->setToolTip(tr("All your instances"));
    m_navLibrary->setCheckable(true);
    m_navBrowse = LobbyUtils::button(tr("Browse"), this, "lobbyNav");
    m_navBrowse->setToolTip(tr("Find modpacks, mods, resource packs and shaders on Modrinth"));
    m_navBrowse->setCheckable(true);
    m_navCosmetics = LobbyUtils::button(tr("Cosmetics"), this, "lobbyNav");
    m_navCosmetics->setToolTip(tr("Capes, hats and wings to wear in game, plus emotes and other extras"));
    m_navCosmetics->setCheckable(true);
    bar->addWidget(m_navLobby);
    bar->addWidget(m_navLibrary);
    bar->addWidget(m_navBrowse);
    bar->addWidget(m_navCosmetics);
    // unlocked extras get their own top tabs (Skin Studio and Mod Settings: Tungsten and Platinum)
    m_navSkins = LobbyUtils::button(tr("Skin Studio"), this, "lobbyNav");
    m_navSkins->setToolTip(tr("Pick, import and preview skins"));
    m_navMods = LobbyUtils::button(tr("Mod Settings"), this, "lobbyNav");
    m_navMods->setToolTip(tr("Settings, video options and key binds for the selected instance and its mods"));
    connect(m_navSkins, &QPushButton::clicked, this, [this] { m_platinumPage->openSkinStudio(); });
    connect(m_navMods, &QPushButton::clicked, this, [this] { m_platinumPage->openModConfig(); });
    connect(m_navLobby, &QPushButton::clicked, this, [this] { showTab(Tab::Lobby); });
    connect(m_navLibrary, &QPushButton::clicked, this, [this] { showTab(Tab::Library); });
    connect(m_navBrowse, &QPushButton::clicked, this, [this] { showTab(Tab::Browse); });
    connect(m_navCosmetics, &QPushButton::clicked, this, [this] { showTab(Tab::Cosmetics); });
    bar->addWidget(m_navSkins);
    bar->addWidget(m_navMods);

    bar->addStretch(1);

    m_navPlatinum = LobbyUtils::button(tr("Special Access Protocols"), this, "lobbyNav");
    m_navPlatinum->setObjectName("platinumNav");
    m_navPlatinum->setCheckable(true);
    m_navPlatinum->setToolTip(tr("Restricted: the Tungsten and Platinum editions of the client"));
    bar->addWidget(m_navPlatinum);
    connect(m_navPlatinum, &QPushButton::clicked, this, [this] { showTab(Tab::Platinum); });

    m_newsButton = LobbyUtils::button(QString(), this, "lobbyFlat");
    m_newsButton->setMaximumWidth(420);
    connect(m_newsButton, &QPushButton::clicked, this, [this] {
        if (m_actions.moreNews)
            m_actions.moreNews->trigger();
    });
    bar->addWidget(m_newsButton);

    m_partyPill = LobbyUtils::button(QString(), this);
    m_partyPill->setIcon(QIcon::fromTheme("accounts"));
    m_partyPill->setToolTip(tr("Show or hide the party & friends panel"));
    connect(m_partyPill, &QPushButton::clicked, this, [] {
        auto settings = APPLICATION->settings();
        settings->set("LobbyPartyPanelVisible", !settings->get("LobbyPartyPanelVisible").toBool());
    });
    bar->addWidget(m_partyPill);

    auto customize = LobbyUtils::button(QString(), this, "lobbyFlat");
    customize->setIcon(QIcon::fromTheme("appearance"));
    customize->setToolTip(tr("Customize the lobby"));
    connect(customize, &QPushButton::clicked, this, [this] { APPLICATION->ShowGlobalSettings(this, "lobby-settings"); });
    bar->addWidget(customize);

    auto settingsButton = LobbyUtils::button(QString(), this, "lobbyFlat");
    settingsButton->setIcon(QIcon::fromTheme("settings"));
    settingsButton->setToolTip(tr("Launcher settings"));
    connect(settingsButton, &QPushButton::clicked, this, [this] {
        if (m_actions.settings)
            m_actions.settings->trigger();
    });
    bar->addWidget(settingsButton);

    m_accountButton = new QToolButton(this);
    m_accountButton->setProperty("lobbyButton", true);
    m_accountButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_accountButton->setPopupMode(QToolButton::InstantPopup);
    m_accountButton->setIconSize(QSize(24, 24));
    m_accountButton->setCursor(Qt::PointingHandCursor);
    m_accountButton->setMenu(new QMenu(m_accountButton));
    bar->addWidget(m_accountButton);

    root->addLayout(bar);
}

void LobbyWidget::buildSidebar()
{
    // per-instance pages, opened in the instance window
    struct Page {
        const char* id;
        const char* icon;
        const char* text;
    };
    const Page pages[] = {
        { "version", "minecraft", QT_TR_NOOP("Version && loaders") },
        { "mods", "loadermods", QT_TR_NOOP("Mods") },
        { "resourcepacks", "resourcepacks", QT_TR_NOOP("Resource packs") },
        { "shaderpacks", "shaderpacks", QT_TR_NOOP("Shader packs") },
        { "datapacks", "datapacks", QT_TR_NOOP("Data packs") },
        { "worlds", "worlds", QT_TR_NOOP("Worlds") },
        { "servers", "server", QT_TR_NOOP("Servers") },
        { "screenshots", "screenshots", QT_TR_NOOP("Screenshots") },
        { "notes", "notes", QT_TR_NOOP("Notes") },
        { "console", "log", QT_TR_NOOP("Game log") },
        { "settings", "instance-settings", QT_TR_NOOP("Instance settings") },
    };
    for (const auto& section : LobbySettings::sidebarSections())
        m_sidebar->addSection(section, LobbySettings::sidebarSectionTitle(section));

    for (const auto& [section, action] : m_actions.sidebar)
        m_sidebar->addAction(section, action);
    for (const auto& page : pages) {
        auto action = new QAction(QIcon::fromTheme(page.icon), tr(page.text), this);
        const QString id = QString::fromLatin1(page.id);
        connect(action, &QAction::triggered, this, [this, id] { openInstancePage(id); });
        m_contentActions.append(action);
        m_sidebar->addAction("content", action);
    }
    auto customize = new QAction(QIcon::fromTheme("appearance"), tr("Customize lobby"), this);
    connect(customize, &QAction::triggered, this, [this] { APPLICATION->ShowGlobalSettings(this, "lobby-settings"); });
    m_sidebar->addAction("launcher", customize);
}

void LobbyWidget::buildCenter()
{
    m_center = new QWidget(this);
    auto col = new QVBoxLayout(m_center);
    col->setContentsMargins(6, 4, 6, 0);
    col->setSpacing(10);

    m_greeting = LobbyUtils::label(QString(), "title", m_center);
    m_subtitle = LobbyUtils::label(QString(), "muted", m_center);
    col->addWidget(m_greeting);
    col->addWidget(m_subtitle);

    // hero: player + selected instance
    auto hero = new QHBoxLayout();
    m_hero = hero;
    hero->setSpacing(18);
    m_player = new LobbyScene(m_center);
    m_player->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
    hero->addWidget(m_player, 2);

    auto right = new QVBoxLayout();
    right->setSpacing(12);
    right->addStretch(1);

    m_instanceCard = LobbyUtils::card(m_center);
    auto card = new QHBoxLayout(m_instanceCard);
    card->setContentsMargins(16, 14, 16, 14);
    card->setSpacing(14);
    m_instanceIcon = new QLabel(m_instanceCard);
    m_instanceIcon->setFixedSize(64, 64);
    card->addWidget(m_instanceIcon, 0, Qt::AlignTop);
    auto texts = new QVBoxLayout();
    texts->setSpacing(2);
    auto selectedLabel = LobbyUtils::label(tr("SELECTED INSTANCE"), "section", m_instanceCard);
    m_instanceName = LobbyUtils::label(QString(), "subtitle", m_instanceCard);
    m_instanceVersion = LobbyUtils::label(QString(), "muted", m_instanceCard);
    m_instanceStats = LobbyUtils::label(QString(), "muted", m_instanceCard);
    texts->addWidget(selectedLabel);
    texts->addWidget(m_instanceName);
    texts->addWidget(m_instanceVersion);
    texts->addWidget(m_instanceStats);
    auto cardButtons = new QHBoxLayout();
    cardButtons->setSpacing(6);
    m_changeInstance = LobbyUtils::button(tr("Change"), m_instanceCard);
    m_editInstance = LobbyUtils::button(tr("Edit"), m_instanceCard);
    auto folder = LobbyUtils::button(tr("Folder"), m_instanceCard);
    m_optimiseInstance = LobbyUtils::button(tr("Optimise"), m_instanceCard);
    m_optimiseInstance->setToolTip(tr("Install performance mods (Sodium, Lithium, FerriteCore, Krypton, …) and tune Java for this instance"));
    cardButtons->addWidget(m_changeInstance);
    cardButtons->addWidget(m_editInstance);
    cardButtons->addWidget(folder);
    cardButtons->addWidget(m_optimiseInstance);
    cardButtons->addStretch(1);
    texts->addSpacing(6);
    texts->addLayout(cardButtons);
    card->addLayout(texts, 1);
    right->addWidget(m_instanceCard);

    connect(m_changeInstance, &QPushButton::clicked, this, [this] {
        if (APPLICATION->instances()->count() == 0) {
            if (m_actions.addInstance)
                m_actions.addInstance->trigger();
            return;
        }
        InstancePickerDialog dlg(m_style, this);
        dlg.setHeading(tr("Choose an instance"), tr("This instance will be shown in the lobby and used by Play."));
        dlg.setServerChoiceVisible(false);
        dlg.setLaunchText(tr("Select"));
        if (m_instance)
            dlg.setSelectedInstance(m_instance->id());
        if (dlg.exec() == QDialog::Accepted && !dlg.choice().instanceId.isEmpty())
            emit selectInstanceRequested(dlg.choice().instanceId);
    });
    connect(m_editInstance, &QPushButton::clicked, this, [this] {
        if (m_actions.editInstance)
            m_actions.editInstance->trigger();
    });
    connect(folder, &QPushButton::clicked, this, [this] {
        if (m_actions.instanceFolder)
            m_actions.instanceFolder->trigger();
    });
    connect(m_optimiseInstance, &QPushButton::clicked, this, &LobbyWidget::openOptimise);

    // launch row
    auto launchRow = new QHBoxLayout();
    launchRow->setSpacing(6);
    m_launchButton = new QPushButton(m_center);
    m_launchButton->setObjectName("lobbyLaunchButton");
    m_launchButton->setCursor(Qt::PointingHandCursor);
    m_launchButton->setMinimumHeight(58);
    m_launchMenuButton = new QPushButton(QStringLiteral("▾"), m_center);
    m_launchMenuButton->setObjectName("lobbyLaunchMenuButton");
    m_launchMenuButton->setCursor(Qt::PointingHandCursor);
    m_launchMenuButton->setMinimumHeight(58);
    m_launchMenuButton->setToolTip(tr("More ways to launch"));
    launchRow->addWidget(m_launchButton, 1);
    launchRow->addWidget(m_launchMenuButton);
    right->addLayout(launchRow);
    right->addStretch(1);
    connect(m_launchButton, &QPushButton::clicked, this, &LobbyWidget::launchPressed);
    connect(m_launchMenuButton, &QPushButton::clicked, this, &LobbyWidget::showLaunchMenu);

    hero->addLayout(right, 3);
    col->addLayout(hero, 1);

    // quick play
    m_quickPlayBox = new QWidget(m_center);
    auto qp = new QVBoxLayout(m_quickPlayBox);
    qp->setContentsMargins(0, 0, 0, 0);
    qp->setSpacing(6);
    auto qpHead = new QHBoxLayout();
    qpHead->addWidget(LobbyUtils::label(tr("QUICK PLAY"), "section", m_quickPlayBox));
    qpHead->addStretch(1);
    auto addServer = LobbyUtils::button(tr("+ Add server"), m_quickPlayBox, "lobbyFlat");
    connect(addServer, &QPushButton::clicked, this, [this] { addFeaturedServer(); });
    qpHead->addWidget(addServer);
    qp->addLayout(qpHead);
    auto scroll = transparentScroll(m_quickPlayBox);
    scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setFixedHeight(84);
    auto rowWidget = new QWidget();
    rowWidget->setAttribute(Qt::WA_TranslucentBackground);
    m_quickPlayRow = new QHBoxLayout(rowWidget);
    m_quickPlayRow->setContentsMargins(0, 0, 0, 0);
    m_quickPlayRow->setSpacing(8);
    scroll->setWidget(rowWidget);
    qp->addWidget(scroll);
    col->addWidget(m_quickPlayBox);
}

// ------------------------------------------------------------------------------------------------ style & layout

void LobbyWidget::reloadStyle()
{
    auto settings = APPLICATION->settings();
    m_style = LobbyStyle::load(settings);
    m_background.setStyle(m_style);
    LobbyUtils::applyStyle(this, m_style);
    m_partyPanel->setLobbyStyle(m_style);
    m_platinumPage->setLobbyStyle(m_style);
    m_libraryPage->setLobbyStyle(m_style);
    m_browsePage->setLobbyStyle(m_style);
    m_cosmeticsPage->setLobbyStyle(m_style);
    refreshBranding();
    m_player->setShadowColor(m_style.dark ? QColor(0, 0, 0, 110) : QColor(0, 0, 0, 60));
    m_player->setAccent(m_style.accent);
    applyLayoutSettings();
    refreshLaunchButton();
    refreshAccount();
    refreshQuickPlay();
    update();
}

void LobbyWidget::applyLayoutSettings()
{
    auto settings = APPLICATION->settings();
    // detach and re-add in the configured order
    while (m_body->count() > 0)
        delete m_body->takeAt(0);
    const bool sidebarRight = settings->get("LobbySidebarPosition").toString() == "right";
    const bool partyLeft = settings->get("LobbyPartyPanelPosition").toString() == "left";
    QList<QWidget*> left, rightSide;
    (sidebarRight ? rightSide : left).append(m_sidebar);
    (partyLeft ? left : rightSide).append(m_partyPanel);
    for (auto w : left)
        m_body->addWidget(w);
    m_body->addWidget(m_centerStack, 1);
    for (auto w : rightSide)
        m_body->addWidget(w);

    m_sidebar->setVisible(settings->get("LobbySidebarVisible").toBool());
    m_sidebar->setCompact(settings->get("LobbySidebarCompact").toBool());
    m_sidebar->setHiddenSections(settings->get("LobbySidebarHiddenSections").toString().split(',', Qt::SkipEmptyParts));
    m_partyPanel->setVisible(settings->get("LobbyPartyPanelVisible").toBool());

    m_player->setVisible(settings->get("LobbyShowPlayerModel").toBool());
    m_player->setAnimated(settings->get("LobbyAnimatePlayerModel").toBool());
    refreshScene();
    m_quickPlayBox->setVisible(settings->get("LobbyShowQuickPlay").toBool());
    m_newsButton->setVisible(settings->get("LobbyShowNews").toBool() && !m_newsButton->text().isEmpty());
    const bool greeting = settings->get("LobbyShowGreeting").toBool();
    m_greeting->setVisible(greeting);
    m_subtitle->setVisible(greeting);
    m_instanceCard->setVisible(settings->get("LobbyShowInstanceDetails").toBool());
    // toasts appear at the top right, next to (not on top of) whatever is docked on the right
    int inset = 0;
    if (!partyLeft && m_partyPanel->isVisibleTo(this))
        inset += m_partyPanel->width() + m_body->spacing();
    if (sidebarRight && m_sidebar->isVisibleTo(this))
        inset += m_sidebar->width() + m_body->spacing();
    m_toasts->setRightInset(inset);
    refreshGreeting();
}

void LobbyWidget::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    m_background.paint(p, rect());
}

// ------------------------------------------------------------------------------------------------ refresh

void LobbyWidget::refreshBranding()
{
    const auto tier = Platinum::tier();
    m_logo->setPixmap(Platinum::emblem(30, tier));
    m_brand->setText(tier == Platinum::Tier::Platinum   ? QStringLiteral("BRTHRHD // PLATINUM")
                     : tier == Platinum::Tier::Tungsten ? QStringLiteral("BRTHRHD // TUNGSTEN")
                                                        : BuildConfig.LAUNCHER_DISPLAYNAME);
    m_navPlatinum->setText(tier == Platinum::Tier::Standard ? tr("Special Access Protocols") : tr("Special Access"));
    m_navPlatinum->setIcon(QIcon(Platinum::emblem(16, tier == Platinum::Tier::Standard ? Platinum::Tier::Platinum : tier)));
    m_navSkins->setVisible(Platinum::skinStudioUnlocked());
    m_navMods->setVisible(Platinum::modSettingsUnlocked());
    if (m_optimiseInstance)
        m_optimiseInstance->setVisible(Platinum::optimiseUnlocked());
    if (m_optimiseAction)
        m_optimiseAction->setVisible(Platinum::optimiseUnlocked());
}

void LobbyWidget::showTab(Tab tab)
{
    QWidget* page = m_center;
    if (tab == Tab::Platinum)
        page = m_platinumPage;
    else if (tab == Tab::Library)
        page = m_libraryPage;
    else if (tab == Tab::Browse)
        page = m_browsePage;
    else if (tab == Tab::Cosmetics)
        page = m_cosmeticsPage;
    m_centerStack->setCurrentWidget(page);
    m_navLobby->setChecked(tab == Tab::Lobby);
    m_navLibrary->setChecked(tab == Tab::Library);
    m_navBrowse->setChecked(tab == Tab::Browse);
    m_navCosmetics->setChecked(tab == Tab::Cosmetics);
    m_navPlatinum->setChecked(tab == Tab::Platinum);
    if (tab == Tab::Platinum)
        m_platinumPage->refresh();
    if (tab == Tab::Browse)
        m_browsePage->activate();
    if (tab == Tab::Cosmetics)
        m_cosmeticsPage->refresh();
}

void LobbyWidget::setCurrentInstance(BaseInstance* instance)
{
    if (!instance && APPLICATION->instances()->count() > 0) {
        // the lobby always shows something: fall back to the most recently played instance
        BaseInstance* recent = nullptr;
        auto instances = APPLICATION->instances();
        for (int i = 0; i < instances->count(); i++) {
            auto candidate = instances->at(i);
            if (candidate && (!recent || candidate->lastLaunch() > recent->lastLaunch()))
                recent = candidate;
        }
        if (recent) {
            const auto id = recent->id();
            QTimer::singleShot(0, this, [this, id] {
                if (!m_instance && APPLICATION->instances()->getInstanceById(id))
                    emit selectInstanceRequested(id);
            });
        }
    }
    m_instance = instance;
    m_platinumPage->setInstance(instance);
    m_libraryPage->setCurrentInstance(instance ? instance->id() : QString());
    m_browsePage->setInstance(instance);
    m_cosmeticsPage->setInstance(instance);
    m_background.setInstanceImage(instance ? LobbyBackground::latestScreenshot(instance->gameRoot()) : QString());
    for (auto a : m_contentActions)
        a->setEnabled(instance != nullptr);
    refreshInstanceCard();
    refreshLaunchButton();
    if (m_style.backgroundMode == "instance")
        update();
}

void LobbyWidget::setNewsHeadline(const QString& text, bool available)
{
    m_newsButton->setText(available ? text : QString());
    m_newsButton->setIcon(available ? QIcon::fromTheme("news") : QIcon());
    m_newsButton->setToolTip(available ? tr("Latest news — click to read") : QString());
    m_newsButton->setVisible(available && APPLICATION->settings()->get("LobbyShowNews").toBool());
}

void LobbyWidget::refreshAccount()
{
    auto accounts = APPLICATION->accounts();
    auto account = accounts->defaultAccount();

    // the account menu
    auto menu = m_accountButton->menu();
    menu->clear();
    auto group = new QActionGroup(menu);
    for (int i = 0; i < accounts->count(); i++) {
        auto acc = accounts->at(i);
        auto action = menu->addAction(acc->displayName());
        action->setCheckable(true);
        action->setChecked(acc == account);
        action->setActionGroup(group);
        auto face = acc->getFace(24, 24);
        action->setIcon(face.isNull() ? QIcon::fromTheme("noaccount") : QIcon(face));
        connect(action, &QAction::triggered, this, [acc] { APPLICATION->accounts()->setDefaultAccount(acc); });
    }
    if (accounts->count() == 0)
        menu->addAction(tr("No accounts yet"))->setEnabled(false);
    menu->addSeparator();
    if (m_actions.manageAccounts)
        menu->addAction(m_actions.manageAccounts);

    // the button + the player model
    QImage skin;
    bool slim = false;
    if (account) {
        m_accountButton->setText(account->profileName().isEmpty() ? account->displayName() : account->profileName());
        auto face = account->getFace(24, 24);
        m_accountButton->setIcon(face.isNull() ? QIcon::fromTheme("noaccount") : QIcon(face));
        const auto& profileSkin = account->accountData()->minecraftProfile.skin;
        if (!profileSkin.data.isEmpty())
            skin.loadFromData(profileSkin.data);
        slim = profileSkin.variant.compare("slim", Qt::CaseInsensitive) == 0;
        if (skin.isNull() || skin.width() != 64) {
            const auto type = account->accountType();
            const QString provider = type == AccountType::Elyby ? "elyby" : type == AccountType::Offline ? "offline" : "msa";
            skin = PlayerSkins::instance()->skin(account->profileName(), provider, profileSkin.url);
        }
    } else {
        m_accountButton->setText(tr("Add account"));
        m_accountButton->setIcon(QIcon::fromTheme("noaccount"));
    }
    // Platinum: the skin picked in Skin Studio replaces the account skin in the lobby preview
    const auto lobbySkin = APPLICATION->settings()->get("BrthrhdLobbySkin").toString();
    if (Platinum::skinStudioUnlocked() && !lobbySkin.isEmpty()) {
        QImage chosen(lobbySkin);
        if (SkinStudioDialog::isValidSkin(chosen)) {
            skin = chosen;
            slim = APPLICATION->settings()->get("BrthrhdLobbySkinSlim").toBool();
        }
    }
    if (skin.isNull())
        skin = PlayerSkins::defaultSkin(m_style.accent);
    m_mySkin = skin;
    m_mySlim = slim;
    m_cosmeticsPage->setSkin(skin, slim);
    refreshScene();
    refreshGreeting();
}

void LobbyWidget::refreshGreeting()
{
    auto account = APPLICATION->accounts()->defaultAccount();
    const auto name = account ? account->profileName() : QString();
    m_greeting->setText(name.isEmpty() || !account ? tr("Welcome!") : tr("Welcome back, %1").arg(name));

    QString sub;
    if (m_party->isConnected()) {
        int online = 0;
        for (const auto& f : m_party->friends())
            online += f.status.online ? 1 : 0;
        if (m_party->inParty())
            sub = tr("You're in a party of %1.").arg(m_party->party().members.size());
        else if (online > 0)
            sub = tr("%n friend(s) online.", "", online);
        else
            sub = tr("Ready when you are.");
        if (m_party->isHostingWorld())
            sub += ' ' + tr("Your LAN world is shared.");
    } else {
        sub = tr("Ready when you are.");
    }
    m_subtitle->setText(sub);

    // party pill in the top bar
    QString pill;
    if (m_party->state() == PartyClient::State::Connected)
        pill = m_party->inParty() ? tr("Party %1/%2").arg(m_party->party().members.size()).arg(m_party->party().maxSize) : tr("Social");
    else
        pill = tr("Social (offline)");
    m_partyPill->setText(pill);
}

void LobbyWidget::openOptimise()
{
    if (!Platinum::optimiseUnlocked())
        return;
    if (!m_instance) {
        toast(tr("Select an instance in the lobby first"));
        return;
    }
    OptimiseDialog dlg(m_instance.data(), m_style, this);
    dlg.exec();
}

void LobbyWidget::openExtras()
{
    if (!m_instance) {
        toast(tr("Select an instance in the lobby first"));
        return;
    }
    OptimiseDialog dlg(m_instance.data(), m_style, this, OptimiseDialog::Mode::Extras);
    dlg.exec();
}

void LobbyWidget::refreshInstanceCard()
{
    auto inst = m_instance.data();
    m_editInstance->setEnabled(inst != nullptr);
    m_optimiseInstance->setEnabled(inst != nullptr);
    if (!inst) {
        m_instanceIcon->setPixmap(QIcon::fromTheme("grass").pixmap(64, 64));
        m_instanceName->setText(APPLICATION->instances()->count() ? tr("No instance selected") : tr("No instances yet"));
        m_instanceVersion->setText(APPLICATION->instances()->count() ? tr("Press Play or Change to pick one.")
                                                                     : tr("Create one to start playing."));
        m_instanceStats->clear();
        m_changeInstance->setText(APPLICATION->instances()->count() ? tr("Choose") : tr("Create instance"));
        return;
    }
    m_changeInstance->setText(tr("Change"));
    m_instanceIcon->setPixmap(APPLICATION->icons()->getIcon(inst->iconKey()).pixmap(64, 64));
    m_instanceName->setText(inst->name());
    const auto info = PartyInstanceInfo::fromInstance(inst);
    m_instanceVersion->setText(info.versionLine().isEmpty() ? inst->typeName() : info.versionLine());
    QString stats = inst->isRunning() ? tr("● Running now") : tr("Last played: %1").arg(LobbyUtils::relativeTime(inst->lastLaunch()));
    if (inst->totalTimePlayed() > 0)
        stats += " · " + tr("%1 played").arg(Time::prettifyDuration(inst->totalTimePlayed(), true));
    m_instanceStats->setText(stats);
}

void LobbyWidget::refreshLaunchButton()
{
    auto text = APPLICATION->settings()->get("LobbyLaunchButtonText").toString().trimmed();
    if (text.isEmpty())
        text = tr("PLAY");
    m_launchButton->setText(QStringLiteral("▶  ") + text);
    const bool ask = APPLICATION->settings()->get("LobbyLaunchBehavior").toString() != "selected";
    m_launchButton->setToolTip(ask || !m_instance ? tr("Choose an instance and play") : tr("Play %1").arg(m_instance->name()));
    m_launchButton->setEnabled(APPLICATION->instances()->count() > 0 || m_actions.addInstance);
}

void LobbyWidget::refreshQuickPlay()
{
    if (!m_quickPlayRow)
        return;
    while (m_quickPlayRow->count() > 0) {
        auto item = m_quickPlayRow->takeAt(0);
        if (auto w = item->widget())
            w->deleteLater();
        delete item;
    }
    QList<LobbyUtils::ServerEntry> entries = LobbyUtils::featuredServers();
    for (const auto& recent : LobbyUtils::recentServers()) {
        bool dup = false;
        for (const auto& e : entries)
            dup = dup || e.address.compare(recent.address, Qt::CaseInsensitive) == 0;
        if (!dup)
            entries.append(recent);
    }
    if (entries.isEmpty()) {
        auto empty = LobbyUtils::label(tr("Servers you join show up here. Add your favourites with “+ Add server”."), "muted", nullptr);
        empty->setWordWrap(true);
        m_quickPlayRow->addWidget(empty, 1);
        return;
    }
    for (const auto& e : entries) {
        auto b = new QPushButton();
        b->setProperty("lobbyQuick", true);
        b->setCursor(Qt::PointingHandCursor);
        b->setFixedSize(196, 64);
        auto instance = e.instanceId.isEmpty() ? nullptr : APPLICATION->instances()->getInstanceById(e.instanceId);
        QString second = e.featured ? (e.name == e.address ? tr("★ Favourite") : e.address)
                                    : (instance ? tr("%1 · %2").arg(instance->name(), LobbyUtils::relativeTime(e.lastJoined * 1000))
                                                : LobbyUtils::relativeTime(e.lastJoined * 1000));
        const QString first = (e.featured ? QStringLiteral("★ ") : QString()) + e.name;
        QFontMetrics fm(b->font());
        b->setText(fm.elidedText(first, Qt::ElideRight, 172) + "\n" + fm.elidedText(second, Qt::ElideRight, 172));
        b->setToolTip(tr("Play on %1").arg(e.address));
        b->setStyleSheet(QString("QPushButton { text-align: left; padding: 8px 12px; border-radius: %1px; }").arg(m_style.radius * 2 / 3));
        b->setContextMenuPolicy(Qt::CustomContextMenu);
        const auto address = e.address;
        const auto instanceId = e.instanceId;
        const bool featured = e.featured;
        connect(b, &QPushButton::clicked, this, [this, address, instanceId] { quickPlay(address, instanceId); });
        connect(b, &QPushButton::customContextMenuRequested, this, [this, b, address, instanceId, featured](const QPoint& pos) {
            QMenu menu(this);
            menu.addAction(tr("Play"), this, [this, address, instanceId] { quickPlay(address, instanceId); });
            if (featured) {
                menu.addAction(tr("Remove from favourites"), this, [address] {
                    auto list = LobbyUtils::featuredServers();
                    list.erase(std::remove_if(list.begin(), list.end(), [&](const auto& s) { return s.address == address; }), list.end());
                    LobbyUtils::saveFeaturedServers(list);
                });
            } else {
                menu.addAction(tr("Add to favourites"), this, [this, address] { addFeaturedServer(address); });
                menu.addAction(tr("Forget"), this, [address] { LobbyUtils::forgetRecentServer(address); });
            }
            menu.exec(b->mapToGlobal(pos));
        });
        m_quickPlayRow->addWidget(b);
    }
    m_quickPlayRow->addStretch(1);
}

// ------------------------------------------------------------------------------------------------ launching

void LobbyWidget::launchPressed()
{
    if (APPLICATION->instances()->count() == 0) {
        if (m_actions.addInstance)
            m_actions.addInstance->trigger();
        return;
    }
    const bool ask = APPLICATION->settings()->get("LobbyLaunchBehavior").toString() != "selected";
    if (!ask && m_instance) {
        const bool withParty = m_party->isLeader() && m_party->party().members.size() > 1;
        launchInstance(m_instance->id(), QString(), withParty);
        return;
    }
    pickAndLaunch(tr("What do you want to play?"), tr("Pick an instance to launch."), m_instance ? m_instance->id() : QString(), QString(),
                  true);
}

bool LobbyWidget::pickAndLaunch(const QString& title,
                                const QString& subtitle,
                                const QString& preselect,
                                const QString& server,
                                bool serverEditable,
                                const QString& worldHostId,
                                const QString& worldHostName)
{
    InstancePickerDialog dlg(m_style, this);
    dlg.setHeading(title, subtitle);
    dlg.setSelectedInstance(preselect);
    dlg.setServerChoiceVisible(serverEditable);
    if (!server.isEmpty())
        dlg.setServer(server);
    const bool leaderWithParty = m_party->isLeader() && m_party->party().members.size() > 1 && worldHostId.isEmpty();
    dlg.setPartyOption(leaderWithParty, true, static_cast<int>(m_party->party().members.size()) - 1);
    if (dlg.exec() != QDialog::Accepted)
        return false;
    const auto choice = dlg.choice();
    if (choice.instanceId.isEmpty())
        return false;
    if (!worldHostId.isEmpty()) {
        const auto port = m_party->tunnels()->openGuestTunnel(worldHostId, worldHostName);
        if (port == 0)
            return false;
        launchInstance(choice.instanceId, QString("127.0.0.1:%1").arg(port), false);
        toast(tr("Joining %1's world through the party relay…").arg(worldHostName));
        return true;
    }
    launchInstance(choice.instanceId, serverEditable ? choice.server : server, choice.withParty);
    return true;
}

void LobbyWidget::launchInstance(const QString& instanceId, const QString& server, bool withParty)
{
    auto inst = APPLICATION->instances()->getInstanceById(instanceId);
    if (!inst)
        return;
    emit selectInstanceRequested(instanceId);
    if (withParty && m_party->isLeader())
        m_party->announceLaunch(PartyInstanceInfo::fromInstance(inst), server);
    MinecraftTarget::Ptr target;
    if (!server.trimmed().isEmpty())
        target = std::make_shared<MinecraftTarget>(MinecraftTarget::parse(server.trimmed(), false));
    const bool fresh = inst->canLaunch();
    LaunchSequence::Style style;
    if (APPLICATION->launch(inst, LaunchMode::Normal, target) && fresh && LaunchSequence::configuredStyle(style))
        LaunchSequence::play(window(), inst, APPLICATION->launchController(inst), style);
}

void LobbyWidget::showLaunchMenu()
{
    QMenu menu(this);
    auto inst = m_instance.data();
    if (inst) {
        menu.addAction(tr("Play %1").arg(inst->name()), this, [this, id = inst->id()] {
            launchInstance(id, QString(), m_party->isLeader() && m_party->party().members.size() > 1);
        });
        QMenu launchMenu;
        inst->populateLaunchMenu(&launchMenu);
        if (!launchMenu.actions().isEmpty()) {
            menu.addSeparator();
            for (auto a : launchMenu.actions())
                menu.addAction(a);
        }
        if (inst->isRunning() && m_actions.killInstance) {
            menu.addSeparator();
            menu.addAction(m_actions.killInstance);
        }
    }
    menu.addSeparator();
    menu.addAction(tr("Choose instance…"), this, [this] {
        pickAndLaunch(tr("What do you want to play?"), tr("Pick an instance to launch."), m_instance ? m_instance->id() : QString(),
                      QString(), true);
    });
    if (m_actions.addInstance)
        menu.addAction(m_actions.addInstance);
    menu.exec(m_launchMenuButton->mapToGlobal(QPoint(0, m_launchMenuButton->height())));
}

void LobbyWidget::openInstancePage(const QString& page)
{
    if (!m_instance) {
        toast(tr("Select an instance first."));
        return;
    }
    APPLICATION->showInstanceWindow(m_instance.data(), page);
}

void LobbyWidget::quickPlay(const QString& address, const QString& instanceId)
{
    const bool ask = APPLICATION->settings()->get("LobbyLaunchBehavior").toString() != "selected";
    QString target = instanceId;
    if (target.isEmpty() || !APPLICATION->instances()->getInstanceById(target))
        target = m_instance ? m_instance->id() : QString();
    if (!ask && !target.isEmpty()) {
        launchInstance(target, address, m_party->isLeader() && m_party->party().members.size() > 1);
        return;
    }
    pickAndLaunch(tr("Play on %1").arg(address), tr("Which instance should join the server?"), target, address, true);
}

void LobbyWidget::addFeaturedServer(const QString& address)
{
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Add a server"));
    auto form = new QFormLayout(&dlg);
    auto name = new QLineEdit(&dlg);
    auto addr = new QLineEdit(address, &dlg);
    name->setPlaceholderText(tr("My server"));
    addr->setPlaceholderText(tr("play.example.com"));
    form->addRow(tr("Name:"), name);
    form->addRow(tr("Address:"), addr);
    auto buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    if (dlg.exec() != QDialog::Accepted || addr->text().trimmed().isEmpty())
        return;
    auto list = LobbyUtils::featuredServers();
    LobbyUtils::ServerEntry e;
    e.address = addr->text().trimmed();
    e.name = name->text().trimmed().isEmpty() ? e.address : name->text().trimmed();
    e.featured = true;
    list.append(e);
    LobbyUtils::saveFeaturedServers(list);
}

// ------------------------------------------------------------------------------------------------ party

void LobbyWidget::joinFriendServer(const PartyPerson& person)
{
    const auto match = LobbyUtils::findMatchingInstance(person.status.instance);
    pickAndLaunch(tr("Join %1").arg(person.name),
                  person.status.instance.isEmpty()
                      ? tr("They're on %1.").arg(person.status.server)
                      : tr("They're playing %1 on %2.").arg(person.status.instance.describe(), person.status.server),
                  match.isEmpty() && m_instance ? m_instance->id() : match, person.status.server, true);
}

void LobbyWidget::joinFriendWorld(const PartyPerson& person)
{
    const auto match = LobbyUtils::findMatchingInstance(person.status.instance);
    pickAndLaunch(tr("Join %1's world").arg(person.name),
                  person.status.instance.isEmpty()
                      ? tr("You'll connect through the party server — no port forwarding needed.")
                      : tr("They're playing %1. Pick the same version and mods to join.").arg(person.status.instance.describe()),
                  match.isEmpty() && m_instance ? m_instance->id() : match, QString(), false, person.id, person.name);
}

void LobbyWidget::onPartyLaunch(const PartyLaunchRequest& request)
{
    const auto mode = APPLICATION->settings()->get("PartyFollowLeader").toString();
    const auto what = request.instance.isEmpty() ? tr("Minecraft") : request.instance.describe();
    QString where;
    if (!request.worldHostId.isEmpty())
        where = tr(" in their world \"%1\"").arg(request.worldName);
    else if (!request.server.isEmpty())
        where = tr(" on %1").arg(request.server);

    if (mode == "ignore") {
        toast(tr("%1 started %2%3.").arg(request.by.name, what, where));
        return;
    }
    const auto match = LobbyUtils::findMatchingInstance(request.instance);
    auto go = [this, request](const QString& instanceId) {
        if (!request.worldHostId.isEmpty()) {
            const auto port = m_party->tunnels()->openGuestTunnel(request.worldHostId, request.by.name);
            if (port)
                launchInstance(instanceId, QString("127.0.0.1:%1").arg(port), false);
        } else {
            launchInstance(instanceId, request.server, false);
        }
    };
    if (mode == "auto" && !match.isEmpty()) {
        toast(tr("Following %1 into %2%3…").arg(request.by.name, what, where));
        go(match);
        return;
    }

    QMessageBox box(this);
    box.setWindowTitle(tr("Your party is starting"));
    box.setIcon(QMessageBox::Question);
    box.setText(
        tr("<b>%1</b> is launching <b>%2</b>%3.").arg(request.by.name.toHtmlEscaped(), what.toHtmlEscaped(), where.toHtmlEscaped()));
    auto matchInstance = match.isEmpty() ? nullptr : APPLICATION->instances()->getInstanceById(match);
    box.setInformativeText(matchInstance ? tr("Join them with your instance \"%1\"?").arg(matchInstance->name())
                                         : tr("You don't have a matching instance. Pick one to join with?"));
    QPushButton* joinButton = nullptr;
    if (matchInstance)
        joinButton = box.addButton(tr("Join now"), QMessageBox::AcceptRole);
    auto chooseButton = box.addButton(tr("Choose instance…"), QMessageBox::ActionRole);
    box.addButton(tr("Not now"), QMessageBox::RejectRole);
    box.exec();
    if (joinButton && box.clickedButton() == joinButton) {
        go(match);
    } else if (box.clickedButton() == chooseButton) {
        pickAndLaunch(tr("Join %1").arg(request.by.name), tr("They're playing %1.").arg(what), match, request.server,
                      request.worldHostId.isEmpty(), request.worldHostId, request.by.name);
    }
}

void LobbyWidget::onFriendMessage(const FriendMessage& message, const PartyPerson& from)
{
    if (m_partyPanel->isReading(from.id))
        return;  // the conversation is open in front of them
    auto settings = APPLICATION->settings();
    const auto openChat = [this, id = from.id] {
        if (auto w = window()) {
            w->showNormal();
            w->raise();
            w->activateWindow();
        }
        m_partyPanel->openConversation(id);
    };
    if (QApplication::applicationState() == Qt::ApplicationActive && window()->isActiveWindow()) {
        if (settings->get("PartyShowToasts").toBool())
            m_toasts->showToast(QString("<b>%1</b><br>%2").arg(from.name.toHtmlEscaped(), message.text.left(160).toHtmlEscaped()),
                                { { tr("Reply"), openChat } }, PlayerSkins::instance()->face(from.name, from.provider, from.skinUrl, 28),
                                "message:" + from.id);
        return;
    }
    // in game: a toast and a chat line from the cosmetics mod. The desktop notification goes out too:
    // the game hides toasts while it isn't focused (Dynamic FPS), and fullscreen games keep it out of the way.
    if (settings->get("PartyMessageInGame").toBool())
        Cosmetics::deliverToGames(message.id, from.name, message.text);
    if (settings->get("PartyMessageDesktop").toBool())
        SystemNotify::show(from.name, message.text.left(200), openChat);
}

void LobbyWidget::onPartyNotice(const QString& text, const QString& kind, const QJsonObject& data)
{
    if (kind == "party_join" || kind == "party_leave" || kind == "party_leader")
        m_partyPanel->addSystemMessage(text);
    if (!APPLICATION->settings()->get("PartyShowToasts").toBool())
        return;
    const auto from = PartyPerson::fromJson(data.value("from"));
    QPixmap icon = from.isValid() ? PlayerSkins::instance()->face(from.name, from.provider, from.skinUrl, 28) : QPixmap();
    QList<LobbyToasts::Action> actions;
    QString key;
    if (kind == "party_invite") {
        const auto inviteId = data.value("inviteId").toString();
        key = "invite:" + inviteId;
        actions.append({ tr("Join"), [this, inviteId] { m_partyPanel->acceptInvite(inviteId); } });
        actions.append({ tr("Decline"), [this, inviteId] { m_party->declineInvite(inviteId); } });
    } else if (kind == "friend_request" && from.isValid()) {
        const auto id = from.id;
        key = "friend:" + id;
        actions.append({ tr("Accept"), [this, id] { m_party->acceptFriend(id); } });
        actions.append({ tr("Ignore"), [this, id] { m_party->declineFriend(id); } });
    } else if (kind == "party_created") {
        actions.append({ tr("Invite players"), [this] { m_partyPanel->showInviteDialog(); } });
    }
    const auto body = data.value("body").toString();
    const auto shown = body.isEmpty() ? text.toHtmlEscaped() : QString("<b>%1</b><br>%2").arg(text.toHtmlEscaped(), body.toHtmlEscaped());
    m_toasts->showToast(shown, actions, icon, key);
}

void LobbyWidget::onPartyChanged()
{
    // tell the player when someone in the party opens their world
    QSet<QString> hosting;
    for (const auto& m : m_party->party().members) {
        if (m.id == m_party->me().id || !m.status.canJoinWorld())
            continue;
        hosting.insert(m.id);
        if (!m_hostingMembers.contains(m.id) && APPLICATION->settings()->get("PartyShowToasts").toBool()) {
            const auto person = m;
            m_toasts->showToast(tr("%1 opened their world \"%2\" to the party.").arg(m.name, m.status.worldName),
                                { { tr("Join world"), [this, person] { joinFriendWorld(person); } } },
                                PlayerSkins::instance()->face(m.name, m.provider, m.skinUrl, 28), "world:" + m.id);
        }
    }
    m_hostingMembers = hosting;
    refreshScene();
    refreshGreeting();
}

void LobbyWidget::refreshScene()
{
    auto account = APPLICATION->accounts()->defaultAccount();
    LobbyScene::Member me;
    me.me = true;
    me.name = account ? account->profileName() : QString();
    me.skin = m_mySkin;
    me.slim = m_mySlim;
    me.status = tr("You");
    const auto worn = Cosmetics::current();
    me.cape = worn.cape;
    me.head = worn.head;
    me.back = worn.back;
    QList<LobbyScene::Member> stage;
    const bool showParty =
        APPLICATION->settings()->get("LobbyShowPartyInScene").toBool() && m_party->isConnected() && m_party->inParty();
    if (showParty) {
        const auto& party = m_party->party();
        me.id = m_party->me().id;
        me.leader = party.leaderId == me.id;
        if (!m_party->me().name.isEmpty())
            me.name = m_party->me().name;
        stage << me;
        QList<LobbyScene::Member> others;
        for (const auto& m : party.members) {
            if (m.id == me.id)
                continue;
            LobbyScene::Member x;
            x.id = m.id;
            x.name = m.name;
            x.slim = m.slim;
            x.leader = m.id == party.leaderId;
            x.online = m.status.online;
            x.status = m.status.describe();
            if (APPLICATION->settings()->get("CosmeticsShowOthers").toBool()) {
                const auto theirs = m_party->memberCosmetics(m.uuid);
                x.cape = theirs.cape;
                x.head = theirs.head;
                x.back = theirs.back;
            }
            x.skin = PlayerSkins::instance()->skin(m.name, m.provider, m.skinUrl);
            if (x.skin.isNull()) {
                // until their skin has downloaded: a plain one in a colour of their own
                static QHash<QString, QImage> placeholders;
                auto it = placeholders.find(m.id);
                if (it == placeholders.end())
                    it = placeholders.insert(m.id, PlayerSkins::defaultSkin(QColor::fromHsv(int(qHash(m.id) % 360), 140, 200)));
                x.skin = *it;
            }
            others << x;
        }
        // the leader stands closest to you
        std::stable_sort(others.begin(), others.end(), [](const auto& a, const auto& b) { return a.leader && !b.leader; });
        stage << others;
    } else {
        stage << me;
    }
    m_player->setMembers(stage);
    // give a group more of the width
    if (m_hero) {
        m_hero->setStretch(0, stage.size() > 1 ? 4 : 2);
        m_hero->setStretch(1, stage.size() > 1 ? 3 : 3);
    }
}

void LobbyWidget::toast(const QString& text)
{
    m_toasts->showToast(text);
}
