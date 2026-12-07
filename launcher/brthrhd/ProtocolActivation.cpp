// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  The one-time cinematics that play when a Special Access Protocol is engaged
 *
 *  Platinum (17.3 s): the interface glitches out, a secure-boot terminal runs, twelve stars spiral into a ring, the V
 *                     slams into the centre, "PLATINUM CHIP PROTOCOL // ENGAGED", white flash.
 *  Tungsten (15 s):   blue glitch, terminal, the flag's bands slide in, a tungsten cube spins up and implodes, the
 *                     seal of Vladistan is stamped in its place, "TUNGSTEN CUBE PROTOCOL // ENGAGED".
 *  Upgrade (22.8 s):  override alarm over the Tungsten interface, takeover terminal, the Tungsten seal cracks, glows
 *                     white-hot and shatters, the Platinum stars form out of the debris, "UPGRADE COMPLETE".
 */

#include "ProtocolActivation.h"

#include <QKeyEvent>
#include <QPainter>
#include <QPainterPath>
#include <QRandomGenerator>
#include <QtMath>

#include <array>

#include "BuildConfig.h"

namespace {

// --- timelines (ms)
namespace P {  // Platinum
constexpr int glitch = 2000, boot = 7600, title = 12800, finale = 15800, total = 17300;
}
namespace T {  // Tungsten
constexpr int glitch = 1800, boot = 5800, title = 11000, finale = 13500, total = 15000;
}
namespace U {  // Upgrade
constexpr int alarm = 2200, collapse = 3200, term = 8600, crackEnd = 11600, emblem = 12800, title = 17800, finale = 21300, total = 22800;
}

const QColor kFlagBlue(43, 79, 153);
const QColor kFlagLight(71, 110, 189);

double clamp01(double v)
{
    return qBound(0.0, v, 1.0);
}
double ease(double t)
{
    t = clamp01(t);
    return 1 - qPow(1 - t, 3);
}
double easeIn(double t)
{
    t = clamp01(t);
    return t * t * t;
}

QPainterPath sixStar(QPointF c, double R)
{
    QPainterPath path;
    const double r = R * 0.5;
    for (int i = 0; i < 12; ++i) {
        const double a = -M_PI / 2 + i * M_PI / 6;
        const double rad = (i % 2 == 0) ? R : r;
        const QPointF pt(c.x() + qCos(a) * rad, c.y() + qSin(a) * rad);
        i == 0 ? path.moveTo(pt) : path.lineTo(pt);
    }
    path.closeSubpath();
    return path;
}

/** A metallic cube, orthographic projection, spin around the vertical axis. */
void drawCube(QPainter& p, QPointF c, double size, double spin, QColor edge, double heat = 0)
{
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
        if (n.z > 0)
            continue;
        QPolygonF poly;
        for (int k = 0; k < 4; ++k)
            poly << QPointF(c.x() + v[faces[f][k]].x * size, c.y() + v[faces[f][k]].y * size);
        const double light = qBound(0.0, -n.z * 0.6 + (-n.y) * 0.35 + 0.25, 1.0);
        const int base = int(70 + 120 * light);
        auto mix = [heat](int a, int b) { return qBound(0, int(a + (b - a) * heat), 255); };
        QLinearGradient g(poly.boundingRect().topLeft(), poly.boundingRect().bottomRight());
        g.setColorAt(0, QColor(mix(base + 30, 255), mix(base + 38, 250), mix(qMin(255, base + 60), 235)));
        g.setColorAt(1, QColor(mix(base - 25, 255), mix(base - 18, 230), mix(base + 5, 200)));
        p.setBrush(g);
        p.setPen(QPen(edge, 1.6));
        p.drawPolygon(poly);
    }
}

const QStringList kPlatinumBoot = {
    "PCP-01 // PLATINUM CHIP PROTOCOL BOOTLOADER v1.0",
    "> HANDSHAKE WITH CHIP ................ OK",
    "> NOVASTAR KEY ....................... ACCEPTED",
    "> BROTHERHOOD SIGNATURE .............. VERIFIED",
    "> DECRYPTING PLATINUM PARTITION",
    "> PURGING STANDARD PALETTE ........... DONE",
    "> MOUNTING SKIN STUDIO ............... OK",
    "> MOUNTING MOD SETTINGS ............... OK",
    "> LOADING V-CORE",
};

const QStringList kTungstenBoot = {
    "TCP-74 // TUNGSTEN CUBE PROTOCOL v0.74",
    "> PASSKEY ............................ ACCEPTED",
    "> FEDERAL DEMOCRATIC REPUBLIC ........ VERIFIED",
    "> COUNTING THE VOTES ................. DONE",
    "> FORGING TUNGSTEN CUBE",
    "> RECOLOURING INTERFACE .............. DONE",
    "> MOUNTING SKIN STUDIO ............... OK",
    "> RAISING THE FLAG",
};

const QStringList kUpgradeBoot = {
    "TCP-74 // TUNGSTEN CUBE PROTOCOL ........... ACTIVE",
    "> INCOMING AUTHORITY: PLATINUM CHIP PROTOCOL",
    "> NOVASTAR KEY ............................. ACCEPTED",
    "> TUNGSTEN CLEARANCE ....................... INSUFFICIENT",
    "> OVERRIDING TUNGSTEN CUBE",
    "> DECOMMISSIONING TCP-74 ................... DONE",
    "> ESCALATING TO PCP-01 ..................... OK",
    "> MIGRATING SKIN STUDIO .................... OK",
    "> MOUNTING MOD SETTINGS ..................... OK",
    "> LOADING V-CORE",
};

bool hasBar(const QString& line)
{
    return line.contains("DECRYPTING") || line.contains("V-CORE") || line.contains("FORGING") || line.contains("RAISING") ||
           line.contains("OVERRIDING");
}
}  // namespace

void ProtocolActivation::play(QWidget* window, Mode mode, std::function<void()> switchOver, std::function<void()> done)
{
    auto overlay = new ProtocolActivation(window, mode, std::move(switchOver), std::move(done));
    overlay->show();
    overlay->raise();
    overlay->setFocus();
}

ProtocolActivation::ProtocolActivation(QWidget* window, Mode mode, std::function<void()> switchOver, std::function<void()> done)
    : QWidget(window), m_mode(mode), m_switchOver(std::move(switchOver)), m_done(std::move(done))
{
    switch (mode) {
        case Mode::Platinum:
            m_total = P::total, m_switchAt = P::glitch, m_finale = P::finale;
            break;
        case Mode::Tungsten:
            m_total = T::total, m_switchAt = T::glitch, m_finale = T::finale;
            break;
        case Mode::Upgrade:
            m_total = U::total, m_switchAt = U::collapse, m_finale = U::finale;
            break;
    }
    setAttribute(Qt::WA_DeleteOnClose);
    setFocusPolicy(Qt::StrongFocus);
    setGeometry(window->rect());
    m_snapshot = window->grab().toImage();
    m_vmark = QImage(":/brthrhd/v-mark.png");
    m_seal = QImage(":/brthrhd/emblem-tungsten.png");

    if (mode == Mode::Upgrade) {
        auto* rng = QRandomGenerator::global();
        // shards: a jittered grid over the seal, each cell split into two triangles
        const int n = 8;
        QVector<QPointF> pts((n + 1) * (n + 1));
        for (int y = 0; y <= n; ++y)
            for (int x = 0; x <= n; ++x) {
                const bool edge = x == 0 || y == 0 || x == n || y == n;
                const double jx = edge ? 0 : (rng->bounded(1.0) - 0.5) * 0.7 / n;
                const double jy = edge ? 0 : (rng->bounded(1.0) - 0.5) * 0.7 / n;
                pts[y * (n + 1) + x] = QPointF(double(x) / n + jx, double(y) / n + jy);
            }
        for (int y = 0; y < n; ++y)
            for (int x = 0; x < n; ++x) {
                const QPointF a = pts[y * (n + 1) + x], b = pts[y * (n + 1) + x + 1], c = pts[(y + 1) * (n + 1) + x],
                              d = pts[(y + 1) * (n + 1) + x + 1];
                for (const QPolygonF& tri : { QPolygonF{ a, b, d }, QPolygonF{ a, d, c } }) {
                    const QPointF ctr = (tri[0] + tri[1] + tri[2]) / 3.0;
                    const QPointF off = ctr - QPointF(0.5, 0.5);
                    const double dist = qSqrt(off.x() * off.x() + off.y() * off.y());
                    if (dist > 0.56)
                        continue;  // outside the round seal
                    Shard s;
                    s.poly = tri;
                    s.centre = ctr;
                    s.dir = dist > 0.001 ? off / dist : QPointF(0, -1);
                    s.dir += QPointF(rng->bounded(0.6) - 0.3, rng->bounded(0.6) - 0.3);
                    s.spin = (rng->bounded(2.0) - 1) * 540;
                    s.speed = 0.6 + rng->bounded(0.9) + (0.6 - dist);
                    m_shards << s;
                }
            }
        // cracks: random walks from the centre outwards, with a few side branches
        for (int i = 0; i < 9; ++i) {
            const double base = i * 2 * M_PI / 9 + rng->bounded(0.4);
            QPolygonF line;
            QPointF pt(0.5, 0.5);
            line << pt;
            double a = base;
            for (int k = 0; k < 9; ++k) {
                a += rng->bounded(0.7) - 0.35;
                pt += QPointF(qCos(a), qSin(a)) * (0.045 + rng->bounded(0.025));
                line << pt;
                if (k > 2 && rng->bounded(4) == 0) {
                    QPolygonF branch;
                    QPointF bp = pt;
                    branch << bp;
                    double ba = a + (rng->bounded(2) ? 0.9 : -0.9);
                    for (int j = 0; j < 4; ++j) {
                        ba += rng->bounded(0.6) - 0.3;
                        bp += QPointF(qCos(ba), qSin(ba)) * 0.035;
                        branch << bp;
                    }
                    m_cracks << branch;
                }
            }
            m_cracks.prepend(line);
        }
    }

    window->installEventFilter(this);
    m_frame.setInterval(16);
    connect(&m_frame, &QTimer::timeout, this, &ProtocolActivation::tick);
    m_clock.start();
    m_frame.start();
}

bool ProtocolActivation::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == parentWidget() && event->type() == QEvent::Resize)
        setGeometry(parentWidget()->rect());
    return QWidget::eventFilter(watched, event);
}

void ProtocolActivation::keyPressEvent(QKeyEvent* event)
{
    // Esc skips to the finale (the sequences are long on purpose)
    if (event->key() == Qt::Key_Escape) {
        const qint64 t = m_clock.elapsed() + m_offset;
        if (t < m_finale)
            m_offset += m_finale - t;
    }
}

void ProtocolActivation::tick()
{
    const qint64 t = m_clock.elapsed() + m_offset;
    if (!m_switched && t >= m_switchAt) {
        m_switched = true;
        if (m_switchOver)
            m_switchOver();
        raise();
    }
    if (t >= m_total) {
        m_frame.stop();
        if (!m_switched && m_switchOver)
            m_switchOver();
        if (m_done)
            m_done();
        close();
        return;
    }
    update();
}

QRectF ProtocolActivation::sealRect() const
{
    const double r = height() * 0.30;
    const QPointF c(width() / 2.0, height() * 0.42);
    return QRectF(c.x() - r, c.y() - r, 2 * r, 2 * r);
}

// ------------------------------------------------------------------------------------------------ building blocks

void ProtocolActivation::paintGlitch(QPainter& p, double local, double duration, QColor tint)
{
    const double t = local * 1400.0 / duration;  // the effect is laid out on a 1.4 s scale
    const double W = width(), H = height();
    auto* rng = QRandomGenerator::global();
    p.fillRect(rect(), Qt::black);
    QImage img = m_snapshot;
    if (t > 500)
        img = img.convertToFormat(QImage::Format_Grayscale8).convertToFormat(QImage::Format_ARGB32_Premultiplied);
    const double collapse = ease((t - 750) / 450.0);
    const double shrink = ease((t - 1150) / 220.0);
    const double h = qMax(2.0, H * (1 - collapse));
    const double w = qMax(2.0, W * (1 - shrink));
    const QRectF target((W - w) / 2, (H - h) / 2, w, h);

    if (collapse < 1) {
        const int slices = 18;
        for (int i = 0; i < slices; ++i) {
            const double sy = img.height() * i / double(slices);
            const double sh = img.height() / double(slices);
            const double jitter = t < 700 ? (rng->bounded(2.0) - 1) * 40 * clamp01(t / 300.0) * (rng->bounded(4) == 0 ? 1 : 0.15) : 0;
            p.drawImage(QRectF(target.left() + jitter, target.top() + target.height() * i / slices, target.width(), target.height() / slices + 1),
                        img, QRectF(0, sy, img.width(), sh));
        }
        if (t < 700) {
            p.setOpacity(0.35);
            p.setCompositionMode(QPainter::CompositionMode_Screen);
            p.drawImage(target.translated(6 + rng->bounded(6), 0), m_snapshot);
            p.setCompositionMode(QPainter::CompositionMode_SourceOver);
            p.setOpacity(1);
            tint.setAlpha(int(90 * clamp01(t / 700.0)));
            p.fillRect(rect(), tint);
        }
    } else {
        QRadialGradient g(QPointF(W / 2, H / 2), qMax(w, 30.0));
        g.setColorAt(0, QColor(255, 255, 255, int(255 * (1 - clamp01((t - 1300) / 100.0)))));
        g.setColorAt(1, QColor(255, 255, 255, 0));
        p.setPen(Qt::NoPen);
        p.setBrush(g);
        p.drawRect(QRectF(W / 2 - w / 2 - 20, H / 2 - 4, w + 40, 8));
    }
}

void ProtocolActivation::paintAlarm(QPainter& p, double local)
{
    const double W = width(), H = height();
    auto* rng = QRandomGenerator::global();
    const double k = clamp01(local / U::alarm);
    // the Tungsten interface, shaking harder and harder
    const QPointF shake((rng->bounded(2.0) - 1) * 14 * k * k, (rng->bounded(2.0) - 1) * 10 * k * k);
    p.fillRect(rect(), Qt::black);
    p.drawImage(QRectF(shake, size()), m_snapshot);
    // red alarm strobe
    const double strobe = 0.5 + 0.5 * qSin(local / 90.0);
    p.fillRect(rect(), QColor(230, 20, 30, int((40 + 80 * strobe) * clamp01(local / 300.0))));
    // hazard stripes top and bottom
    const double bandH = H * 0.07;
    for (double y : { 0.0, H - bandH }) {
        p.save();
        p.setClipRect(QRectF(0, y, W, bandH));
        p.fillRect(QRectF(0, y, W, bandH), QColor(15, 15, 18));
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(230, 30, 40));
        const double off = std::fmod(local / 6, 60);
        for (double x = -bandH * 2 - 60 + off; x < W + 60; x += 60) {
            QPolygonF stripe{ QPointF(x, y + bandH), QPointF(x + 30, y + bandH), QPointF(x + 30 + bandH, y), QPointF(x + bandH, y) };
            p.drawPolygon(stripe);
        }
        p.restore();
    }
    // warning banner
    const double bh = H * 0.16;
    const QRectF banner(0, H / 2 - bh / 2, W, bh);
    p.fillRect(banner, QColor(10, 10, 12, 225));
    p.setPen(QPen(QColor(230, 30, 40), 2));
    p.drawLine(banner.topLeft(), banner.topRight());
    p.drawLine(banner.bottomLeft(), banner.bottomRight());
    QFont f = font();
    f.setPixelSize(int(H * 0.05));
    f.setWeight(QFont::Black);
    f.setLetterSpacing(QFont::AbsoluteSpacing, H * 0.008);
    p.setFont(f);
    const bool on = int(local / 260) % 2 == 0;
    p.setPen(on ? QColor(255, 255, 255) : QColor(240, 60, 60));
    p.drawText(banner.adjusted(0, 0, 0, -bh * 0.3), Qt::AlignCenter, tr("PLATINUM OVERRIDE DETECTED"));
    QFont f2 = font();
    f2.setPixelSize(qMax(11, int(H * 0.02)));
    f2.setLetterSpacing(QFont::AbsoluteSpacing, 3);
    p.setFont(f2);
    p.setPen(QColor(255, 180, 180));
    p.drawText(banner.adjusted(0, bh * 0.45, 0, 0), Qt::AlignCenter, tr("TUNGSTEN CUBE PROTOCOL WILL BE DECOMMISSIONED"));
}

void ProtocolActivation::paintGrid(QPainter& p, double t, QColor line)
{
    const double W = width(), H = height();
    p.setPen(QPen(line, 1));
    for (double x = std::fmod(t / 30, 40); x < W; x += 40)
        p.drawLine(QPointF(x, 0), QPointF(x, H));
    for (double y = 0; y < H; y += 40)
        p.drawLine(QPointF(0, y), QPointF(W, y));
}

void ProtocolActivation::paintTerminal(QPainter& p, double local, double duration, const QStringList& lines, const QString& header,
                                       QColor text)
{
    const double W = width(), H = height();
    QFont mono("monospace");
    mono.setStyleHint(QFont::Monospace);
    mono.setPixelSize(qMax(12, int(H / 52)));
    p.setFont(mono);
    const QFontMetricsF fm(mono);
    // typing speed is fitted so every line (and its progress bar) has finished a moment before the phase ends
    const double perLine = 140;
    const double barMs = 650;
    int chars = 0, bars = 0;
    for (const auto& l : lines) {
        chars += l.size();
        bars += hasBar(l) ? 1 : 0;
    }
    const double charMs = qBound(3.0, (duration * 0.88 - lines.size() * perLine - bars * barMs) / qMax(1, chars), 15.0);

    // hex stream on the right
    auto* rng = QRandomGenerator::global();
    QColor hex = text;
    hex.setAlpha(28);
    p.setPen(hex);
    const double colX = W * 0.64;
    for (int row = 0; row * fm.height() < H; ++row) {
        QString line;
        for (int k = 0; k < 8; ++k)
            line += QString("%1 ").arg(rng->bounded(0x10000), 4, 16, QChar('0')).toUpper();
        p.drawText(QPointF(colX, row * fm.height() + fm.ascent() - std::fmod(local / 4, fm.height())), line);
    }

    const double x = W * 0.08;
    double y = H * 0.2;
    double start = 0;
    for (int i = 0; i < lines.size(); ++i) {
        const double lt = local - start;
        if (lt <= 0)
            break;
        const QString& full = lines[i];
        const int chars = qMin<int>(full.size(), int(lt / charMs));
        const QString shown = full.left(chars);
        QColor c = i == 0 ? Qt::white : text;
        const bool bad = full.contains("INSUFFICIENT") || full.contains("OVERRIDING") || full.contains("DECOMMISSIONING");
        if (bad)
            c = QColor(245, 80, 80);
        else if (chars == full.size() && (full.endsWith("OK") || full.endsWith("ACCEPTED") || full.endsWith("VERIFIED") ||
                                          full.endsWith("DONE") || full.endsWith("ACTIVE")))
            c = Qt::white;
        p.setPen(c);
        p.drawText(QPointF(x, y), shown);
        if (chars == full.size() && hasBar(full)) {
            const double prog = clamp01((lt - full.size() * charMs) / barMs);
            QString bar = " [";
            for (int b = 0; b < 20; ++b)
                bar += b < prog * 20 ? QChar(0x2588) : QChar(0x2591);
            bar += QString("] %1%").arg(int(prog * 100), 3);
            p.drawText(QPointF(x + fm.horizontalAdvance(full), y), bar);
        }
        start += full.size() * charMs + perLine + (hasBar(full) ? barMs : 0);
        y += fm.height() * 1.5;
    }
    if (int(local / 300) % 2 == 0) {
        p.setPen(Qt::white);
        p.drawText(QPointF(x, y), "_");
    }
    QColor frame = text;
    frame.setAlpha(60);
    p.setPen(QPen(frame, 1));
    p.setBrush(Qt::NoBrush);
    p.drawRect(QRectF(W * 0.05, H * 0.12, W * 0.9, H * 0.76));
    QFont small = mono;
    small.setPixelSize(qMax(10, int(H / 70)));
    p.setFont(small);
    frame.setAlpha(130);
    p.setPen(frame);
    p.drawText(QPointF(W * 0.05, H * 0.12 - 8), header);
    p.drawText(QPointF(W * 0.95 - QFontMetricsF(small).horizontalAdvance("ESC TO SKIP"), H * 0.88 + 18), "ESC TO SKIP");
}

void ProtocolActivation::paintEmblem(QPainter& p, double local, double stagger, double fly, double vAt)
{
    const double W = width(), H = height();
    const QPointF c(W / 2, H * 0.42);
    const double ringR = H * 0.27;
    const double starR = H * 0.032;

    p.save();
    p.translate(c);
    for (int i = 0; i < 3; ++i) {
        p.save();
        p.rotate((i % 2 ? -1 : 1) * local / (14.0 + i * 6));
        p.setPen(QPen(QColor(255, 255, 255, 40 + i * 15), 1, i == 1 ? Qt::DashLine : Qt::SolidLine));
        p.setBrush(Qt::NoBrush);
        const double r = ringR * (1.25 + 0.12 * i) * ease(local / 1400.0);
        p.drawEllipse(QPointF(0, 0), r, r);
        p.restore();
    }
    p.restore();

    p.setPen(Qt::NoPen);
    for (int i = 0; i < 12; ++i) {
        const double st = (local - i * stagger) / fly;
        if (st <= 0)
            continue;
        const double k = ease(st);
        const double finalA = -M_PI / 2 + i * M_PI / 6;
        const double a = finalA + (1 - k) * 2.6;
        const double r = ringR + (1 - k) * qMax(W, H) * 0.8;
        const QPointF pos(c.x() + qCos(a) * r, c.y() + qSin(a) * r);
        for (int tr = 1; tr <= 6 && k < 1; ++tr) {
            const double kk = ease(st - tr * 0.025);
            const double aa = finalA + (1 - kk) * 2.6;
            const double rr = ringR + (1 - kk) * qMax(W, H) * 0.8;
            p.setBrush(QColor(255, 255, 255, 46 - tr * 7));
            p.drawPath(sixStar(QPointF(c.x() + qCos(aa) * rr, c.y() + qSin(aa) * rr), starR * (1 - tr * 0.08)));
        }
        p.setBrush(Qt::white);
        p.drawPath(sixStar(pos, starR));
        if (st > 1 && st < 1.4) {
            const double s = (st - 1) / 0.4;
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(QColor(255, 255, 255, int(200 * (1 - s))), 1.5));
            p.drawEllipse(pos, starR * (1 + 2 * s), starR * (1 + 2 * s));
            p.setPen(Qt::NoPen);
        }
    }

    // the V slams in after the ring is complete
    const double vt = (local - vAt) / 520.0;
    if (vt > 0 && !m_vmark.isNull()) {
        const double k = ease(vt);
        const double scale = 3.0 - 2.0 * k;
        const double h = ringR * 1.15 * scale;
        const double w = h * m_vmark.width() / m_vmark.height();
        p.setOpacity(clamp01(vt * 1.5));
        p.drawImage(QRectF(c.x() - w / 2 + ringR * 0.04, c.y() - h / 2, w, h), m_vmark);
        p.setOpacity(1);
        if (vt > 1 && vt < 2.6) {
            const double s = (vt - 1) / 1.6;
            p.setPen(QPen(QColor(255, 255, 255, int(230 * (1 - s))), 3 * (1 - s) + 0.5));
            p.setBrush(Qt::NoBrush);
            p.drawEllipse(c, ringR * (0.6 + 1.8 * ease(s)), ringR * (0.6 + 1.8 * ease(s)));
            p.fillRect(rect(), QColor(255, 255, 255, int(140 * (1 - ease(s * 3)))));
        }
        // slow breathing glow once it has landed
        if (vt > 2) {
            QRadialGradient g(c, ringR * 1.4);
            g.setColorAt(0, QColor(255, 255, 255, int(26 + 14 * qSin(local / 400.0))));
            g.setColorAt(1, QColor(255, 255, 255, 0));
            p.fillRect(rect(), g);
        }
    }
}

void ProtocolActivation::paintFlag(QPainter& p, double local)
{
    const double W = width(), H = height();
    const QRectF seal = sealRect();
    const QPointF c = seal.center();
    const double R = seal.width() / 2;

    // the navy of the flag rises out of the dark
    QColor bg = kFlagBlue;
    bg.setAlphaF(ease(local / 900.0));
    p.fillRect(rect(), bg);

    // the two light bands with white edges slide in from both sides (positions follow the flag)
    const double slide = ease((local - 300) / 1100.0);
    for (auto band : { std::pair<double, double>{ -0.449, -0.167 }, std::pair<double, double>{ 0.157, 0.442 } }) {
        const double y0 = c.y() + band.first * R / 0.98, y1 = c.y() + band.second * R / 0.98;
        const double half = W / 2 * slide;
        for (const QRectF& r : { QRectF(0, y0, half, y1 - y0), QRectF(W - half, y0, half, y1 - y0) }) {
            p.fillRect(r, kFlagLight);
            p.fillRect(QRectF(r.left(), y0, r.width(), 3), Qt::white);
            p.fillRect(QRectF(r.left(), y1 - 3, r.width(), 3), Qt::white);
        }
    }

    // the tungsten cube spins up in the middle, faster and faster, glows, then implodes
    const double cubeT = local - 1000;
    if (cubeT > 0 && cubeT < 3400) {
        const double grow = ease(cubeT / 600.0);
        const double implode = easeIn((cubeT - 2900) / 500.0);
        const double heat = clamp01((cubeT - 1800) / 1100.0);
        const double spin = cubeT / 900.0 + qPow(cubeT / 1000.0, 3) * 0.9;
        const double size = H * 0.12 * grow * (1 - implode) * (1 + 0.15 * heat);
        QRadialGradient g(c, H * 0.35);
        g.setColorAt(0, QColor(170, 200, 255, int(140 * grow * (0.4 + 0.6 * heat))));
        g.setColorAt(1, QColor(170, 200, 255, 0));
        p.fillRect(rect(), g);
        if (size > 0.5)
            drawCube(p, c, size, spin, QColor(200, 220, 255, 230), heat * 0.8);
        // energy streaks being pulled into the cube
        auto* rng = QRandomGenerator::global();
        if (heat > 0 && implode < 1) {
            p.setPen(QPen(QColor(220, 235, 255, int(150 * heat)), 1.2));
            for (int i = 0; i < 14; ++i) {
                const double a = rng->bounded(2 * M_PI);
                const double r1 = H * (0.18 + rng->bounded(0.25));
                p.drawLine(QPointF(c.x() + qCos(a) * r1, c.y() + qSin(a) * r1), QPointF(c.x() + qCos(a) * r1 * 0.6, c.y() + qSin(a) * r1 * 0.6));
            }
        }
    }

    // implosion flash
    const double flashT = (local - 4300) / 600.0;
    if (flashT > 0 && flashT < 1)
        p.fillRect(rect(), QColor(235, 242, 255, int(230 * (1 - ease(flashT)))));

    // the seal: the white ring draws itself, then the emblem is wiped in with a turn
    const double ringT = (local - 4200) / 700.0;
    if (ringT > 0) {
        const double sweep = ease(ringT);
        p.setPen(QPen(Qt::white, R * 0.03));
        p.setBrush(Qt::NoBrush);
        p.drawArc(seal.adjusted(-R * 0.02, -R * 0.02, R * 0.02, R * 0.02), 90 * 16, int(-360 * 16 * sweep));
    }
    const double sealT = (local - 4400) / 1000.0;
    if (sealT > 0 && !m_seal.isNull()) {
        const double k = ease(sealT);
        QPainterPath pie;
        pie.moveTo(c);
        pie.arcTo(seal.adjusted(-R, -R, R, R), 90, -360 * k);
        pie.closeSubpath();
        p.save();
        p.setClipPath(pie);
        p.translate(c);
        p.rotate(-35 * (1 - k));
        const double s = 1.12 - 0.12 * k;
        p.scale(s, s);
        p.drawImage(QRectF(-R, -R, 2 * R, 2 * R), m_seal);
        p.restore();
    }
    // the star "stamp": shockwave and a bright glint once the seal is complete
    const double stampT = (local - 5400) / 900.0;
    if (stampT > 0 && stampT < 1) {
        p.setPen(QPen(QColor(255, 255, 255, int(230 * (1 - stampT))), 3 * (1 - stampT) + 0.5));
        p.setBrush(Qt::NoBrush);
        const double r = R * (1 + 1.6 * ease(stampT));
        p.drawEllipse(c, r, r);
        p.fillRect(rect(), QColor(255, 255, 255, int(90 * (1 - ease(stampT * 2)))));
    }
    if (local > 5400) {
        // glint sweeping across the seal
        const double g = std::fmod((local - 5400) / 2200.0, 1.0);
        const double gx = seal.left() - R + g * (seal.width() + 2 * R);
        QPainterPath circle;
        circle.addEllipse(seal);
        p.save();
        p.setClipPath(circle);
        QLinearGradient lg(gx - R * 0.3, seal.top(), gx + R * 0.3, seal.bottom());
        lg.setColorAt(0, QColor(255, 255, 255, 0));
        lg.setColorAt(0.5, QColor(255, 255, 255, 70));
        lg.setColorAt(1, QColor(255, 255, 255, 0));
        p.fillRect(seal, lg);
        p.restore();
    }
}

void ProtocolActivation::paintSealBreak(QPainter& p, double local)
{
    const double H = height();
    auto* rng = QRandomGenerator::global();
    QRectF seal = sealRect();
    const double R = seal.width() / 2;
    const double crack = clamp01((local - 500) / 1700.0);
    const double heat = clamp01((local - 1400) / 1600.0);
    // the seal appears, then trembles harder as it cracks
    const double appear = ease(local / 500.0);
    const double tremble = 2 + 10 * crack * crack + 8 * heat;
    seal.translate((rng->bounded(2.0) - 1) * tremble * appear * crack, (rng->bounded(2.0) - 1) * tremble * appear * crack);
    const QPointF c = seal.center();

    // a hot glow builds behind it
    QRadialGradient glow(c, R * (1.3 + heat));
    glow.setColorAt(0, QColor(255, 255, 255, int(180 * heat)));
    glow.setColorAt(0.5, QColor(255, 220, 200, int(90 * heat)));
    glow.setColorAt(1, QColor(255, 200, 180, 0));
    p.fillRect(rect(), glow);

    p.setOpacity(appear);
    p.drawImage(seal, m_seal);
    p.setOpacity(1);

    // white-hot: the seal is washed out towards white
    if (heat > 0) {
        QPainterPath circle;
        circle.addEllipse(seal);
        p.fillPath(circle, QColor(255, 246, 238, int(220 * heat * heat)));
    }

    // cracks grow from the centre
    if (crack > 0) {
        auto toSeal = [&](QPointF n) { return QPointF(seal.left() + n.x() * seal.width(), seal.top() + n.y() * seal.height()); };
        for (int pass = 0; pass < 2; ++pass) {
            p.setPen(pass == 0 ? QPen(QColor(200, 225, 255, int(90 + 100 * heat)), 6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin)
                               : QPen(QColor(255, 255, 255), 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            for (int i = 0; i < m_cracks.size(); ++i) {
                const QPolygonF& line = m_cracks[i];
                // branches start a little later than the main cracks
                const double k = clamp01(crack * 1.15 - (i >= 9 ? 0.25 : 0));
                const int segs = line.size() - 1;
                const double upto = k * segs;
                for (int s = 0; s < segs && s < upto; ++s) {
                    const double part = qMin(1.0, upto - s);
                    const QPointF a = toSeal(line[s]);
                    const QPointF b = toSeal(line[s] + (line[s + 1] - line[s]) * part);
                    p.drawLine(a, b);
                }
            }
        }
    }

    // final flare just before it breaks
    const double flare = clamp01((local - 2700) / 300.0);
    if (flare > 0)
        p.fillRect(rect(), QColor(255, 255, 255, int(255 * flare)));
    Q_UNUSED(H);
}

void ProtocolActivation::paintShards(QPainter& p, double local)
{
    const double H = height();
    const QRectF seal = sealRect();
    const double k = clamp01(local / 2200.0);
    const double fly = ease(k) * H * 0.9;
    for (const Shard& s : m_shards) {
        const QPointF centre(seal.left() + s.centre.x() * seal.width(), seal.top() + s.centre.y() * seal.height());
        QPolygonF poly;
        for (const QPointF& pt : s.poly)
            poly << QPointF(seal.left() + pt.x() * seal.width(), seal.top() + pt.y() * seal.height());
        const QPointF move = s.dir * fly * s.speed + QPointF(0, H * 0.35 * k * k);  // outwards, then falling
        p.save();
        p.setOpacity(1 - easeIn(k));
        p.translate(centre + move);
        p.rotate(s.spin * k);
        p.translate(-centre);
        p.setClipping(false);
        QPainterPath path;
        path.addPolygon(poly);
        path.closeSubpath();
        p.setClipPath(path);
        p.drawImage(seal, m_seal);
        // shards are still glowing from the heat
        p.fillPath(path, QColor(255, 240, 225, int(200 * (1 - clamp01(k * 2.5)))));
        p.setClipping(false);
        p.setPen(QPen(QColor(255, 255, 255, int(200 * (1 - k))), 1));
        p.setBrush(Qt::NoBrush);
        p.drawPolygon(poly);
        p.restore();
    }
    // the shockwave of the break
    if (k < 0.6) {
        const double s = k / 0.6;
        p.setPen(QPen(QColor(255, 255, 255, int(220 * (1 - s))), 4 * (1 - s) + 0.5));
        p.setBrush(Qt::NoBrush);
        const double r = seal.width() / 2 * (1 + 2.5 * ease(s));
        p.drawEllipse(seal.center(), r, r);
    }
    // flash fades away
    if (local < 500)
        p.fillRect(rect(), QColor(255, 255, 255, int(255 * (1 - local / 500.0))));
}

void ProtocolActivation::paintTitle(QPainter& p, double local, const QString& line1, const QString& line2, const QString& footer,
                                    QColor top, QColor bottom, QColor accent)
{
    const double W = width(), H = height();
    const double perChar = 60;
    QFont f = font();
    f.setPixelSize(int(H * 0.06));
    f.setWeight(QFont::Black);
    f.setLetterSpacing(QFont::AbsoluteSpacing, H * 0.012);
    p.setFont(f);
    QFontMetricsF fm(f);
    const int n1 = qMin<int>(line1.size(), int(local / perChar));
    const double y1 = H * 0.83;
    QLinearGradient grad(0, y1 - fm.ascent(), 0, y1);
    grad.setColorAt(0, top);
    grad.setColorAt(1, bottom);
    p.setPen(QPen(QBrush(grad), 1));
    p.drawText(QPointF(W / 2 - fm.horizontalAdvance(line1) / 2, y1), line1.left(n1));

    const double after = local - line1.size() * perChar - 300;
    if (after > 0) {
        QFont f2 = f;
        f2.setPixelSize(int(H * 0.03));
        f2.setLetterSpacing(QFont::AbsoluteSpacing, H * 0.03);
        p.setFont(f2);
        QFontMetricsF fm2(f2);
        const double k = ease(after / 600.0);
        QColor c2 = accent;
        c2.setAlphaF(k);
        p.setPen(c2);
        p.drawText(QPointF(W / 2 - fm2.horizontalAdvance(line2) / 2, y1 + fm2.height() * 1.4), line2);
        QFont f3 = font();
        f3.setPixelSize(11);
        f3.setLetterSpacing(QFont::AbsoluteSpacing, 2);
        p.setFont(f3);
        p.setPen(QColor(255, 255, 255, int(130 * k)));
        p.drawText(QPointF(W / 2 - QFontMetricsF(f3).horizontalAdvance(footer) / 2, H - 24), footer);
    }
    for (int i = 0; i < 3; ++i) {
        const double k = std::fmod((local + i * 420) / 1500.0, 1.0);
        const double x = -W * 0.3 + k * W * 1.6;
        QLinearGradient g(x - 160, 0, x + 160, 0);
        g.setColorAt(0, QColor(255, 255, 255, 0));
        g.setColorAt(0.5, QColor(255, 255, 255, 60));
        g.setColorAt(1, QColor(255, 255, 255, 0));
        p.fillRect(QRectF(0, y1 - fm.ascent() - 4 + i * 3, W, 2), g);
    }
}

void ProtocolActivation::paintUpgradeTitle(QPainter& p, double local)
{
    const double W = width(), H = height();
    // 0 - 1600: the old name appears and is struck out, then breaks apart
    const QString oldName = "TUNGSTEN CUBE PROTOCOL";
    if (local < 1600) {
        QFont f = font();
        f.setPixelSize(int(H * 0.045));
        f.setWeight(QFont::Black);
        f.setLetterSpacing(QFont::AbsoluteSpacing, H * 0.01);
        p.setFont(f);
        QFontMetricsF fm(f);
        const double y = H * 0.83;
        const double tw = fm.horizontalAdvance(oldName);
        const double fade = 1 - clamp01((local - 1100) / 500.0);
        auto* rng = QRandomGenerator::global();
        const double jitter = local > 1100 ? (rng->bounded(2.0) - 1) * 12 : 0;
        p.setPen(QColor(110, 150, 235, int(255 * fade * ease(local / 250.0))));
        p.drawText(QPointF(W / 2 - tw / 2 + jitter, y), oldName);
        const double strike = ease((local - 350) / 450.0);
        p.setPen(QPen(QColor(245, 70, 70, int(255 * fade)), 4));
        p.drawLine(QPointF(W / 2 - tw / 2 - 10, y - fm.ascent() * 0.35), QPointF(W / 2 - tw / 2 - 10 + (tw + 20) * strike, y - fm.ascent() * 0.35));
        return;
    }
    paintTitle(p, local - 1600, "PLATINUM CHIP PROTOCOL", "UPGRADE COMPLETE",
               BuildConfig.BRTHRHD_VERSION.toUpper() + "  //  TUNGSTEN  >>  PLATINUM", QColor(255, 255, 255), QColor(140, 146, 158),
               Qt::white);
}

void ProtocolActivation::paintScanlines(QPainter& p)
{
    const double W = width(), H = height();
    p.setPen(QColor(0, 0, 0, 50));
    for (int y = 0; y < H; y += 3)
        p.drawLine(0, y, W, y);
    QRadialGradient v(QPointF(W / 2, H / 2), qMax(W, H) * 0.75);
    v.setColorAt(0.5, QColor(0, 0, 0, 0));
    v.setColorAt(1, QColor(0, 0, 0, 200));
    p.fillRect(rect(), v);
}

void ProtocolActivation::paintFinale(QPainter& p, double t, QColor flash)
{
    const double k = (t - m_finale) / double(m_total - m_finale);
    flash.setAlpha(int(255 * ease(k / 0.3)));
    p.fillRect(rect(), flash);
}

// ------------------------------------------------------------------------------------------------ sequences

void ProtocolActivation::paintPlatinum(QPainter& p, double t)
{
    if (t < P::glitch) {
        paintGlitch(p, t, P::glitch, QColor(220, 20, 20));
        return;
    }
    p.fillRect(rect(), QColor(3, 3, 4));
    paintGrid(p, t, QColor(255, 255, 255, 9));
    if (t < P::boot + 500) {
        p.setOpacity(t > P::boot ? 1 - (t - P::boot) / 500.0 : 1);
        paintTerminal(p, t - P::glitch, P::boot - P::glitch, kPlatinumBoot, "PCP-01 // SECURE BOOT", QColor(200, 205, 214));
        p.setOpacity(1);
    }
    if (t > P::boot)
        paintEmblem(p, t - P::boot, 190, 1300, 3600);
    if (t > P::title)
        paintTitle(p, t - P::title, "PLATINUM CHIP PROTOCOL", "ENGAGED", BuildConfig.BRTHRHD_VERSION.toUpper() + "  //  PLATINUM EDITION",
                   Qt::white, QColor(140, 146, 158), Qt::white);
    paintScanlines(p);
    if (t > P::finale)
        paintFinale(p, t, Qt::white);
}

void ProtocolActivation::paintTungsten(QPainter& p, double t)
{
    if (t < T::glitch) {
        paintGlitch(p, t, T::glitch, QColor(40, 90, 230));
        return;
    }
    p.fillRect(rect(), QColor(4, 8, 20));
    paintGrid(p, t, QColor(120, 160, 255, 12));
    if (t < T::boot + 500) {
        p.setOpacity(t > T::boot ? 1 - (t - T::boot) / 500.0 : 1);
        paintTerminal(p, t - T::glitch, T::boot - T::glitch, kTungstenBoot, "TCP-74 // SECURE BOOT", QColor(170, 195, 245));
        p.setOpacity(1);
    }
    if (t > T::boot)
        paintFlag(p, t - T::boot);
    if (t > T::title) {
        // darken the lower part so the title reads over the flag
        QLinearGradient shade(0, height() * 0.68, 0, height());
        shade.setColorAt(0, QColor(0, 0, 0, 0));
        shade.setColorAt(0.4, QColor(5, 12, 30, int(220 * ease((t - T::title) / 500.0))));
        shade.setColorAt(1, QColor(5, 12, 30, int(240 * ease((t - T::title) / 500.0))));
        p.fillRect(rect(), shade);
        paintTitle(p, t - T::title, "TUNGSTEN CUBE PROTOCOL", "ENGAGED", tr("SLAVA VLADISTAN") + "  //  " + BuildConfig.BRTHRHD_VERSION.toUpper(),
                   Qt::white, QColor(140, 175, 240), QColor(200, 220, 255));
    }
    paintScanlines(p);
    if (t > T::finale)
        paintFinale(p, t, QColor(225, 235, 255));
}

void ProtocolActivation::paintUpgrade(QPainter& p, double t)
{
    if (t < U::alarm) {
        paintAlarm(p, t);
        return;
    }
    if (t < U::collapse) {
        paintGlitch(p, t - U::alarm, U::collapse - U::alarm, QColor(230, 30, 40));
        return;
    }
    // the stage turns from Tungsten navy to Platinum black once the seal has broken
    const double toBlack = clamp01((t - U::crackEnd) / 1500.0);
    p.fillRect(rect(), QColor(int(4 * (1 - toBlack) + 3 * toBlack), int(8 * (1 - toBlack) + 3 * toBlack), int(20 * (1 - toBlack) + 4 * toBlack)));
    paintGrid(p, t, QColor(int(120 + 135 * toBlack), int(160 + 95 * toBlack), 255, 11));
    if (t < U::term + 500) {
        p.setOpacity(t > U::term ? 1 - (t - U::term) / 500.0 : 1);
        paintTerminal(p, t - U::collapse, U::term - U::collapse, kUpgradeBoot, "TCP-74 >> PCP-01 // OVERRIDE", QColor(170, 195, 245));
        p.setOpacity(1);
    }
    if (t > U::term && t < U::crackEnd)
        paintSealBreak(p, t - U::term);
    if (t >= U::crackEnd)
        paintShards(p, t - U::crackEnd);
    if (t > U::emblem)
        paintEmblem(p, t - U::emblem, 170, 1300, 3400);
    if (t > U::title)
        paintUpgradeTitle(p, t - U::title);
    paintScanlines(p);
    if (t > U::finale)
        paintFinale(p, t, Qt::white);
}

void ProtocolActivation::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    const double t = m_clock.elapsed() + m_offset;
    const double W = width(), H = height();

    // last part of the finale: a fading frame around a growing hole, the new interface shows through
    if (t > m_finale + (m_total - m_finale) * 0.3) {
        const double k = (t - m_finale) / double(m_total - m_finale);
        const double r = easeIn((k - 0.3) / 0.7) * qMax(W, H);
        QPainterPath all;
        all.addRect(rect());
        QPainterPath hole;
        hole.addEllipse(QPointF(W / 2, H / 2), r, r);
        const QColor flash = m_mode == Mode::Tungsten ? QColor(225, 235, 255) : QColor(255, 255, 255);
        p.fillPath(all.subtracted(hole), QColor(flash.red(), flash.green(), flash.blue(), int(255 * (1 - (k - 0.3) / 0.7))));
        return;
    }

    switch (m_mode) {
        case Mode::Platinum:
            paintPlatinum(p, t);
            break;
        case Mode::Tungsten:
            paintTungsten(p, t);
            break;
        case Mode::Upgrade:
            paintUpgrade(p, t);
            break;
    }
}
