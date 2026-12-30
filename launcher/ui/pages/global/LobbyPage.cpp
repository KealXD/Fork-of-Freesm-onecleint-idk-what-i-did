// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Freesm Launcher - Minecraft Launcher
 *  Lobby view settings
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

#include "brthrhd/GpuCheck.h"
#include "brthrhd/LaunchSequence.h"
#include "LobbyPage.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QRadioButton>
#include <QColorDialog>
#include <QComboBox>
#include <QFileDialog>
#include <QFontDatabase>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPushButton>
#include <QScrollArea>
#include <QThread>
#include <QSlider>
#include <QSpinBox>
#include <QTabWidget>
#include <QVBoxLayout>

#include "Application.h"
#include "BuildConfig.h"
#include "ui/lobby/LobbyScenery.h"
#include "brthrhd/AutoUpdater.h"
#include "FileSystem.h"
#include "settings/SettingsObject.h"
#include "ui/lobby/LobbySettings.h"
#include "ui/lobby/LobbyUtils.h"

namespace {
SettingsObject* S()
{
    return APPLICATION->settings();
}

QWidget* scrollable(QWidget* content)
{
    auto scroll = new QScrollArea();
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidget(content);
    return scroll;
}
}  // namespace

LobbyPage::LobbyPage(QWidget* parent) : QWidget(parent)
{
    for (const auto& key : LobbySettings::keys())
        m_snapshot.insert(QString::fromLatin1(key.name), S()->get(QString::fromLatin1(key.name)));
    for (const char* key : { "BrthrhdLook", "BrthrhdSplash" })
        m_snapshot.insert(QString::fromLatin1(key), S()->get(QString::fromLatin1(key)));

    auto layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    auto intro = new QLabel(tr("Changes show up in the lobby straight away. Cancel puts everything back."), this);
    intro->setWordWrap(true);
    intro->setContentsMargins(6, 6, 6, 0);
    layout->addWidget(intro);
    auto tabs = new QTabWidget(this);
    tabs->addTab(scrollable(buildAppearance()), tr("Appearance"));
    tabs->addTab(scrollable(buildLayout()), tr("Layout"));
    tabs->addTab(scrollable(buildLaunching()), tr("Play button && servers"));
    tabs->addTab(scrollable(buildLaunchSequence()), tr("Launch sequence"));
    tabs->addTab(scrollable(buildParty()), tr("Party && friends"));
    tabs->addTab(scrollable(buildUpdates()), tr("Updates"));
    layout->addWidget(tabs);
    loadValues();
}

LobbyPage::~LobbyPage()
{
    if (m_applied)
        return;
    // cancelled: restore the values from when the page was opened
    for (auto it = m_snapshot.cbegin(); it != m_snapshot.cend(); ++it) {
        if (S()->get(it.key()) != it.value())
            S()->set(it.key(), it.value());
    }
}

bool LobbyPage::apply()
{
    if (m_partyUrl && m_partyUrl->text().trimmed() != S()->get("PartyServerUrl").toString())
        S()->set("PartyServerUrl", m_partyUrl->text().trimmed());
    m_applied = true;
    return true;
}

void LobbyPage::loadValues()
{
    for (const auto& load : m_loaders)
        load();
    refreshFeaturedList();
}

// ------------------------------------------------------------------------------------------------ binding helpers

QCheckBox* LobbyPage::check(const QString& text, const char* key)
{
    auto box = new QCheckBox(text);
    const QString k = QString::fromLatin1(key);
    m_loaders.append([box, k] {
        QSignalBlocker b(box);
        box->setChecked(S()->get(k).toBool());
    });
    connect(box, &QCheckBox::toggled, this, [k](bool on) { S()->set(k, on); });
    return box;
}

QComboBox* LobbyPage::combo(const QList<QPair<QString, QString>>& items, const char* key)
{
    auto box = new QComboBox();
    for (const auto& [label, value] : items)
        box->addItem(label, value);
    const QString k = QString::fromLatin1(key);
    m_loaders.append([box, k] {
        QSignalBlocker b(box);
        box->setCurrentIndex(qMax(0, box->findData(S()->get(k).toString())));
    });
    connect(box, &QComboBox::currentIndexChanged, this, [box, k] { S()->set(k, box->currentData().toString()); });
    return box;
}

QSlider* LobbyPage::slider(int min, int max, const char* key, QLabel* valueLabel, const QString& suffix)
{
    auto s = new QSlider(Qt::Horizontal);
    s->setRange(min, max);
    const QString k = QString::fromLatin1(key);
    m_loaders.append([s, k, valueLabel, suffix] {
        QSignalBlocker b(s);
        s->setValue(S()->get(k).toInt());
        valueLabel->setText(QString::number(s->value()) + suffix);
    });
    connect(s, &QSlider::valueChanged, this, [k, valueLabel, suffix](int v) {
        valueLabel->setText(QString::number(v) + suffix);
        S()->set(k, v);
    });
    return s;
}

void LobbyPage::setColorButton(QPushButton* button, const QString& color)
{
    const QColor c(color);
    button->setText(c.name());
    button->setStyleSheet(QString("QPushButton { background: %1; color: %2; border-radius: 4px; padding: 4px 14px; }")
                              .arg(c.name(), c.lightness() > 150 ? "#111" : "#fff"));
}

// ------------------------------------------------------------------------------------------------ tabs

QWidget* LobbyPage::buildUpdates()
{
    auto w = new QWidget(this);
    auto v = new QVBoxLayout(w);
    auto box = new QGroupBox(tr("BRTHRHD Client updates"), w);
    auto bl = new QVBoxLayout(box);
    auto autoCheck = check(tr("Check for updates automatically and ask before installing them"), "BrthrhdAutoUpdate");
    bl->addWidget(autoCheck);
    auto version = new QLabel(tr("You have %1 (build %2).").arg(BuildConfig.BRTHRHD_VERSION).arg(BuildConfig.BRTHRHD_BUILD), box);
    bl->addWidget(version);
    auto status = new QLabel(box);
    status->setWordWrap(true);
    bl->addWidget(status);
    auto checkButton = new QPushButton(tr("Check for updates now"), box);
    checkButton->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    bl->addWidget(checkButton);
    auto updater = APPLICATION->brthrhdUpdater();
    connect(updater, &AutoUpdater::statusChanged, status, &QLabel::setText);
    connect(checkButton, &QPushButton::clicked, updater, [updater] { updater->checkNow(true); });
    if (AutoUpdater::discontinued()) {
        autoCheck->setVisible(false);
        checkButton->setVisible(false);
        status->setText(tr("Discontinued. %1").arg(AutoUpdater::discontinuedText()));
    } else if (AutoUpdater::packageKind().isEmpty())
        status->setText(tr("This copy can only tell you about new versions. Install the Flatpak (Linux) or the Windows "
                           "installer to get one-click updates."));
    v->addWidget(box);
    v->addStretch(1);
    return w;
}

QWidget* LobbyPage::buildAppearance()
{
    auto w = new QWidget();
    auto v = new QVBoxLayout(w);

    // the client's logo, loading screen and lobby colours
    auto lookBox = new QGroupBox(tr("Client look"), w);
    auto lf = new QFormLayout(lookBox);
    lf->addRow(tr("Look:"), combo({ { tr("Standard (red star)"), "standard" },
                                    { tr("Tungsten (blue seal)"), "tungsten" },
                                    { tr("Platinum (V emblem)"), "platinum" } },
                                  "BrthrhdLook"));
    lf->addRow(check(tr("Play the loading screen at start-up"), "BrthrhdSplash"));
    v->addWidget(lookBox);

    // presets
    auto presetBox = new QGroupBox(tr("Theme presets"), w);
    auto pl = new QHBoxLayout(presetBox);
    m_preset = new QComboBox(presetBox);
    for (const auto& p : LobbySettings::builtinPresets())
        m_preset->addItem(p.name, p.id);
    auto applyPreset = new QPushButton(tr("Apply"), presetBox);
    auto importButton = new QPushButton(tr("Import…"), presetBox);
    auto exportButton = new QPushButton(tr("Export…"), presetBox);
    auto resetButton = new QPushButton(tr("Reset"), presetBox);
    pl->addWidget(m_preset, 1);
    pl->addWidget(applyPreset);
    pl->addWidget(importButton);
    pl->addWidget(exportButton);
    pl->addWidget(resetButton);
    v->addWidget(presetBox);
    connect(applyPreset, &QPushButton::clicked, this, [this] {
        for (const auto& p : LobbySettings::builtinPresets()) {
            if (p.id == m_preset->currentData().toString())
                LobbySettings::importAppearance(S(), p.values);
        }
        loadValues();
    });
    connect(resetButton, &QPushButton::clicked, this, [this] {
        LobbySettings::resetAppearance(S());
        loadValues();
    });
    connect(exportButton, &QPushButton::clicked, this, [this] {
        const auto path = QFileDialog::getSaveFileName(this, tr("Export lobby theme"), "lobby-theme.json", tr("Lobby theme (*.json)"));
        if (path.isEmpty())
            return;
        QJsonObject obj = LobbySettings::exportAppearance(S());
        obj.insert("format", "freesm-lobby-theme-1");
        try {
            FS::write(path, QJsonDocument(obj).toJson());
        } catch (const Exception& e) {
            QMessageBox::warning(this, tr("Export failed"), e.cause());
        }
    });
    connect(importButton, &QPushButton::clicked, this, [this] {
        const auto path = QFileDialog::getOpenFileName(this, tr("Import lobby theme"), QString(), tr("Lobby theme (*.json)"));
        if (path.isEmpty())
            return;
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) {
            QMessageBox::warning(this, tr("Import failed"), f.errorString());
            return;
        }
        const auto obj = QJsonDocument::fromJson(f.readAll()).object();
        if (LobbySettings::importAppearance(S(), obj) == 0)
            QMessageBox::warning(this, tr("Import failed"), tr("That file doesn't contain a lobby theme."));
        loadValues();
    });

    // colours
    auto colors = new QGroupBox(tr("Colours"), w);
    auto cf = new QFormLayout(colors);
    m_accent = new QPushButton(colors);
    m_loaders.append([this] { setColorButton(m_accent, S()->get("LobbyAccentColor").toString()); });
    connect(m_accent, &QPushButton::clicked, this, [this] {
        const auto c = QColorDialog::getColor(QColor(S()->get("LobbyAccentColor").toString()), this, tr("Accent colour"));
        if (c.isValid()) {
            S()->set("LobbyAccentColor", c.name());
            setColorButton(m_accent, c.name());
        }
    });
    cf->addRow(tr("Accent colour:"), m_accent);
    cf->addRow(tr("Colour scheme:"), combo({ { tr("Dark"), "dark" }, { tr("Light"), "light" } }, "LobbyColorScheme"));
    cf->addRow(tr("Play button style:"), combo({ { tr("Gradient"), "gradient" }, { tr("Filled"), "filled" }, { tr("Outline"), "outline" } },
                                               "LobbyLaunchButtonStyle"));
    v->addWidget(colors);

    // background
    auto bg = new QGroupBox(tr("Background"), w);
    auto bf = new QFormLayout(bg);
    QList<QPair<QString, QString>> backgrounds{ { tr("Blocky landscape (tinted with the accent)"), "procedural" } };
    for (const auto& id : LobbyScenery::ids())
        backgrounds.append({ tr("Scenery: %1").arg(LobbyScenery::title(id)), id });
    backgrounds.append({ { tr("Image file"), "image" },
                         { tr("Latest screenshot of the selected instance"), "instance" },
                         { tr("Current cat pack"), "cat" },
                         { tr("Solid colour"), "solid" } });
    auto backgroundBox = combo(backgrounds, "LobbyBackgroundMode");
    backgroundBox->setIconSize(QSize(48, 27));
    for (int i = 0; i < backgroundBox->count(); i++) {
        const auto id = backgroundBox->itemData(i).toString();
        if (LobbyScenery::isScenery(id))
            backgroundBox->setItemIcon(i, LobbyScenery::thumbnail(id, QSize(96, 54)));
    }
    bf->addRow(tr("Background:"), backgroundBox);
    auto imageRow = new QHBoxLayout();
    m_image = new QLineEdit(bg);
    m_image->setPlaceholderText(tr("Path to a PNG or JPG"));
    auto browse = new QPushButton(tr("Browse…"), bg);
    imageRow->addWidget(m_image, 1);
    imageRow->addWidget(browse);
    bf->addRow(tr("Image:"), imageRow);
    m_loaders.append([this] {
        QSignalBlocker b(m_image);
        m_image->setText(S()->get("LobbyBackgroundImage").toString());
    });
    connect(m_image, &QLineEdit::editingFinished, this, [this] { S()->set("LobbyBackgroundImage", m_image->text().trimmed()); });
    connect(browse, &QPushButton::clicked, this, [this] {
        const auto path =
            QFileDialog::getOpenFileName(this, tr("Background image"), QString(), tr("Images (*.png *.jpg *.jpeg *.webp *.bmp *.gif)"));
        if (path.isEmpty())
            return;
        m_image->setText(path);
        S()->set("LobbyBackgroundImage", path);
        S()->set("LobbyBackgroundMode", "image");
        loadValues();
    });
    bf->addRow(tr("Image fit:"), combo({ { tr("Fill (crop)"), "cover" },
                                         { tr("Fit inside"), "contain" },
                                         { tr("Stretch"), "stretch" },
                                         { tr("Tile"), "tile" },
                                         { tr("Centre"), "center" } },
                                       "LobbyBackgroundFit"));
    m_solid = new QPushButton(bg);
    m_loaders.append([this] { setColorButton(m_solid, S()->get("LobbySolidColor").toString()); });
    connect(m_solid, &QPushButton::clicked, this, [this] {
        const auto c = QColorDialog::getColor(QColor(S()->get("LobbySolidColor").toString()), this, tr("Background colour"));
        if (c.isValid()) {
            S()->set("LobbySolidColor", c.name());
            setColorButton(m_solid, c.name());
        }
    });
    bf->addRow(tr("Solid colour:"), m_solid);
    auto addSlider = [&](QFormLayout* form, const QString& label, int min, int max, const char* key, const QString& suffix) {
        auto row = new QHBoxLayout();
        auto value = new QLabel();
        value->setMinimumWidth(44);
        row->addWidget(slider(min, max, key, value, suffix), 1);
        row->addWidget(value);
        form->addRow(label, row);
    };
    addSlider(bf, tr("Darken:"), 0, 90, "LobbyBackgroundDim", "%");
    addSlider(bf, tr("Blur:"), 0, 40, "LobbyBackgroundBlur", " px");
    v->addWidget(bg);

    // panels & text
    auto panels = new QGroupBox(tr("Panels && text"), w);
    auto pf = new QFormLayout(panels);
    pf->addRow(check(tr("Solid side panels (recommended; smoother scrolling)"), "LobbySolidPanels"));
    addSlider(pf, tr("Panel opacity:"), 0, 100, "LobbyPanelOpacity", "%");
    addSlider(pf, tr("Corner roundness:"), 0, 28, "LobbyCornerRadius", " px");
    addSlider(pf, tr("Text size:"), 70, 160, "LobbyFontScale", "%");
    m_font = new QComboBox(panels);
    m_font->addItem(tr("Default"), QString());
    for (const auto& family : QFontDatabase::families())
        m_font->addItem(family, family);
    m_loaders.append([this] {
        QSignalBlocker b(m_font);
        m_font->setCurrentIndex(qMax(0, m_font->findData(S()->get("LobbyFontFamily").toString())));
    });
    connect(m_font, &QComboBox::currentIndexChanged, this, [this] { S()->set("LobbyFontFamily", m_font->currentData().toString()); });
    pf->addRow(tr("Font:"), m_font);
    v->addWidget(panels);

    // game performance (global defaults; instances can still override them in their own settings)
    auto perf = new QGroupBox(tr("Game performance"), w);
    auto perfLayout = new QVBoxLayout(perf);
    perfLayout->addWidget(check(tr("Performance Java settings (fewer random freezes, frame drops and ping spikes)"), "OptimizedJvmFlags"));
    {
        auto gcRow = new QHBoxLayout();
        gcRow->addWidget(new QLabel(tr("Memory cleanup (garbage collector):"), perf));
        gcRow->addWidget(combo({ { tr("Automatic (recommended)"), "auto" },
                                 { tr("Low-pause ZGC (Java 21+, needs spare CPU cores and RAM)"), "zgc" },
                                 { tr("Tuned G1"), "g1" } },
                               "BrthrhdGcMode"),
                         1);
        perfLayout->addLayout(gcRow);
        const bool bigCpu = QThread::idealThreadCount() >= 8;
        auto gcHint = new QLabel(bigCpu ? tr("On this PC, Automatic uses ZGC for Minecraft 1.20.5+ (Java 21) with at least 4 GB of memory: "
                                             "pauses under a millisecond instead of 20–45 ms. Older versions use tuned G1.")
                                        : tr("On this PC (%1 CPU threads), Automatic uses tuned G1: ZGC needs more spare cores to pay off. "
                                             "You can still pick ZGC if you have Minecraft 1.20.5+ and want the shortest pauses.")
                                              .arg(QThread::idealThreadCount()),
                                 perf);
        gcHint->setWordWrap(true);
        perfLayout->addWidget(gcHint);
    }
    perfLayout->addWidget(check(tr("With ZGC, reserve all of the game's memory at start (no mid-game hitches; starts a moment slower)"), "BrthrhdPreTouch"));
    perfLayout->addWidget(check(tr("Give the game priority over background programs"), "BrthrhdGamePriority"));
    if (APPLICATION->capabilities() & Application::SupportsGameMode)
        perfLayout->addWidget(check(tr("Use Feral GameMode while playing (Linux)"), "EnableFeralGamemode"));
    perfLayout->addWidget(check(tr("Close the launcher while the game is running (it always stays open while you're in a party)"), "CloseAfterLaunch"));
    auto gpuLabel = new QLabel(tr("Graphics card in use: %1").arg(GpuCheck::summary()), perf);
    gpuLabel->setWordWrap(true);
    gpuLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    perfLayout->addWidget(gpuLabel);
#ifdef Q_OS_LINUX
    perfLayout->addWidget(check(tr("Run the game on the dedicated graphics card (laptops with two GPUs)"), "UseDiscreteGpu"));
#endif
    auto perfHint = new QLabel(tr("Memory for the game: Settings → Java. 4–6 GB suits most modpacks; more is not faster."), perf);
    perfHint->setWordWrap(true);
    perfLayout->addWidget(perfHint);
    v->addWidget(perf);

    // custom QSS
    auto advanced = new QGroupBox(tr("Advanced"), w);
    auto af = new QVBoxLayout(advanced);
    auto qssHelp = new QLabel(tr("Load your own Qt stylesheet on top of the lobby. Widgets are named #lobbyRoot, #lobbySidebar, "
                                 "#lobbyPartyPanel and #lobbyLaunchButton; cards have the property lobbyCard=\"true\"."),
                              advanced);
    qssHelp->setWordWrap(true);
    auto qssRow = new QHBoxLayout();
    m_qss = new QLineEdit(advanced);
    m_qss->setPlaceholderText(tr("No custom stylesheet"));
    auto qssBrowse = new QPushButton(tr("Browse…"), advanced);
    auto qssClear = new QPushButton(tr("Clear"), advanced);
    qssRow->addWidget(m_qss, 1);
    qssRow->addWidget(qssBrowse);
    qssRow->addWidget(qssClear);
    af->addWidget(qssHelp);
    af->addLayout(qssRow);
    v->addWidget(advanced);
    m_loaders.append([this] {
        QSignalBlocker b(m_qss);
        m_qss->setText(S()->get("LobbyCustomQss").toString());
    });
    connect(m_qss, &QLineEdit::editingFinished, this, [this] { S()->set("LobbyCustomQss", m_qss->text().trimmed()); });
    connect(qssBrowse, &QPushButton::clicked, this, [this] {
        const auto path = QFileDialog::getOpenFileName(this, tr("Lobby stylesheet"), QString(), tr("Qt stylesheets (*.qss *.css)"));
        if (!path.isEmpty()) {
            m_qss->setText(path);
            S()->set("LobbyCustomQss", path);
        }
    });
    connect(qssClear, &QPushButton::clicked, this, [this] {
        m_qss->clear();
        S()->set("LobbyCustomQss", QString());
    });

    v->addStretch(1);
    return w;
}

QWidget* LobbyPage::buildLayout()
{
    auto w = new QWidget();
    auto v = new QVBoxLayout(w);

    auto general = new QGroupBox(tr("General"), w);
    auto gl = new QVBoxLayout(general);
    gl->addWidget(check(tr("Open the launcher in the lobby (otherwise the classic instance grid)"), "LobbyEnabled"));
    v->addWidget(general);

    auto sidebar = new QGroupBox(tr("Side menu"), w);
    auto sf = new QFormLayout(sidebar);
    sf->addRow(check(tr("Show the side menu"), "LobbySidebarVisible"));
    sf->addRow(check(tr("Compact (icons only)"), "LobbySidebarCompact"));
    sf->addRow(tr("Position:"), combo({ { tr("Left"), "left" }, { tr("Right"), "right" } }, "LobbySidebarPosition"));
    auto sectionsLabel = new QLabel(tr("Sections:"), sidebar);
    auto sectionsBox = new QWidget(sidebar);
    auto sectionsLayout = new QHBoxLayout(sectionsBox);
    sectionsLayout->setContentsMargins(0, 0, 0, 0);
    for (const auto& id : LobbySettings::sidebarSections()) {
        auto box = new QCheckBox(LobbySettings::sidebarSectionTitle(id), sectionsBox);
        sectionsLayout->addWidget(box);
        m_loaders.append([box, id] {
            QSignalBlocker b(box);
            box->setChecked(!S()->get("LobbySidebarHiddenSections").toString().split(',', Qt::SkipEmptyParts).contains(id));
        });
        connect(box, &QCheckBox::toggled, this, [id](bool on) {
            auto hidden = S()->get("LobbySidebarHiddenSections").toString().split(',', Qt::SkipEmptyParts);
            hidden.removeAll(id);
            if (!on)
                hidden.append(id);
            S()->set("LobbySidebarHiddenSections", hidden.join(','));
        });
    }
    sectionsLayout->addStretch(1);
    sf->addRow(sectionsLabel, sectionsBox);
    v->addWidget(sidebar);

    auto social = new QGroupBox(tr("Party panel"), w);
    auto pf = new QFormLayout(social);
    pf->addRow(check(tr("Show the party && friends panel"), "LobbyPartyPanelVisible"));
    pf->addRow(tr("Position:"), combo({ { tr("Right"), "right" }, { tr("Left"), "left" } }, "LobbyPartyPanelPosition"));
    v->addWidget(social);

    auto show = new QGroupBox(tr("Show in the lobby"), w);
    auto sl = new QVBoxLayout(show);
    sl->addWidget(check(tr("3D player model"), "LobbyShowPlayerModel"));
    sl->addWidget(check(tr("Animate the player model"), "LobbyAnimatePlayerModel"));
    sl->addWidget(check(tr("Show my party standing next to me"), "LobbyShowPartyInScene"));
    sl->addWidget(check(tr("Greeting"), "LobbyShowGreeting"));
    sl->addWidget(check(tr("Selected instance details"), "LobbyShowInstanceDetails"));
    sl->addWidget(check(tr("Quick play servers"), "LobbyShowQuickPlay"));
    sl->addWidget(check(tr("News headline"), "LobbyShowNews"));
    v->addWidget(show);

    v->addStretch(1);
    return w;
}

QWidget* LobbyPage::buildLaunching()
{
    auto w = new QWidget();
    auto v = new QVBoxLayout(w);

    auto play = new QGroupBox(tr("Play button"), w);
    auto pf = new QFormLayout(play);
    auto text = new QLineEdit(play);
    text->setPlaceholderText(tr("PLAY"));
    text->setMaxLength(24);
    m_loaders.append([text] {
        QSignalBlocker b(text);
        text->setText(S()->get("LobbyLaunchButtonText").toString());
    });
    connect(text, &QLineEdit::textChanged, this, [](const QString& t) { S()->set("LobbyLaunchButtonText", t); });
    pf->addRow(tr("Button text:"), text);
    pf->addRow(tr("When pressed:"),
               combo({ { tr("Ask which instance to launch"), "ask" }, { tr("Launch the selected instance right away"), "selected" } },
                     "LobbyLaunchBehavior"));
    v->addWidget(play);

    auto servers = new QGroupBox(tr("Favourite servers (Quick Play)"), w);
    auto sl = new QVBoxLayout(servers);
    m_featured = new QListWidget(servers);
    m_featured->setMinimumHeight(140);
    auto buttons = new QHBoxLayout();
    auto add = new QPushButton(tr("Add…"), servers);
    auto edit = new QPushButton(tr("Edit…"), servers);
    auto remove = new QPushButton(tr("Remove"), servers);
    auto clearRecent = new QPushButton(tr("Clear recent servers"), servers);
    buttons->addWidget(add);
    buttons->addWidget(edit);
    buttons->addWidget(remove);
    buttons->addStretch(1);
    buttons->addWidget(clearRecent);
    sl->addWidget(m_featured);
    sl->addLayout(buttons);
    v->addWidget(servers);

    auto askServer = [this](LobbyUtils::ServerEntry& entry) {
        bool ok = false;
        const auto name = QInputDialog::getText(this, tr("Favourite server"), tr("Name:"), QLineEdit::Normal, entry.name, &ok);
        if (!ok)
            return false;
        const auto address = QInputDialog::getText(this, tr("Favourite server"), tr("Address:"), QLineEdit::Normal, entry.address, &ok);
        if (!ok || address.trimmed().isEmpty())
            return false;
        entry.address = address.trimmed();
        entry.name = name.trimmed().isEmpty() ? entry.address : name.trimmed();
        return true;
    };
    connect(add, &QPushButton::clicked, this, [this, askServer] {
        LobbyUtils::ServerEntry e;
        if (!askServer(e))
            return;
        auto list = LobbyUtils::featuredServers();
        list.append(e);
        LobbyUtils::saveFeaturedServers(list);
        refreshFeaturedList();
    });
    connect(edit, &QPushButton::clicked, this, [this, askServer] {
        const int row = m_featured->currentRow();
        auto list = LobbyUtils::featuredServers();
        if (row < 0 || row >= list.size())
            return;
        if (!askServer(list[row]))
            return;
        LobbyUtils::saveFeaturedServers(list);
        refreshFeaturedList();
    });
    connect(remove, &QPushButton::clicked, this, [this] {
        const int row = m_featured->currentRow();
        auto list = LobbyUtils::featuredServers();
        if (row < 0 || row >= list.size())
            return;
        list.removeAt(row);
        LobbyUtils::saveFeaturedServers(list);
        refreshFeaturedList();
    });
    connect(clearRecent, &QPushButton::clicked, this, [] { S()->set("LobbyRecentServers", "[]"); });

    v->addStretch(1);
    return w;
}

void LobbyPage::refreshFeaturedList()
{
    if (!m_featured)
        return;
    m_featured->clear();
    for (const auto& s : LobbyUtils::featuredServers())
        m_featured->addItem(s.name == s.address ? s.address : QString("%1 — %2").arg(s.name, s.address));
}

QWidget* LobbyPage::buildLaunchSequence()
{
    auto w = new QWidget();
    auto v = new QVBoxLayout(w);
    auto about = new QLabel(tr("Pick the animation that covers the launcher while the game starts. It follows the real launch: "
                               "checks while the launcher signs in and downloads, a build-up while your mods load, and a finale "
                               "when the game window opens. It uses your edition's emblem and colours. Esc or a click skips it."),
                            w);
    about->setWordWrap(true);
    v->addWidget(about);

    auto group = new QButtonGroup(w);
    using Style = LaunchSequence::Style;
    for (Style style : { Style::Jet, Style::Cannon, Style::Elevator, Style::Strike }) {
        auto card = new QGroupBox(w);
        auto row = new QHBoxLayout(card);
        auto thumb = new QLabel(card);
        thumb->setPixmap(QPixmap::fromImage(LaunchSequence::thumbnail(style, QSize(288, 162))));
        thumb->setFixedSize(288, 162);
        row->addWidget(thumb);
        auto col = new QVBoxLayout();
        auto radio = new QRadioButton(LaunchSequence::styleName(style), card);
        QFont f = radio->font();
        f.setBold(true);
        f.setPointSizeF(f.pointSizeF() * 1.15);
        radio->setFont(f);
        radio->setProperty("styleKey", LaunchSequence::styleKey(style));
        group->addButton(radio);
        col->addWidget(radio);
        auto desc = new QLabel(LaunchSequence::styleDescription(style), card);
        desc->setWordWrap(true);
        col->addWidget(desc);
        col->addStretch(1);
        auto preview = new QPushButton(tr("Preview"), card);
        preview->setToolTip(tr("Play it now with a made-up launch"));
        connect(preview, &QPushButton::clicked, this, [this, style] { LaunchSequence::preview(window(), style); });
        auto buttons = new QHBoxLayout();
        buttons->addWidget(preview);
        buttons->addStretch(1);
        col->addLayout(buttons);
        row->addLayout(col, 1);
        v->addWidget(card);
    }
    auto other = new QGroupBox(tr("Other"), w);
    auto ol = new QVBoxLayout(other);
    auto random = new QRadioButton(tr("A different one each launch"), other);
    random->setProperty("styleKey", "random");
    auto off = new QRadioButton(tr("Off (no launch sequence)"), other);
    off->setProperty("styleKey", "off");
    group->addButton(random);
    group->addButton(off);
    ol->addWidget(random);
    ol->addWidget(off);
    v->addWidget(other);
    v->addStretch(1);

    m_loaders.append([group] {
        QString key = S()->get("BrthrhdLaunchStyle").toString();
        if (!S()->get("BrthrhdLaunchSequence").toBool())
            key = "off";
        for (auto b : group->buttons()) {
            QSignalBlocker blocker(b);
            b->setChecked(b->property("styleKey").toString() == key);
        }
    });
    connect(group, &QButtonGroup::buttonToggled, this, [](QAbstractButton* b, bool on) {
        if (!on)
            return;
        const QString key = b->property("styleKey").toString();
        S()->set("BrthrhdLaunchStyle", key);
        if (key != "off")
            S()->set("BrthrhdLaunchSequence", true);
    });
    return w;
}

QWidget* LobbyPage::buildParty()
{
    auto w = new QWidget();
    auto v = new QVBoxLayout(w);

    auto about = new QLabel(tr("Parties, friends, \"join friend\" and world sharing go through a small party server. "
                               "It checks who you are with your account's own login service (Ely.by or Microsoft) — your password "
                               "and tokens never reach it. Leave the address empty to use the BRTHRHD party server; "
                               "to host your own, see <i>party-server/README.md</i> in the launcher's source."),
                            w);
    about->setWordWrap(true);
    v->addWidget(about);

    auto server = new QGroupBox(tr("Party server"), w);
    auto sf = new QFormLayout(server);
    auto urlRow = new QHBoxLayout();
    m_partyUrl = new QLineEdit(server);
    m_partyUrl->setPlaceholderText(QString(BuildConfig.PARTY_SERVER_URL).isEmpty() ? tr("https://party.example.com")
                                                                                 : tr("Default: %1").arg(BuildConfig.PARTY_SERVER_URL));
    auto test = new QPushButton(tr("Test"), server);
    urlRow->addWidget(m_partyUrl, 1);
    urlRow->addWidget(test);
    sf->addRow(tr("Address:"), urlRow);
    m_partyTest = new QLabel(server);
    m_partyTest->setWordWrap(true);
    sf->addRow(QString(), m_partyTest);
    sf->addRow(check(tr("Connect automatically when the launcher starts"), "PartyAutoConnect"));
    m_loaders.append([this] {
        QSignalBlocker b(m_partyUrl);
        m_partyUrl->setText(S()->get("PartyServerUrl").toString());
    });
    connect(m_partyUrl, &QLineEdit::editingFinished, this, [this] {
        if (m_partyUrl->text().trimmed() != S()->get("PartyServerUrl").toString())
            S()->set("PartyServerUrl", m_partyUrl->text().trimmed());
    });
    connect(test, &QPushButton::clicked, this, &LobbyPage::testPartyServer);
    v->addWidget(server);

    auto privacy = new QGroupBox(tr("Privacy && joining"), w);
    auto pf = new QFormLayout(privacy);
    pf->addRow(check(tr("Show friends which server I'm on (party members always see it)"), "PartyShareServer"));
    pf->addRow(tr("Who can join my LAN world:"), combo({ { tr("Friends and party members"), "friends" },
                                                         { tr("Only party members"), "party" },
                                                         { tr("Nobody (don't share)"), "nobody" } },
                                                       "PartyWorldAccess"));
    auto lanHelp = new QLabel(tr("When you use “Open to LAN” in game, the launcher shares the world through the party server, so "
                                 "your party can join without port forwarding."),
                              privacy);
    lanHelp->setWordWrap(true);
    pf->addRow(lanHelp);
    pf->addRow(check(tr("Let friends connect straight to my LAN world (UPnP) for lower ping"), "PartyDirectWorlds"));
    auto directHelp = new QLabel(tr("Friends on your own network always connect directly. With this on, the launcher also asks your router "
                                    "(UPnP) to open the world's port, so friends elsewhere skip the relay too: their ping becomes the "
                                    "real distance between you instead of a detour through the party server. Friends allowed to join "
                                    "will see your internet address. If your router says no, the relay is used as before."),
                                 privacy);
    directHelp->setWordWrap(true);
    pf->addRow(directHelp);
    v->addWidget(privacy);

    auto follow = new QGroupBox(tr("Playing together"), w);
    auto ff = new QFormLayout(follow);
    ff->addRow(
        tr("When my party leader starts a game:"),
        combo({ { tr("Ask me"), "ask" }, { tr("Launch automatically (matching instance)"), "auto" }, { tr("Only notify me"), "ignore" } },
              "PartyFollowLeader"));
    ff->addRow(check(tr("Show pop-up notifications for invites, requests and joins"), "PartyShowToasts"));
    v->addWidget(follow);

    auto messages = new QGroupBox(tr("Friend messages"), w);
    auto mf = new QFormLayout(messages);
    mf->addRow(check(tr("Show a desktop notification when the launcher isn't in front"), "PartyMessageDesktop"));
    mf->addRow(check(tr("Show messages in game (Fabric 1.21.11 and 26.x, with BRTHRHD Cosmetics)"), "PartyMessageInGame"));
    v->addWidget(messages);

    v->addStretch(1);
    return w;
}

void LobbyPage::testPartyServer()
{
    auto text = m_partyUrl->text().trimmed();
    if (text.isEmpty())
        text = BuildConfig.PARTY_SERVER_URL;
    if (text.isEmpty()) {
        m_partyTest->setText(tr("Enter an address first."));
        return;
    }
    if (!text.contains("://"))
        text.prepend("https://");
    while (text.endsWith('/'))
        text.chop(1);
    QNetworkRequest request(QUrl(text + "/v1/info"));
    request.setHeader(QNetworkRequest::UserAgentHeader, APPLICATION->getUserAgent());
    request.setTransferTimeout(10000);
    m_partyTest->setText(tr("Testing…"));
    auto reply = APPLICATION->network()->get(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        const auto obj = QJsonDocument::fromJson(reply->readAll()).object();
        if (reply->error() != QNetworkReply::NoError || obj.value("service").toString() != "brthrhd-party") {
            m_partyTest->setText(tr("✗ Not a party server, or unreachable: %1").arg(reply->errorString()));
            return;
        }
        if (obj.value("version").toInt() < 2) {
            m_partyTest->setText(tr("✗ This party server is too old for this launcher. Update it from party-server/ in the source."));
            return;
        }
        QStringList providers;
        for (const auto& p : obj.value("providers").toArray())
            providers << p.toObject().value("name").toString();
        if (obj.value("allow_offline").toBool())
            providers << tr("offline accounts");
        m_partyTest->setText(tr("✓ %1 — accepts %2. Parties of up to %3.")
                                 .arg(obj.value("name").toString(), providers.join(", "))
                                 .arg(obj.value("max_party_size").toInt()));
    });
}
