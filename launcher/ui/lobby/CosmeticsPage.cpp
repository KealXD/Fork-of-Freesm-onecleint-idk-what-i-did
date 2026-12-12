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
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QToolButton>
#include <QVBoxLayout>

#include "Application.h"
#include "BaseInstance.h"
#include "party/PartyClient.h"
#include "party/PartyTypes.h"
#include "settings/SettingsObject.h"
#include "ui/lobby/LobbyUtils.h"
#include "ui/lobby/PlayerModelWidget.h"

namespace {

constexpr int kColumns = 5;
const QSize kIconSize(84, 100);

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
    auto intro = LobbyUtils::label(tr("Capes, hats and wings you wear in game. Everyone with BRTHRHD Cosmetics sees them, and the "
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
    m_sync = LobbyUtils::label(QString(), "muted", this);
    m_sync->setWordWrap(true);
    m_sync->setFixedWidth(220);
    left->addWidget(m_sync);
    m_instanceNote = LobbyUtils::label(QString(), "muted", this);
    m_instanceNote->setWordWrap(true);
    m_instanceNote->setFixedWidth(220);
    left->addWidget(m_instanceNote);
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
    for (auto slot : { Cosmetics::Slot::Cape, Cosmetics::Slot::Head, Cosmetics::Slot::Back }) {
        hostCol->addWidget(LobbyUtils::label(Cosmetics::slotName(slot), "subtitle", host));
        auto grid = new QGridLayout();
        grid->setSpacing(8);
        QList<Cosmetics::Item> list{ Cosmetics::Item{ slot, QString(), tr("None") } };
        list += Cosmetics::items(slot);
        for (int i = 0; i < list.size(); i++) {
            const auto& item = list[i];
            auto b = new QToolButton(host);
            b->setCheckable(true);
            b->setAutoExclusive(false);
            b->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
            b->setIconSize(kIconSize);
            b->setFixedSize(kIconSize.width() + 22, kIconSize.height() + 34);
            b->setCursor(Qt::PointingHandCursor);
            b->setObjectName("cosmeticTile");
            b->setText(item.name);
            connect(b, &QToolButton::clicked, this, [this, slot, id = item.id] { pick(slot, id); });
            grid->addWidget(b, i / kColumns, i % kColumns, Qt::AlignLeft);
            m_tiles << Tile{ slot, item.id, b };
        }
        grid->setColumnStretch(kColumns, 1);
        hostCol->addLayout(grid);
        hostCol->addSpacing(6);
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
}

void CosmeticsPage::updateTiles()
{
    for (auto& t : m_tiles) {
        Cosmetics::Item item{ t.slot, t.id, t.button->text() };
        const bool locked = !t.id.isEmpty() && Cosmetics::isLocked(item);
        t.button->setEnabled(!locked);
        t.button->setChecked(m_selection[t.slot] == t.id);
        t.button->setToolTip(locked ? QString("🔒 ") + Cosmetics::lockReason(item) : QString());
        const auto icon = m_icons.value(key(t.slot, t.id));
        if (!icon.isNull())
            t.button->setIcon(QIcon(icon));
    }
}

void CosmeticsPage::updatePreview()
{
    m_preview->setCosmetics(m_selection.cape, m_selection.head, m_selection.back);
    QStringList worn;
    for (auto slot : { Cosmetics::Slot::Cape, Cosmetics::Slot::Head, Cosmetics::Slot::Back })
        for (const auto& item : Cosmetics::items(slot))
            if (item.id == m_selection[slot])
                worn << item.name;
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
    m_extras->setEnabled(m_instance != nullptr);
}

void CosmeticsPage::renderIcons()
{
    if (m_skin.isNull() || (m_skin == m_iconSkin && m_slim == m_iconSlim && !m_icons.isEmpty()))
        return;
    m_iconSkin = m_skin;
    m_iconSlim = m_slim;
    m_icons.clear();
    PlayerModelWidget model;
    model.setAttribute(Qt::WA_DontShowOnScreen);
    model.setAnimated(false);
    model.setShadowColor(QColor(0, 0, 0, 0));
    model.resize(kIconSize);
    model.setSkin(m_skin, m_slim);
    for (const auto& t : m_tiles) {
        QString cape, head, back;
        switch (t.slot) {
            case Cosmetics::Slot::Cape:
                cape = t.id;
                model.setView(158, 6, 1.45f, 15.0f);
                break;
            case Cosmetics::Slot::Head:
                head = t.id;
                model.setView(-30, 10, 2.3f, 32.0f);
                break;
            case Cosmetics::Slot::Back:
                back = t.id;
                model.setView(205, 8, 1.25f, 19.0f);
                break;
        }
        model.setCosmetics(cape, head, back);
        const qreal dpr = devicePixelRatioF();
        QPixmap pix(kIconSize * dpr);
        pix.setDevicePixelRatio(dpr);
        pix.fill(Qt::transparent);
        model.render(&pix, QPoint(), QRegion(), QWidget::DrawChildren);
        m_icons.insert(key(t.slot, t.id), pix);
    }
}
