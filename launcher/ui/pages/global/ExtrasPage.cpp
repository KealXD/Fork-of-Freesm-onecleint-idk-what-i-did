// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Freesm Launcher - Minecraft Launcher
 *  Extras: client badges, name colours and premium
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

#include "ExtrasPage.h"

#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QElapsedTimer>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QStandardItemModel>
#include <QTimer>
#include <QVBoxLayout>

#include <array>
#include <memory>

#include "Application.h"
#include "brthrhd/NameColours.h"
#include "party/PartyClient.h"
#include "settings/SettingsObject.h"

namespace {
/** Your name as others see it over your head in game. */
class NameTagPreview : public QWidget {
   public:
    explicit NameTagPreview(QWidget* parent) : QWidget(parent)
    {
        setFixedHeight(84);
        m_clock.start();
        m_timer.setInterval(50);
        connect(&m_timer, &QTimer::timeout, this, qOverload<>(&QWidget::update));
    }
    void show(const QString& name, const QString& badge, const NameColours::Look& look)
    {
        m_name = name;
        m_badge = badge;
        m_look = look;
        run();
        update();
    }

   protected:
    void showEvent(QShowEvent*) override { run(); }
    void hideEvent(QHideEvent*) override { m_timer.stop(); }
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
        QPainterPath round;
        round.addRoundedRect(QRectF(rect()), 6, 6);
        p.setClipPath(round);
        QLinearGradient sky(0, 0, 0, height());
        sky.setColorAt(0, QColor("#6f9fe8"));
        sky.setColorAt(1, QColor("#a9c8f5"));
        p.fillRect(rect(), sky);
        constexpr int kTag = 46, kBadge = 40, kPad = 6;
        QFont f = font();
        f.setPixelSize(24);
        f.setWeight(QFont::DemiBold);
        p.setFont(f);
        const int text = QFontMetrics(f).horizontalAdvance(m_name);
        const int badge = m_badge.isEmpty() ? 0 : kBadge + kPad;
        const QRect tag((width() - text - badge - 2 * kPad) / 2, (height() - kTag) / 2, text + badge + 2 * kPad, kTag);
        p.fillRect(tag, QColor(0, 0, 0, 90));
        if (badge) {
            const qreal dpr = devicePixelRatioF();
            // every size is drawn for itself, so take the nearest
            const int size = dpr <= 1 ? 40 : dpr <= 1.4 ? 56 : 128;
            const QPixmap picture(QString(":/brthrhd/cosmetics/textures/badge/%1_%2.png").arg(m_badge).arg(size));
            auto scaled = picture.scaled(QSize(kBadge, kBadge) * dpr, Qt::KeepAspectRatio, Qt::SmoothTransformation);
            scaled.setDevicePixelRatio(dpr);
            p.drawPixmap(tag.left() + kPad, tag.top() + (kTag - kBadge) / 2, scaled);
        }
        const auto colours = NameColours::letters(m_look, int(m_name.size()), m_clock.elapsed());
        const QFontMetricsF fm(f);
        const QPointF start(tag.left() + kPad + badge, tag.top() + (kTag + fm.ascent() - fm.descent()) / 2);
        for (int i = 0; i < m_name.size(); ++i) {
            const QPointF at = start + QPointF(fm.horizontalAdvance(m_name.left(i)), 0);
            p.setPen(QColor(colours[i].red() / 4, colours[i].green() / 4, colours[i].blue() / 4));  // the game's shadow
            p.drawText(at + QPointF(2, 2), m_name.mid(i, 1));
            p.setPen(colours[i]);
            p.drawText(at, m_name.mid(i, 1));
        }
    }

   private:
    void run()
    {
        if (m_look.moves && isVisible())
            m_timer.start();
        else
            m_timer.stop();
    }

    QString m_name, m_badge;
    NameColours::Look m_look;
    QElapsedTimer m_clock;
    QTimer m_timer;
};

/** A strip of the colours a look has. */
QIcon swatch(const NameColours::Look& look, const QSize& size, qreal dpr)
{
    QPixmap picture(size * dpr);
    picture.setDevicePixelRatio(dpr);
    picture.fill(Qt::transparent);
    QPainter p(&picture);
    p.setRenderHint(QPainter::Antialiasing);
    QLinearGradient g(0, 0, size.width(), 0);
    const auto colours = NameColours::letters({ look.rainbow, look.colours, false }, 13);
    for (int i = 0; i < colours.size(); ++i)
        g.setColorAt(i / double(colours.size() - 1), colours[i]);
    p.setPen(QPen(QColor(0, 0, 0, 110), 1));
    p.setBrush(g);
    p.drawRoundedRect(QRectF(QPointF(0, 0), size).adjusted(0.5, 0.5, -0.5, -0.5), 4, 4);
    p.end();
    QIcon icon(picture);
    icon.addPixmap(picture, QIcon::Disabled);
    return icon;
}

/** What the page has picked for the name; the colours are remembered while another effect is on. */
struct Paint {
    std::array<QColor, 3> colours{ QColor("#ff4d6d"), QColor("#ffd166"), QColor("#4dd0e1") };
    bool third = false;
    bool moves = false;
};
}  // namespace

ExtrasPage::ExtrasPage(QWidget* parent) : QWidget(parent)
{
    auto outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    auto scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    outer->addWidget(scroll);
    auto w = new QWidget(scroll);
    scroll->setWidget(w);
    auto v = new QVBoxLayout(w);
    auto party = APPLICATION->party();

    auto badges = new QGroupBox(tr("Name tag"), w);
    auto bf = new QFormLayout(badges);
    auto about = new QLabel(tr("Players on the BRTHRHD Client have a small badge next to their name in game, over their head and in the "
                               "player list. Others on the client see yours while you're playing (Fabric 1.21.11 and 26.x)."),
                            badges);
    about->setWordWrap(true);
    bf->addRow(about);
    m_show = new QCheckBox(tr("Show badges and name colours in game"), badges);
    m_show->setChecked(APPLICATION->settings()->get("BadgesShow").toBool());
    bf->addRow(m_show);
    auto preview = new NameTagPreview(badges);
    bf->addRow(preview);
    auto style = new QComboBox(badges);
    style->setIconSize(QSize(20, 20));
    style->addItem(QIcon(":/brthrhd/cosmetics/textures/badge/star_40.png"), tr("Star"), "star");
    style->addItem(QIcon(":/brthrhd/cosmetics/textures/badge/v_40.png"), QString(), "v");
    bf->addRow(tr("Your badge:"), style);
    auto stars = new QCheckBox(tr("Ring of stars around the V"), badges);
    bf->addRow(QString(), stars);

    auto effect = new QComboBox(badges);
    effect->addItem(tr("White"), "none");
    effect->addItem(tr("One colour"), "solid");
    effect->addItem(tr("Gradient"), "gradient");
    effect->addItem(tr("Rainbow"), "rainbow");
    bf->addRow(tr("Name colour:"), effect);
    auto colourRow = new QWidget(badges);
    auto cl = new QHBoxLayout(colourRow);
    cl->setContentsMargins(0, 0, 0, 0);
    std::array<QPushButton*, 3> colourButtons{};
    for (auto& b : colourButtons) {
        b = new QPushButton(colourRow);
        b->setAutoDefault(false);
        b->setIconSize(QSize(20, 20));
        b->setToolTip(tr("Pick a colour"));
        cl->addWidget(b);
    }
    auto third = new QPushButton(colourRow);
    third->setAutoDefault(false);
    cl->addWidget(third);
    cl->addStretch(1);
    bf->addRow(QString(), colourRow);
    auto moves = new QCheckBox(tr("Moving colours"), badges);
    bf->addRow(QString(), moves);
    auto presetRow = new QWidget(badges);
    auto prl = new QGridLayout(presetRow);
    prl->setContentsMargins(0, 0, 0, 0);
    struct Preset {
        QString name;
        const char* look;
    };
    const Preset presets[] = { { tr("Sunset"), "ff5e62-ff9966-ffd166" }, { tr("Ocean"), "36d1dc-5b86e5" },   { tr("Aurora"), "00f5a0-00d9f5-b388ff" },
                               { tr("Neon"), "ff2bd6-7a5cff-00e5ff" },   { tr("Gold"), "ffe08a-ffb300-fff3c4" }, { tr("Fire"), "ffe259-ff7b00-ff3d3d" },
                               { tr("Ice"), "ffffff-8fd3ff" },           { tr("Mint"), "a8ff78-78ffd6" } };
    QList<QPushButton*> presetButtons;
    for (const auto& preset : presets) {
        auto b = new QPushButton(presetRow);
        b->setAutoDefault(false);
        b->setProperty("look", QString(preset.look));
        b->setIconSize(QSize(44, 18));
        b->setIcon(swatch(NameColours::parse(preset.look), b->iconSize(), w->devicePixelRatioF()));
        b->setToolTip(preset.name);
        b->setAccessibleName(preset.name);
        prl->addWidget(b, int(presetButtons.size()) / 4, int(presetButtons.size()) % 4);
        presetButtons << b;
    }
    prl->setColumnStretch(4, 1);
    bf->addRow(tr("Ready-made:"), presetRow);

    auto note = new QLabel(badges);
    note->setWordWrap(true);
    bf->addRow(QString(), note);
    v->addWidget(badges);

    auto premium = new QGroupBox(tr("Premium"), w);
    auto pl = new QVBoxLayout(premium);
    auto premiumAbout = new QLabel(tr("An activation code unlocks the V badge and name colours for the account you're signed in with."), premium);
    premiumAbout->setWordWrap(true);
    pl->addWidget(premiumAbout);
    auto row = new QHBoxLayout();
    auto code = new QLineEdit(premium);
    code->setPlaceholderText(tr("Activation code"));
    code->setMaxLength(64);
    auto activate = new QPushButton(tr("Activate"), premium);
    activate->setAutoDefault(false);
    row->addWidget(code, 1);
    row->addWidget(activate);
    pl->addLayout(row);
    auto result = new QLabel(premium);
    result->setWordWrap(true);
    pl->addWidget(result);
    v->addWidget(premium);
    v->addStretch(1);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

    // the badge is kept with your account on the party server, so these are saved there straight away
    auto paint = std::make_shared<Paint>();
    auto refresh = [=] {
        const auto& b = party->badge();
        const bool ready = party->cosmeticsSyncable() && b.known;
        QSignalBlocker b1(style), b2(stars), b3(effect), b4(moves);
        style->setItemText(1, b.premium ? tr("V") : tr("V (premium)"));
        if (auto model = qobject_cast<QStandardItemModel*>(style->model()))
            model->item(1)->setEnabled(b.premium);
        style->setCurrentIndex(b.style == "v" ? 1 : 0);
        style->setEnabled(ready);
        stars->setChecked(b.stars);
        stars->setEnabled(ready && b.style == "v");
        const auto look = NameColours::parse(b.nametag);
        for (int i = 0; i < look.colours.size(); ++i)
            paint->colours[i] = look.colours[i];
        if (look.colours.size() > 1)
            paint->third = look.colours.size() == 3;
        if (look.rainbow || look.colours.size() > 1)
            paint->moves = look.moves;
        effect->setItemText(0, b.premium ? tr("White") : tr("White (colours need premium)"));
        effect->setCurrentIndex(look.rainbow ? 3 : int(qMin(look.colours.size(), 2)));
        const bool colourable = ready && b.premium;
        effect->setEnabled(colourable);
        colourRow->setVisible(!look.colours.isEmpty());
        colourRow->setEnabled(colourable);
        for (int i = 0; i < 3; ++i) {
            colourButtons[i]->setVisible(i < look.colours.size());
            colourButtons[i]->setText(paint->colours[i].name().toUpper());
            colourButtons[i]->setIcon(swatch({ false, { paint->colours[i] }, false }, colourButtons[i]->iconSize(), w->devicePixelRatioF()));
        }
        third->setVisible(look.colours.size() > 1);
        third->setText(paint->third ? QStringLiteral("\u2212") : QStringLiteral("+"));
        third->setToolTip(paint->third ? tr("Remove the third colour") : tr("Add a third colour"));
        third->setAccessibleName(third->toolTip());
        moves->setVisible(look.rainbow || look.colours.size() > 1);
        moves->setChecked(paint->moves);
        moves->setEnabled(colourable);
        presetRow->setEnabled(colourable);
        bf->setRowVisible(presetRow, b.premium);
        scroll->setMinimumWidth(w->minimumSizeHint().width() + scroll->verticalScrollBar()->sizeHint().width());
        const QString name = party->me().name;
        preview->show(name.isEmpty() ? tr("You") : name, b.picture(), look);
        note->setText(!party->isConnected()             ? tr("Connect to the party server (Party && friends) to have a badge.").replace("&&", "&")
                      : !b.known                         ? tr("This party server doesn't have badges yet.")
                      : !party->cosmeticsSyncable()      ? tr("Badges need a Microsoft or Ely.by account.")
                                                         : b.premium ? tr("Saved with your account straight away. Very dark colours are made lighter, so your name can be read.")
                                                                   : tr("Saved with your account straight away."));
        code->setVisible(!b.premium);
        activate->setVisible(!b.premium);
        activate->setEnabled(ready && !code->text().trimmed().isEmpty());
        code->setEnabled(ready);
        if (b.premium)
            result->setText(tr("✓ Premium is active on this account."));
    };
    auto save = [=] {
        NameColours::Look look;
        const QString kind = effect->currentData().toString();
        look.rainbow = kind == "rainbow";
        if (kind == "solid")
            look.colours = { paint->colours[0] };
        else if (kind == "gradient")
            look.colours = QList<QColor>(paint->colours.begin(), paint->colours.begin() + (paint->third ? 3 : 2));
        look.moves = paint->moves;
        party->setBadge(style->currentData().toString(), stars->isChecked(), look.toString(), [=, guard = QPointer<QWidget>(w)](bool ok, const QJsonObject&, const QString& error) {
            if (!guard)
                return;
            refresh();
            if (!ok)
                note->setText(tr("✗ Couldn't save: %1").arg(error));
        });
    };
    auto send = [=] {
        if (!activate->isEnabled())
            return;
        activate->setEnabled(false);
        result->setText(tr("Checking…"));
        party->activatePremium(code->text().trimmed(), [=, guard = QPointer<QWidget>(w)](bool ok, const QJsonObject&, const QString& error) {
            if (!guard)
                return;
            if (ok)
                code->clear();
            refresh();
            if (!ok)
                result->setText(tr("✗ %1").arg(error));
        });
    };
    connect(style, &QComboBox::currentIndexChanged, w, save);
    connect(stars, &QCheckBox::toggled, w, save);
    connect(effect, &QComboBox::currentIndexChanged, w, save);
    connect(moves, &QCheckBox::toggled, w, [=](bool on) {
        paint->moves = on;
        save();
    });
    connect(third, &QPushButton::clicked, w, [=] {
        paint->third = !paint->third;
        save();
    });
    for (int i = 0; i < 3; ++i) {
        connect(colourButtons[i], &QPushButton::clicked, w, [=] {
            const QColor picked = QColorDialog::getColor(paint->colours[i], w, tr("Name colour"));
            if (!picked.isValid())
                return;
            paint->colours[i] = picked;
            save();
        });
    }
    for (auto b : std::as_const(presetButtons)) {
        connect(b, &QPushButton::clicked, w, [=] {
            const auto look = NameColours::parse(b->property("look").toString());
            for (int i = 0; i < look.colours.size(); ++i)
                paint->colours[i] = look.colours[i];
            paint->third = look.colours.size() == 3;
            QSignalBlocker quiet(effect);
            effect->setCurrentIndex(2);
            save();
        });
    }
    connect(code, &QLineEdit::textChanged, w, [=] {
        result->clear();
        refresh();
    });
    connect(code, &QLineEdit::returnPressed, w, send);
    connect(activate, &QPushButton::clicked, w, send);
    connect(party, &PartyClient::badgeChanged, w, refresh);
    connect(party, &PartyClient::stateChanged, w, [=] {
        if (!party->isConnected())
            result->clear();
        refresh();
    });
    refresh();
}

QIcon ExtrasPage::icon() const
{
    return QIcon(":/brthrhd/cosmetics/textures/badge/star_128.png");
}

bool ExtrasPage::apply()
{
    if (m_show->isChecked() != APPLICATION->settings()->get("BadgesShow").toBool())
        APPLICATION->settings()->set("BadgesShow", m_show->isChecked());
    return true;
}
