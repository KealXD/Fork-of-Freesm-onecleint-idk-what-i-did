// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Freesm Launcher - Minecraft Launcher
 *  Extras: client badges and premium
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
#include <QComboBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QPushButton>
#include <QSignalBlocker>
#include <QStandardItemModel>
#include <QVBoxLayout>

#include "Application.h"
#include "party/PartyClient.h"
#include "settings/SettingsObject.h"

namespace {
/** Your name as others see it over your head in game. */
class NameTagPreview : public QWidget {
   public:
    explicit NameTagPreview(QWidget* parent) : QWidget(parent) { setFixedHeight(84); }
    void show(const QString& name, const QString& badge)
    {
        m_name = name;
        m_badge = badge;
        update();
    }

   protected:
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
        p.setPen(Qt::white);
        p.drawText(tag.adjusted(kPad + badge, 0, 0, 0), Qt::AlignVCenter | Qt::AlignLeft, m_name);
    }

   private:
    QString m_name, m_badge;
};
}  // namespace

ExtrasPage::ExtrasPage(QWidget* parent) : QWidget(parent)
{
    auto w = this;
    auto v = new QVBoxLayout(w);
    auto party = APPLICATION->party();

    auto badges = new QGroupBox(tr("Client badges"), w);
    auto bf = new QFormLayout(badges);
    auto about = new QLabel(tr("Players on the BRTHRHD Client have a small badge next to their name in game, over their head and in the "
                               "player list. Others on the client see yours while you're playing (Fabric 1.21.11 and 26.x)."),
                            badges);
    about->setWordWrap(true);
    bf->addRow(about);
    m_show = new QCheckBox(tr("Show badges next to names in game"), badges);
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
    auto note = new QLabel(badges);
    note->setWordWrap(true);
    bf->addRow(QString(), note);
    v->addWidget(badges);

    auto premium = new QGroupBox(tr("Premium"), w);
    auto pl = new QVBoxLayout(premium);
    auto premiumAbout = new QLabel(tr("An activation code unlocks the V badge for the account you're signed in with."), premium);
    premiumAbout->setWordWrap(true);
    pl->addWidget(premiumAbout);
    auto row = new QHBoxLayout();
    auto code = new QLineEdit(premium);
    code->setPlaceholderText("BRTHRHD-XXXX-XXXX-XXXX-XXXX");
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

    // the badge is kept with your account on the party server, so these are saved there straight away
    auto refresh = [=] {
        const auto& b = party->badge();
        const bool ready = party->cosmeticsSyncable() && b.known;
        QSignalBlocker b1(style), b2(stars);
        style->setItemText(1, b.premium ? tr("V") : tr("V (premium)"));
        if (auto model = qobject_cast<QStandardItemModel*>(style->model()))
            model->item(1)->setEnabled(b.premium);
        style->setCurrentIndex(b.style == "v" ? 1 : 0);
        style->setEnabled(ready);
        stars->setChecked(b.stars);
        stars->setEnabled(ready && b.style == "v");
        const QString name = party->me().name;
        preview->show(name.isEmpty() ? tr("You") : name, b.picture());
        note->setText(!party->isConnected()             ? tr("Connect to the party server (Party && friends) to have a badge.").replace("&&", "&")
                      : !b.known                         ? tr("This party server doesn't have badges yet.")
                      : !party->cosmeticsSyncable()      ? tr("Badges need a Microsoft or Ely.by account.")
                                                         : tr("Saved with your account straight away."));
        code->setVisible(!b.premium);
        activate->setVisible(!b.premium);
        activate->setEnabled(ready && !code->text().trimmed().isEmpty());
        code->setEnabled(ready);
        if (b.premium)
            result->setText(tr("✓ Premium is active on this account."));
    };
    auto save = [=] {
        party->setBadge(style->currentData().toString(), stars->isChecked(), [=, guard = QPointer<QWidget>(w)](bool ok, const QJsonObject&, const QString& error) {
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
