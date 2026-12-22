// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  The lobby's Cosmetics tab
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

#include "CosmeticsPage.h"

#include <QCheckBox>
#include <QSignalBlocker>
#include <QComboBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QDateTime>
#include <QJsonObject>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include "Application.h"
#include "BaseInstance.h"
#include "brthrhd/CapeEditorDialog.h"
#include "minecraft/MinecraftInstance.h"
#include "party/PartyClient.h"
#include "party/PartyTypes.h"
#include "settings/SettingsObject.h"
#include "ui/lobby/LobbyUtils.h"
#include "ui/lobby/PlayerModelWidget.h"

namespace {

constexpr int kColumns = 5;
const QSize kIconSize(84, 100);
const QString kDrawTile = QStringLiteral("+draw");

QString key(Cosmetics::Slot slot, const QString& id)
{
    return QString::number(static_cast<int>(slot)) + ":" + id;
}

}  // namespace

CosmeticsPage::CosmeticsPage(PartyClient* party, QWidget* parent) : QWidget(parent), m_party(party)
{
    auto col = new QVBoxLayout(this);
    col->setContentsMargins(24, 16, 24, 16);
    col->setSpacing(10);

    auto head = new QHBoxLayout();
    auto titles = new QVBoxLayout();
    titles->setSpacing(2);
    titles->addWidget(LobbyUtils::label(tr("Cosmetics"), "title", this));
    auto intro = LobbyUtils::label(tr("Capes, hats, wings and cyberware you wear in game. Everyone with BRTHRHD Cosmetics sees them, and the "
                                      "launcher adds the mod to supported Fabric instances when they start."),
                                   "muted", this);
    intro->setWordWrap(true);
    titles->addWidget(intro);
    head->addLayout(titles, 1);
    m_extras = LobbyUtils::button(tr("Extras…"), this, "lobbyFlat");
    m_extras->setToolTip(tr("Add Emotecraft (emotes) and open-source Polyfrost mods (chat, HUD, nametags…) to the selected instance"));
    connect(m_extras, &QPushButton::clicked, this, &CosmeticsPage::extrasRequested);
    head->addWidget(m_extras, 0, Qt::AlignTop);
    col->addLayout(head);

    auto body = new QHBoxLayout();
    body->setSpacing(16);
    col->addLayout(body, 1);

    // left: live preview and switches
    auto left = new QVBoxLayout();
    left->setSpacing(8);
    m_preview = new PlayerModelWidget(this);
    m_preview->setMinimumSize(220, 320);
    m_preview->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
    m_preview->setToolTip(tr("Drag to turn"));
    left->addWidget(m_preview, 1);
    m_previewCaption = LobbyUtils::label(QString(), "muted", this);
    m_previewCaption->setAlignment(Qt::AlignHCenter);
    m_previewCaption->setWordWrap(true);
    m_previewCaption->setFixedWidth(220);
    left->addWidget(m_previewCaption);

    auto settings = APPLICATION->settings();
    m_inGame = new QCheckBox(tr("Wear cosmetics in game"), this);
    m_inGame->setToolTip(tr("Adds BRTHRHD Cosmetics to supported instances on launch. Off removes it again."));
    m_inGame->setChecked(settings->get("CosmeticsInGame").toBool());
    connect(m_inGame, &QCheckBox::toggled, this, [this](bool on) {
        APPLICATION->settings()->set("CosmeticsInGame", on);
        updateStatus();
    });
    left->addWidget(m_inGame);
    m_showOthers = new QCheckBox(tr("Show other players' cosmetics"), this);
    m_showOthers->setChecked(settings->get("CosmeticsShowOthers").toBool());
    connect(m_showOthers, &QCheckBox::toggled, this, [](bool on) {
        APPLICATION->settings()->set("CosmeticsShowOthers", on);
        Cosmetics::refreshRunningGames();
    });
    left->addWidget(m_showOthers);
    auto smear = new QCheckBox(tr("Sandevistan: afterimages when sprinting"), this);
    smear->setToolTip(tr("While you sprint in game wearing the Sandevistan, you leave a trail of glowing afterimages "
                         "(also for other players wearing it). Applies to running games straight away."));
    smear->setChecked(settings->get("CosmeticsSprintSmear").toBool());
    connect(smear, &QCheckBox::toggled, this, [](bool on) {
        APPLICATION->settings()->set("CosmeticsSprintSmear", on);
        Cosmetics::refreshRunningGames();
    });
    left->addWidget(smear);
    auto styleRow = new QHBoxLayout();
    styleRow->setContentsMargins(22, 0, 0, 0);
    auto styleLabel = LobbyUtils::label(tr("Style"), "muted", this);
    auto style = new QComboBox(this);
    style->addItem(tr("Classic (short trail)"), "classic");
    style->addItem(tr("Surge (long, bright trail)"), "surge");
    style->setToolTip(tr("Classic leaves a short, light trail that fades in under half a second. Surge leaves a "
                         "longer, denser and brighter trail whose afterimages hang in the air and swell as they fade. "
                         "Other players see your trail in the style you pick here."));
    style->setCurrentIndex(qMax(0, style->findData(settings->get("CosmeticsSmearStyle").toString())));
    connect(style, &QComboBox::currentIndexChanged, this, [style](int) {
        APPLICATION->settings()->set("CosmeticsSmearStyle", style->currentData().toString());
        if (auto party = APPLICATION->party())
            party->pushCosmetics();
        Cosmetics::refreshRunningGames();
    });
    styleRow->addWidget(styleLabel);
    styleRow->addWidget(style, 1);
    left->addLayout(styleRow);
    auto fastOnly = new QCheckBox(tr("Only when sprinting fast (Speed II)"), this);
    fastOnly->setToolTip(tr("Your afterimages only appear while you sprint with Speed II or faster, not on every "
                            "sprint. Other players see it the same way."));
    fastOnly->setChecked(settings->get("CosmeticsSmearFastOnly").toBool());
    connect(fastOnly, &QCheckBox::toggled, this, [](bool on) {
        APPLICATION->settings()->set("CosmeticsSmearFastOnly", on);
        if (auto party = APPLICATION->party())
            party->pushCosmetics();
        Cosmetics::refreshRunningGames();
    });
    auto fastRow = new QHBoxLayout();
    fastRow->setContentsMargins(22, 0, 0, 0);
    fastRow->addWidget(fastOnly);
    left->addLayout(fastRow);
    auto syncSmear = [smear, style, styleLabel, fastOnly] {
        style->setEnabled(smear->isChecked());
        styleLabel->setEnabled(smear->isChecked());
        fastOnly->setEnabled(smear->isChecked());
    };
    connect(smear, &QCheckBox::toggled, this, syncSmear);
    syncSmear();
    if (m_party)
        connect(m_party, &PartyClient::cosmeticsChangedInGame, this, [this, smear, style, fastOnly, syncSmear] {
            auto settings = APPLICATION->settings();
            const QSignalBlocker b1(smear), b2(style), b3(fastOnly), b4(m_showOthers);
            smear->setChecked(settings->get("CosmeticsSprintSmear").toBool());
            style->setCurrentIndex(qMax(0, style->findData(settings->get("CosmeticsSmearStyle").toString())));
            fastOnly->setChecked(settings->get("CosmeticsSmearFastOnly").toBool());
            syncSmear();
            refresh();
            emit selectionChanged();
        });
    m_sync = LobbyUtils::label(QString(), "muted", this);
    m_sync->setWordWrap(true);
    m_sync->setFixedWidth(220);
    left->addWidget(m_sync);
    m_instanceNote = LobbyUtils::label(QString(), "muted", this);
    m_instanceNote->setWordWrap(true);
    m_instanceNote->setFixedWidth(220);
    left->addWidget(m_instanceNote);
    m_gameStatus = LobbyUtils::label(QString(), "muted", this);
    m_gameStatus->setWordWrap(true);
    m_gameStatus->setFixedWidth(220);
    m_gameStatus->setTextInteractionFlags(Qt::TextSelectableByMouse);
    left->addWidget(m_gameStatus);
    body->addLayout(left);

    // right: a grid of tiles per slot
    auto scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setStyleSheet("QScrollArea, QScrollArea > QWidget > QWidget { background: transparent; }");
    auto host = new QWidget();
    auto hostCol = new QVBoxLayout(host);
    hostCol->setContentsMargins(0, 0, 6, 0);
    hostCol->setSpacing(8);
    for (auto slot : Cosmetics::kSlots) {
        hostCol->addWidget(LobbyUtils::label(Cosmetics::slotName(slot), "subtitle", host));
        auto grid = new QGridLayout();
        grid->setSpacing(8);
        grid->setColumnStretch(kColumns, 1);
        m_grids.insert(static_cast<int>(slot), grid);
        m_tileHost = host;
        hostCol->addLayout(grid);
        hostCol->addSpacing(6);
        buildGrid(slot);
    }
    hostCol->addStretch(1);
    scroll->setWidget(host);
    body->addWidget(scroll, 1);

    if (m_party) {
        connect(m_party, &PartyClient::stateChanged, this, &CosmeticsPage::updateStatus);
        connect(m_party, &PartyClient::meChanged, this, &CosmeticsPage::updateStatus);
    }
    m_selection = Cosmetics::current();
    updateTiles();
    updatePreview();
    updateStatus();

    // the game writes its status file as it goes
    auto poll = new QTimer(this);
    poll->setInterval(4000);
    connect(poll, &QTimer::timeout, this, [this] {
        if (isVisible())
            m_gameStatus->setText(gameStatusText());
    });
    poll->start();
}

void CosmeticsPage::setLobbyStyle(const LobbyStyle& style)
{
    m_style = style;
    m_preview->setShadowColor(style.dark ? QColor(0, 0, 0, 110) : QColor(0, 0, 0, 60));
    const auto accent = style.accent.name();
    const auto border = style.border().name(QColor::HexArgb);
    const auto hover = style.hover().name(QColor::HexArgb);
    const auto panel = style.panel().name(QColor::HexArgb);
    setStyleSheet(QString("QToolButton#cosmeticTile { background: %1; border: 1px solid %2; border-radius: %5px; padding: 4px; }"
                          "QToolButton#cosmeticTile:hover { background: %3; }"
                          "QToolButton#cosmeticTile:checked { border: 2px solid %4; }"
                          "QToolButton#cosmeticTile:disabled { color: %6; }")
                      .arg(panel, border, hover, accent)
                      .arg(qMax(4, style.radius / 2))
                      .arg(style.mutedText().name()));
}

void CosmeticsPage::setInstance(BaseInstance* instance)
{
    m_instance = instance;
    updateStatus();
}

void CosmeticsPage::setSkin(const QImage& skin, bool slim)
{
    if (skin == m_skin && slim == m_slim)
        return;
    m_skin = skin;
    m_slim = slim;
    m_preview->setSkin(skin, slim);
    if (isVisible())
        renderIcons();
}

void CosmeticsPage::refresh()
{
    m_selection = Cosmetics::current();
    m_inGame->setChecked(APPLICATION->settings()->get("CosmeticsInGame").toBool());
    m_showOthers->setChecked(APPLICATION->settings()->get("CosmeticsShowOthers").toBool());
    renderIcons();
    updateTiles();
    updatePreview();
    updateStatus();
}

void CosmeticsPage::pick(Cosmetics::Slot slot, const QString& id)
{
    m_selection[slot] = id;
    Cosmetics::setCurrent(m_selection);
    m_selection = Cosmetics::current();
    updateTiles();
    updatePreview();
    updateStatus();
    emit selectionChanged();
}

void CosmeticsPage::buildGrid(Cosmetics::Slot slot)
{
    auto grid = m_grids.value(static_cast<int>(slot));
    for (int i = m_tiles.size() - 1; i >= 0; i--)
        if (m_tiles[i].slot == slot)
            delete m_tiles.takeAt(i).button;

    struct Entry {
        QString id;
        QString name;
    };
    QList<Entry> list{ { QString(), tr("None") } };
    if (slot == Cosmetics::Slot::Cape) {
        int n = 0;
        for (const auto& id : Cosmetics::customCapes())
            list << Entry{ id, tr("Your cape %1").arg(++n) };
        list << Entry{ kDrawTile, tr("Draw a cape") };
    }
    for (const auto& item : Cosmetics::items(slot))
        list << Entry{ item.id, item.name };

    for (int i = 0; i < list.size(); i++) {
        const auto& entry = list[i];
        auto b = new QToolButton(m_tileHost);
        b->setCheckable(entry.id != kDrawTile);
        b->setAutoExclusive(false);
        b->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
        b->setIconSize(kIconSize);
        b->setFixedSize(kIconSize.width() + 22, kIconSize.height() + 34);
        b->setCursor(Qt::PointingHandCursor);
        b->setObjectName("cosmeticTile");
        b->setText(entry.name);
        if (entry.id == kDrawTile) {
            b->setToolTip(tr("Draw your own cape or import a picture"));
            QPixmap plus(kIconSize);
            plus.fill(Qt::transparent);
            QPainter pp(&plus);
            pp.setRenderHint(QPainter::Antialiasing);
            QPen pen(palette().color(QPalette::WindowText), 4, Qt::SolidLine, Qt::RoundCap);
            pp.setPen(pen);
            const QPoint c(kIconSize.width() / 2, kIconSize.height() / 2);
            pp.drawLine(c - QPoint(14, 0), c + QPoint(14, 0));
            pp.drawLine(c - QPoint(0, 14), c + QPoint(0, 14));
            pp.end();
            b->setIcon(QIcon(plus));
            connect(b, &QToolButton::clicked, this, [this] { editCape(QString()); });
        } else {
            connect(b, &QToolButton::clicked, this, [this, slot, id = entry.id] { pick(slot, id); });
        }
        if (Cosmetics::isCustomCape(entry.id)) {
            b->setContextMenuPolicy(Qt::CustomContextMenu);
            connect(b, &QWidget::customContextMenuRequested, this, [this, b, id = entry.id](const QPoint& pos) {
                QMenu menu(this);
                menu.addAction(tr("Edit…"), this, [this, id] { editCape(id); });
                menu.addAction(tr("Delete"), this, [this, id] { deleteCape(id); });
                menu.exec(b->mapToGlobal(pos));
            });
        }
        grid->addWidget(b, i / kColumns, i % kColumns, Qt::AlignLeft);
        m_tiles << Tile{ slot, entry.id, b };
    }
}

void CosmeticsPage::editCape(const QString& id)
{
    CapeEditorDialog dialog(id, m_skin, m_slim, m_style, window());
    if (dialog.exec() != QDialog::Accepted || dialog.capeId().isEmpty())
        return;
    const QString newId = dialog.capeId();
    if (!id.isEmpty() && id != newId)
        Cosmetics::deleteCustomCape(id);
    buildGrid(Cosmetics::Slot::Cape);
    renderIcons();
    pick(Cosmetics::Slot::Cape, newId);
}

void CosmeticsPage::deleteCape(const QString& id)
{
    if (QMessageBox::question(window(), tr("Delete cape"), tr("Delete this cape? It can't be brought back.")) != QMessageBox::Yes)
        return;
    Cosmetics::deleteCustomCape(id);
    m_icons.remove(key(Cosmetics::Slot::Cape, id));
    emit selectionChanged();
    m_selection = Cosmetics::current();
    buildGrid(Cosmetics::Slot::Cape);
    renderIcons();
    updateTiles();
    updatePreview();
    updateStatus();
}

void CosmeticsPage::updateTiles()
{
    for (auto& t : m_tiles) {
        t.button->setChecked(m_selection[t.slot] == t.id);
        if (t.id == kDrawTile)
            continue;
        t.button->setToolTip(Cosmetics::isCustomCape(t.id) ? tr("Right-click to edit or delete") : QString());
        const auto icon = m_icons.value(key(t.slot, t.id));
        if (!icon.isNull())
            t.button->setIcon(QIcon(icon));
    }
}

void CosmeticsPage::updatePreview()
{
    m_preview->setCosmetics(m_selection.cape, m_selection.head, m_selection.back, m_selection.arms, m_selection.legs);
    QStringList worn;
    for (auto slot : Cosmetics::kSlots)
        for (const auto& item : Cosmetics::items(slot))
            if (item.id == m_selection[slot])
                worn << item.name;
    if (Cosmetics::isCustomCape(m_selection.cape))
        worn.prepend(tr("Your own cape"));
    m_previewCaption->setText(worn.isEmpty() ? tr("Wearing nothing") : worn.join(" · "));
}

void CosmeticsPage::updateStatus()
{
    if (!m_party || m_party->state() == PartyClient::State::NotConfigured)
        m_sync->setText(tr("Party server not set up: only you will see your cosmetics."));
    else if (!m_party->isConnected())
        m_sync->setText(tr("Offline: friends will see changes once the party server reconnects."));
    else if (!m_party->cosmeticsSyncable())
        m_sync->setText(tr("Only you see these: others see cosmetics of players signed in with a Microsoft or ely.by account."));
    else
        m_sync->setText(tr("✓ Synced: other players with the mod see what you wear."));

    QString note;
    if (!m_inGame->isChecked()) {
        note = tr("In-game cosmetics are off; the mod is taken out of instances on launch.");
    } else if (m_instance) {
        const auto info = PartyInstanceInfo::fromInstance(m_instance);
        const auto loader = info.loader.toLower();
        const bool fabricLike = loader.contains("fabric") || loader.contains("quilt");
        if (fabricLike && !Cosmetics::modJarFor(info.mcVersion).isEmpty())
            note = tr("✓ %1 is supported: cosmetics are added next time it starts.").arg(m_instance->name());
        else
            note = tr("%1 can't show cosmetics. Supported: %2.").arg(m_instance->name(), Cosmetics::supportedVersionsText());
    } else {
        note = tr("Supported: %1.").arg(Cosmetics::supportedVersionsText());
    }
    m_instanceNote->setText(note);
    m_gameStatus->setText(gameStatusText());
    m_extras->setEnabled(m_instance != nullptr);
}

void CosmeticsPage::renderIcons()
{
    if (m_skin.isNull())
        return;
    if (m_skin != m_iconSkin || m_slim != m_iconSlim)
        m_icons.clear();
    m_iconSkin = m_skin;
    m_iconSlim = m_slim;
    PlayerModelWidget model;
    model.setAttribute(Qt::WA_DontShowOnScreen);
    model.setAnimated(false);
    model.setShadowColor(QColor(0, 0, 0, 0));
    model.resize(kIconSize);
    model.setSkin(m_skin, m_slim);
    for (const auto& t : m_tiles) {
        if (t.id == kDrawTile || m_icons.contains(key(t.slot, t.id)))
            continue;
        QString cape, head, back, arms, legs;
        switch (t.slot) {
            case Cosmetics::Slot::Cape:
                cape = t.id;
                model.setView(158, 6, 1.45f, 15.0f);
                break;
            case Cosmetics::Slot::Head:
                head = t.id;
                model.setView(-30, 10, 1.7f, 34.0f);
                break;
            case Cosmetics::Slot::Back:
                back = t.id;
                model.setView(200, 8, 0.78f, 21.0f);
                break;
            case Cosmetics::Slot::Arms:
                arms = t.id;
                model.setView(-35, 6, 1.3f, 15.0f);
                break;
            case Cosmetics::Slot::Legs:
                legs = t.id;
                model.setView(150, 8, 1.3f, 9.0f);
                break;
        }
        model.setCosmetics(cape, head, back, arms, legs);
        const qreal dpr = devicePixelRatioF();
        QPixmap pix(kIconSize * dpr);
        pix.setDevicePixelRatio(dpr);
        pix.fill(Qt::transparent);
        model.render(&pix, QPoint(), QRegion(), QWidget::DrawChildren);
        m_icons.insert(key(t.slot, t.id), pix);
    }
}

QString CosmeticsPage::gameStatusText() const
{
    auto mc = dynamic_cast<MinecraftInstance*>(m_instance.data());
    if (!mc || !m_inGame->isChecked())
        return {};
    const auto info = PartyInstanceInfo::fromInstance(mc);
    const auto loader = info.loader.toLower();
    if (!(loader.contains("fabric") || loader.contains("quilt")) || Cosmetics::modJarFor(info.mcVersion).isEmpty())
        return {};
    const QJsonObject st = Cosmetics::lastGameStatus(mc);
    if (st.isEmpty())
        return tr("Last game: the mod hasn't run in %1 yet.").arg(mc->name());
    const auto when = [](qint64 ms) { return QDateTime::fromMSecsSinceEpoch(ms).toString(QLocale().dateTimeFormat(QLocale::ShortFormat)); };
    const QString error = st.value("error").toString();
    if (!error.isEmpty())
        return tr("Last game: cosmetics couldn't be drawn. %1").arg(error.left(300));
    const qint64 drawn = st.value("self_drawn").toInteger();
    const qint64 started = st.value("started").toInteger();
    QString text;
    if (drawn > 0)
        text = tr("Last game (%1): ✓ the mod drew your cosmetics.").arg(when(drawn));
    else if (st.value("joined").toInteger() > 0)
        text = tr("Last game (%1): the mod ran, but you weren't wearing anything it could draw. Press F5 in game to see yourself.")
                   .arg(when(started));
    else
        text = tr("Last game (%1): the mod loaded; join a world to see your cosmetics.").arg(when(started));
    const QString server = st.value("server_error").toString();
    if (!server.isEmpty())
        text += " " + tr("Couldn't reach the cosmetics server: %1").arg(server.left(160));
    return text;
}
