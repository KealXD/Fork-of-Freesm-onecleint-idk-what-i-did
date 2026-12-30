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

#include "LobbySettings.h"

#include <QCoreApplication>
#include <QFile>

#include "BuildConfig.h"
#include "settings/SettingsObject.h"

namespace LobbySettings {

const QList<Key>& keys()
{
    static const QList<Key> s_keys = {
        // ---- appearance (shareable presets)
        { "LobbyAccentColor", "#8b5cf6", true },
        { "LobbyColorScheme", "dark", true },
        { "LobbyBackgroundMode", "procedural", true },
        { "LobbyBackgroundImage", "", true },
        { "LobbyBackgroundFit", "cover", true },
        { "LobbyBackgroundDim", 25, true },
        { "LobbyBackgroundBlur", 0, true },
        { "LobbySolidColor", "#15131d", true },
        { "LobbyPanelOpacity", 72, true },
        { "LobbySolidPanels", true, true },
        { "LobbyCornerRadius", 14, true },
        { "LobbyFontScale", 100, true },
        { "LobbyFontFamily", "", true },
        { "LobbyLaunchButtonStyle", "gradient", true },
        { "LobbyCustomQss", "", true },
        // ---- layout
        { "LobbyEnabled", true, false },
        { "LobbySidebarVisible", true, false },
        { "LobbySidebarPosition", "left", false },
        { "LobbySidebarCompact", false, false },
        { "LobbySidebarHiddenSections", "", false },
        { "LobbyPartyPanelVisible", true, false },
        { "LobbyPartyPanelPosition", "right", false },
        { "LobbyShowPlayerModel", true, false },
        { "LobbyAnimatePlayerModel", true, false },
        { "LobbyShowPartyInScene", true, false },
        { "LobbyShowQuickPlay", true, false },
        { "LobbyShowNews", false, false },
        { "LobbyShowGreeting", true, false },
        { "LobbyShowInstanceDetails", true, false },
        // ---- launching
        { "LobbyLaunchButtonText", "", false },
        { "LobbyLaunchBehavior", "ask", false },
        { "LobbyFeaturedServers", "[]", false },
        { "LobbyRecentServers", "[]", false },
        // ---- party
        { "BrthrhdLaunchStyle", "jet", false },  // jet, cannon, elevator, strike, random, off
        { "PartyServerUrl", BuildConfig.PARTY_SERVER_URL, false },
        { "PartyAutoConnect", true, false },
        { "PartyShareServer", true, false },
        { "PartyWorldAccess", "friends", false },
        { "PartyDirectWorlds", false, false },
        { "PartyFollowLeader", "ask", false },
        { "PartyShowToasts", true, false },
        { "PartyMessageDesktop", true, false },  // desktop notification for friend messages while the launcher isn't in front
        { "PartyMessageInGame", true, false },   // toast in the game (BRTHRHD Cosmetics mod)
        // ---- cosmetics (BRTHRHD Cosmetics mod)
        { "CosmeticCape", "", false },
        { "CosmeticHead", "", false },
        { "CosmeticBack", "", false },
        { "CosmeticArms", "", false },
        { "CosmeticLegs", "", false },
        { "CosmeticNeural", "", false },
        { "CosmeticsInGame", true, false },
        { "CosmeticsShowOthers", true, false },
        { "CosmeticsSprintSmear", true, false },  // Sandevistan afterimages while sprinting in game
        { "CosmeticsSmearStyle", QString("classic"), false },  // "classic" or "surge"
        { "CosmeticsSmearFastOnly", false, false },  // afterimages only when sprinting with Speed II or so
        { "CosmeticsHackKey", QString("key.keyboard.h"), false },  // quickhacks (netrunner implant): a key by Minecraft's name
        { "CosmeticsHackSeconds", 3, false },                      // how long yours black out a screen
        { "CosmeticsHackReadout", true, false },                   // whether yours show on your HUD what became of them
        { "CosmeticsHackSound", true, false },                     // whether you hear it when yours hit
        { "CosmeticsAllowHacks", true, false },                    // whether others' black out yours
        // ---- badges next to names in game (same mod); which one is yours is kept with your account on the party server
        { "BadgesShow", true, false },
    };
    return s_keys;
}

void registerAll(SettingsObject* settings)
{
    for (const auto& key : keys())
        settings->registerSetting(QString::fromLatin1(key.name), key.defaultValue);
    // your accounts' badges as the party server last told, for games started without it; nothing Cancel should put back
    settings->registerSetting("BadgeOfAccounts", "{}");  // by account: the badge, and after a space the name's colours
}

QStringList sidebarSections()
{
    return { "instance", "content", "library", "launcher", "folders", "help" };
}

QString sidebarSectionTitle(const QString& id)
{
    if (id == "instance")
        return QCoreApplication::translate("Lobby", "Instance");
    if (id == "content")
        return QCoreApplication::translate("Lobby", "Content");
    if (id == "library")
        return QCoreApplication::translate("Lobby", "Library");
    if (id == "launcher")
        return QCoreApplication::translate("Lobby", "Launcher");
    if (id == "folders")
        return QCoreApplication::translate("Lobby", "Folders");
    if (id == "help")
        return QCoreApplication::translate("Lobby", "Help & community");
    return id;
}

QList<Preset> builtinPresets()
{
    auto make = [](const QString& id, const QString& name, std::initializer_list<std::pair<const char*, QVariant>> overrides) {
        Preset p{ id, name, {} };
        for (const auto& key : keys()) {
            if (key.appearance)
                p.values.insert(QString::fromLatin1(key.name), QJsonValue::fromVariant(key.defaultValue));
        }
        for (const auto& [k, v] : overrides)
            p.values.insert(QString::fromLatin1(k), QJsonValue::fromVariant(v));
        return p;
    };
    auto tr = [](const char* s) { return QCoreApplication::translate("Lobby", s); };
    return {
        make("midnight", tr("Midnight (default)"), {}),
        make("ely", tr("Ely green"), { { "LobbyAccentColor", "#2fbf71" }, { "LobbyPanelOpacity", 70 } }),
        make("nether", tr("Nether"), { { "LobbyAccentColor", "#ff5a36" }, { "LobbyCornerRadius", 10 }, { "LobbyPanelOpacity", 76 } }),
        make("ocean", tr("Ocean"), { { "LobbyAccentColor", "#22b8f0" }, { "LobbyCornerRadius", 18 }, { "LobbyPanelOpacity", 64 } }),
        make("glass", tr("Glass"), { { "LobbyAccentColor", "#c4b5fd" }, { "LobbyPanelOpacity", 36 }, { "LobbyCornerRadius", 20 } }),
        make("daylight", tr("Daylight"),
             { { "LobbyAccentColor", "#2563eb" },
               { "LobbyColorScheme", "light" },
               { "LobbyPanelOpacity", 80 },
               { "LobbyBackgroundDim", 0 } }),
        make("minimal", tr("Minimal"),
             { { "LobbyAccentColor", "#e4e4e7" },
               { "LobbyBackgroundMode", "solid" },
               { "LobbySolidColor", "#101014" },
               { "LobbyPanelOpacity", 92 },
               { "LobbyCornerRadius", 6 },
               { "LobbyLaunchButtonStyle", "outline" } }),
    };
}

QJsonObject exportAppearance(SettingsObject* settings)
{
    QJsonObject obj;
    for (const auto& key : keys()) {
        if (key.appearance)
            obj.insert(QString::fromLatin1(key.name), QJsonValue::fromVariant(settings->get(QString::fromLatin1(key.name))));
    }
    return obj;
}

int importAppearance(SettingsObject* settings, const QJsonObject& obj)
{
    int applied = 0;
    for (const auto& key : keys()) {
        const auto name = QString::fromLatin1(key.name);
        if (!key.appearance || !obj.contains(name))
            continue;
        auto value = obj.value(name).toVariant();
        // keep the stored type stable (numbers come back as doubles from JSON)
        if (key.defaultValue.typeId() == QMetaType::Int)
            value = value.toInt();
        else if (key.defaultValue.typeId() == QMetaType::Bool)
            value = value.toBool();
        else
            value = value.toString();
        settings->set(name, value);
        applied++;
    }
    return applied;
}

void resetAppearance(SettingsObject* settings)
{
    for (const auto& key : keys()) {
        if (key.appearance)
            settings->set(QString::fromLatin1(key.name), key.defaultValue);
    }
}

}  // namespace LobbySettings

// ------------------------------------------------------------------------------------------------ LobbyStyle

LobbyStyle LobbyStyle::load(SettingsObject* settings)
{
    LobbyStyle s;
    s.accent = QColor(settings->get("LobbyAccentColor").toString());
    if (!s.accent.isValid())
        s.accent = QColor("#8b5cf6");
    s.dark = settings->get("LobbyColorScheme").toString() != "light";
    s.backgroundMode = settings->get("LobbyBackgroundMode").toString();
    s.backgroundImage = settings->get("LobbyBackgroundImage").toString();
    s.backgroundFit = settings->get("LobbyBackgroundFit").toString();
    s.backgroundDim = qBound(0, settings->get("LobbyBackgroundDim").toInt(), 90);
    s.backgroundBlur = qBound(0, settings->get("LobbyBackgroundBlur").toInt(), 40);
    s.solidColor = QColor(settings->get("LobbySolidColor").toString());
    if (!s.solidColor.isValid())
        s.solidColor = QColor("#15131d");
    s.panelOpacity = qBound(0, settings->get("LobbyPanelOpacity").toInt(), 100);
    s.solidPanels = settings->get("LobbySolidPanels").toBool();
    s.radius = qBound(0, settings->get("LobbyCornerRadius").toInt(), 28);
    s.fontScale = qBound(70, settings->get("LobbyFontScale").toInt(), 160);
    s.fontFamily = settings->get("LobbyFontFamily").toString();
    s.launchStyle = settings->get("LobbyLaunchButtonStyle").toString();
    s.customQssPath = settings->get("LobbyCustomQss").toString();
    const auto look = settings->contains("BrthrhdLook") ? settings->get("BrthrhdLook").toString() : QString();
    s.platinum = look == "platinum";
    if (s.platinum) {
        s.accent = QColor("#e6e9ef");
        s.dark = true;
        s.solidColor = QColor("#050505");
        s.radius = qMin(s.radius, 4);
        s.launchStyle = "platinum";
    } else if (look == "tungsten") {
        s.tungsten = true;
        s.accent = QColor("#5b86d9");
        s.dark = true;
        s.solidColor = QColor("#0a1430");
        s.radius = qMin(s.radius, 8);
        s.launchStyle = "tungsten";
    }
    return s;
}

QColor LobbyStyle::text() const
{
    return dark ? QColor(244, 244, 248) : QColor(22, 22, 29);
}

QColor LobbyStyle::mutedText() const
{
    return dark ? QColor(255, 255, 255, 160) : QColor(0, 0, 0, 150);
}

QColor LobbyStyle::panel() const
{
    QColor c = dark ? QColor(14, 13, 22) : QColor(255, 255, 255);
    c.setAlpha(panelOpacity * 255 / 100);
    return c;
}

QColor LobbyStyle::border() const
{
    return dark ? QColor(255, 255, 255, 22) : QColor(0, 0, 0, 22);
}

QColor LobbyStyle::hover() const
{
    return dark ? QColor(255, 255, 255, 22) : QColor(0, 0, 0, 16);
}

QColor LobbyStyle::input() const
{
    return dark ? QColor(255, 255, 255, 14) : QColor(0, 0, 0, 10);
}

QString LobbyStyle::backgroundKey() const
{
    return QStringList{
        backgroundMode,    backgroundImage, backgroundFit,   QString::number(backgroundDim), QString::number(backgroundBlur),
        solidColor.name(), accent.name(),   dark ? "d" : "l", platinum ? "p" : (tungsten ? "t" : "")
    }
        .join('|');
}

namespace {
QString rgba(const QColor& c)
{
    return QString("rgba(%1, %2, %3, %4)").arg(c.red()).arg(c.green()).arg(c.blue()).arg(c.alpha());
}
}  // namespace

QString LobbyStyle::styleSheet() const
{
    const QString T = rgba(text());
    const QString M = rgba(mutedText());
    const QString P = rgba(panel());
    const QString B = rgba(border());
    const QString H = rgba(hover());
    const QString I = rgba(input());
    const QString A = accent.name();
    const QString A2 = accent.lighter(125).name();
    const QString AD = accent.darker(135).name();
    QColor accentSoft = accent;
    accentSoft.setAlpha(60);
    const QString AS = rgba(accentSoft);
    const QColor onAccentColor = accent.lightness() > 170 ? QColor(20, 20, 26) : QColor(255, 255, 255);
    const QString onAccent = onAccentColor.name();
    const int r = radius;
    const int rs = qMax(0, radius * 2 / 3);
    const QString font = fontFamily.isEmpty() ? QString() : QString("font-family: \"%1\";").arg(fontFamily);

    QString launchBg;
    if (launchStyle == "platinum")
        launchBg = "background: qlineargradient(x1:0, y1:0, x2:1, y2:1, stop:0 #ffffff, stop:0.5 #c9ced8, stop:1 #8a909c); color: #050505; "
                   "border: 1px solid #ffffff;";
    else if (launchStyle == "tungsten")
        launchBg = "background: qlineargradient(x1:0, y1:0, x2:1, y2:1, stop:0 #6f95e0, stop:0.5 #3c63b4, stop:1 #1d3a7a); color: #ffffff; "
                   "border: 1px solid #a9c1f0;";
    else if (launchStyle == "outline")
        launchBg = QString("background: %1; color: %2; border: 2px solid %2;").arg(rgba(panel()), A);
    else if (launchStyle == "filled")
        launchBg = QString("background: %1; color: %2; border: none;").arg(A, onAccent);
    else
        launchBg = QString("background: qlineargradient(x1:0, y1:0, x2:1, y2:1, stop:0 %1, stop:1 %2); color: %3; border: none;")
                       .arg(A2, AD, onAccent);

    QString qss = QString(R"(
#lobbyRoot { color: %1; font-size: %2px; %3 }
#lobbyRoot QLabel { color: %1; background: transparent; }
#lobbyRoot QLabel[lobbyRole="muted"] { color: %4; }
#lobbyRoot QLabel[lobbyRole="title"] { font-size: %5px; font-weight: 800; }
#lobbyRoot QLabel[lobbyRole="subtitle"] { font-size: %6px; font-weight: 600; }
#lobbyRoot QLabel[lobbyRole="section"] { color: %4; font-size: %7px; font-weight: 700; }
#lobbyRoot QLabel[lobbyRole="badge"] { background: %8; color: %1; border-radius: 6px; padding: 1px 6px; font-size: %7px; font-weight: 700; }
#lobbyRoot QFrame[lobbyCard="true"] { background: %9; border: 1px solid %10; border-radius: %11px; }
#lobbyRoot QFrame[lobbyRow="true"] { background: transparent; border: none; border-radius: %12px; }
#lobbyRoot QFrame[lobbyRow="true"]:hover { background: %13; }
#lobbyRoot QPushButton, #lobbyRoot QToolButton[lobbyButton="true"] {
    background: %14; color: %1; border: 1px solid %10; border-radius: %12px; padding: 6px 12px; }
#lobbyRoot QPushButton:hover, #lobbyRoot QToolButton[lobbyButton="true"]:hover { background: %13; border-color: %15; }
#lobbyRoot QPushButton:pressed { background: %8; }
#lobbyRoot QPushButton:disabled { color: %4; }
#lobbyRoot QPushButton:checked { background: %15; color: %16; border-color: %15; }
#lobbyRoot QPushButton[lobbyAccent="true"] { background: %15; color: %16; border: none; font-weight: 700; }
#lobbyRoot QPushButton[lobbyAccent="true"]:hover { background: %17; }
#lobbyRoot QPushButton[lobbyAccent="true"]:disabled { background: %14; color: %4; border: 1px solid %10; }
#lobbyRoot QPushButton[lobbyFlat="true"], #lobbyRoot QToolButton[lobbyFlat="true"] { background: transparent; border: none; padding: 4px 8px; }
#lobbyRoot QPushButton[lobbyFlat="true"]:hover, #lobbyRoot QToolButton[lobbyFlat="true"]:hover { background: %13; }
#lobbyRoot QPushButton#lobbyLaunchButton { %18 border-radius: %11px; padding: 12px 40px; font-size: %19px; font-weight: 900; }
#lobbyRoot QPushButton#lobbyLaunchButton:hover { border-color: %17; }
#lobbyRoot QPushButton#lobbyLaunchButton:disabled { background: %14; color: %4; }
#lobbyRoot QPushButton#lobbyLaunchMenuButton { %18 border-radius: %11px; padding: 12px 10px; font-size: %19px; }
#lobbyRoot QPushButton[lobbyNav="true"] { background: transparent; border: none; border-radius: %12px; padding: 6px 14px; font-weight: 700; color: %4; }
#lobbyRoot QPushButton[lobbyNav="true"]:checked { background: %8; color: %1; }
#lobbyRoot QPushButton[lobbyNav="true"]:hover { color: %1; }
#lobbySidebar QToolButton { text-align: left; background: transparent; border: none; border-radius: %12px; padding: 6px 10px; color: %1; }
#lobbySidebar QToolButton:hover { background: %13; }
#lobbySidebar QToolButton:pressed { background: %8; }
#lobbySidebar QToolButton:disabled { color: %4; }
#lobbySidebar QToolButton::menu-indicator { image: none; width: 0px; }
#lobbySidebar QToolButton[lobbyCompact="true"] { padding: 6px 0px; text-align: center; }
#lobbyRoot QToolButton[lobbyMore="true"] { background: transparent; border: none; border-radius: %12px; padding: 2px 8px; color: %1; font-weight: 900; }
#lobbyRoot QToolButton[lobbyMore="true"]:hover { background: %13; }
#lobbyRoot QToolButton[lobbyMore="true"]::menu-indicator { image: none; width: 0px; }
#lobbyRoot QLineEdit, #lobbyRoot QComboBox, #lobbyRoot QPlainTextEdit {
    background: %14; color: %1; border: 1px solid %10; border-radius: %12px; padding: 5px 8px; selection-background-color: %15; selection-color: %16; }
#lobbyRoot QLineEdit:focus, #lobbyRoot QComboBox:focus { border-color: %15; }
#lobbyRoot QComboBox QAbstractItemView { background: %20; color: %1; selection-background-color: %15; selection-color: %16; border: 1px solid %10; }
#lobbyRoot QListWidget, #lobbyRoot QListView, #lobbyRoot QTextBrowser, #lobbyRoot QScrollArea { background: transparent; border: none; color: %1; }
#lobbyRoot QListWidget::item { border-radius: %12px; padding: 2px; }
#lobbyRoot QListWidget::item:selected, #lobbyRoot QListView::item:selected { background: %8; color: %1; }
#lobbyRoot QListWidget::item:hover, #lobbyRoot QListView::item:hover { background: %13; }
#lobbyRoot QCheckBox { color: %1; background: transparent; }
#lobbyRoot QScrollBar:vertical { background: transparent; width: 8px; margin: 2px; }
#lobbyRoot QScrollBar::handle:vertical { background: %10; border-radius: 3px; min-height: 24px; }
#lobbyRoot QScrollBar::handle:vertical:hover { background: %4; }
#lobbyRoot QScrollBar:horizontal { background: transparent; height: 8px; margin: 2px; }
#lobbyRoot QScrollBar::handle:horizontal { background: %10; border-radius: 3px; min-width: 24px; }
#lobbyRoot QScrollBar::add-line, #lobbyRoot QScrollBar::sub-line { width: 0px; height: 0px; }
#lobbyRoot QScrollBar::add-page, #lobbyRoot QScrollBar::sub-page { background: transparent; }
#lobbyRoot QToolTip { background: %20; color: %1; border: 1px solid %10; padding: 4px; }
#lobbyRoot QMenu { background: %20; color: %1; border: 1px solid %10; padding: 4px; }
#lobbyRoot QMenu::item { padding: 6px 20px 6px 12px; border-radius: 6px; }
#lobbyRoot QMenu::item:selected { background: %15; color: %16; }
#lobbyRoot QMenu::item:disabled { color: %4; }
#lobbyRoot QMenu::separator { height: 1px; background: %10; margin: 4px 6px; }
)")
                      .arg(T)                              // 1
                      .arg(px(13))                         // 2
                      .arg(font)                           // 3
                      .arg(M)                              // 4
                      .arg(px(30))                         // 5
                      .arg(px(16))                         // 6
                      .arg(px(11))                         // 7
                      .arg(AS)                             // 8
                      .arg(P)                              // 9
                      .arg(B)                              // 10
                      .arg(r)                              // 11
                      .arg(rs)                             // 12
                      .arg(H)                              // 13
                      .arg(I)                              // 14
                      .arg(A)                              // 15
                      .arg(onAccent)                       // 16
                      .arg(A2)                             // 17
                      .arg(launchBg)                       // 18
                      .arg(px(22))                         // 19
                      .arg(dark ? "#1b1926" : "#ffffff");  // 20

    if (solidPanels) {
        // Fully opaque side panels: scrolling a see-through list over the lobby background makes the
        // background appear to smear behind the moving text, and some GPU/compositor setups leave trails.
        const QString solid = (dark ? QColor(22, 21, 32) : QColor(250, 250, 253)).name();
        qss += QString("\n#lobbyRoot QFrame#lobbySidebar, #lobbyRoot QFrame#lobbyPartyPanel { background: %1; }\n").arg(solid);
    }

    if (platinum) {
        qss += QStringLiteral(R"(
#lobbyRoot QFrame#lobbySidebar, #lobbyRoot QFrame#lobbyPartyPanel { background: #0a0a0b; border: 1px solid #3a3d44; }
#lobbyRoot QFrame[lobbyCard="true"] { background: rgba(10,10,12,215); border: 1px solid #4a4e57; }
#lobbyRoot QLabel[lobbyRole="title"] { font-weight: 900; }
#lobbyRoot QLabel[lobbyRole="section"] { color: #9aa0ab; }
#lobbyRoot QPushButton[lobbyNav="true"] { border-radius: 0px; border-bottom: 2px solid transparent; }
#lobbyRoot QPushButton[lobbyNav="true"]:checked { background: transparent; color: #ffffff; border-bottom: 2px solid #ffffff; }
#lobbyRoot QPushButton#lobbyLaunchButton:hover { background: #ffffff; }
)");
    } else if (tungsten) {
        qss += QStringLiteral(R"(
#lobbyRoot QFrame#lobbySidebar, #lobbyRoot QFrame#lobbyPartyPanel { background: #0c1a3a; border: 1px solid #2c4f99; }
#lobbyRoot QFrame[lobbyCard="true"] { background: rgba(12,26,58,215); border: 1px solid #3a62b0; }
#lobbyRoot QLabel[lobbyRole="section"] { color: #8fa9de; }
#lobbyRoot QPushButton[lobbyNav="true"]:checked { background: #2c4f99; color: #ffffff; }
#lobbyRoot QPushButton#lobbyLaunchButton:hover { background: #7aa0ea; }
)");
    }

    if (!customQssPath.isEmpty()) {
        QFile f(customQssPath);
        if (f.open(QIODevice::ReadOnly))
            qss += '\n' + QString::fromUtf8(f.readAll());
    }
    return qss;
}
