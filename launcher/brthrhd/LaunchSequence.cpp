// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  Launch sequence: a jet engine start-up that covers the launcher while the game boots
 *
 *  The engine is seen from behind: nozzle petals around a turbine, the edition's emblem on the tail cone.
 *  Pre-flight checks run while the launcher prepares (logins, downloads), the engine spools up while the
 *  game loads its mods, and the afterburner lights when the game opens its window.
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
#include <QtMath>

#include <cmath>

#include "BaseInstance.h"
#include "brthrhd/Platinum.h"
#include "launch/LaunchTask.h"
#include "launch/LogModel.h"
#include "party/PartyTypes.h"
#include "tasks/Task.h"

namespace {
constexpr int kTakeoff = 2300;  // ms from afterburner to the fade
constexpr int kAbortHold = 2600;
constexpr int kTypeStep = 210;  // ms between checklist lines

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

void LaunchSequence::play(QWidget* window, BaseInstance* instance, Task* controller)
{
    if (!window || !instance)
        return;
    auto seq = new LaunchSequence(window, instance, controller);
    seq->show();
    seq->raise();
    seq->setFocus();
}

LaunchSequence::LaunchSequence(QWidget* window, BaseInstance* instance, Task* controller)
    : QWidget(window), m_instance(instance), m_controller(controller)
{
    setGeometry(window->rect());
    setFocusPolicy(Qt::StrongFocus);
    setCursor(Qt::BlankCursor);
    window->installEventFilter(this);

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

    const auto info = PartyInstanceInfo::fromInstance(instance);
    addLine(tr("BATTERY"), tr("ON"));
    addLine(tr("MASTER ARM"), tr("ON"));
    addLine(tr("CANOPY"), tr("CLOSED / LOCKED"));
    addLine(tr("CALLSIGN"), m_callsign);
    addLine(tr("FLIGHT PLAN"), instance->name().toUpper());
    if (!info.mcVersion.isEmpty())
        addLine(tr("AIRFRAME"), info.versionLine().toUpper());
    addLine(tr("JFS"), tr("RUNNING"));
    addLine(tr("PRE-FLIGHT"), tr("IN PROGRESS"), false, true);
    m_preflightLine = m_lines.size() - 1;

    if (controller) {
        connect(controller, &Task::status, this, [this](const QString& s) { m_status = s.trimmed(); });
        connect(controller, &Task::failed, this, [this](const QString& reason) { abort(reason.isEmpty() ? tr("Launch failed") : reason); });
        connect(controller, &Task::aborted, this, [this] { abort(tr("Launch cancelled")); });
        connect(controller, &Task::finished, this, [this] { abort(tr("Game closed")); });
    }
    connect(instance, &BaseInstance::launchTaskChanged, this, &LaunchSequence::onLaunchTask);
    if (auto task = instance->getLaunchTask())
        onLaunchTask(task);

    m_clock.start();
    m_frame.setInterval(16);
    connect(&m_frame, &QTimer::timeout, this, &LaunchSequence::tick);
    m_frame.start();
}

void LaunchSequence::addLine(const QString& label, const QString& value, bool warn, bool live)
{
    const qint64 now = m_clock.isValid() ? m_clock.elapsed() : 0;
    qint64 at = m_lines.isEmpty() ? 250 : m_lines.last().at + kTypeStep;
    at = qMax(at, now);
    m_lines.append({ label, value, at, warn, live });
}

double LaunchSequence::stageTime() const
{
    return double(m_clock.elapsed() - m_stageStart);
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
    m_stageStart = m_clock.elapsed();
    if (m_preflightLine >= 0) {
        m_lines[m_preflightLine].value = tr("COMPLETE");
        m_lines[m_preflightLine].live = false;
    }
    addLine(tr("THROTTLE"), tr("IDLE"));
    addLine(tr("IGNITION"), tr("CONTACT"));
    const auto info = m_instance ? PartyInstanceInfo::fromInstance(m_instance) : PartyInstanceInfo{};
    if (!info.loader.isEmpty())
        addLine(tr("LOADER"), tr("%1 ONLINE").arg(info.loader.toUpper()));
    addLine(tr("N2"), QString(), false, true);
}

void LaunchSequence::takeoff()
{
    if (m_stage == Stage::Takeoff || m_stage == Stage::Abort)
        return;
    if (m_stage == Stage::Preflight)
        ignite();
    m_stage = Stage::Takeoff;
    m_stageStart = m_clock.elapsed();
    for (auto& l : m_lines)
        l.live = false;
    // let the queue catch up straight away: the afterburner shouldn't wait for typing
    const qint64 now = m_clock.elapsed();
    for (auto& l : m_lines)
        l.at = qMin(l.at, now);
    addLine(tr("THROTTLE"), tr("MAX AFTERBURNER"));
    addLine(tr("STATUS"), tr("CLEARED FOR TAKEOFF"));
}

void LaunchSequence::abort(const QString& reason)
{
    if (m_stage == Stage::Takeoff || m_stage == Stage::Abort)
        return;
    m_stage = Stage::Abort;
    m_stageStart = m_clock.elapsed();
    m_abortReason = reason.simplified();
    for (auto& l : m_lines)
        l.live = false;
    const qint64 now = m_clock.elapsed();
    for (auto& l : m_lines)
        l.at = qMin(l.at, now);
    addLine(tr("ABORT"), m_abortReason.toUpper(), true);
    addLine(tr("ENGINE"), tr("SHUTDOWN"), true);
}

void LaunchSequence::skip()
{
    if (m_fadeFrom >= 0)
        return;
    m_fadeFrom = m_clock.elapsed();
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
    if (watched == parentWidget() && event->type() == QEvent::Resize)
        setGeometry(parentWidget()->rect());
    return QWidget::eventFilter(watched, event);
}

void LaunchSequence::tick()
{
    const qint64 now = m_clock.elapsed();
    const double dt = double(qBound<qint64>(0, now - m_last, qint64(100)));
    m_last = now;

    // the launcher hid itself for the game (or was closed): nothing to show any more
    if (m_stage != Stage::Preflight && parentWidget() && !parentWidget()->isVisible()) {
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
    const double roll = m_stage == Stage::Takeoff ? 0.4 + 2.2 * easeInOut(st / kTakeoff) : 0.0;
    m_runway += dt / 1000.0 * (0.04 + m_spool * m_spool * 0.5 + roll);

    if (m_fadeFrom < 0) {
        if (m_stage == Stage::Takeoff && st > kTakeoff) {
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
    const qint64 now = m_clock.elapsed();
    const double w = width(), h = height();

    double opacity = easeOut(now / 300.0);
    if (m_fadeFrom >= 0)
        opacity *= 1 - easeInOut(double(now - m_fadeFrom) / m_fadeLength);
    p.setOpacity(opacity);

    p.fillRect(rect(), QColor(4, 6, 10));

    // shake: the engine rumbles harder as it spools, the afterburner kicks
    const double st = stageTime();
    double shake = m_spool * m_spool * 2.2;
    if (m_stage == Stage::Takeoff)
        shake += 7 * std::exp(-st / 500.0) + 2.0;
    const double u = qMax(0.6, qMin(w / 1280.0, h / 800.0));
    if (shake > 0.05) {
        auto rng = QRandomGenerator::global();
        p.translate((rng->generateDouble() - 0.5) * shake * u, (rng->generateDouble() - 0.5) * shake * u);
    }

    const QPointF c(w * 0.5, h * 0.47);
    const double R = qMin(w * 0.19, h * 0.29);

    // heat glow behind everything
    {
        QRadialGradient g(c, R * 3.2);
        double heat = 0.12 + 0.6 * m_spool * m_spool;
        if (m_stage == Stage::Takeoff)
            heat += 0.4 * easeOut(st / 400.0);
        g.setColorAt(0, alpha(m_flame, heat * 0.55));
        g.setColorAt(0.4, alpha(m_flame, heat * 0.18));
        g.setColorAt(1, QColor(0, 0, 0, 0));
        p.fillRect(rect().adjusted(-20, -20, 20, 20), g);
    }

    paintRunway(p, m_runway);
    paintJet(p, c, R);
    paintHud(p);
    if (m_stage == Stage::Takeoff)
        paintFinale(p, c, R);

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
    const qint64 now = m_clock.elapsed();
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
    const qint64 now = m_clock.elapsed();
    const double w = width(), h = height();
    const double u = qMax(0.6, qMin(w / 1280.0, h / 800.0));
    const double st = stageTime();
    QColor hud = m_hud;
    if (m_stage == Stage::Abort)
        hud = mix(m_hud, QColor(255, 70, 60), st / 300.0);
    const QPointF c(w * 0.5, h * 0.47);
    const double R = qMin(w * 0.19, h * 0.29);

    // reticle around the engine
    {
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
        p.drawText(QRectF(m, m * 0.8 + 24 * u, w * 0.45, 18 * u), Qt::AlignLeft | Qt::AlignVCenter, tr("LAUNCH SEQUENCE"));

        const double secs = now / 1000.0;
        const QString clock = QStringLiteral("T+%1:%2").arg(int(secs) / 60, 2, 10, QChar('0')).arg(std::fmod(secs, 60.0), 4, 'f', 1, QChar('0'));
        QString stage;
        switch (m_stage) {
            case Stage::Preflight:
                stage = tr("PRE-FLIGHT");
                break;
            case Stage::Ignition:
                stage = tr("ENGINE START");
                break;
            case Stage::Takeoff:
                stage = tr("TAKEOFF");
                break;
            case Stage::Abort:
                stage = tr("ABORT");
                break;
        }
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
                status = m_status.isEmpty() ? tr("PRE-FLIGHT CHECKS") : m_status.toUpper();
                break;
            case Stage::Ignition:
                status = m_mods > 0 ? tr("ENGINE START  //  LOADING %1 MODS").arg(m_mods) : tr("ENGINE START  //  SPOOLING UP");
                break;
            case Stage::Takeoff:
                status = tr("AFTERBURNER  //  CLEARED FOR TAKEOFF");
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
        p.drawText(QRectF(bx - 90 * u, by - 4 * u, 82 * u, 17 * u), Qt::AlignRight | Qt::AlignVCenter, tr("THRUST"));
        p.drawText(QRectF(bx + barW + 8 * u, by - 4 * u, 90 * u, 17 * u), Qt::AlignLeft | Qt::AlignVCenter,
                   m_stage == Stage::Takeoff && m_spool > 0.9 ? tr("A/B") : QStringLiteral("%1%").arg(int(m_spool * 100)));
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
    const qint64 now = m_clock.elapsed();
    const double u = qMax(0.6, qMin(width() / 1280.0, height() / 800.0));
    QColor hud = m_stage == Stage::Abort ? mix(m_hud, QColor(255, 70, 60), stageTime() / 300.0) : m_hud;

    p.setFont(mono(10 * u, true));
    p.setPen(alpha(hud, 0.6));
    p.drawText(QRectF(area.left(), area.top(), area.width(), 16 * u), Qt::AlignLeft | Qt::AlignVCenter, tr("// START-UP CHECKLIST"));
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
        if (l.label == tr("N2") && value.isEmpty())
            value = QStringLiteral("%1%").arg(m_spool * 104, 0, 'f', 1);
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
    const double n2 = m_spool * 104;
    const double egt = 180 + m_spool * 560 + lightoff * 140 + ab * 90;
    const double ff = 500 + m_spool * m_spool * 9500 + ab * 26000;

    const double r = qMin(area.width() * 0.36, area.height() / 3 * 0.36);
    const double step = area.height() / 3;
    const double x = area.center().x();
    paintGauge(p, QPointF(x, area.top() + step * 0.5), r, n2 / 110, tr("N2 RPM"), QStringLiteral("%1%").arg(n2, 0, 'f', 1), n2 > 98);
    paintGauge(p, QPointF(x, area.top() + step * 1.5), r, egt / 950, tr("EGT"), QStringLiteral("%1°C").arg(int(egt)), egt > 760);
    paintGauge(p, QPointF(x, area.top() + step * 2.5), r, ff / 36000, tr("FUEL FLOW"), QStringLiteral("%1 PPH").arg(int(ff)), ab > 0.2);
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

void LaunchSequence::paintFinale(QPainter& p, QPointF c, double R)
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
            p.drawText(QRectF(0, ec.y() + size / 2 + 60 * u, w, 24 * u), Qt::AlignCenter, tr("CLEARED FOR TAKEOFF"));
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
