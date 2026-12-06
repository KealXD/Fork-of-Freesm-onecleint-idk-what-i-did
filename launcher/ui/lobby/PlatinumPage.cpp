// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  The "Special Access Protocols" lobby tab
 */

#include "PlatinumPage.h"

#include <QCheckBox>
#include <QHBoxLayout>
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

#include <array>

#include "Application.h"
#include "BaseInstance.h"
#include "brthrhd/ModConfigDialog.h"
#include "brthrhd/Platinum.h"
#include "brthrhd/ProtocolActivation.h"
#include "brthrhd/SkinStudioDialog.h"
#include "settings/SettingsObject.h"
#include "ui/lobby/LobbyUtils.h"

// ------------------------------------------------------------------------------------------------ badge

ProtocolBadge::ProtocolBadge(Kind kind, QWidget* parent) : QWidget(parent), m_kind(kind)
{
    setMinimumSize(160, 150);
    m_frame.setInterval(33);
    connect(&m_frame, &QTimer::timeout, this, QOverload<>::of(&QWidget::update));
    m_clock.start();
}

void ProtocolBadge::setState(State state)
{
    m_state = state;
    m_stateAt = m_clock.elapsed();
    update();
}

void ProtocolBadge::showEvent(QShowEvent*)
{
    m_frame.start();
}

void ProtocolBadge::hideEvent(QHideEvent*)
{
    m_frame.stop();
}

void ProtocolBadge::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const double t = m_clock.elapsed();
    const double since = t - m_stateAt;
    const bool cube = m_kind == Kind::Cube;
    const QRectF area(0, 0, width(), height() - 26);

    QColor glow = cube ? QColor(110, 150, 235) : QColor(220, 226, 236);
    if (m_state == State::Denied && since < 1400)
        glow = QColor(235, 40, 40);
    else if (m_state == State::Granted || m_state == State::Engaged)
        glow = cube ? QColor(150, 190, 255) : QColor(255, 255, 255);
    else if (m_state == State::Included)
        glow = QColor(200, 205, 215);

    if (cube)
        paintCube(p, area, glow, t, since);
    else
        paintChip(p, area, glow, t, since);

    // label under the badge
    QFont f = font();
    f.setPixelSize(11);
    f.setBold(true);
    f.setLetterSpacing(QFont::AbsoluteSpacing, 3);
    p.setFont(f);
    const QString id = cube ? QStringLiteral("TCP-74") : QStringLiteral("PCP-01");
    QString text = id + tr(" // LOCKED");
    QColor tc(170, 176, 188);
    if (m_state == State::Denied && since < 1400) {
        text = tr("ACCESS DENIED");
        tc = QColor(240, 70, 70);
    } else if (m_state == State::Granted) {
        text = tr("ACCESS GRANTED");
        tc = Qt::white;
    } else if (m_state == State::Engaged) {
        text = id + tr(" // ENGAGED");
        tc = Qt::white;
    } else if (m_state == State::Included) {
        text = id + tr(" // IN PLATINUM");
        tc = QColor(210, 214, 222);
    }
    p.setPen(tc);
    p.drawText(QRectF(0, height() - 22, width(), 20), Qt::AlignHCenter | Qt::AlignTop, text);
}

void ProtocolBadge::paintCube(QPainter& p, QRectF area, QColor glow, double t, double since)
{
    const QPointF c = area.center();
    const double size = qMin(area.width(), area.height()) * 0.27;
    const bool engaged = m_state == State::Engaged || m_state == State::Granted;
    const double pulse = 0.5 + 0.5 * qSin(t / 320.0);

    // halo
    QRadialGradient halo(c, size * 2.6);
    QColor h = glow;
    h.setAlphaF(m_state == State::Idle ? 0.12 + 0.08 * pulse : 0.25 + 0.15 * pulse);
    halo.setColorAt(0, h);
    h.setAlphaF(0);
    halo.setColorAt(1, h);
    p.fillRect(area, halo);

    // the seal floats behind the cube once engaged
    if (engaged || m_state == State::Included) {
        const auto seal = Platinum::emblem(int(size * 3.4), Platinum::Tier::Tungsten);
        p.setOpacity(m_state == State::Included ? 0.25 : 0.55);
        p.drawPixmap(QPointF(c.x() - seal.width() / 2.0, c.y() - seal.height() / 2.0), seal);
        p.setOpacity(1);
    }

    // rotating tungsten cube (orthographic projection)
    const double spin = (m_state == State::Granted && since < 1500) ? t / 160.0 : t / 1500.0;
    const double tilt = 0.52;
    struct V3 {
        double x, y, z;
    };
    auto rot = [&](V3 v) {
        const double ca = qCos(spin), sa = qSin(spin);
        V3 r{ v.x * ca + v.z * sa, v.y, -v.x * sa + v.z * ca };
        const double cb = qCos(tilt), sb = qSin(tilt);
        return V3{ r.x, r.y * cb - r.z * sb, r.y * sb + r.z * cb };
    };
    std::array<V3, 8> v;
    for (int i = 0; i < 8; ++i)
        v[i] = rot({ (i & 1) ? 1.0 : -1.0, (i & 2) ? 1.0 : -1.0, (i & 4) ? 1.0 : -1.0 });
    const int faces[6][4] = { { 0, 1, 3, 2 }, { 4, 6, 7, 5 }, { 0, 4, 5, 1 }, { 2, 3, 7, 6 }, { 0, 2, 6, 4 }, { 1, 5, 7, 3 } };
    const V3 normals[6] = { { 0, 0, -1 }, { 0, 0, 1 }, { 0, -1, 0 }, { 0, 1, 0 }, { -1, 0, 0 }, { 1, 0, 0 } };
    for (int f = 0; f < 6; ++f) {
        const V3 n = rot(normals[f]);
        if (n.z > 0)  // facing away (screen z points into the screen)
            continue;
        QPolygonF poly;
        for (int k = 0; k < 4; ++k)
            poly << QPointF(c.x() + v[faces[f][k]].x * size, c.y() + v[faces[f][k]].y * size);
        const double light = qBound(0.0, -n.z * 0.6 + (-n.y) * 0.35 + 0.25, 1.0);
        QLinearGradient g(poly.boundingRect().topLeft(), poly.boundingRect().bottomRight());
        const int base = int(70 + 120 * light);
        g.setColorAt(0, QColor(base + 30, base + 38, qMin(255, base + 60)));
        g.setColorAt(1, QColor(base - 25, base - 18, base + 5));
        p.setBrush(g);
        QColor edge = glow;
        edge.setAlpha(engaged ? 230 : 140);
        p.setPen(QPen(edge, engaged ? 1.8 : 1.2));
        p.drawPolygon(poly);
        // engraved "W" (tungsten) on the front-most face
        if (n.z < -0.75) {
            QFont wf = font();
            wf.setPixelSize(int(size * 0.9));
            wf.setWeight(QFont::Black);
            p.setFont(wf);
            QColor wc = glow;
            wc.setAlpha(int(110 + 110 * pulse));
            p.setPen(wc);
            p.drawText(poly.boundingRect(), Qt::AlignCenter, "W");
        }
    }

    // scan line while locked
    if (m_state == State::Idle || m_state == State::Denied) {
        const double k = std::fmod(t / 1800.0, 1.0);
        const double y = c.y() - size * 1.6 + size * 3.2 * k;
        QColor sc = glow;
        sc.setAlpha(110);
        p.setPen(QPen(sc, 1));
        p.drawLine(QPointF(c.x() - size * 1.8, y), QPointF(c.x() + size * 1.8, y));
    }

    // granted: expanding rings
    if (m_state == State::Granted && since < 1200) {
        for (int i = 0; i < 3; ++i) {
            const double k = qBound(0.0, (since - i * 180) / 900.0, 1.0);
            if (k <= 0 || k >= 1)
                continue;
            p.setPen(QPen(QColor(170, 200, 255, int(220 * (1 - k))), 2.5 * (1 - k) + 0.5));
            p.setBrush(Qt::NoBrush);
            const double r = size * (1.2 + 2.2 * k);
            p.drawEllipse(c, r, r);
        }
    }
}

void ProtocolBadge::paintChip(QPainter& p, QRectF area, QColor glow, double t, double since)
{
    const double side = qMin(area.width(), area.height()) * 0.62;
    const QPointF c = area.center();
    const QRectF chip(c.x() - side / 2, c.y() - side / 2, side, side);

    const double pulse = 0.5 + 0.5 * qSin(t / (m_state == State::Engaged ? 500.0 : 300.0));

    // halo
    QRadialGradient halo(c, side);
    QColor h = glow;
    h.setAlphaF(m_state == State::Idle ? 0.10 + 0.08 * pulse : 0.22 + 0.15 * pulse);
    halo.setColorAt(0, h);
    h.setAlphaF(0);
    halo.setColorAt(1, h);
    p.fillRect(area, halo);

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
        const auto em = Platinum::emblem(int(die.width() * 0.9), Platinum::Tier::Platinum);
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

}

// ------------------------------------------------------------------------------------------------ page

PlatinumPage::PlatinumPage(QWidget* parent) : QWidget(parent)
{
    auto root = new QVBoxLayout(this);
    root->setContentsMargins(6, 4, 6, 4);
    root->setSpacing(10);

    auto title = LobbyUtils::label(tr("SPECIAL ACCESS PROTOCOLS"), "title", this);
    title->setAlignment(Qt::AlignHCenter);
    auto sub = LobbyUtils::label(tr("Restricted access."), "muted", this);
    sub->setAlignment(Qt::AlignHCenter);
    root->addWidget(title);
    root->addWidget(sub);

    auto row = new QHBoxLayout();
    row->setSpacing(12);
    row->addWidget(buildColumn(m_tungsten, false), 1);
    row->addWidget(buildColumn(m_platinum, true), 1);
    root->addLayout(row, 1);
    refresh();
}

QWidget* PlatinumPage::buildColumn(Column& c, bool platinum)
{
    auto card = LobbyUtils::card(this);
    auto col = new QVBoxLayout(card);
    col->setContentsMargins(16, 14, 16, 14);
    col->setSpacing(8);

    auto name = LobbyUtils::label(platinum ? tr("PLATINUM CHIP PROTOCOL") : tr("TUNGSTEN CUBE PROTOCOL"), "subtitle", card);
    name->setAlignment(Qt::AlignHCenter);
    col->addWidget(name);
    c.state = LobbyUtils::label(QString(), "muted", card);
    c.state->setAlignment(Qt::AlignHCenter);
    col->addWidget(c.state);

    c.badge = new ProtocolBadge(platinum ? ProtocolBadge::Kind::Chip : ProtocolBadge::Kind::Cube, card);
    c.badge->setMinimumHeight(200);
    col->addWidget(c.badge, 3);

    c.stack = new QStackedWidget(card);

    // 0: lock
    auto lock = new QWidget(c.stack);
    auto ll = new QVBoxLayout(lock);
    ll->setContentsMargins(0, 0, 0, 0);
    auto codeRow = new QHBoxLayout();
    c.code = new QLineEdit(lock);
    c.code->setEchoMode(QLineEdit::Password);
    c.code->setPlaceholderText(platinum ? tr("Access code") : tr("Passkey"));
    c.code->setAlignment(Qt::AlignHCenter);
    c.code->setMinimumWidth(140);
    c.engage = LobbyUtils::button(tr("ENGAGE"), lock, "lobbyAccent");
    codeRow->addWidget(c.code, 1);
    codeRow->addWidget(c.engage);
    ll->addLayout(codeRow);
    c.status = LobbyUtils::label(QString(), "muted", lock);
    c.status->setAlignment(Qt::AlignHCenter);
    c.status->setWordWrap(true);
    ll->addWidget(c.status);
    ll->addStretch(1);
    c.stack->addWidget(lock);
    connect(c.engage, &QPushButton::clicked, this, [this, platinum] { tryCode(platinum); });
    connect(c.code, &QLineEdit::returnPressed, this, [this, platinum] { tryCode(platinum); });

    // 1: tools
    auto tools = new QWidget(c.stack);
    auto tl = new QVBoxLayout(tools);
    tl->setContentsMargins(0, 0, 0, 0);
    tl->setSpacing(6);
    auto skins = LobbyUtils::button(tr("Open Skin Studio"), tools, "lobbyAccent");
    connect(skins, &QPushButton::clicked, this, &PlatinumPage::openSkinStudio);
    tl->addWidget(skins);
    if (platinum) {
        auto mods = LobbyUtils::button(tr("Open Mod Config Studio"), tools, "lobbyAccent");
        connect(mods, &QPushButton::clicked, this, &PlatinumPage::openModConfig);
        tl->addWidget(mods);
    }
    auto splash = new QCheckBox(tr("Play the loading screen at start-up"), tools);
    splash->setChecked(APPLICATION->settings()->get("BrthrhdSplash").toBool());
    connect(splash, &QCheckBox::toggled, this, [](bool on) { APPLICATION->settings()->set("BrthrhdSplash", on); });
    tl->addWidget(splash);
    auto off = LobbyUtils::button(tr("Disengage"), tools);
    connect(off, &QPushButton::clicked, this, [this, platinum] {
        const bool backToTungsten = platinum && APPLICATION->settings()->get("BrthrhdTungsten").toBool();
        const QString q = platinum ? (backToTungsten ? tr("Turn off the Platinum Chip Protocol? The client goes back to Tungsten.")
                                                     : tr("Turn off the Platinum Chip Protocol?"))
                                   : tr("Turn off the Tungsten Cube Protocol?");
        if (QMessageBox::question(this, tr("Disengage"), q) != QMessageBox::Yes)
            return;
        platinum ? Platinum::deactivate() : Platinum::deactivateTungsten();
        refresh();
    });
    tl->addWidget(off);
    tl->addStretch(1);
    c.stack->addWidget(tools);

    // 2: Tungsten is part of Platinum
    auto included = LobbyUtils::label(tr("Superseded by the Platinum Chip Protocol.\nEverything Tungsten had is included."), "muted", c.stack);
    included->setAlignment(Qt::AlignHCenter | Qt::AlignTop);
    included->setWordWrap(true);
    c.stack->addWidget(included);

    col->addWidget(c.stack, 2);
    return card;
}

void PlatinumPage::refresh()
{
    if (m_granting)
        return;
    const auto tier = Platinum::tier();
    // Tungsten column
    if (tier == Platinum::Tier::Platinum) {
        m_tungsten.stack->setCurrentIndex(2);
        m_tungsten.badge->setState(ProtocolBadge::State::Included);
        m_tungsten.state->setText(tr("Included in Platinum"));
    } else if (tier == Platinum::Tier::Tungsten) {
        m_tungsten.stack->setCurrentIndex(1);
        m_tungsten.badge->setState(ProtocolBadge::State::Engaged);
        m_tungsten.state->setText(tr("Engaged"));
    } else {
        m_tungsten.stack->setCurrentIndex(0);
        m_tungsten.badge->setState(ProtocolBadge::State::Idle);
        m_tungsten.state->setText(tr("Locked"));
    }
    // Platinum column
    if (tier == Platinum::Tier::Platinum) {
        m_platinum.stack->setCurrentIndex(1);
        m_platinum.badge->setState(ProtocolBadge::State::Engaged);
        m_platinum.state->setText(tr("Engaged"));
    } else {
        m_platinum.stack->setCurrentIndex(0);
        m_platinum.badge->setState(ProtocolBadge::State::Idle);
        m_platinum.state->setText(tier == Platinum::Tier::Tungsten ? tr("Locked: upgrade available") : tr("Locked"));
    }
    for (Column* c : { &m_tungsten, &m_platinum }) {
        c->code->clear();
        c->status->clear();
        c->engage->setEnabled(true);
    }
    QWidget* focus = tier == Platinum::Tier::Standard ? m_tungsten.code : tier == Platinum::Tier::Tungsten ? m_platinum.code : nullptr;
    if (focus)
        QTimer::singleShot(0, focus, [focus] { focus->setFocus(); });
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

void PlatinumPage::tryCode(bool platinum)
{
    Column& c = platinum ? m_platinum : m_tungsten;
    const QString code = c.code->text();
    if (code.isEmpty() || m_granting)
        return;
    c.engage->setEnabled(false);
    c.status->setText(tr("Verifying…"));
    // short dramatic pause before the verdict
    QTimer::singleShot(650, this, [this, code, platinum] {
        Column& c = platinum ? m_platinum : m_tungsten;
        c.engage->setEnabled(true);
        const bool ok = platinum ? Platinum::checkCode(code) : Platinum::checkTungstenCode(code);
        if (!ok) {
            ++c.attempts;
            c.badge->setState(ProtocolBadge::State::Denied);
            c.status->setText(c.attempts >= 3 ? tr("Access denied. The Brotherhood is watching.") : tr("Access denied."));
            c.code->selectAll();
            shake(c.code);
            return;
        }
        c.attempts = 0;
        m_granting = true;
        c.badge->setState(ProtocolBadge::State::Granted);
        c.status->setText(tr("Access granted."));

        ProtocolActivation::Mode mode = ProtocolActivation::Mode::Tungsten;
        if (platinum)
            mode = Platinum::tungstenActive() ? ProtocolActivation::Mode::Upgrade : ProtocolActivation::Mode::Platinum;
        // short beat on the badge, then the full sequence over the whole window
        QTimer::singleShot(1000, this, [this, code, platinum, mode] {
            ProtocolActivation::play(
                window(), mode,
                [code, platinum] { platinum ? Platinum::unlock(code) : Platinum::unlockTungsten(code); },
                [this, mode] {
                    m_granting = false;
                    refresh();
                    emit toast(mode == ProtocolActivation::Mode::Tungsten  ? tr("Tungsten Cube Protocol engaged")
                               : mode == ProtocolActivation::Mode::Upgrade ? tr("Upgraded to the Platinum Chip Protocol")
                                                                           : tr("Platinum Chip Protocol engaged"));
                });
        });
    });
}

void PlatinumPage::openSkinStudio()
{
    if (!Platinum::skinStudioUnlocked())
        return;
    SkinStudioDialog dlg(m_style, this);
    dlg.exec();
}

void PlatinumPage::openModConfig()
{
    if (!Platinum::active())
        return;
    if (!m_instance) {
        emit toast(tr("Select an instance in the lobby first"));
        return;
    }
    ModConfigDialog dlg(m_instance, m_style, this);
    dlg.exec();
}
