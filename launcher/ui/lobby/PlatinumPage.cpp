// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  The "Platinum Chip Protocol" lobby tab
 */

#include "PlatinumPage.h"

#include <QCheckBox>
#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QPropertyAnimation>
#include <QPushButton>
#include <QSequentialAnimationGroup>
#include <QStackedWidget>
#include <QVBoxLayout>
#include <QtMath>

#include "Application.h"
#include "BaseInstance.h"
#include "brthrhd/ModConfigDialog.h"
#include "brthrhd/Platinum.h"
#include "brthrhd/SkinStudioDialog.h"
#include "settings/SettingsObject.h"
#include "ui/lobby/LobbyUtils.h"

// ------------------------------------------------------------------------------------------------ chip

PlatinumChip::PlatinumChip(QWidget* parent) : QWidget(parent)
{
    setMinimumSize(180, 180);
    m_frame.setInterval(33);
    connect(&m_frame, &QTimer::timeout, this, QOverload<>::of(&QWidget::update));
    m_clock.start();
}

void PlatinumChip::setState(State state)
{
    m_state = state;
    m_stateAt = m_clock.elapsed();
    update();
}

void PlatinumChip::showEvent(QShowEvent*)
{
    m_frame.start();
}

void PlatinumChip::hideEvent(QHideEvent*)
{
    m_frame.stop();
}

void PlatinumChip::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const double t = m_clock.elapsed();
    const double since = t - m_stateAt;
    const double side = qMin(width(), height()) * 0.62;
    const QPointF c(width() / 2.0, height() / 2.0);
    const QRectF chip(c.x() - side / 2, c.y() - side / 2, side, side);

    QColor glow(220, 226, 236);
    if (m_state == State::Denied && since < 1400)
        glow = QColor(235, 40, 40);
    else if (m_state == State::Granted || m_state == State::Engaged)
        glow = QColor(255, 255, 255);
    const double pulse = 0.5 + 0.5 * qSin(t / (m_state == State::Engaged ? 500.0 : 300.0));

    // halo
    QRadialGradient halo(c, side);
    QColor h = glow;
    h.setAlphaF(m_state == State::Idle ? 0.10 + 0.08 * pulse : 0.22 + 0.15 * pulse);
    halo.setColorAt(0, h);
    h.setAlphaF(0);
    halo.setColorAt(1, h);
    p.fillRect(rect(), halo);

    // pins
    p.setPen(QPen(QColor(150, 156, 168), 3, Qt::SolidLine, Qt::FlatCap));
    const int pins = 7;
    for (int i = 0; i < pins; ++i) {
        const double k = chip.left() + side * (i + 1) / (pins + 1.0);
        const double l = side * 0.12;
        p.drawLine(QPointF(k, chip.top()), QPointF(k, chip.top() - l));
        p.drawLine(QPointF(k, chip.bottom()), QPointF(k, chip.bottom() + l));
        const double v = chip.top() + side * (i + 1) / (pins + 1.0);
        p.drawLine(QPointF(chip.left(), v), QPointF(chip.left() - l, v));
        p.drawLine(QPointF(chip.right(), v), QPointF(chip.right() + l, v));
    }

    // body: brushed platinum
    QLinearGradient body(chip.topLeft(), chip.bottomRight());
    body.setColorAt(0, QColor(238, 241, 246));
    body.setColorAt(0.45, QColor(160, 166, 178));
    body.setColorAt(0.55, QColor(205, 210, 219));
    body.setColorAt(1, QColor(96, 101, 112));
    p.setPen(QPen(QColor(255, 255, 255, 180), 1.5));
    p.setBrush(body);
    p.drawRoundedRect(chip, side * 0.08, side * 0.08);

    // inner die
    const QRectF die = chip.adjusted(side * 0.18, side * 0.18, -side * 0.18, -side * 0.18);
    p.setPen(QPen(QColor(30, 32, 38), 1));
    p.setBrush(QColor(14, 15, 18));
    p.drawRoundedRect(die, 4, 4);

    // circuit traces on the die
    p.setPen(QPen(QColor(glow.red(), glow.green(), glow.blue(), 90), 1.2));
    for (int i = 1; i < 6; ++i) {
        const double y = die.top() + die.height() * i / 6.0;
        const double x1 = die.left() + die.width() * (0.1 + 0.12 * (i % 3));
        p.drawLine(QPointF(die.left() + 4, y), QPointF(x1, y));
        p.drawLine(QPointF(x1, y), QPointF(x1 + 10, y - 8));
        const double x2 = die.right() - die.width() * (0.1 + 0.1 * ((i + 1) % 3));
        p.drawLine(QPointF(die.right() - 4, y), QPointF(x2, y));
    }

    // core: the V emblem when engaged, otherwise a glowing star core
    if (m_state == State::Engaged || m_state == State::Granted) {
        const auto em = Platinum::emblem(int(die.width() * 0.9), true);
        p.drawPixmap(QPointF(c.x() - em.width() / 2.0, c.y() - em.height() / 2.0), em);
    } else {
        QRadialGradient core(c, die.width() * 0.32);
        QColor cc = glow;
        cc.setAlphaF(0.55 + 0.4 * pulse);
        core.setColorAt(0, cc);
        cc.setAlphaF(0);
        core.setColorAt(1, cc);
        p.setPen(Qt::NoPen);
        p.setBrush(core);
        p.drawEllipse(c, die.width() * 0.32, die.width() * 0.32);
        p.setBrush(glow);
        QPainterPath star;
        const double R = die.width() * 0.16, r = R * 0.42;
        for (int i = 0; i < 12; ++i) {
            const double a = -M_PI / 2 + i * M_PI / 6;
            const double rad = (i % 2 == 0) ? R : r;
            const QPointF pt(c.x() + qCos(a) * rad, c.y() + qSin(a) * rad);
            i == 0 ? star.moveTo(pt) : star.lineTo(pt);
        }
        star.closeSubpath();
        p.drawPath(star);
    }

    // scan line
    if (m_state == State::Idle || m_state == State::Denied) {
        const double k = std::fmod(t / 1600.0, 1.0);
        const double y = die.top() + die.height() * k;
        QLinearGradient scan(die.left(), y - 10, die.left(), y + 2);
        QColor sc = glow;
        sc.setAlpha(0);
        scan.setColorAt(0, sc);
        sc.setAlpha(150);
        scan.setColorAt(1, sc);
        p.fillRect(QRectF(die.left(), y - 10, die.width(), 12), scan);
    }

    // granted: expanding white rings
    if (m_state == State::Granted && since < 1200) {
        for (int i = 0; i < 3; ++i) {
            const double k = qBound(0.0, (since - i * 180) / 900.0, 1.0);
            if (k <= 0 || k >= 1)
                continue;
            p.setPen(QPen(QColor(255, 255, 255, int(220 * (1 - k))), 2.5 * (1 - k) + 0.5));
            p.setBrush(Qt::NoBrush);
            const double r = side * (0.4 + 0.9 * k);
            p.drawEllipse(c, r, r);
        }
    }

    // label under the chip
    QFont f = font();
    f.setPixelSize(11);
    f.setBold(true);
    f.setLetterSpacing(QFont::AbsoluteSpacing, 3);
    p.setFont(f);
    QString text = tr("PCP-01 // LOCKED");
    QColor tc(170, 176, 188);
    if (m_state == State::Denied && since < 1400) {
        text = tr("ACCESS DENIED");
        tc = QColor(240, 70, 70);
    } else if (m_state == State::Granted) {
        text = tr("ACCESS GRANTED");
        tc = Qt::white;
    } else if (m_state == State::Engaged) {
        text = tr("PCP-01 // ENGAGED");
        tc = Qt::white;
    }
    p.setPen(tc);
    const QRectF tr_(0, chip.bottom() + side * 0.16, width(), 20);
    p.drawText(tr_, Qt::AlignHCenter | Qt::AlignTop, text);
}

// ------------------------------------------------------------------------------------------------ page

PlatinumPage::PlatinumPage(QWidget* parent) : QWidget(parent)
{
    auto root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    m_stack = new QStackedWidget(this);
    m_stack->addWidget(buildLock());
    m_stack->addWidget(buildHub());
    root->addWidget(m_stack);
    refresh();
}

void PlatinumPage::refresh()
{
    if (m_granting)
        return;
    const bool on = Platinum::active();
    m_stack->setCurrentIndex(on ? 1 : 0);
    if (!on) {
        m_chip->setState(PlatinumChip::State::Idle);
        m_code->clear();
        m_status->clear();
        QTimer::singleShot(0, m_code, [this] { m_code->setFocus(); });
    }
}

QWidget* PlatinumPage::buildLock()
{
    auto w = new QWidget(this);
    auto col = new QVBoxLayout(w);
    col->setContentsMargins(20, 10, 20, 10);
    col->setSpacing(10);
    col->addStretch(1);

    auto title = LobbyUtils::label(tr("PLATINUM CHIP PROTOCOL"), "title", w);
    title->setAlignment(Qt::AlignHCenter);
    auto sub = LobbyUtils::label(tr("Restricted access. Insert the access code to engage the Platinum edition of the client."), "muted", w);
    sub->setAlignment(Qt::AlignHCenter);
    sub->setWordWrap(true);
    col->addWidget(title);
    col->addWidget(sub);

    m_chip = new PlatinumChip(w);
    m_chip->setMinimumHeight(240);
    col->addWidget(m_chip, 3);

    auto row = new QHBoxLayout();
    row->addStretch(1);
    m_code = new QLineEdit(w);
    m_code->setEchoMode(QLineEdit::Password);
    m_code->setPlaceholderText(tr("Access code"));
    m_code->setMinimumWidth(260);
    m_code->setAlignment(Qt::AlignHCenter);
    m_engage = LobbyUtils::button(tr("ENGAGE"), w, "lobbyAccent");
    m_engage->setMinimumWidth(110);
    row->addWidget(m_code);
    row->addWidget(m_engage);
    row->addStretch(1);
    col->addLayout(row);

    m_status = LobbyUtils::label(QString(), "muted", w);
    m_status->setAlignment(Qt::AlignHCenter);
    col->addWidget(m_status);

    auto perks = LobbyUtils::label(tr("Unlocks: Skin Studio  •  Mod Config Studio  •  Platinum interface  •  V loading screen"), "section", w);
    perks->setAlignment(Qt::AlignHCenter);
    perks->setWordWrap(true);
    col->addSpacing(8);
    col->addWidget(perks);
    col->addStretch(1);

    connect(m_engage, &QPushButton::clicked, this, &PlatinumPage::tryCode);
    connect(m_code, &QLineEdit::returnPressed, this, &PlatinumPage::tryCode);
    return w;
}

void PlatinumPage::shake(QWidget* target)
{
    const QPoint start = target->pos();
    auto group = new QSequentialAnimationGroup(target);
    for (int dx : { -14, 12, -9, 7, -4, 0 }) {
        auto a = new QPropertyAnimation(target, "pos", group);
        a->setDuration(45);
        a->setEndValue(start + QPoint(dx, 0));
        group->addAnimation(a);
    }
    group->start(QAbstractAnimation::DeleteWhenStopped);
}

void PlatinumPage::tryCode()
{
    const QString code = m_code->text();
    if (code.isEmpty())
        return;
    m_engage->setEnabled(false);
    m_status->setText(tr("Verifying…"));
    // short dramatic pause before the verdict
    QTimer::singleShot(650, this, [this, code] {
        m_engage->setEnabled(true);
        // check without applying yet, so the "granted" animation plays first
        if (!Platinum::unlock(code)) {
            ++m_attempts;
            m_chip->setState(PlatinumChip::State::Denied);
            m_status->setText(m_attempts >= 3 ? tr("Access denied. The Brotherhood is watching.") : tr("Access denied."));
            m_code->selectAll();
            shake(m_code);
            return;
        }
        // unlock() already switched the mode on; play the burst, then show the hub
        m_attempts = 0;
        m_granting = true;
        m_chip->setState(PlatinumChip::State::Granted);
        m_status->setText(tr("Access granted. Welcome, brother."));
        QTimer::singleShot(1500, this, [this] {
            m_granting = false;
            refresh();
            emit toast(tr("Platinum Chip Protocol engaged"));
        });
    });
}

QWidget* PlatinumPage::featureCard(const QString& title, const QString& text, const QString& button, std::function<void()> action)
{
    auto card = LobbyUtils::card(this);
    auto l = new QVBoxLayout(card);
    l->setContentsMargins(16, 14, 16, 14);
    l->setSpacing(6);
    l->addWidget(LobbyUtils::label(title, "subtitle", card));
    auto t = LobbyUtils::label(text, "muted", card);
    t->setWordWrap(true);
    l->addWidget(t, 1);
    if (!button.isEmpty()) {
        auto b = LobbyUtils::button(button, card, "lobbyAccent");
        connect(b, &QPushButton::clicked, this, action);
        l->addWidget(b, 0, Qt::AlignLeft);
    }
    return card;
}

QWidget* PlatinumPage::buildHub()
{
    auto w = new QWidget(this);
    auto col = new QVBoxLayout(w);
    col->setContentsMargins(6, 4, 6, 4);
    col->setSpacing(12);

    auto head = new QHBoxLayout();
    m_hubChip = new PlatinumChip(w);
    m_hubChip->setFixedSize(200, 160);
    m_hubChip->setState(PlatinumChip::State::Engaged);
    head->addWidget(m_hubChip);
    auto texts = new QVBoxLayout();
    texts->addStretch(1);
    texts->addWidget(LobbyUtils::label(tr("PROTOCOL ENGAGED"), "title", w));
    auto sub = LobbyUtils::label(tr("Platinum edition active. These tools are now unlocked."), "muted", w);
    sub->setWordWrap(true);
    texts->addWidget(sub);
    texts->addStretch(1);
    head->addLayout(texts, 1);
    col->addLayout(head);

    auto grid = new QGridLayout();
    grid->setSpacing(12);
    grid->addWidget(featureCard(tr("Skin Studio"),
                                tr("Pick, import and preview skins in 3D right in the launcher, copy any player's skin, and choose "
                                   "the skin your lobby shows."),
                                tr("Open Skin Studio"),
                                [this] {
                                    SkinStudioDialog dlg(m_style, this);
                                    dlg.exec();
                                }),
                    0, 0);
    grid->addWidget(featureCard(tr("Mod Config Studio"),
                                tr("Browse and edit every mod's config file of the selected instance: search, syntax colours, "
                                   "JSON check and automatic backups."),
                                tr("Open Mod Config Studio"),
                                [this] {
                                    if (!m_instance) {
                                        emit toast(tr("Select an instance in the lobby first"));
                                        return;
                                    }
                                    ModConfigDialog dlg(m_instance, m_style, this);
                                    dlg.exec();
                                }),
                    0, 1);

    auto look = LobbyUtils::card(w);
    auto ll = new QVBoxLayout(look);
    ll->setContentsMargins(16, 14, 16, 14);
    ll->addWidget(LobbyUtils::label(tr("Platinum interface"), "subtitle", look));
    auto lt = LobbyUtils::label(tr("Monochrome platinum lobby, V emblem logo and the Platinum loading screen."), "muted", look);
    lt->setWordWrap(true);
    ll->addWidget(lt);
    auto splash = new QCheckBox(tr("Play the loading screen at start-up"), look);
    splash->setChecked(APPLICATION->settings()->get("BrthrhdSplash").toBool());
    connect(splash, &QCheckBox::toggled, this, [](bool on) { APPLICATION->settings()->set("BrthrhdSplash", on); });
    ll->addWidget(splash);
    ll->addStretch(1);
    grid->addWidget(look, 1, 0);

    grid->addWidget(featureCard(tr("Disengage"), tr("Return to the standard edition. You can engage again with the access code."),
                                tr("Disengage protocol"),
                                [this] {
                                    if (QMessageBox::question(this, tr("Disengage"), tr("Turn off the Platinum Chip Protocol?")) !=
                                        QMessageBox::Yes)
                                        return;
                                    Platinum::deactivate();
                                    refresh();
                                }),
                    1, 1);
    col->addLayout(grid, 1);
    return w;
}
