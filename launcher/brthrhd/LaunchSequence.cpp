// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  Launch sequences that cover the launcher while the game boots
 *
 *  All of them follow the real launch in the same three stages: checks while the launcher prepares (logins,
 *  downloads), a build-up while the game loads its mods, and a finale when the game opens its window.
 *    Jet:      an engine seen from behind, nozzle petals around a turbine, afterburner on take-off.
 *    Cannon:   a captive star at the end of a tunnel of accelerator rings, which light up as it charges; fires.
 *    Elevator: a climber rides a tether from the planet up to a rotating ring station and docks.
 *    Strike:   seen from orbit, TNT drops onto a blocky target in rings as mods load; detonates when the game opens.
 *  The edition's emblem sits at the heart of each (tail cone, star core, station hub).
 */

#include "LaunchSequence.h"

#include <QConicalGradient>
#include <QEvent>
#include <QKeyEvent>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QRadialGradient>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QScreen>
#include <QSettings>
#include <QtMath>

#include <cmath>

#include "Application.h"
#include "BaseInstance.h"
#include "settings/SettingsObject.h"
#include "brthrhd/Platinum.h"
#include "launch/LaunchTask.h"
#include "launch/LogModel.h"
#include "party/PartyTypes.h"
#include "tasks/Task.h"

namespace {
constexpr int kTakeoff = 2300;  // ms from afterburner to the fade
constexpr int kAbortHold = 2600;
constexpr int kTypeStep = 210;  // ms between checklist lines
constexpr int kFinaleDelay = 900;  // strike: the blast plays before the emblem comes up

double clamp01(double v)
{
    return qBound(0.0, v, 1.0);
}
double easeOut(double t)
{
    t = clamp01(t);
    return 1 - std::pow(1 - t, 3);
}
double easeInOut(double t)
{
    t = clamp01(t);
    return t < 0.5 ? 4 * t * t * t : 1 - std::pow(-2 * t + 2, 3) / 2;
}
double lerp(double a, double b, double t)
{
    return a + (b - a) * t;
}
QColor mix(const QColor& a, const QColor& b, double t)
{
    t = clamp01(t);
    return QColor::fromRgbF(lerp(a.redF(), b.redF(), t), lerp(a.greenF(), b.greenF(), t), lerp(a.blueF(), b.blueF(), t),
                            lerp(a.alphaF(), b.alphaF(), t));
}
QColor alpha(QColor c, double a)
{
    c.setAlphaF(clamp01(a) * c.alphaF());
    return c;
}
QFont mono(double px, bool bold = false)
{
    QFont f(QStringLiteral("DejaVu Sans Mono"));
    f.setStyleHint(QFont::Monospace);
    f.setPixelSize(qMax(8, int(px)));
    f.setBold(bold);
    return f;
}
}  // namespace

QString LaunchSequence::styleKey(Style style)
{
    switch (style) {
        case Style::Cannon:
            return QStringLiteral("cannon");
        case Style::Elevator:
            return QStringLiteral("elevator");
        case Style::Strike:
            return QStringLiteral("strike");
        default:
            return QStringLiteral("jet");
    }
}

QString LaunchSequence::styleName(Style style)
{
    switch (style) {
        case Style::Cannon:
            return tr("Stellar Cannon");
        case Style::Elevator:
            return tr("Orbital Elevator");
        case Style::Strike:
            return tr("Orbital Strike");
        default:
            return tr("Jet Engine Start-up");
    }
}

QString LaunchSequence::styleDescription(Style style)
{
    switch (style) {
        case Style::Cannon:
            return tr("A captive star at the end of a tunnel of accelerator rings. The rings light up one by one as the cannon "
                      "charges while your mods load, and it fires when the game opens.");
        case Style::Elevator:
            return tr("A climber rides a space elevator tether from the planet up to a rotating ring station, and docks "
                      "when the game opens.");
        case Style::Strike:
            return tr("Seen from orbit: the strike platform locks onto a blocky landscape and drops TNT onto the target in "
                      "rings while your mods load, then sets it all off when the game opens.");
        default:
            return tr("A fighter jet engine start: pre-flight checklist, turbine spool-up with live gauges, then afterburner "
                      "and take-off when the game opens.");
    }
}

bool LaunchSequence::configuredStyle(Style& style)
{
    auto settings = APPLICATION->settings();
    if (!settings->get("BrthrhdLaunchSequence").toBool())
        return false;
    const QString key = settings->contains("BrthrhdLaunchStyle") ? settings->get("BrthrhdLaunchStyle").toString() : QStringLiteral("jet");
    if (key == "off")
        return false;
    if (key == "random") {
        style = Style(QRandomGenerator::global()->bounded(4));
        return true;
    }
    style = key == "cannon" ? Style::Cannon : key == "elevator" ? Style::Elevator : key == "strike" ? Style::Strike : Style::Jet;
    return true;
}

void LaunchSequence::play(QWidget* window, BaseInstance* instance, Task* controller, Style style)
{
    if (!window || !instance)
        return;
    auto seq = new LaunchSequence(window, instance, controller, style);
    seq->show();
    seq->raise();
    seq->setFocus();
}

void LaunchSequence::preview(QWidget* window, Style style)
{
    if (!window)
        return;
    // its own big window on top of the settings dialog (a child window, so it still gets keys and clicks)
    auto seq = new LaunchSequence(window, nullptr, nullptr, style);
    seq->m_demo = true;
    seq->setWindowFlags(Qt::Window | Qt::FramelessWindowHint);
    QRect area(0, 0, 1280, 720);
    if (auto screen = window->screen()) {
        const QRect avail = screen->availableGeometry();
        QSize size(1280, 720);
        if (size.width() > avail.width() * 0.9 || size.height() > avail.height() * 0.9)
            size.scale(avail.size() * 0.9, Qt::KeepAspectRatio);
        area = QRect(QPoint(0, 0), size);
        area.moveCenter(avail.center());
    }
    seq->setGeometry(area);
    seq->show();
    seq->raise();
    seq->setFocus();
}

QImage LaunchSequence::thumbnail(Style style, QSize size)
{
    // render a mid-build-up frame at a comfortable size, then scale down
    const QSize big(1280, 720);
    LaunchSequence seq(nullptr, nullptr, nullptr, style);
    seq.m_frame.stop();
    seq.resize(big);
    seq.m_fixedNow = 7000;
    for (auto& l : seq.m_lines)
        l.at = qMin<qint64>(l.at, 2000);
    seq.ignite();
    seq.m_stageStart = 3000;
    seq.m_mods = 77;
    seq.addLine(tr("PAYLOAD"), tr("%1 MODS").arg(77));
    for (auto& l : seq.m_lines)
        l.at = qMin<qint64>(l.at, 6000);
    seq.m_spool = 0.72;
    seq.m_fanAngle = 1.3;
    seq.m_runway = 0.37;
    if (style == Style::Strike) {
        // most charges down, a few still falling
        seq.armStrike(seq.m_fixedNow);
        const int n = seq.m_charges.size();
        int deployed = 0;
        for (const auto& ch : seq.m_charges)
            if (ch.launched >= 0)
                deployed++;
        for (int i = 0; i < deployed && i < n; i++)
            seq.m_charges[i].launched = i >= deployed - 5 ? seq.m_fixedNow - 180 - (deployed - 1 - i) * 210 : 3000;
    }
    QImage img(big, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::black);
    seq.render(&img);
    return img.scaled(size, Qt::KeepAspectRatio, Qt::SmoothTransformation);
}

LaunchSequence::LaunchSequence(QWidget* window, BaseInstance* instance, Task* controller, Style style)
    : QWidget(window), m_instance(instance), m_controller(controller), m_style(style)
{
    if (window) {
        setGeometry(window->rect());
        window->installEventFilter(this);
    }
    setProperty("brthrhdCoversWindow", true);  // the lobby stage keeps its overlay under this
    setFocusPolicy(Qt::StrongFocus);
    setCursor(Qt::BlankCursor);

    m_tier = int(Platinum::tier());
    switch (Platinum::tier()) {
        case Platinum::Tier::Platinum:
            m_hud = QColor(232, 236, 246);
            m_accent = QColor(235, 238, 245);
            m_flame = QColor(150, 140, 255);
            m_flameCore = QColor(255, 255, 255);
            m_brand = QStringLiteral("BRTHRHD // PLATINUM");
            m_callsign = QStringLiteral("NOVASTAR");
            break;
        case Platinum::Tier::Tungsten:
            m_hud = QColor(150, 200, 255);
            m_accent = QColor(90, 140, 240);
            m_flame = QColor(60, 130, 255);
            m_flameCore = QColor(215, 238, 255);
            m_brand = QStringLiteral("BRTHRHD // TUNGSTEN");
            m_callsign = QStringLiteral("VLADISTAN-1");
            break;
        default:
            m_hud = QColor(255, 196, 64);
            m_accent = QColor(220, 30, 30);
            m_flame = QColor(255, 100, 24);
            m_flameCore = QColor(255, 236, 180);
            m_brand = QStringLiteral("BRTHRHD");
            m_callsign = QStringLiteral("RED STAR");
            break;
    }
    m_emblem = Platinum::emblem(512, Platinum::Tier(m_tier)).toImage();

    if (instance) {
        const auto info = PartyInstanceInfo::fromInstance(instance);
        m_name = instance->name().toUpper();
        m_version = info.mcVersion.isEmpty() ? QString() : info.versionLine().toUpper();
        m_loader = info.loader.toUpper();
    } else {
        m_name = tr("PREVIEW");
        m_version = QStringLiteral("1.21.1 FABRIC");
        m_loader = QStringLiteral("FABRIC");
    }

    // star fields (fixed seed: the same sky every time)
    QRandomGenerator rng(1977);
    for (int i = 0; i < 260; i++) {
        if (m_style == Style::Elevator)
            m_stars.append(QVector3D(float(rng.generateDouble()), float(rng.generateDouble()), float(0.25 + 0.75 * rng.generateDouble())));
        else
            m_stars.append(QVector3D(float(rng.generateDouble() * 2 - 1), float(rng.generateDouble() * 2 - 1), float(0.05 + rng.generateDouble())));
    }

    switch (m_style) {
        case Style::Jet:
            addLine(tr("BATTERY"), tr("ON"));
            addLine(tr("MASTER ARM"), tr("ON"));
            addLine(tr("CANOPY"), tr("CLOSED / LOCKED"));
            addLine(tr("CALLSIGN"), m_callsign);
            addLine(tr("FLIGHT PLAN"), m_name);
            if (!m_version.isEmpty())
                addLine(tr("AIRFRAME"), m_version);
            addLine(tr("JFS"), tr("RUNNING"));
            addLine(tr("PRE-FLIGHT"), tr("IN PROGRESS"), false, true);
            break;
        case Style::Cannon:
            addLine(tr("CONTAINMENT"), tr("STABLE"));
            addLine(tr("STELLAR CORE"), tr("CAPTURED"));
            addLine(tr("ACCELERATOR"), tr("RINGS ALIGNED"));
            addLine(tr("CALLSIGN"), m_callsign);
            addLine(tr("TARGET"), m_name);
            if (!m_version.isEmpty())
                addLine(tr("FIRING SOLUTION"), m_version);
            addLine(tr("INTERLOCKS"), tr("RELEASED"));
            addLine(tr("PRE-FIRE"), tr("IN PROGRESS"), false, true);
            break;
        case Style::Elevator:
            addLine(tr("CABIN"), tr("SEALED"));
            addLine(tr("PRESSURE"), tr("101.3 KPA"));
            addLine(tr("TETHER"), tr("TENSIONED"));
            addLine(tr("CALLSIGN"), m_callsign);
            addLine(tr("MANIFEST"), m_name);
            if (!m_version.isEmpty())
                addLine(tr("CARGO CLASS"), m_version);
            addLine(tr("MAGLEV"), tr("LOCKED"));
            addLine(tr("BOARDING"), tr("IN PROGRESS"), false, true);
            break;
        case Style::Strike:
            buildStrikeMap();
            addLine(tr("UPLINK"), tr("ESTABLISHED"));
            addLine(tr("ORBIT"), tr("412 KM / STABLE"));
            addLine(tr("PAYLOAD BAY"), tr("%1 x TNT").arg(m_charges.size()));
            addLine(tr("CALLSIGN"), m_callsign);
            addLine(tr("TARGET"), m_name);
            addLine(tr("GRID"), QStringLiteral("X %1  Z %2").arg(m_gridCoords.x()).arg(m_gridCoords.y()));
            if (!m_version.isEmpty())
                addLine(tr("WORLD"), m_version);
            addLine(tr("TARGETING"), tr("IN PROGRESS"), false, true);
            break;
    }
    m_preflightLine = m_lines.size() - 1;

    if (controller) {
        connect(controller, &Task::status, this, [this](const QString& s) { m_status = s.trimmed(); });
        connect(controller, &Task::failed, this, [this](const QString& reason) { abort(reason.isEmpty() ? tr("Launch failed") : reason); });
        connect(controller, &Task::aborted, this, [this] { abort(tr("Launch cancelled")); });
        connect(controller, &Task::finished, this, [this] { abort(tr("Game closed")); });
    }
    if (instance) {
        connect(instance, &BaseInstance::launchTaskChanged, this, &LaunchSequence::onLaunchTask);
        if (auto task = instance->getLaunchTask())
            onLaunchTask(task);
    }

    m_clock.start();
    m_frame.setInterval(16);
    connect(&m_frame, &QTimer::timeout, this, &LaunchSequence::tick);
    if (window)
        m_frame.start();
}

qint64 LaunchSequence::elapsed() const
{
    if (m_fixedNow >= 0)
        return m_fixedNow;
    return m_clock.isValid() ? m_clock.elapsed() : 0;
}

void LaunchSequence::runDemo(qint64 now)
{
    // a made-up launch for the settings preview
    if (m_stage == Stage::Preflight) {
        m_status = now < 1200 ? tr("Checking account") : now < 2400 ? tr("Downloading assets") : tr("Starting the game");
        if (now > 3400)
            ignite();
    } else if (m_stage == Stage::Ignition) {
        if (m_mods < 0 && now > 5200) {
            m_mods = 77;
            addLine(tr("PAYLOAD"), tr("%1 MODS").arg(m_mods));
        }
        if (now > 10000)
            takeoff();
    }
}

double LaunchSequence::altitude() const
{
    // elevator: how far up the tether the climber is (0 base .. 1 docked)
    const double climb = clamp01((m_spool - 0.09) / 0.82) * 0.9;
    switch (m_stage) {
        case Stage::Preflight:
            return 0;
        case Stage::Ignition:
        case Stage::Abort:
            return climb;
        case Stage::Takeoff:
            return lerp(m_altAtDock, 1.0, easeInOut(stageTime() / 900.0));
    }
    return climb;
}

void LaunchSequence::addLine(const QString& label, const QString& value, bool warn, bool live)
{
    const qint64 now = elapsed();
    qint64 at = m_lines.isEmpty() ? 250 : m_lines.last().at + kTypeStep;
    at = qMax(at, now);
    m_lines.append({ label, value, at, warn, live });
}

double LaunchSequence::stageTime() const
{
    return double(elapsed() - m_stageStart);
}

void LaunchSequence::onLaunchTask(LaunchTask* task)
{
    if (m_log)
        disconnect(m_log, nullptr, this, nullptr);
    m_log = nullptr;
    if (!task)
        return;
    auto model = task->getLogModel();
    if (!model)
        return;
    LogModel* raw = model.get();
    m_log = raw;
    connect(raw, &QAbstractItemModel::rowsInserted, this, [this, raw](const QModelIndex&, int first, int last) {
        for (int row = first; row <= last; row++)
            onLogLine(raw->data(raw->index(row, 0), Qt::DisplayRole).toString());
    });
}

void LaunchSequence::onLogLine(const QString& line)
{
    static const QRegularExpression modsRe(QStringLiteral("Loading (\\d+) mods"));
    if (m_stage == Stage::Preflight &&
        (line.contains(QLatin1String("Minecraft process ID")) || line.contains(QLatin1String("/INFO]")) ||
         line.contains(QLatin1String("/WARN]"))))
        ignite();
    if (m_stage != Stage::Ignition)
        return;
    if (m_mods < 0) {
        const auto match = modsRe.match(line);
        if (match.hasMatch()) {
            m_mods = match.captured(1).toInt();
            addLine(tr("PAYLOAD"), tr("%1 MODS").arg(m_mods));
        }
    }
    // the game is about to open (or has opened) its window
    if (line.contains(QLatin1String("Setting user:")) || line.contains(QLatin1String("Backend library:")) ||
        line.contains(QLatin1String("LWJGL Version")) || line.contains(QLatin1String("Sound engine started")))
        takeoff();
}

void LaunchSequence::ignite()
{
    if (m_stage != Stage::Preflight)
        return;
    m_stage = Stage::Ignition;
    m_stageStart = elapsed();
    if (m_preflightLine >= 0) {
        m_lines[m_preflightLine].value = tr("COMPLETE");
        m_lines[m_preflightLine].live = false;
    }
    switch (m_style) {
        case Style::Jet:
            addLine(tr("THROTTLE"), tr("IDLE"));
            addLine(tr("IGNITION"), tr("CONTACT"));
            m_liveLabel = tr("N2");
            break;
        case Style::Cannon:
            addLine(tr("CORE TAP"), tr("OPEN"));
            addLine(tr("FIELD"), tr("RISING"));
            m_liveLabel = tr("CHARGE");
            break;
        case Style::Elevator:
            addLine(tr("CLAMPS"), tr("RELEASED"));
            addLine(tr("ASCENT"), tr("ENGAGED"));
            m_liveLabel = tr("ALTITUDE");
            break;
        case Style::Strike:
            addLine(tr("LOCK"), tr("ACQUIRED"));
            addLine(tr("BAY DOORS"), tr("OPEN"));
            m_liveLabel = tr("DEPLOYED");
            break;
    }
    if (!m_loader.isEmpty())
        addLine(tr("LOADER"), tr("%1 ONLINE").arg(m_loader));
    addLine(m_liveLabel, QString(), false, true);
}

void LaunchSequence::takeoff()
{
    if (m_stage == Stage::Takeoff || m_stage == Stage::Abort)
        return;
    if (m_stage == Stage::Preflight)
        ignite();
    m_stage = Stage::Takeoff;
    m_stageStart = elapsed();
    for (auto& l : m_lines)
        l.live = false;
    // let the queue catch up straight away: the afterburner shouldn't wait for typing
    const qint64 now = elapsed();
    for (auto& l : m_lines)
        l.at = qMin(l.at, now);
    m_altAtDock = clamp01((m_spool - 0.09) / 0.82) * 0.9;
    switch (m_style) {
        case Style::Jet:
            addLine(tr("THROTTLE"), tr("MAX AFTERBURNER"));
            addLine(tr("STATUS"), tr("CLEARED FOR TAKEOFF"));
            break;
        case Style::Cannon:
            addLine(tr("TRIGGER"), tr("PULLED"));
            addLine(tr("STATUS"), tr("FIRE"));
            break;
        case Style::Elevator:
            addLine(tr("DOCKING"), tr("CAPTURED"));
            addLine(tr("STATUS"), tr("WELCOME ABOARD"));
            break;
        case Style::Strike: {
            armStrike(now);
            addLine(tr("DETONATION"), tr("ALL CHARGES"));
            addLine(tr("STATUS"), tr("IMPACT"));
            // blocks thrown out of the crater
            QRandomGenerator rng(m_seed + 99);
            m_debris.clear();
            const QPointF target(m_terrain.width() / 2.0, m_terrain.height() / 2.0);
            for (int i = 0; i < 90; i++) {
                Debris d;
                const double a = rng.generateDouble() * 2 * M_PI;
                const double r0 = rng.generateDouble() * 10;
                d.dir = QPointF(std::cos(a), std::sin(a));
                d.origin = target + d.dir * r0;
                d.speed = 7 + rng.generateDouble() * 24;
                d.up = 0.7 + rng.generateDouble() * 0.9;
                d.spin = (rng.generateDouble() - 0.5) * 14;
                d.delay = 260 + int(r0 * 40) + int(rng.generateDouble() * 120);
                const QPoint px(qBound(0, int(d.origin.x()), m_terrain.width() - 1), qBound(0, int(d.origin.y()), m_terrain.height() - 1));
                d.colour = rng.generateDouble() < 0.4 ? m_terrain.pixelColor(px) : rng.generateDouble() < 0.5 ? QColor(120, 84, 56) : QColor(116, 116, 116);
                m_debris.append(d);
            }
            break;
        }
    }
}

void LaunchSequence::abort(const QString& reason)
{
    if (m_stage == Stage::Takeoff || m_stage == Stage::Abort)
        return;
    m_stage = Stage::Abort;
    m_stageStart = elapsed();
    m_abortReason = reason.simplified();
    for (auto& l : m_lines)
        l.live = false;
    const qint64 now = elapsed();
    for (auto& l : m_lines)
        l.at = qMin(l.at, now);
    addLine(tr("ABORT"), m_abortReason.toUpper(), true);
    if (m_style == Style::Cannon)
        addLine(tr("CORE"), tr("VENTED"), true);
    else if (m_style == Style::Strike)
        addLine(tr("PAYLOAD"), tr("DISARMED"), true);
    else if (m_style == Style::Elevator)
        addLine(tr("CLIMBER"), tr("RETURNING TO BASE"), true);
    else
        addLine(tr("ENGINE"), tr("SHUTDOWN"), true);
}

void LaunchSequence::skip()
{
    if (m_fadeFrom >= 0)
        return;
    m_fadeFrom = elapsed();
    m_fadeLength = 350;
}

void LaunchSequence::keyPressEvent(QKeyEvent*)
{
    skip();
}

void LaunchSequence::mousePressEvent(QMouseEvent*)
{
    skip();
}

bool LaunchSequence::eventFilter(QObject* watched, QEvent* event)
{
    if (!isWindow() && watched == parentWidget() && event->type() == QEvent::Resize)
        setGeometry(parentWidget()->rect());
    return QWidget::eventFilter(watched, event);
}

void LaunchSequence::tick()
{
    const qint64 now = elapsed();
    const double dt = double(qBound<qint64>(0, now - m_last, qint64(100)));
    m_last = now;

    if (m_demo)
        runDemo(now);

    // the launcher hid itself for the game (or was closed): nothing to show any more
    if (m_stage != Stage::Preflight && !m_demo && parentWidget() && !parentWidget()->isVisible()) {
        m_frame.stop();
        deleteLater();
        return;
    }

    const double st = stageTime();
    switch (m_stage) {
        case Stage::Preflight:
            m_target = 0.08 + 0.03 * std::sin(now / 700.0);
            break;
        case Stage::Ignition:
            m_target = 0.30 + 0.50 * (1 - std::exp(-st / 6000.0)) + (m_mods > 0 ? 0.05 : 0.0);
            break;
        case Stage::Takeoff:
            m_target = 1.0;
            break;
        case Stage::Abort:
            m_target = 0.0;
            break;
    }
    const double rate = m_stage == Stage::Takeoff ? 1 / 380.0 : m_stage == Stage::Abort ? 1 / 700.0 : 1 / 950.0;
    m_spool += (m_target - m_spool) * qMin(1.0, dt * rate);

    // turbine turns at a speed the eye can follow; past that it blurs (see paintEngine)
    m_fanAngle += dt / 1000.0 * (0.5 + qMin(m_spool, 0.55) * 9.0);
    if (m_style == Style::Jet) {
        const double roll = m_stage == Stage::Takeoff ? 0.4 + 2.2 * easeInOut(st / kTakeoff) : 0.0;
        m_runway += dt / 1000.0 * (0.04 + m_spool * m_spool * 0.5 + roll);
    } else if (m_style == Style::Cannon) {
        // stars rush past faster as the cannon charges, and streak on firing
        const double speed = 0.04 + m_spool * m_spool * 0.6 + (m_stage == Stage::Takeoff ? 2.5 * easeOut(st / 500.0) : 0.0);
        for (auto& star : m_stars) {
            star.setZ(float(star.z() - dt / 1000.0 * speed));
            if (star.z() < 0.05f)
                star.setZ(star.z() + 1.0f);
        }
        m_runway += dt / 1000.0 * (0.2 + m_spool);
    } else if (m_style == Style::Strike) {
        armStrike(now);
    } else {
        // the sky slides down past the climber
        const double climb = m_stage == Stage::Takeoff ? (1 - easeOut(st / 900.0)) * m_spool : m_spool;
        m_runway += dt / 1000.0 * (0.004 + climb * climb * 0.12);
    }

    if (m_fadeFrom < 0) {
        if (m_stage == Stage::Takeoff && st > takeoffLength()) {
            m_fadeFrom = now;
            m_fadeLength = 650;
        } else if (m_stage == Stage::Abort && st > kAbortHold) {
            m_fadeFrom = now;
            m_fadeLength = 900;
        } else if (m_stage == Stage::Preflight && !m_controller && now > 90000) {
            m_fadeFrom = now;
        } else if (m_stage == Stage::Ignition && st > 180000) {
            takeoff();  // a game that never says its window is up: don't sit here forever
        }
    }
    if (m_fadeFrom >= 0 && now - m_fadeFrom >= m_fadeLength) {
        m_frame.stop();
        hide();
        deleteLater();
        return;
    }
    update();
}

// ------------------------------------------------------------------------------------------------ painting

void LaunchSequence::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    const qint64 now = elapsed();
    const double w = width(), h = height();

    double opacity = easeOut(now / 300.0);
    if (m_fadeFrom >= 0)
        opacity *= 1 - easeInOut(double(now - m_fadeFrom) / m_fadeLength);
    p.setOpacity(opacity);

    p.fillRect(rect(), QColor(4, 6, 10));

    // shake: the engine rumbles harder as it spools, the afterburner kicks
    const double st = stageTime();
    double shake = m_spool * m_spool * 2.2;
    if (m_style == Style::Jet && m_stage == Stage::Takeoff)
        shake += 7 * std::exp(-st / 500.0) + 2.0;
    else if (m_style == Style::Cannon)
        shake = m_spool * m_spool * 1.4 + (m_stage == Stage::Takeoff ? 10 * std::exp(-st / 350.0) + 1.0 : 0.0);
    else if (m_style == Style::Strike)
        shake = m_spool * 0.5 + (m_stage == Stage::Takeoff && st > 250 ? 13 * std::exp(-(st - 250) / 380.0) : 0.0);
    else if (m_style == Style::Elevator)
        shake = m_spool * 0.8 + (m_stage == Stage::Takeoff ? 4 * std::exp(-std::pow((st - 900) / 200.0, 2)) : 0.0);
    const double u = qMax(0.6, qMin(w / 1280.0, h / 800.0));
    if (shake > 0.05) {
        auto rng = QRandomGenerator::global();
        p.translate((rng->generateDouble() - 0.5) * shake * u, (rng->generateDouble() - 0.5) * shake * u);
    }

    const QPointF c(w * 0.5, h * 0.47);
    const double R = qMin(w * 0.19, h * 0.29);

    // heat glow behind everything (the elevator has its planet, the strike its landscape)
    if (m_style != Style::Elevator && m_style != Style::Strike) {
        QRadialGradient g(c, R * 3.2);
        double heat = 0.12 + 0.6 * m_spool * m_spool;
        if (m_stage == Stage::Takeoff)
            heat += 0.4 * easeOut(st / 400.0);
        g.setColorAt(0, alpha(m_flame, heat * 0.55));
        g.setColorAt(0.4, alpha(m_flame, heat * 0.18));
        g.setColorAt(1, QColor(0, 0, 0, 0));
        p.fillRect(rect().adjusted(-20, -20, 20, 20), g);
    }

    switch (m_style) {
        case Style::Jet:
            paintRunway(p, m_runway);
            paintJet(p, c, R);
            break;
        case Style::Cannon:
            paintWarp(p, c);
            paintCannon(p, c, R);
            break;
        case Style::Elevator:
            paintElevator(p);
            break;
        case Style::Strike:
            paintStrike(p);
            break;
    }
    paintHud(p);
    if (m_stage == Stage::Takeoff) {
        switch (m_style) {
            case Style::Jet:
                paintFinale(p, c, R, tr("CLEARED FOR TAKEOFF"));
                break;
            case Style::Cannon:
                paintFinale(p, c, R, tr("STELLAR CANNON  //  FIRE"));
                break;
            case Style::Elevator:
                paintFinale(p, stationHub(), R, tr("DOCKING COMPLETE"));
                break;
            case Style::Strike:
                // the emblem comes up once the blast has had its moment
                if (st > kFinaleDelay) {
                    m_stageStart += kFinaleDelay;
                    paintFinale(p, c, R, tr("ORBITAL STRIKE  //  IMPACT"));
                    m_stageStart -= kFinaleDelay;
                }
                break;
        }
    }

    // scanlines and vignette over everything
    p.resetTransform();
    p.setPen(QColor(0, 0, 0, 28));
    for (int y = 0; y < h; y += 3)
        p.drawLine(0, y, int(w), y);
    QRadialGradient v(QPointF(w / 2, h / 2), qMax(w, h) * 0.72);
    v.setColorAt(0.6, QColor(0, 0, 0, 0));
    v.setColorAt(1, QColor(0, 0, 0, 200));
    p.fillRect(rect(), v);
}

void LaunchSequence::paintRunway(QPainter& p, double travel)
{
    const double w = width(), h = height();
    const QPointF vp(w * 0.5, h * 0.47);
    const QColor line = m_stage == Stage::Abort ? QColor(255, 70, 60) : m_hud;

    // horizon
    QLinearGradient hz(0, 0, w, 0);
    hz.setColorAt(0, QColor(0, 0, 0, 0));
    hz.setColorAt(0.5, alpha(line, 0.35));
    hz.setColorAt(1, QColor(0, 0, 0, 0));
    p.setPen(QPen(QBrush(hz), 1));
    p.drawLine(QPointF(0, vp.y()), QPointF(w, vp.y()));

    // runway edges and lights rushing past, centre-line dashes
    auto project = [&](double z, double x) {  // z: 0 far .. 1 at the screen edge, x: -1..1 across the runway
        const double d = std::pow(z, 2.4);
        return QPointF(vp.x() + x * w * 0.75 * d, vp.y() + (h - vp.y()) * d);
    };
    p.setPen(QPen(alpha(line, 0.22), 1));
    p.drawLine(project(0, -1), project(1.05, -1));
    p.drawLine(project(0, 1), project(1.05, 1));
    const int n = 14;
    for (int k = 0; k < n; k++) {
        const double z = std::fmod(k / double(n) + travel, 1.0);
        const double z2 = qMin(1.05, z + 0.035);
        const double a = clamp01(z * 1.6);
        if (project(z2, 0).y() < h * 0.8) {  // keep the centre line clear of the thrust bar
            p.setPen(QPen(alpha(line, 0.55 * a), qMax(1.0, 5 * std::pow(z, 2.4))));
            p.drawLine(project(z, 0), project(z2, 0));
        }
        p.setPen(Qt::NoPen);
        p.setBrush(alpha(line, 0.8 * a));
        const double r = qMax(0.8, 4.5 * std::pow(z, 2.4));
        p.drawEllipse(project(z, -1), r, r);
        p.drawEllipse(project(z, 1), r, r);
    }
}

void LaunchSequence::paintJet(QPainter& p, QPointF c, double R)
{
    const qint64 now = elapsed();
    const double st = stageTime();
    const double ab = m_stage == Stage::Takeoff ? easeOut(st / 450.0) : 0.0;  // afterburner

    // nozzle: open at idle, closes towards military power, wide open on afterburner
    double aperture = lerp(0.80, 0.64, clamp01(m_spool / 0.85));
    aperture = lerp(aperture, 0.95, ab);
    const double inner = R * aperture;

    // housing ring
    {
        QConicalGradient metal(c, 35);
        metal.setColorAt(0.00, QColor(70, 74, 82));
        metal.setColorAt(0.20, QColor(160, 166, 178));
        metal.setColorAt(0.35, QColor(54, 58, 66));
        metal.setColorAt(0.62, QColor(120, 126, 138));
        metal.setColorAt(0.80, QColor(40, 43, 50));
        metal.setColorAt(1.00, QColor(70, 74, 82));
        QPainterPath ring;
        ring.addEllipse(c, R * 1.1, R * 1.1);
        ring.addEllipse(c, R * 0.98, R * 0.98);
        ring.setFillRule(Qt::OddEvenFill);
        p.setPen(Qt::NoPen);
        p.setBrush(metal);
        p.drawPath(ring);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(QColor(0, 0, 0, 160), 2));
        p.drawEllipse(c, R * 0.98, R * 0.98);
        p.setPen(QPen(QColor(255, 255, 255, 40), 1));
        p.drawEllipse(c, R * 1.1, R * 1.1);
    }

    // petals
    const int petals = 18;
    const double half = M_PI / petals;
    for (int i = 0; i < petals; i++) {
        const double th = i * 2 * M_PI / petals + 0.1;
        auto at = [&](double r, double a) { return QPointF(c.x() + r * std::cos(a), c.y() + r * std::sin(a)); };
        QPolygonF poly;
        poly << at(R * 0.985, th - half * 1.04) << at(R * 0.985, th + half * 1.04) << at(inner, th + half * 0.92 + 0.12)
             << at(inner, th - half * 0.92 + 0.12);
        QLinearGradient g(at(R, th), at(inner, th + 0.12));
        const int shade = i % 2 ? 0 : 14;
        g.setColorAt(0, QColor(46 + shade, 49 + shade, 56 + shade));
        g.setColorAt(0.75, QColor(92 + shade, 96 + shade, 106 + shade));
        g.setColorAt(1, mix(QColor(120, 124, 132), m_flame, 0.25 + 0.6 * m_spool));
        p.setBrush(g);
        p.setPen(QPen(QColor(10, 11, 14, 200), 1.2));
        p.drawPolygon(poly);
    }

    // inside the nozzle
    p.setPen(Qt::NoPen);
    {
        QRadialGradient g(c, inner);
        g.setColorAt(0, QColor(18, 16, 20));
        g.setColorAt(0.85, mix(QColor(10, 10, 12), m_flame, 0.15 + 0.3 * m_spool));
        g.setColorAt(1, mix(QColor(30, 30, 34), m_flame, 0.5 * m_spool));
        p.setBrush(g);
        p.drawEllipse(c, inner, inner);
    }

    // turbine stage: distinct blades at low speed, a blurred disc once it's really turning
    const double hub = inner * 0.36;
    const double blur = clamp01((m_spool - 0.42) / 0.35);
    {
        const int blades = 30;
        const QColor bladeColour = mix(QColor(150, 152, 162), m_flame, 0.2 + 0.5 * m_spool);
        p.setPen(QPen(alpha(bladeColour, 1.0 - 0.8 * blur), qMax(1.5, inner * 0.022), Qt::SolidLine, Qt::RoundCap));
        for (int i = 0; i < blades; i++) {
            const double a = m_fanAngle + i * 2 * M_PI / blades;
            QPainterPath blade;
            blade.moveTo(c.x() + hub * std::cos(a), c.y() + hub * std::sin(a));
            const double mid = (hub + inner * 0.95) / 2;
            blade.quadTo(c.x() + mid * std::cos(a + 0.14), c.y() + mid * std::sin(a + 0.14), c.x() + inner * 0.95 * std::cos(a + 0.2),
                         c.y() + inner * 0.95 * std::sin(a + 0.2));
            p.drawPath(blade);
        }
        if (blur > 0) {
            QRadialGradient disc(c, inner * 0.96);
            disc.setColorAt(hub / inner * 0.98, QColor(0, 0, 0, 0));
            disc.setColorAt(hub / inner + 0.02, alpha(bladeColour, 0.45 * blur));
            disc.setColorAt(0.75, alpha(bladeColour, 0.30 * blur));
            disc.setColorAt(1, QColor(0, 0, 0, 0));
            p.setPen(Qt::NoPen);
            p.setBrush(disc);
            p.drawEllipse(c, inner * 0.96, inner * 0.96);
            p.setBrush(Qt::NoBrush);
            for (int k = 1; k <= 3; k++) {
                p.setPen(QPen(alpha(bladeColour, 0.25 * blur), 1));
                const double r = hub + (inner * 0.95 - hub) * k / 4.0;
                p.drawEllipse(c, r, r);
            }
        }
    }

    // the flame
    {
        const double flicker = 0.9 + 0.06 * std::sin(now * 0.047) + 0.04 * std::sin(now * 0.131);
        const double f = clamp01((std::pow(m_spool, 1.6) * 0.75 + ab * 0.6) * flicker);
        QRadialGradient g(c, inner);
        g.setColorAt(0, alpha(m_flameCore, f));
        g.setColorAt(0.35, alpha(m_flame, f * 0.75));
        g.setColorAt(0.8, alpha(m_flame, f * 0.25));
        g.setColorAt(1, QColor(0, 0, 0, 0));
        p.setPen(Qt::NoPen);
        p.setBrush(g);
        p.drawEllipse(c, inner, inner);

        // shock diamonds on afterburner: bright rings travelling outwards
        if (ab > 0) {
            p.setBrush(Qt::NoBrush);
            for (int k = 0; k < 5; k++) {
                const double ph = std::fmod(now / 380.0 + k / 5.0, 1.0);
                const double r = inner * (0.12 + ph * 0.86);
                p.setPen(QPen(alpha(m_flameCore, ab * (1 - ph) * 0.85), 1.5 + 6 * (1 - ph)));
                p.drawEllipse(c, r, r);
            }
        }
    }

    // tail cone with the edition's emblem, heat-tinted
    {
        QRadialGradient g(c - QPointF(hub * 0.3, hub * 0.3), hub * 1.4);
        g.setColorAt(0, QColor(96, 100, 110));
        g.setColorAt(1, mix(QColor(24, 25, 30), m_flame, 0.35 * m_spool));
        p.setPen(QPen(alpha(m_hud, 0.35 + 0.4 * m_spool), 1.5));
        p.setBrush(g);
        p.drawEllipse(c, hub, hub);
        const double finale = m_stage == Stage::Takeoff ? easeOut((st - 200) / 600.0) : 0.0;
        if (finale < 1) {
            p.save();
            p.setOpacity(p.opacity() * (1 - finale));
            const double s = hub * 1.6;
            p.drawImage(QRectF(c.x() - s / 2, c.y() - s / 2, s, s), m_emblem);
            p.restore();
        }
    }
}

void LaunchSequence::paintHud(QPainter& p)
{
    const qint64 now = elapsed();
    const double w = width(), h = height();
    const double u = qMax(0.6, qMin(w / 1280.0, h / 800.0));
    const double st = stageTime();
    QColor hud = m_hud;
    if (m_stage == Stage::Abort)
        hud = mix(m_hud, QColor(255, 70, 60), st / 300.0);
    const QPointF c(w * 0.5, h * 0.47);
    const double R = qMin(w * 0.19, h * 0.29);

    // reticle around the engine / cannon (the strike draws its own on the ground)
    if (m_style != Style::Elevator && m_style != Style::Strike) {
        const double rr = R * 1.24;
        const double spin = now / 9000.0 + m_runway * 0.15;
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(alpha(hud, 0.35), 1));
        p.drawEllipse(c, rr, rr);
        for (int i = 0; i < 72; i++) {
            const double a = spin + i * 2 * M_PI / 72;
            const double len = i % 6 == 0 ? 10 * u : 4 * u;
            p.setPen(QPen(alpha(hud, i % 6 == 0 ? 0.7 : 0.35), i % 6 == 0 ? 1.6 : 1));
            p.drawLine(QPointF(c.x() + rr * std::cos(a), c.y() + rr * std::sin(a)),
                       QPointF(c.x() + (rr + len) * std::cos(a), c.y() + (rr + len) * std::sin(a)));
        }
        // corner brackets
        const double b = R * 1.42, arm = 22 * u;
        p.setPen(QPen(alpha(hud, 0.8), 2));
        for (int sx : { -1, 1 })
            for (int sy : { -1, 1 }) {
                const QPointF k(c.x() + sx * b, c.y() + sy * b * 0.86);
                p.drawLine(k, k - QPointF(sx * arm, 0));
                p.drawLine(k, k - QPointF(0, sy * arm));
            }
    }

    // top: brand, instance, mission clock, stage
    {
        const double m = 28 * u;
        p.setPen(hud);
        p.setFont(mono(16 * u, true));
        p.drawText(QRectF(m, m * 0.8, w * 0.45, 24 * u), Qt::AlignLeft | Qt::AlignVCenter, m_brand);
        p.setPen(alpha(hud, 0.65));
        p.setFont(mono(11 * u));
        p.drawText(QRectF(m, m * 0.8 + 24 * u, w * 0.45, 18 * u), Qt::AlignLeft | Qt::AlignVCenter, m_style == Style::Cannon ? tr("FIRING SEQUENCE") : m_style == Style::Elevator ? tr("ASCENT SEQUENCE") : m_style == Style::Strike ? tr("STRIKE SEQUENCE") : tr("LAUNCH SEQUENCE"));

        const double secs = now / 1000.0;
        const QString clock = QStringLiteral("T+%1:%2").arg(int(secs) / 60, 2, 10, QChar('0')).arg(std::fmod(secs, 60.0), 4, 'f', 1, QChar('0'));
        static const char* names[4][3] = { { "PRE-FLIGHT", "ENGINE START", "TAKEOFF" },
                                           { "PRE-FIRE", "CHARGING", "FIRE" },
                                           { "BOARDING", "ASCENT", "DOCKING" },
                                           { "TARGETING", "DEPLOYING", "IMPACT" } };
        QString stage = m_stage == Stage::Abort ? tr("ABORT") : tr(names[int(m_style)][int(m_stage)]);
        p.setPen(hud);
        p.setFont(mono(16 * u, true));
        p.drawText(QRectF(w * 0.55 - m, m * 0.8, w * 0.45, 24 * u), Qt::AlignRight | Qt::AlignVCenter, clock);
        p.setPen(alpha(hud, 0.65));
        p.setFont(mono(11 * u));
        p.drawText(QRectF(w * 0.55 - m, m * 0.8 + 24 * u, w * 0.45, 18 * u), Qt::AlignRight | Qt::AlignVCenter, stage);

        // heading tape
        const double tapeW = w * 0.3, tx = c.x() - tapeW / 2, ty = m * 0.8 + 6 * u;
        const double heading = 274 + std::sin(now / 4200.0) * 1.6;
        p.setFont(mono(10 * u));
        for (int d = int(heading) - 20; d <= int(heading) + 20; d++) {
            const double x = c.x() + (d - heading) / 20.0 * tapeW / 2;
            const double edge = 1 - std::abs(d - heading) / 20.0;
            if (d % 5 == 0) {
                p.setPen(QPen(alpha(hud, 0.8 * edge), 1));
                p.drawLine(QPointF(x, ty + 14 * u), QPointF(x, ty + (d % 10 == 0 ? 24 : 20) * u));
            }
            if (d % 10 == 0) {
                p.setPen(alpha(hud, edge));
                p.drawText(QRectF(x - 20 * u, ty - 2 * u, 40 * u, 14 * u), Qt::AlignCenter,
                           QString::number(((d % 360) + 360) % 360).rightJustified(3, '0'));
            }
        }
        p.setPen(QPen(alpha(hud, 0.4), 1));
        p.drawLine(QPointF(tx, ty + 24 * u), QPointF(tx + tapeW, ty + 24 * u));
        QPolygonF caret;
        caret << QPointF(c.x(), ty + 26 * u) << QPointF(c.x() - 5 * u, ty + 33 * u) << QPointF(c.x() + 5 * u, ty + 33 * u);
        p.setPen(Qt::NoPen);
        p.setBrush(hud);
        p.drawPolygon(caret);
    }

    // dark glass behind the side panels
    const QRectF list(w * 0.035, h * 0.17, w * 0.27, h * 0.62), gauges(w * 0.77, h * 0.16, w * 0.19, h * 0.64);
    for (const QRectF& r : { list.adjusted(-12 * u, -10 * u, 12 * u, 10 * u), gauges.adjusted(-6 * u, -6 * u, 6 * u, 6 * u) }) {
        p.setPen(QPen(alpha(hud, 0.18), 1));
        p.setBrush(QColor(4, 6, 10, 170));
        p.drawRoundedRect(r, 6 * u, 6 * u);
    }
    paintChecklist(p, list);
    paintGauges(p, gauges);

    // bottom: status and thrust bar
    {
        const double barW = w * 0.42, bx = (w - barW) / 2, by = h * 0.9;
        QString status;
        switch (m_stage) {
            case Stage::Preflight:
                status = m_status.isEmpty() ? tr("CHECKS IN PROGRESS") : m_status.toUpper();
                break;
            case Stage::Ignition: {
                const QString head = m_style == Style::Cannon ? tr("CHARGING") : m_style == Style::Elevator ? tr("ASCENT") : m_style == Style::Strike ? tr("DEPLOYING") : tr("ENGINE START");
                const QString idle = m_style == Style::Cannon ? tr("DRAWING ON THE STAR")
                                     : m_style == Style::Elevator ? tr("CLIMBING THE TETHER")
                                     : m_style == Style::Strike   ? tr("DROPPING THE PAYLOAD")
                                                                  : tr("SPOOLING UP");
                status = QStringLiteral("%1  //  %2").arg(head, m_mods > 0 ? tr("LOADING %1 MODS").arg(m_mods) : idle);
                break;
            }
            case Stage::Takeoff:
                status = m_style == Style::Cannon ? tr("STELLAR CANNON  //  FIRE")
                         : m_style == Style::Elevator ? tr("DOCKING  //  WELCOME ABOARD")
                         : m_style == Style::Strike   ? tr("ORBITAL STRIKE  //  IMPACT")
                                                      : tr("AFTERBURNER  //  CLEARED FOR TAKEOFF");
                break;
            case Stage::Abort:
                status = tr("ABORT  //  %1").arg(m_abortReason.toUpper());
                break;
        }
        p.setFont(mono(13 * u, true));
        p.setPen(hud);
        const QFontMetricsF fm(p.font());
        p.drawText(QRectF(bx - w * 0.1, by - 30 * u, barW + w * 0.2, 20 * u), Qt::AlignCenter,
                   fm.elidedText(status, Qt::ElideRight, barW + w * 0.2));

        p.setPen(QPen(alpha(hud, 0.6), 1));
        p.setBrush(Qt::NoBrush);
        p.drawRect(QRectF(bx, by, barW, 9 * u));
        QLinearGradient fill(bx, 0, bx + barW, 0);
        fill.setColorAt(0, alpha(hud, 0.5));
        fill.setColorAt(0.8, hud);
        fill.setColorAt(1, m_stage == Stage::Takeoff ? m_flameCore : hud);
        p.setPen(Qt::NoPen);
        p.setBrush(fill);
        p.drawRect(QRectF(bx + 2, by + 2, (barW - 4) * clamp01(m_spool), 9 * u - 4));
        // military-power detent
        p.setPen(QPen(alpha(hud, 0.9), 1));
        p.drawLine(QPointF(bx + barW * 0.85, by - 3 * u), QPointF(bx + barW * 0.85, by + 12 * u));
        p.setFont(mono(10 * u));
        p.setPen(alpha(hud, 0.7));
        p.drawText(QRectF(bx - 90 * u, by - 4 * u, 82 * u, 17 * u), Qt::AlignRight | Qt::AlignVCenter,
                   m_style == Style::Cannon || m_style == Style::Strike ? tr("CHARGE") : m_style == Style::Elevator ? tr("ASCENT") : tr("THRUST"));
        p.drawText(QRectF(bx + barW + 8 * u, by - 4 * u, 90 * u, 17 * u), Qt::AlignLeft | Qt::AlignVCenter,
                   m_stage == Stage::Takeoff && m_spool > 0.9
                       ? (m_style == Style::Cannon ? tr("MAX") : m_style == Style::Elevator ? tr("DOCK") : m_style == Style::Strike ? tr("FIRE") : tr("A/B"))
                       : QStringLiteral("%1%").arg(int(m_spool * 100)));
        p.setPen(alpha(hud, 0.4));
        p.drawText(QRectF(w - 200 * u, h - 26 * u, 180 * u, 16 * u), Qt::AlignRight | Qt::AlignVCenter, tr("ESC  SKIP"));
    }

    // big abort stencil
    if (m_stage == Stage::Abort && (int(st / 350) % 2 == 0 || st > 1800)) {
        QFont f = font();
        f.setPixelSize(int(72 * u));
        f.setWeight(QFont::Black);
        f.setLetterSpacing(QFont::AbsoluteSpacing, 14 * u);
        p.setFont(f);
        p.setPen(QColor(255, 70, 60, 220));
        p.drawText(QRectF(0, c.y() - 50 * u, w, 100 * u), Qt::AlignCenter, tr("ABORT"));
    }
}

void LaunchSequence::paintChecklist(QPainter& p, QRectF area)
{
    const qint64 now = elapsed();
    const double u = qMax(0.6, qMin(width() / 1280.0, height() / 800.0));
    QColor hud = m_stage == Stage::Abort ? mix(m_hud, QColor(255, 70, 60), stageTime() / 300.0) : m_hud;

    p.setFont(mono(10 * u, true));
    p.setPen(alpha(hud, 0.6));
    p.drawText(QRectF(area.left(), area.top(), area.width(), 16 * u), Qt::AlignLeft | Qt::AlignVCenter,
               m_style == Style::Cannon ? tr("// FIRE CONTROL") : m_style == Style::Elevator ? tr("// ASCENT CHECKLIST") : m_style == Style::Strike ? tr("// STRIKE CONTROL") : tr("// START-UP CHECKLIST"));
    p.setPen(QPen(alpha(hud, 0.35), 1));
    p.drawLine(QPointF(area.left(), area.top() + 19 * u), QPointF(area.right(), area.top() + 19 * u));

    const QFont f = mono(13 * u);
    p.setFont(f);
    const QFontMetricsF fm(f);
    const double lineH = 23 * u;
    const int maxLines = qMax(4, int((area.height() - 30 * u) / lineH));
    int first = 0;
    int shown = 0;
    for (const auto& l : m_lines)
        if (l.at <= now)
            shown++;
    first = qMax(0, shown - maxLines);

    double y = area.top() + 28 * u;
    int index = 0;
    for (const auto& l : m_lines) {
        if (l.at > now)
            break;
        if (index++ < first)
            continue;
        const double age = now - l.at;
        QColor colour = l.warn ? QColor(255, 80, 64) : hud;
        // label types in, dots run, value lands
        const int labelChars = qMin<int>(l.label.size(), int(age / 18));
        p.setPen(colour);
        p.drawText(QRectF(area.left(), y, area.width(), lineH), Qt::AlignLeft | Qt::AlignVCenter, l.label.left(labelChars));

        QString value = l.value;
        if (!m_liveLabel.isEmpty() && l.label == m_liveLabel && value.isEmpty()) {
            value = m_style == Style::Strike     ? QStringLiteral("%1 / %2 TNT").arg(deployedCharges()).arg(m_charges.size())
                    : m_style == Style::Elevator ? QStringLiteral("%1 KM").arg(int(altitude() * 35786))
                                               : QStringLiteral("%1%").arg(m_spool * (m_style == Style::Jet ? 104 : 100), 0, 'f', 1);
        }
        const double valueAt = 140;
        if (age > valueAt) {
            const double vw = qMin(fm.horizontalAdvance(value), area.width() * 0.6);
            const QString shownValue = fm.elidedText(value, Qt::ElideRight, area.width() * 0.6);
            QColor vc = colour;
            if (l.live && int(now / 420) % 2)
                vc = alpha(vc, 0.35);
            p.setPen(vc);
            p.drawText(QRectF(area.right() - vw - 2, y, vw + 2, lineH), Qt::AlignRight | Qt::AlignVCenter, shownValue);
            // dot leader between the two
            const double from = area.left() + fm.horizontalAdvance(l.label) + 6 * u;
            const double to = area.right() - vw - 6 * u;
            p.setPen(Qt::NoPen);
            p.setBrush(alpha(colour, 0.45));
            for (double x = from; x < to; x += 6 * u)
                p.drawEllipse(QPointF(x, y + lineH / 2 + 3 * u), 0.9 * u, 0.9 * u);
        }
        y += lineH;
    }
}

void LaunchSequence::paintGauges(QPainter& p, QRectF area)
{
    const double st = stageTime();
    const double ab = m_stage == Stage::Takeoff ? easeOut(st / 450.0) : 0.0;
    // exhaust temperature overshoots a little at light-off, like the real thing
    double lightoff = 0;
    if (m_stage == Stage::Ignition)
        lightoff = std::exp(-std::pow((st - 1600) / 700.0, 2));
    const double r = qMin(area.width() * 0.36, area.height() / 3 * 0.36);
    const double step = area.height() / 3;
    const double x = area.center().x();
    const QPointF g1(x, area.top() + step * 0.5), g2(x, area.top() + step * 1.5), g3(x, area.top() + step * 2.5);
    switch (m_style) {
        case Style::Jet: {
            const double n2 = m_spool * 104;
            const double egt = 180 + m_spool * 560 + lightoff * 140 + ab * 90;
            const double ff = 500 + m_spool * m_spool * 9500 + ab * 26000;
            paintGauge(p, g1, r, n2 / 110, tr("N2 RPM"), QStringLiteral("%1%").arg(n2, 0, 'f', 1), n2 > 98);
            paintGauge(p, g2, r, egt / 950, tr("EGT"), QStringLiteral("%1°C").arg(int(egt)), egt > 760);
            paintGauge(p, g3, r, ff / 36000, tr("FUEL FLOW"), QStringLiteral("%1 PPH").arg(int(ff)), ab > 0.2);
            break;
        }
        case Style::Cannon: {
            const double charge = m_spool * 100;
            const double core = 5.8 + m_spool * 9.4 + lightoff * 1.5 + ab * 6;
            const double field = 2 + m_spool * 38 + ab * 22;
            paintGauge(p, g1, r, charge / 100, tr("CHARGE"), QStringLiteral("%1%").arg(charge, 0, 'f', 1), charge > 95);
            paintGauge(p, g2, r, core / 22, tr("CORE TEMP"), QStringLiteral("%1 MK").arg(core, 0, 'f', 1), core > 16);
            paintGauge(p, g3, r, field / 64, tr("FIELD"), QStringLiteral("%1 T").arg(field, 0, 'f', 1), field > 45);
            break;
        }
        case Style::Elevator: {
            const double alt = altitude();
            const double climb = (m_stage == Stage::Takeoff ? 1 - ab : 1.0) * std::pow(m_spool, 1.4) * 11800;
            const double load = qBound(0.0, 38 + m_spool * 54 - ab * 30, 100.0);
            paintGauge(p, g1, r, alt, tr("ALTITUDE"), QStringLiteral("%1 KM").arg(int(alt * 35786)), alt > 0.97);
            paintGauge(p, g2, r, climb / 12500, tr("CLIMB RATE"), QStringLiteral("%1 KM/H").arg(int(climb)), climb > 11000);
            paintGauge(p, g3, r, load / 100, tr("TETHER LOAD"), QStringLiteral("%1%").arg(int(load)), load > 90);
            break;
        }
        case Style::Strike: {
            const double charge = m_spool * 100;
            const int deployed = deployedCharges(), total = qMax(1, int(m_charges.size()));
            double lock = strikeLock();
            if (m_stage == Stage::Preflight)
                lock = 0.18 + 0.12 * std::sin(elapsed() / 380.0) * std::sin(elapsed() / 970.0);
            paintGauge(p, g1, r, charge / 100, tr("CHARGE"), QStringLiteral("%1%").arg(charge, 0, 'f', 1), charge > 95);
            paintGauge(p, g2, r, double(deployed) / total, tr("PAYLOAD"), QStringLiteral("%1 TNT").arg(deployed), deployed == total);
            paintGauge(p, g3, r, lock, tr("TARGET LOCK"), QStringLiteral("%1%").arg(int(lock * 100)), lock > 0.99);
            break;
        }
    }
}

void LaunchSequence::paintGauge(QPainter& p, QPointF c, double r, double value, const QString& name, const QString& readout, bool hot)
{
    const double u = qMax(0.6, qMin(width() / 1280.0, height() / 800.0));
    QColor hud = m_stage == Stage::Abort ? mix(m_hud, QColor(255, 70, 60), stageTime() / 300.0) : m_hud;
    const QRectF box(c.x() - r, c.y() - r, 2 * r, 2 * r);
    const int start = 225 * 16, span = -270 * 16;

    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(alpha(hud, 0.2), 4 * u, Qt::SolidLine, Qt::FlatCap));
    p.drawArc(box, start, span);
    p.setPen(QPen(hot ? m_flameCore : hud, 4 * u, Qt::SolidLine, Qt::FlatCap));
    p.drawArc(box, start, int(span * clamp01(value)));
    // ticks
    for (int i = 0; i <= 10; i++) {
        const double a = qDegreesToRadians(225.0 - 27.0 * i);
        const double r1 = r * 0.8, r2 = r * (i % 5 == 0 ? 0.68 : 0.74);
        p.setPen(QPen(alpha(hud, i >= 9 ? 0.9 : 0.5), 1));
        p.drawLine(QPointF(c.x() + r1 * std::cos(a), c.y() - r1 * std::sin(a)), QPointF(c.x() + r2 * std::cos(a), c.y() - r2 * std::sin(a)));
    }
    // needle
    const double a = qDegreesToRadians(225.0 - 270.0 * clamp01(value));
    p.setPen(QPen(hot ? m_flameCore : hud, 2 * u, Qt::SolidLine, Qt::RoundCap));
    p.drawLine(c, QPointF(c.x() + r * 0.86 * std::cos(a), c.y() - r * 0.86 * std::sin(a)));
    p.setPen(Qt::NoPen);
    p.setBrush(hud);
    p.drawEllipse(c, 3 * u, 3 * u);

    p.setPen(hud);
    p.setFont(mono(12 * u, true));
    p.drawText(QRectF(c.x() - r * 1.4, c.y() + r * 0.62, r * 2.8, 18 * u), Qt::AlignCenter, readout);
    p.setPen(alpha(hud, 0.6));
    p.setFont(mono(9 * u));
    p.drawText(QRectF(c.x() - r * 1.4, c.y() + r * 0.62 + 18 * u, r * 2.8, 14 * u), Qt::AlignCenter, name);
}

void LaunchSequence::paintFinale(QPainter& p, QPointF c, double R, const QString& subtitle)
{
    const double w = width(), h = height();
    const double u = qMax(0.6, qMin(w / 1280.0, h / 800.0));
    const double st = stageTime();

    // anamorphic flare through the nozzle
    {
        const double a = easeOut(st / 300.0) * (1 - 0.5 * clamp01((st - 900) / 1200.0));
        QLinearGradient g(0, c.y(), w, c.y());
        g.setColorAt(0, QColor(0, 0, 0, 0));
        g.setColorAt(0.5, alpha(m_flameCore, 0.85 * a));
        g.setColorAt(1, QColor(0, 0, 0, 0));
        p.fillRect(QRectF(0, c.y() - 2.5 * u, w, 5 * u), g);
        QLinearGradient g2(0, c.y(), w, c.y());
        g2.setColorAt(0, QColor(0, 0, 0, 0));
        g2.setColorAt(0.5, alpha(m_flame, 0.35 * a));
        g2.setColorAt(1, QColor(0, 0, 0, 0));
        p.fillRect(QRectF(0, c.y() - 14 * u, w, 28 * u), g2);
    }

    // the emblem comes off the tail cone and fills the screen
    const double e = easeOut((st - 200) / 800.0);
    if (e > 0) {
        const double size = lerp(R * 0.5, qMin(w, h) * 0.42, e);
        const QPointF ec(c.x(), lerp(c.y(), h * 0.42, e));
        QRadialGradient glow(ec, size * 0.9);
        glow.setColorAt(0, alpha(m_accent, 0.55 * e));
        glow.setColorAt(1, QColor(0, 0, 0, 0));
        p.setPen(Qt::NoPen);
        p.setBrush(glow);
        p.drawEllipse(ec, size * 0.9, size * 0.9);
        p.save();
        p.setOpacity(p.opacity() * e);
        p.drawImage(QRectF(ec.x() - size / 2, ec.y() - size / 2, size, size), m_emblem);
        p.restore();

        const double t = clamp01((st - 650) / 500.0);
        if (t > 0) {
            QFont f = font();
            f.setPixelSize(int(40 * u));
            f.setWeight(QFont::Black);
            f.setLetterSpacing(QFont::AbsoluteSpacing, lerp(30, 8, easeOut(t)) * u);
            p.setFont(f);
            p.setPen(alpha(m_hud, t));
            p.drawText(QRectF(0, ec.y() + size / 2 + 10 * u, w, 50 * u), Qt::AlignCenter, m_brand);
            QFont f2 = mono(14 * u, true);
            f2.setLetterSpacing(QFont::AbsoluteSpacing, 6 * u);
            p.setFont(f2);
            p.setPen(alpha(m_hud, clamp01((st - 900) / 400.0) * 0.85));
            p.drawText(QRectF(0, ec.y() + size / 2 + 60 * u, w, 24 * u), Qt::AlignCenter, subtitle);
        }
    }

    // white-out as the jet goes
    const double flash = st < 1650 ? 0 : st < 1900 ? (st - 1650) / 250.0 : 1 - (st - 1900) / 500.0;
    if (flash > 0) {
        QRadialGradient g(c, qMax(w, h));
        g.setColorAt(0, alpha(QColor(255, 255, 255), clamp01(flash)));
        g.setColorAt(1, alpha(m_flameCore, clamp01(flash) * 0.6));
        p.fillRect(rect().adjusted(-20, -20, 20, 20), g);
    }
}

// ------------------------------------------------------------------------------------------------ stellar cannon

void LaunchSequence::paintWarp(QPainter& p, QPointF c)
{
    // stars streaming out of the tunnel towards the viewer
    const double w = width(), h = height();
    const double scale = qMax(w, h) * 0.18;
    const double streak = 0.015 + m_spool * m_spool * 0.06 + (m_stage == Stage::Takeoff ? 0.25 * easeOut(stageTime() / 500.0) : 0.0);
    for (const auto& star : m_stars) {
        const double z = star.z();
        const QPointF a(c.x() + star.x() / z * scale, c.y() + star.y() / z * scale);
        const double z2 = z + streak;
        const QPointF b(c.x() + star.x() / z2 * scale, c.y() + star.y() / z2 * scale);
        const double bright = clamp01((1.1 - z) * 1.2);
        p.setPen(QPen(alpha(mix(QColor(200, 210, 235), m_flameCore, 0.3), bright), qMax(0.8, 2.2 * (1 - z))));
        p.drawLine(a, b);
    }
}

void LaunchSequence::paintCannon(QPainter& p, QPointF c, double R)
{
    const qint64 now = elapsed();
    const double st = stageTime();
    const double charge = m_spool;
    const double fire = m_stage == Stage::Takeoff ? easeOut(st / 400.0) : 0.0;
    const int N = 10;
    auto scaleAt = [](double i) { return 1.0 / (1.0 + 0.42 * i); };

    // the captive star at the far end
    const double Rs = R * 0.25 * (1 + 0.3 * charge + 0.5 * fire);
    {
        const double flicker = 1 + 0.04 * std::sin(now * 0.021) + 0.03 * std::sin(now * 0.057);
        QRadialGradient corona(c, Rs * 4.2 * flicker);
        corona.setColorAt(0, alpha(m_flameCore, 0.9));
        corona.setColorAt(0.22, alpha(m_flame, 0.55 + 0.3 * charge));
        corona.setColorAt(0.5, alpha(m_flame, 0.12 + 0.2 * charge));
        corona.setColorAt(1, QColor(0, 0, 0, 0));
        p.setPen(Qt::NoPen);
        p.setBrush(corona);
        p.drawEllipse(c, Rs * 4.2 * flicker, Rs * 4.2 * flicker);
        // flares licking off the surface
        for (int k = 0; k < 12; k++) {
            const double a = k * 2 * M_PI / 12 + now / 6000.0 * (k % 2 ? 1 : -1);
            const double len = Rs * (1.5 + 0.6 * std::sin(now / 380.0 + k * 1.7) + charge);
            QPainterPath ray;
            ray.moveTo(c.x() + Rs * 0.8 * std::cos(a - 0.12), c.y() + Rs * 0.8 * std::sin(a - 0.12));
            ray.lineTo(c.x() + len * std::cos(a), c.y() + len * std::sin(a));
            ray.lineTo(c.x() + Rs * 0.8 * std::cos(a + 0.12), c.y() + Rs * 0.8 * std::sin(a + 0.12));
            ray.closeSubpath();
            p.setBrush(alpha(m_flame, 0.22 + 0.2 * charge));
            p.drawPath(ray);
        }
        QRadialGradient body(c, Rs);
        body.setColorAt(0, QColor(255, 255, 255));
        body.setColorAt(0.6, m_flameCore);
        body.setColorAt(1, mix(m_flameCore, m_flame, 0.6));
        p.setBrush(body);
        p.drawEllipse(c, Rs, Rs);
    }

    // accelerator rings, far to near: they light up from the star outwards as the charge builds
    const double pulsePeriod = 1500 - 1000 * charge;
    const double pulse = (1 - std::fmod(now / pulsePeriod, 1.0)) * (N + 1) - 1;  // ring index the energy wave is at
    const double clampAngles[3] = { 0.26, 2.36, 4.45 };
    for (int i = N - 1; i >= 0; i--) {
        const double sc = scaleAt(i);
        const double r = R * 1.32 * sc;
        const double bw = R * 0.12 * sc;
        const double lit = qMax(clamp01(charge * N * 1.15 - (N - 1 - i)), fire);
        const double wave = (m_stage == Stage::Preflight ? 0.15 : 0.35 + charge) * std::exp(-std::pow(i - pulse, 2) / 0.6);
        const double depthShade = 0.35 + 0.65 * sc;

        // rails back to the next ring out
        if (i < N - 1) {
            const double sc2 = scaleAt(i + 1);
            p.setPen(QPen(QColor(int(60 * depthShade), int(64 * depthShade), int(74 * depthShade)), qMax(1.0, 5 * sc)));
            for (double a : clampAngles)
                p.drawLine(QPointF(c.x() + (r + bw * 0.5) * std::cos(a), c.y() + (r + bw * 0.5) * std::sin(a)),
                           QPointF(c.x() + (R * 1.32 * sc2 + R * 0.06 * sc2) * std::cos(a), c.y() + (R * 1.32 * sc2 + R * 0.06 * sc2) * std::sin(a)));
        }

        // the ring band
        QConicalGradient metal(c, 30 + i * 11);
        metal.setColorAt(0.0, QColor(int(70 * depthShade), int(74 * depthShade), int(84 * depthShade)));
        metal.setColorAt(0.25, QColor(int(150 * depthShade), int(156 * depthShade), int(170 * depthShade)));
        metal.setColorAt(0.5, QColor(int(50 * depthShade), int(54 * depthShade), int(62 * depthShade)));
        metal.setColorAt(0.75, QColor(int(120 * depthShade), int(126 * depthShade), int(140 * depthShade)));
        metal.setColorAt(1.0, QColor(int(70 * depthShade), int(74 * depthShade), int(84 * depthShade)));
        QPainterPath band;
        band.addEllipse(c, r + bw / 2, r + bw / 2);
        band.addEllipse(c, r - bw / 2, r - bw / 2);
        band.setFillRule(Qt::OddEvenFill);
        p.setPen(QPen(QColor(0, 0, 0, 150), 1));
        p.setBrush(metal);
        p.drawPath(band);

        // energised inner edge
        const double glow = clamp01(lit * 0.75 + wave);
        if (glow > 0.01) {
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(alpha(m_flame, glow * 0.35), bw * 0.9));
            p.drawEllipse(c, r - bw * 0.5, r - bw * 0.5);
            p.setPen(QPen(alpha(m_flameCore, glow), qMax(1.0, 3.5 * sc)));
            p.drawEllipse(c, r - bw * 0.5, r - bw * 0.5);
        }

        // clamps with status lights
        for (int k = 0; k < 6; k++) {
            const double a = k * M_PI / 3 + 0.26 + (i % 2 ? M_PI / 6 : 0);
            p.save();
            p.translate(c.x() + r * std::cos(a), c.y() + r * std::sin(a));
            p.rotate(qRadiansToDegrees(a) + 90);
            p.setPen(QPen(QColor(0, 0, 0, 160), 1));
            p.setBrush(QColor(int(110 * depthShade), int(114 * depthShade), int(126 * depthShade)));
            p.drawRect(QRectF(-bw * 0.8, -bw * 0.75, bw * 1.6, bw * 1.5));
            p.setPen(Qt::NoPen);
            p.setBrush(lit > 0.5 ? alpha(m_hud, 0.95) : QColor(60, 20, 20));
            p.drawEllipse(QPointF(0, 0), qMax(1.0, bw * 0.18), qMax(1.0, bw * 0.18));
            p.restore();
        }
    }

    // energy streaming down the barrel towards the viewer
    if (charge > 0.12) {
        for (int k = 0; k < 28; k++) {
            const double depth = (1 - std::fmod(now / (1800 - 1200 * charge) + k / 28.0, 1.0)) * (N - 1);
            const double sc = scaleAt(depth);
            const double a = k * 2.399 + now / 900.0;
            const double r = R * 1.32 * sc * 0.82;
            p.setPen(Qt::NoPen);
            p.setBrush(alpha(m_flameCore, clamp01((charge - 0.12) * 1.6) * (0.4 + 0.6 * sc)));
            p.drawEllipse(QPointF(c.x() + r * std::cos(a), c.y() + r * std::sin(a)), 2.5 * sc + 0.6, 2.5 * sc + 0.6);
        }
    }

    // the emblem in the heart of the star
    {
        const double fade = m_stage == Stage::Takeoff ? easeOut((st - 200) / 600.0) : 0.0;
        if (fade < 1) {
            p.save();
            p.setOpacity(p.opacity() * (1 - fade));
            const double s = Rs * 1.05;
            p.drawImage(QRectF(c.x() - s / 2, c.y() - s / 2, s, s), m_emblem);
            p.restore();
        }
    }

    // the shot: a wall of light coming down the barrel
    if (m_stage == Stage::Takeoff && st < 900) {
        const double t = clamp01(st / 520.0);
        const double radius = lerp(Rs, std::hypot(width(), height()), t * t);
        QRadialGradient beam(c, radius);
        beam.setColorAt(0, alpha(QColor(255, 255, 255), 1 - st / 900.0));
        beam.setColorAt(0.6, alpha(m_flameCore, (1 - st / 900.0) * 0.85));
        beam.setColorAt(1, alpha(m_flame, 0));
        p.setPen(Qt::NoPen);
        p.setBrush(beam);
        p.drawEllipse(c, radius, radius);
        for (int k = 0; k < 3; k++) {
            const double ph = clamp01(st / 700.0 - k * 0.12);
            if (ph <= 0 || ph >= 1)
                continue;
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(alpha(m_flameCore, 1 - ph), 3 + 10 * (1 - ph)));
            const double rr = lerp(R * 0.3, std::hypot(width(), height()) * 0.7, ph);
            p.drawEllipse(c, rr, rr);
        }
    }
}

// ------------------------------------------------------------------------------------------------ orbital elevator

QPointF LaunchSequence::stationHub() const
{
    return QPointF(width() * 0.5, height() * 0.3);
}

void LaunchSequence::paintElevator(QPainter& p)
{
    const qint64 now = elapsed();
    const double w = width(), h = height();
    const double u = qMax(0.6, qMin(w / 1280.0, h / 800.0));
    const double st = stageTime();
    const double alt = altitude();
    const double dock = m_stage == Stage::Takeoff ? easeOut((st - 700) / 500.0) : 0.0;

    // sky, sliding down past the climber
    for (const auto& star : m_stars) {
        const double layer = star.z();
        const double y = std::fmod(star.y() + m_runway * layer, 1.0) * h;
        const double size = 0.5 + 1.4 * layer;
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(210, 220, 240, int(60 + 150 * layer)));
        p.drawEllipse(QPointF(star.x() * w, y), size * u, size * u);
    }

    // the planet falling away below
    const double PR = w * 1.25;
    const double top = lerp(h * 0.74, h * 1.12, easeInOut(alt));
    const QPointF pc(w * 0.5, top + PR);
    {
        // atmosphere
        for (int k = 0; k < 3; k++) {
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(QColor(90, 170, 255, 90 - k * 28), (6 + k * 10) * u));
            p.drawEllipse(pc, PR + (3 + k * 7) * u, PR + (3 + k * 7) * u);
        }
        QLinearGradient ground(0, top, 0, top + h * 0.35);
        ground.setColorAt(0, QColor(28, 58, 108));
        ground.setColorAt(0.25, QColor(12, 26, 52));
        ground.setColorAt(1, QColor(4, 8, 16));
        p.setPen(Qt::NoPen);
        p.setBrush(ground);
        p.drawEllipse(pc, PR, PR);
        // city lights on the night side
        QRandomGenerator rng(4242);
        for (int i = 0; i < 160; i++) {
            const double a = (rng.generateDouble() - 0.5) * 0.55;
            const double d = PR * (0.004 + 0.05 * rng.generateDouble() * rng.generateDouble());
            const QPointF pt(pc.x() + (PR - d) * std::sin(a), pc.y() - (PR - d) * std::cos(a));
            if (pt.y() > h + 4)
                continue;
            p.setBrush(QColor(255, 205, 130, int(80 + 140 * rng.generateDouble())));
            const double sz = (0.6 + rng.generateDouble()) * u;
            p.drawEllipse(pt, sz, sz);
        }
    }

    // the station, growing as we come up to it
    const QPointF hub = stationHub();
    const double ringA = w * lerp(0.15, 0.2, alt);
    const double ringB = ringA * 0.28;
    const double hubR = ringA * 0.16;
    const double spin = now / 5200.0;
    auto onRing = [&](double a, double scale = 1.0) {
        return QPointF(hub.x() + ringA * scale * std::cos(a), hub.y() + ringB * scale * std::sin(a));
    };
    const QColor metalLight(150, 156, 170), metalDark(56, 60, 70);
    const double bandW = qMax(4.0, ringA * 0.07);

    // back half of the ring (upper arc on screen), then spokes, hub, front half
    auto drawRingHalf = [&](bool back) {
        QPainterPath arc;
        const int steps = 80;
        for (int i = 0; i <= steps; i++) {
            const double a = back ? M_PI + i * M_PI / steps : i * M_PI / steps;
            const QPointF pt = onRing(a);
            i == 0 ? arc.moveTo(pt) : arc.lineTo(pt);
        }
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(back ? metalDark : metalLight, bandW, Qt::SolidLine, Qt::FlatCap));
        p.drawPath(arc);
        p.setPen(QPen(QColor(0, 0, 0, 120), 1));
        p.drawPath(arc);
        // habitat windows and modules turning with the ring
        for (int k = 0; k < 24; k++) {
            double a = std::fmod(spin + k * 2 * M_PI / 24, 2 * M_PI);
            const bool isBack = a > M_PI;
            if (isBack != back)
                continue;
            const QPointF pt = onRing(a);
            const double near = 0.5 + 0.5 * std::sin(a);  // 1 at the front of the ring
            p.setPen(Qt::NoPen);
            const bool lit = k % 3 != 0 || dock > 0.5;
            p.setBrush(lit ? alpha(QColor(255, 226, 160), 0.35 + 0.6 * near) : alpha(metalDark, 0.9));
            p.drawRect(QRectF(pt.x() - bandW * 0.35, pt.y() - bandW * 0.22, bandW * 0.7, bandW * 0.44));
        }
    };
    drawRingHalf(true);
    // spokes
    p.setPen(QPen(metalDark, qMax(2.0, bandW * 0.35)));
    for (int k = 0; k < 6; k++) {
        const double a = spin + k * M_PI / 3;
        p.drawLine(hub, onRing(a));
    }
    // mast and solar arrays above the hub
    {
        const double mastTop = hub.y() - ringA * 0.42;
        p.setPen(QPen(metalLight, qMax(2.0, bandW * 0.3)));
        p.drawLine(QPointF(hub.x(), hub.y() - hubR), QPointF(hub.x(), mastTop));
        for (int k = 0; k < 2; k++) {
            const double y = mastTop + k * ringA * 0.14;
            for (int sx : { -1, 1 }) {
                QRectF panel(sx > 0 ? hub.x() + 4 * u : hub.x() - 4 * u - ringA * 0.3, y - ringA * 0.035, ringA * 0.3, ringA * 0.07);
                QLinearGradient g(panel.topLeft(), panel.bottomRight());
                g.setColorAt(0, QColor(30, 50, 110));
                g.setColorAt(0.5, QColor(70, 100, 170));
                g.setColorAt(1, QColor(24, 40, 90));
                p.setPen(QPen(QColor(150, 170, 220, 120), 1));
                p.setBrush(g);
                p.drawRect(panel);
            }
        }
        // beacon
        if (int(now / 700) % 2 == 0) {
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(255, 80, 70));
            p.drawEllipse(QPointF(hub.x(), mastTop - 3 * u), 3 * u, 3 * u);
        }
    }
    // tether from the planet to the docking port
    const double base = top;
    const double portY = hub.y() + hubR;
    {
        QLinearGradient g(0, portY, 0, base);
        g.setColorAt(0, alpha(m_hud, 0.9));
        g.setColorAt(1, alpha(m_hud, 0.35));
        p.setPen(QPen(QBrush(g), 2 * u));
        p.drawLine(QPointF(hub.x(), portY), QPointF(hub.x(), base));
        // markers sliding down as we climb
        p.setPen(QPen(alpha(m_hud, 0.6), 1));
        const double gap = 26 * u;
        const double off = std::fmod(m_runway * h * 4, gap);
        for (double y = portY + off; y < base; y += gap)
            p.drawLine(QPointF(hub.x() - 4 * u, y), QPointF(hub.x() + 4 * u, y));
        // ground station
        QPolygonF tower;
        tower << QPointF(hub.x() - 26 * u, base + 2 * u) << QPointF(hub.x() + 26 * u, base + 2 * u) << QPointF(hub.x() + 7 * u, base - 22 * u)
              << QPointF(hub.x() - 7 * u, base - 22 * u);
        p.setPen(QPen(QColor(0, 0, 0, 160), 1));
        p.setBrush(QColor(70, 76, 90));
        p.drawPolygon(tower);
    }
    // hub with the emblem
    {
        QRadialGradient g(hub - QPointF(hubR * 0.3, hubR * 0.3), hubR * 1.4);
        g.setColorAt(0, QColor(170, 176, 190));
        g.setColorAt(1, QColor(40, 43, 52));
        p.setPen(QPen(alpha(m_hud, 0.5 + 0.5 * dock), 1.5));
        p.setBrush(g);
        p.drawEllipse(hub, hubR, hubR);
        const double fade = m_stage == Stage::Takeoff ? easeOut((st - 200) / 600.0) : 0.0;
        if (fade < 1) {
            p.save();
            p.setOpacity(p.opacity() * (1 - fade));
            const double s = hubR * 1.7;
            p.drawImage(QRectF(hub.x() - s / 2, hub.y() - s / 2, s, s), m_emblem);
            p.restore();
        }
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(90, 96, 110));
        p.drawRect(QRectF(hub.x() - hubR * 0.35, portY - hubR * 0.12, hubR * 0.7, hubR * 0.24));
    }
    drawRingHalf(false);

    // the climber
    {
        const double carH = 30 * u, carW = 18 * u;
        const double y = lerp(base - 22 * u - carH / 2, portY + carH / 2 + 2 * u, alt);
        const QPointF car(hub.x(), y);
        // light trail
        if (m_stage != Stage::Preflight) {
            QLinearGradient trail(0, y, 0, y + h * 0.25 * m_spool);
            trail.setColorAt(0, alpha(m_flame, 0.6));
            trail.setColorAt(1, alpha(m_flame, 0));
            p.setPen(Qt::NoPen);
            p.setBrush(trail);
            p.drawRect(QRectF(car.x() - 3 * u, y, 6 * u, h * 0.25 * m_spool));
        }
        QRadialGradient halo(car, carH * 1.6);
        halo.setColorAt(0, alpha(m_flame, 0.45 + 0.3 * m_spool));
        halo.setColorAt(1, alpha(m_flame, 0));
        p.setBrush(halo);
        p.drawEllipse(car, carH * 1.6, carH * 1.6);
        p.setPen(QPen(QColor(0, 0, 0, 180), 1));
        p.setBrush(QColor(196, 200, 212));
        p.drawRoundedRect(QRectF(car.x() - carW / 2, y - carH / 2, carW, carH), 4 * u, 4 * u);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(255, 226, 160));
        for (int k = 0; k < 3; k++)
            p.drawRect(QRectF(car.x() - carW * 0.3, y - carH * 0.32 + k * carH * 0.24, carW * 0.6, carH * 0.12));
        // tracking box
        QColor hud = m_stage == Stage::Abort ? QColor(255, 70, 60) : m_hud;
        const double b = carH * 0.95, arm = 7 * u;
        p.setPen(QPen(alpha(hud, 0.9), 1.5));
        for (int sx : { -1, 1 })
            for (int sy : { -1, 1 }) {
                const QPointF k(car.x() + sx * b, car.y() + sy * b);
                p.drawLine(k, k - QPointF(sx * arm, 0));
                p.drawLine(k, k - QPointF(0, sy * arm));
            }
        p.setFont(mono(10 * u, true));
        p.drawText(QRectF(car.x() + b + 8 * u, car.y() - 16 * u, 200 * u, 14 * u), Qt::AlignLeft | Qt::AlignVCenter, tr("CLIMBER-1"));
        p.setPen(alpha(hud, 0.7));
        p.setFont(mono(10 * u));
        p.drawText(QRectF(car.x() + b + 8 * u, car.y() - 1 * u, 200 * u, 14 * u), Qt::AlignLeft | Qt::AlignVCenter,
                   QStringLiteral("%1 KM").arg(int(alt * 35786)));
    }

    // docking: rings of light run out across the station
    if (dock > 0) {
        for (int k = 0; k < 3; k++) {
            const double ph = clamp01((st - 700) / 900.0 - k * 0.15);
            if (ph <= 0 || ph >= 1)
                continue;
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(alpha(m_flameCore, 1 - ph), 2 + 6 * (1 - ph)));
            p.drawEllipse(hub, ringA * (0.2 + 1.4 * ph), ringB * (0.2 + 1.4 * ph));
        }
    }
}

// ------------------------------------------------------------------------------------------------ orbital strike

namespace {
constexpr int kMap = 160;        // landscape size in blocks
constexpr int kFall = 1100;      // ms from the bay to the ground
constexpr double kCrater = 21;   // crater radius in blocks
constexpr double kRim = 6;       // scorched rim around it

quint32 mixHash(int x, int y, quint32 seed)
{
    quint32 h = quint32(x) * 374761393u + quint32(y) * 668265263u + seed * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}

double noiseAt(int x, int y, quint32 seed)
{
    return (mixHash(x, y, seed) & 0xffffff) / double(0xffffff);
}

double smoothNoise(double x, double y, quint32 seed)
{
    const int xi = int(std::floor(x)), yi = int(std::floor(y));
    double fx = x - xi, fy = y - yi;
    fx = fx * fx * (3 - 2 * fx);
    fy = fy * fy * (3 - 2 * fy);
    return lerp(lerp(noiseAt(xi, yi, seed), noiseAt(xi + 1, yi, seed), fx), lerp(noiseAt(xi, yi + 1, seed), noiseAt(xi + 1, yi + 1, seed), fx), fy);
}

double fbm(double x, double y, quint32 seed)
{
    double sum = 0, amp = 0.5, norm = 0;
    for (int o = 0; o < 4; o++) {
        sum += amp * smoothNoise(x, y, seed + o * 101);
        norm += amp;
        x *= 2.03;
        y *= 2.03;
        amp *= 0.5;
    }
    return sum / norm;
}

QColor shade(const QColor& c, double f)
{
    return QColor(qBound(0, int(c.red() * f), 255), qBound(0, int(c.green() * f), 255), qBound(0, int(c.blue() * f), 255));
}

// distance from the target used for the crater, with a ragged edge
double craterDistance(int x, int y, quint32 seed)
{
    return std::hypot(x + 0.5 - kMap / 2.0, y + 0.5 - kMap / 2.0) + (noiseAt(x, y, seed + 21) - 0.5) * 2.8;
}

void drawTnt(QPainter& p, const QRectF& r, double flash, bool dud)
{
    const QColor body = dud ? QColor(105, 105, 105) : QColor(204, 42, 32);
    const QColor band = dud ? QColor(170, 170, 170) : QColor(236, 232, 226);
    p.setPen(Qt::NoPen);
    p.setBrush(mix(body, Qt::white, flash));
    p.drawRect(r);
    // darker stripes down the body and a light band round the middle, like a stick bundle
    p.setBrush(mix(shade(body, 0.72), Qt::white, flash));
    for (double fx : { 0.22, 0.5, 0.78 })
        p.drawRect(QRectF(r.left() + r.width() * fx - r.width() * 0.05, r.top(), r.width() * 0.1, r.height()));
    p.setBrush(mix(band, Qt::white, flash));
    p.drawRect(QRectF(r.left(), r.top() + r.height() * 0.36, r.width(), r.height() * 0.28));
    p.setBrush(mix(shade(body, 0.45), Qt::white, flash));
    p.drawRect(QRectF(r.left() + r.width() * 0.38, r.top() + r.height() * 0.44, r.width() * 0.24, r.height() * 0.12));
    // fuse on top
    p.setBrush(QColor(60, 52, 44));
    p.drawRect(QRectF(r.center().x() - r.width() * 0.06, r.top() + r.height() * 0.06, r.width() * 0.12, r.height() * 0.14));
}
}  // namespace

void LaunchSequence::buildStrikeMap()
{
    m_seed = quint32(qHash(m_name)) ^ 0x5eedu;
    m_gridCoords = QPoint(int(m_seed % 20000) - 10000, int((m_seed / 20000) % 20000) - 10000);
    const double mid = kMap / 2.0;

    QVector<double> height(kMap * kMap);
    for (int y = 0; y < kMap; y++)
        for (int x = 0; x < kMap; x++) {
            const double d = std::hypot(x + 0.5 - mid, y + 0.5 - mid);
            height[y * kMap + x] = fbm(x / 36.0, y / 36.0, m_seed) * 1.3 - 0.15 + 0.24 * std::exp(-d * d / (2 * 20.0 * 20.0));
        }
    auto H = [&](int x, int y) { return height[qBound(0, y, kMap - 1) * kMap + qBound(0, x, kMap - 1)]; };

    m_terrain = QImage(kMap, kMap, QImage::Format_RGB32);
    for (int y = 0; y < kMap; y++)
        for (int x = 0; x < kMap; x++) {
            const double h = H(x, y);
            const double jitter = 0.95 + 0.1 * noiseAt(x, y, m_seed + 7);
            QColor c;
            bool land = true;
            if (h < 0.36) {
                c = mix(QColor(40, 66, 160), QColor(62, 108, 206), clamp01((h - 0.26) / 0.1));
                land = false;
            } else if (h < 0.395) {
                c = QColor(219, 207, 152);
            } else if (h < 0.64) {
                c = mix(QColor(110, 170, 72), QColor(80, 136, 52), (h - 0.395) / 0.245);
            } else if (h < 0.74) {
                c = QColor(86, 118, 66);
            } else if (h < 0.84) {
                c = QColor(126, 126, 126);
            } else {
                c = QColor(236, 240, 246);
            }
            if (land) {
                // map-style relief: a step up from the block to the north reads lighter, a step down darker
                const int lv = int(h * 30), north = int(H(x, y - 1) * 30);
                c = shade(c, (lv > north ? 1.1 : lv < north ? 0.8 : 1.0) * jitter);
            } else {
                c = shade(c, 0.97 + 0.06 * noiseAt(x, y, m_seed + 9));
            }
            m_terrain.setPixelColor(x, y, c);
        }

    // trees
    for (int y = 1; y < kMap - 1; y++)
        for (int x = 1; x < kMap - 1; x++) {
            const double h = H(x, y);
            if (h < 0.41 || h > 0.70 || noiseAt(x, y, m_seed + 11) > 0.028 || std::hypot(x - mid, y - mid) < 10)
                continue;
            for (int dy = -1; dy <= 1; dy++)
                for (int dx = -1; dx <= 1; dx++) {
                    if (H(x + dx, y + dy) < 0.395)
                        continue;
                    const double f = (dx == 0 && dy == 0 ? 1.18 : dx + dy > 0 ? 0.82 : 1.0) * (0.92 + 0.14 * noiseAt(x + dx, y + dy, m_seed + 13));
                    m_terrain.setPixelColor(x + dx, y + dy, shade(QColor(48, 98, 34), f));
                }
        }

    // a dirt road out of the base (planks where it crosses water)
    for (int x = int(mid) + 6; x < kMap; x++) {
        const int y0 = int(mid) - 1 + int(std::lround((smoothNoise(x / 16.0, 0.5, m_seed + 3) - 0.5) * 14));
        for (int y = y0; y < y0 + 2; y++) {
            if (y < 0 || y >= kMap)
                continue;
            const bool water = H(x, y) < 0.36;
            const QColor road = water ? QColor(162, 130, 80) : QColor(148, 116, 74);
            m_terrain.setPixelColor(x, y, shade(road, 0.9 + 0.15 * noiseAt(x, y, m_seed + 17)));
        }
    }
    // the target: a small walled base with a pitched roof
    for (int y = int(mid) - 5; y <= int(mid) + 5; y++)
        for (int x = int(mid) - 5; x <= int(mid) + 5; x++) {
            const bool wall = qAbs(x - int(mid)) == 5 || qAbs(y - int(mid)) == 5;
            QColor c;
            if (wall)
                c = shade(QColor(122, 122, 122), 0.82 + 0.3 * noiseAt(x, y, m_seed + 19));
            else if (y == int(mid))
                c = QColor(112, 86, 52);
            else
                c = shade(QColor(170, 138, 86), (y < int(mid) ? 1.08 : 0.86) * (0.95 + 0.08 * noiseAt(x, y, m_seed + 23)));
            m_terrain.setPixelColor(x, y, c);
        }

    // what's left once it has gone off
    m_crater = m_terrain.copy();
    for (int y = 0; y < kMap; y++)
        for (int x = 0; x < kMap; x++) {
            const double d = craterDistance(x, y, m_seed);
            if (d < kCrater) {
                const double t = 1 - (d / kCrater) * (d / kCrater);
                QColor base = noiseAt(x, y, m_seed + 27) < 0.45 ? QColor(114, 114, 114) : QColor(122, 86, 57);
                if (noiseAt(x, y, m_seed + 29) < 0.06)
                    base = QColor(38, 34, 32);
                // inner walls: the side facing the light reads brighter
                const double wall = (y + 0.5 - mid) / kCrater * 0.18;
                m_crater.setPixelColor(x, y, shade(base, (1.0 - 0.52 * t + wall) * (0.92 + 0.14 * noiseAt(x, y, m_seed + 31))));
            } else if (d < kCrater + kRim) {
                const double k = 1 - (d - kCrater) / kRim;
                m_crater.setPixelColor(x, y, mix(m_terrain.pixelColor(x, y), QColor(52, 44, 38), k * (0.55 + 0.35 * noiseAt(x, y, m_seed + 33))));
            }
        }
    m_groundRadius = -1;
    updateStrikeGround(0);

    // flat blocky clouds high above
    m_clouds = QImage(110, 110, QImage::Format_ARGB32_Premultiplied);
    for (int y = 0; y < m_clouds.height(); y++)
        for (int x = 0; x < m_clouds.width(); x++) {
            const bool cloud = fbm(x / 9.0, y / 9.0, m_seed + 41) > 0.58;
            m_clouds.setPixel(x, y, cloud ? qRgba(235, 238, 242, 235) : 0);
        }

    // rings of charges round the target, inner ones first
    m_charges.clear();
    m_charges.append({ QPointF(mid, mid), 0, -1 });
    for (int k = 1; k <= 6; k++) {
        const int n = 6 * k;
        for (int i = 0; i < n; i++) {
            const double a = k * 0.45 + i * 2 * M_PI / n;
            const double r = 3.1 * k;
            m_charges.append({ QPointF(std::floor(mid + r * std::cos(a)) + 0.5, std::floor(mid + r * std::sin(a)) + 0.5), k, -1 });
        }
    }
}

void LaunchSequence::updateStrikeGround(double radius)
{
    if (std::abs(radius - m_groundRadius) < 0.05)
        return;
    m_groundRadius = radius;
    QImage ground = m_terrain.copy();
    if (radius > 0)
        for (int y = 0; y < kMap; y++)
            for (int x = 0; x < kMap; x++)
                if (craterDistance(x, y, m_seed) < radius)
                    ground.setPixel(x, y, m_crater.pixel(x, y));
    // pre-scaled with hard edges, so blocks stay crisp when the view rotates
    m_groundBig = ground.scaled(kMap * 4, kMap * 4, Qt::IgnoreAspectRatio, Qt::FastTransformation);
}

void LaunchSequence::armStrike(qint64 now)
{
    if (m_stage == Stage::Takeoff) {
        // fire called before the bay was empty: everything still up there (or not yet dropped) comes down together,
        // landing before the ripple reaches it. Only once, on the fire.
        if (m_strikeDropped)
            return;
        m_strikeDropped = true;
        for (int i = 0; i < m_charges.size(); i++)
            if (m_charges[i].launched < 0 || m_charges[i].launched > now - kFall + 320)
                m_charges[i].launched = now - kFall + 320 + i % 12 * 12;
        return;
    }
    int want = 0;
    if (m_stage == Stage::Ignition)
        want = int(clamp01((m_spool - 0.14) / 0.7) * m_charges.size());
    qint64 next = now;
    for (const auto& ch : m_charges)
        if (ch.launched >= 0)
            next = qMax(next, ch.launched + 70);
    for (int i = 0; i < want; i++)
        if (m_charges[i].launched < 0) {
            m_charges[i].launched = next;
            next += 70;
        }
}

int LaunchSequence::deployedCharges() const
{
    const qint64 now = elapsed();
    int n = 0;
    for (const auto& ch : m_charges)
        if (ch.launched >= 0 && now - ch.launched >= kFall)
            n++;
    return n;
}

qint64 LaunchSequence::detonationAt(int i) const
{
    const auto& ch = m_charges[i];
    // a ripple from the centre outwards, but never before the charge is on the ground
    const qint64 ripple = m_stageStart + 250 + ch.ring * 110 + qint64(noiseAt(i, 0, m_seed + 51) * 60);
    return qMax(ripple, ch.launched + kFall + 40);
}

int LaunchSequence::takeoffLength() const
{
    return m_style == Style::Strike ? kTakeoff + kFinaleDelay : kTakeoff;
}

double LaunchSequence::strikeLock() const
{
    switch (m_stage) {
        case Stage::Preflight:
            return 0;
        case Stage::Ignition:
            return easeInOut(stageTime() / 1300.0);
        default:
            return 1;
    }
}

void LaunchSequence::strikeCamera(QPointF& cam, double& scale, double& angle) const
{
    const qint64 now = elapsed();
    const double st = stageTime();
    const double lock = strikeLock();
    // the view hunts around for the target, then settles on it and slowly drops lower as the payload goes down
    cam = QPointF(kMap / 2.0, kMap / 2.0) + QPointF(8 * std::sin(now / 2300.0), 6 * std::cos(now / 3100.0)) * (1 - lock);
    double zoom = 0;
    switch (m_stage) {
        case Stage::Preflight:
            zoom = 0.03 + 0.03 * std::sin(now / 3000.0);
            break;
        case Stage::Ignition:
        case Stage::Abort:
            zoom = 0.06 + 0.6 * clamp01(m_spool);
            break;
        case Stage::Takeoff:
            // punch in on the fire, then pull back to take in the crater
            zoom = 0.06 + 0.6 * clamp01(m_spool) - 0.45 * easeInOut((st - 250) / 1700.0);
            break;
    }
    const double s0 = std::hypot(double(width()), double(height())) / (kMap - 30);
    scale = s0 * std::pow(3.0, qMax(0.0, zoom));
    angle = now * 0.00004;
}

void LaunchSequence::paintStrike(QPainter& p)
{
    const qint64 now = elapsed();
    const double w = width(), h = height();
    const double u = qMax(0.6, qMin(w / 1280.0, h / 800.0));
    const double st = stageTime();
    const bool fired = m_stage == Stage::Takeoff;
    const bool dud = m_stage == Stage::Abort;
    const QPointF target(kMap / 2.0, kMap / 2.0);
    const QPointF c(w * 0.5, h * 0.5);

    QPointF cam;
    double scale, angle;
    strikeCamera(cam, scale, angle);
    const double cs = std::cos(angle), sn = std::sin(angle);
    // ground point at a height (0 ground .. 1 the platform) to the screen
    auto project = [&](QPointF g, double y) {
        const QPointF d = g - cam;
        return c + QPointF(d.x() * cs - d.y() * sn, d.x() * sn + d.y() * cs) * (scale / (1 - y));
    };

    if (fired)
        updateStrikeGround((kCrater + kRim) * easeOut((st - 250) / 1000.0));

    // ---- ground level
    p.fillRect(rect().adjusted(-20, -20, 20, 20), QColor(40, 66, 160));
    p.save();
    QTransform groundT;
    groundT.translate(c.x(), c.y());
    groundT.rotateRadians(angle);
    groundT.scale(scale, scale);
    groundT.translate(-cam.x(), -cam.y());
    p.setTransform(groundT, true);
    p.drawImage(QRectF(0, 0, kMap, kMap), m_groundBig);

    p.setRenderHint(QPainter::Antialiasing, false);
    for (int i = 0; i < m_charges.size(); i++) {
        const auto& ch = m_charges[i];
        if (ch.launched < 0 || ch.launched > now)
            continue;
        const double f = double(now - ch.launched) / kFall;
        const QRectF block(ch.pos.x() - 0.5, ch.pos.y() - 0.5, 1, 1);
        if (f < 1) {
            // shadow sharpens as it comes down
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(0, 0, 0, int(110 * f * f)));
            p.drawRect(block.adjusted(0.1, 0.1, 0.1, 0.1));
            continue;
        }
        if (fired && now >= detonationAt(i))
            continue;
        double flash = 0;
        if (fired)
            flash = (now / 80) % 2 ? 0.85 : 0.0;  // primed
        else if (!dud && (now / 600 + i) % 9 == 0)
            flash = 0.25;
        drawTnt(p, block, flash, dud);
        // dust kicked up on landing
        const double a = (now - ch.launched - kFall) / 350.0;
        if (a < 1) {
            p.setRenderHint(QPainter::Antialiasing, true);
            p.setPen(QPen(QColor(230, 222, 200, int(150 * (1 - a))), 0.18));
            p.setBrush(Qt::NoBrush);
            p.drawEllipse(ch.pos, 0.6 + 1.3 * easeOut(a), 0.6 + 1.3 * easeOut(a));
            p.setRenderHint(QPainter::Antialiasing, false);
        }
    }
    p.setRenderHint(QPainter::Antialiasing, true);

    // explosions and the blast wave
    double blastGlow = 0;
    if (fired) {
        for (int i = 0; i < m_charges.size(); i++) {
            const double a = double(now - detonationAt(i));
            if (a < 0 || a > 1900)
                continue;
            const double r = 0.9 + 3.0 * easeOut(a / 380.0) + a / 1100.0;
            // white flash, a short orange fireball, then grey-brown smoke that thins out
            QColor col = a < 80 ? QColor(255, 252, 230) : mix(QColor(255, 226, 150), QColor(236, 112, 34), (a - 80) / 140.0);
            if (a > 220)
                col = mix(QColor(236, 112, 34), QColor(64, 60, 56), (a - 220) / 300.0);
            const double alphaOut = (a > 220 ? 0.75 : 1.0) * (1 - clamp01((a - 450) / 1400.0));
            blastGlow += a < 500 ? 1 - a / 500.0 : 0;
            QRadialGradient g(m_charges[i].pos, r);
            g.setColorAt(0, alpha(col, 0.95 * alphaOut));
            g.setColorAt(0.55, alpha(col, 0.5 * alphaOut));
            g.setColorAt(1, alpha(col, 0));
            p.setPen(Qt::NoPen);
            p.setBrush(g);
            p.drawEllipse(m_charges[i].pos, r, r);
        }
        if (st > 250) {
            const double t = clamp01((st - 250) / 1500.0);
            const double rs = 4 + 74 * easeOut(t);
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(QColor(150, 130, 105, int(110 * (1 - t))), 5));
            p.drawEllipse(target, rs * 0.93, rs * 0.93);
            p.setPen(QPen(QColor(255, 255, 255, int(200 * (1 - t))), 0.3 + 1.6 * (1 - t)));
            p.drawEllipse(target, rs, rs);
        }
    }
    p.restore();

    // ---- in the air: debris and charges on their way down (they get smaller as they fall away from us)
    if (fired) {
        p.setPen(Qt::NoPen);
        for (const auto& d : m_debris) {
            double a = (st - d.delay) / 1000.0;
            if (a < 0)
                continue;
            const double land = d.up / 1.6;
            a = qMin(a, land);
            const double y = qMax(0.0, d.up * a - 1.6 * a * a);
            const QPointF at = project(d.origin + d.dir * d.speed * a, y);
            const double size = scale * 0.85 / (1 - y);
            p.save();
            p.translate(at);
            p.rotate(qRadiansToDegrees(d.spin * a + angle));
            p.setBrush(d.colour);
            p.drawRect(QRectF(-size / 2, -size / 2, size, size));
            p.setBrush(shade(d.colour, 0.7));
            p.drawRect(QRectF(-size / 2, size * 0.2, size, size * 0.3));
            p.restore();
        }
    }
    for (const auto& ch : m_charges) {
        if (ch.launched < 0 || ch.launched > now)
            continue;
        const double f = double(now - ch.launched) / kFall;
        if (f >= 1)
            continue;
        const double y = 0.86 * (1 - f * f);  // gravity: slow out of the bay, fast at the end
        const QPointF at = project(ch.pos, y);
        const double size = scale / (1 - y);
        // a faint streak back towards the platform
        p.setPen(QPen(QColor(255, 210, 160, int(70 * f)), qMax(1.0, size * 0.12)));
        p.drawLine(at, project(ch.pos, qMin(0.95, y + 0.05)));
        p.save();
        p.translate(at);
        p.rotate(qRadiansToDegrees(angle) + (1 - f) * (90 + ch.ring * 25));
        drawTnt(p, QRectF(-size / 2, -size / 2, size, size), 0, dud);
        p.restore();
    }

    // ---- clouds far above the ground, cleared by the blast
    {
        const double zoomFade = clamp01(1 - (scale / (std::hypot(w, h) / (kMap - 30)) - 1) / 1.4);
        double a = 0.42 * zoomFade;
        if (fired)
            a *= 1 - easeOut((st - 250) / 500.0);
        if (a > 0.01) {
            const double k = scale / (1 - 0.6);
            p.save();
            p.setRenderHint(QPainter::SmoothPixmapTransform, false);
            p.setOpacity(p.opacity() * a);
            QTransform t;
            t.translate(c.x(), c.y());
            t.rotateRadians(angle);
            t.scale(k, k);
            t.translate(-cam.x(), -cam.y());
            p.setTransform(t, true);
            const double span = kMap * 1.5;
            const double drift = std::fmod(now * 0.0016, span);
            for (int i = -1; i <= 0; i++)
                p.drawImage(QRectF(kMap / 2.0 - span / 2 + drift + i * span, kMap / 2.0 - span / 2, span, span), m_clouds);
            p.restore();
        }
    }

    // ---- light from the blast
    if (fired) {
        const double flash = st < 250 ? 0 : 0.9 * std::exp(-(st - 250) / 260.0);
        if (flash > 0.01)
            p.fillRect(rect().adjusted(-20, -20, 20, 20), alpha(mix(QColor(255, 255, 255), m_flameCore, 0.3), flash));
        const double glow = qMin(1.0, blastGlow / 12.0);
        if (glow > 0.01) {
            QRadialGradient g(project(target, 0), 28 * scale);
            g.setColorAt(0, QColor(255, 170, 70, int(60 * glow)));
            g.setColorAt(1, QColor(255, 120, 40, 0));
            p.fillRect(rect(), g);
        }
    }

    // ---- targeting overlay on the ground
    QColor hud = dud ? mix(m_hud, QColor(255, 70, 60), st / 300.0) : m_hud;
    double overlay = fired ? 1 - easeOut(st / 450.0) : 1.0;
    if (overlay <= 0.01)
        return;
    const double lock = strikeLock();
    const QPointF tc = project(target, 0);
    p.save();
    p.setOpacity(p.opacity() * overlay);

    if (m_stage == Stage::Preflight) {
        // scan bar sweeping the map while it hunts
        const double sy = h * (0.12 + 0.76 * std::fmod(now / 2600.0, 1.0));
        QLinearGradient g(0, sy - 30 * u, 0, sy);
        g.setColorAt(0, alpha(hud, 0));
        g.setColorAt(1, alpha(hud, 0.22));
        p.fillRect(QRectF(0, sy - 30 * u, w, 30 * u), g);
        p.setPen(QPen(alpha(hud, 0.5), 1));
        p.drawLine(QPointF(0, sy), QPointF(w, sy));
    }

    // range rings in blocks
    p.setBrush(Qt::NoBrush);
    p.setFont(mono(10 * u));
    for (int r : { 10, 20, 30 }) {
        QPen pen(alpha(hud, 0.28), 1, Qt::DashLine);
        p.setPen(pen);
        p.drawEllipse(tc, r * scale, r * scale);
        p.setPen(alpha(hud, 0.5));
        p.drawText(QPointF(tc.x() + r * scale * 0.7071 + 4 * u, tc.y() - r * scale * 0.7071 - 4 * u), QStringLiteral("%1 M").arg(r));
    }
    // crosshair lines, open in the middle
    const double half = qBound(36 * u, lerp(16, 5.5, lock) * scale, 170 * u);
    p.setPen(QPen(alpha(hud, 0.35), 1));
    for (int sx : { -1, 1 }) {
        p.drawLine(QPointF(tc.x() + sx * half * 1.25, tc.y()), QPointF(tc.x() + sx * 32 * scale, tc.y()));
        p.drawLine(QPointF(tc.x(), tc.y() + sx * half * 1.25), QPointF(tc.x(), tc.y() + sx * 32 * scale));
    }
    // ticks turning round the lock box
    const double tr_ = half * 1.55;
    for (int i = 0; i < 48; i++) {
        const double a = now / 2600.0 * (lock > 0.99 ? 0.3 : 1.0) + i * 2 * M_PI / 48;
        const double len = (i % 4 == 0 ? 9 : 4) * u;
        p.setPen(QPen(alpha(hud, i % 4 == 0 ? 0.75 : 0.35), i % 4 == 0 ? 1.5 : 1));
        p.drawLine(QPointF(tc.x() + tr_ * std::cos(a), tc.y() + tr_ * std::sin(a)),
                   QPointF(tc.x() + (tr_ + len) * std::cos(a), tc.y() + (tr_ + len) * std::sin(a)));
    }
    // lock box: blinks while searching, solid once locked
    const bool show = lock > 0.99 || (now / 260) % 2 == 0 || m_stage != Stage::Preflight;
    if (show) {
        const double arm = half * 0.42;
        p.setPen(QPen(lock > 0.99 && !dud ? hud : alpha(hud, 0.85), 2.2 * u));
        for (int sx : { -1, 1 })
            for (int sy : { -1, 1 }) {
                const QPointF k(tc.x() + sx * half, tc.y() + sy * half);
                p.drawLine(k, k - QPointF(sx * arm, 0));
                p.drawLine(k, k - QPointF(0, sy * arm));
            }
        p.setPen(QPen(hud, 1.5 * u));
        p.drawLine(QPointF(tc.x() - 5 * u, tc.y()), QPointF(tc.x() + 5 * u, tc.y()));
        p.drawLine(QPointF(tc.x(), tc.y() - 5 * u), QPointF(tc.x(), tc.y() + 5 * u));
    }
    // read-out beside the box
    {
        const QString state = dud ? tr("DISARMED") : m_stage == Stage::Preflight ? tr("SEARCHING") : fired ? tr("IMPACT") : lock > 0.99 ? tr("LOCKED") : tr("LOCKING");
        const QStringList rows = { QStringLiteral("TGT  %1").arg(m_name.left(18)), QStringLiteral("X %1  Z %2").arg(m_gridCoords.x()).arg(m_gridCoords.y()),
                                   QStringLiteral("RNG  412 KM"), state };
        p.setFont(mono(11 * u, true));
        double y = tc.y() - half;
        const double x = tc.x() + half + 14 * u;
        for (int i = 0; i < rows.size(); i++) {
            p.setPen(i == rows.size() - 1 ? hud : alpha(hud, 0.75));
            p.drawText(QPointF(x, y + 10 * u), rows[i]);
            y += 16 * u;
        }
        p.setPen(QPen(alpha(hud, 0.5), 1));
        p.drawLine(QPointF(tc.x() + half, tc.y() - half), QPointF(x - 4 * u, tc.y() - half));
    }
    p.restore();
}
