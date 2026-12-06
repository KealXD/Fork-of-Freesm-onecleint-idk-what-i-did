// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  The one-time cinematic that plays when the Platinum Chip Protocol is engaged
 *
 *  0.0 - 1.4 s  the old interface glitches, loses its colour and collapses like a switched-off CRT
 *  1.4 - 4.2 s  boot terminal: handshake, key, decryption progress, hex stream
 *  4.2 - 7.4 s  twelve stars spiral in to form the ring, the V slams into the centre
 *  7.4 - 9.2 s  "PLATINUM CHIP PROTOCOL // ENGAGED", light streaks
 *  9.2 - 10.2 s white flash, fade out to the new interface
 */

#include "PlatinumActivation.h"

#include <QKeyEvent>
#include <QPainter>
#include <QPainterPath>
#include <QRandomGenerator>
#include <QtMath>

#include "BuildConfig.h"

namespace {
constexpr int kTotal = 10200;
constexpr int kSwitchAt = 1400;  // the interface underneath changes while the screen is black
constexpr int kFinale = 9200;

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

const QStringList kBootLines = {
    "PCP-01 // PLATINUM CHIP PROTOCOL BOOTLOADER v1.0",
    "> HANDSHAKE WITH CHIP ................ OK",
    "> NOVASTAR KEY ....................... ACCEPTED",
    "> BROTHERHOOD SIGNATURE .............. VERIFIED",
    "> DECRYPTING PLATINUM PARTITION",
    "> PURGING STANDARD PALETTE ........... DONE",
    "> MOUNTING SKIN STUDIO ............... OK",
    "> MOUNTING MOD CONFIG STUDIO ......... OK",
    "> LOADING V-CORE",
};
}  // namespace

void PlatinumActivation::play(QWidget* window, std::function<void()> switchOver, std::function<void()> done)
{
    auto overlay = new PlatinumActivation(window, std::move(switchOver), std::move(done));
    overlay->show();
    overlay->raise();
    overlay->setFocus();
}

PlatinumActivation::PlatinumActivation(QWidget* window, std::function<void()> switchOver, std::function<void()> done)
    : QWidget(window), m_switchOver(std::move(switchOver)), m_done(std::move(done))
{
    setAttribute(Qt::WA_DeleteOnClose);
    setFocusPolicy(Qt::StrongFocus);
    setGeometry(window->rect());
    m_snapshot = window->grab().toImage();
    m_vmark = QImage(":/brthrhd/v-mark.png");
    window->installEventFilter(this);
    m_frame.setInterval(16);
    connect(&m_frame, &QTimer::timeout, this, &PlatinumActivation::tick);
    m_clock.start();
    m_frame.start();
}

bool PlatinumActivation::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == parentWidget() && event->type() == QEvent::Resize)
        setGeometry(parentWidget()->rect());
    return QWidget::eventFilter(watched, event);
}

void PlatinumActivation::keyPressEvent(QKeyEvent* event)
{
    // Esc skips to the finale (the sequence is long on purpose)
    if (event->key() == Qt::Key_Escape) {
        const qint64 t = m_clock.elapsed() + m_offset;
        if (t < kFinale)
            m_offset += kFinale - t;
    }
}

void PlatinumActivation::tick()
{
    const qint64 t = m_clock.elapsed() + m_offset;
    if (!m_switched && t >= kSwitchAt) {
        m_switched = true;
        if (m_switchOver)
            m_switchOver();
        raise();
    }
    if (t >= kTotal) {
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

void PlatinumActivation::paintGlitch(QPainter& p, double t)
{
    const double W = width(), H = height();
    auto* rng = QRandomGenerator::global();
    // 0 - 700: RGB split + slice jitter, red tint growing
    // 700 - 1400: grey, then collapse to a line and a dot
    QImage img = m_snapshot;
    if (t > 500) {
        img = img.convertToFormat(QImage::Format_Grayscale8).convertToFormat(QImage::Format_ARGB32_Premultiplied);
    }
    const double collapse = ease((t - 750) / 450.0);  // vertical squash
    const double shrink = ease((t - 1150) / 220.0);   // horizontal squash to a dot
    const double h = qMax(2.0, H * (1 - collapse));
    const double w = qMax(2.0, W * (1 - shrink));
    const QRectF target((W - w) / 2, (H - h) / 2, w, h);

    if (collapse < 1) {
        const int slices = 18;
        for (int i = 0; i < slices; ++i) {
            const double sy = img.height() * i / double(slices);
            const double sh = img.height() / double(slices);
            const double jitter = t < 700 ? (rng->bounded(2.0) - 1) * 40 * clamp01(t / 300.0) * (rng->bounded(4) == 0 ? 1 : 0.15) : 0;
            const QRectF src(0, sy, img.width(), sh);
            const QRectF dst(target.left() + jitter, target.top() + target.height() * i / slices, target.width(), target.height() / slices + 1);
            p.drawImage(dst, img, src);
        }
        if (t < 700) {
            // chromatic ghost
            p.setOpacity(0.35);
            p.setCompositionMode(QPainter::CompositionMode_Screen);
            p.drawImage(target.translated(6 + rng->bounded(6), 0), m_snapshot);
            p.setCompositionMode(QPainter::CompositionMode_SourceOver);
            p.setOpacity(1);
            QColor red(220, 20, 20, int(90 * clamp01(t / 700.0)));
            p.fillRect(rect(), red);
        }
    } else {
        // the bright line/dot of a CRT switching off
        p.setPen(Qt::NoPen);
        QRadialGradient g(QPointF(W / 2, H / 2), qMax(w, 30.0));
        g.setColorAt(0, QColor(255, 255, 255, int(255 * (1 - clamp01((t - 1300) / 100.0)))));
        g.setColorAt(1, QColor(255, 255, 255, 0));
        p.setBrush(g);
        p.drawRect(QRectF(W / 2 - w / 2 - 20, H / 2 - 4, w + 40, 8));
    }
}

void PlatinumActivation::paintBoot(QPainter& p, double t)
{
    const double W = width(), H = height();
    const double local = t - 1400;  // 0 - 2800
    QFont mono("monospace");
    mono.setStyleHint(QFont::Monospace);
    mono.setPixelSize(qMax(12, int(H / 52)));
    p.setFont(mono);
    const QFontMetricsF fm(mono);

    // hex stream on the right
    auto* rng = QRandomGenerator::global();
    p.setPen(QColor(255, 255, 255, 28));
    const double colX = W * 0.62;
    for (int row = 0; row * fm.height() < H; ++row) {
        QString line;
        for (int k = 0; k < 8; ++k)
            line += QString("%1 ").arg(rng->bounded(0x10000), 4, 16, QChar('0')).toUpper();
        p.drawText(QPointF(colX, row * fm.height() + fm.ascent() - std::fmod(local / 4, fm.height())), line);
    }

    // terminal lines, typed one after another
    const double x = W * 0.08;
    double y = H * 0.22;
    const double perLine = 260;
    for (int i = 0; i < kBootLines.size(); ++i) {
        const double lt = local - i * perLine;
        if (lt <= 0)
            break;
        const QString& full = kBootLines[i];
        const int chars = qMin<int>(full.size(), int(lt / 9));
        QString shown = full.left(chars);
        QColor c = i == 0 ? QColor(255, 255, 255) : QColor(200, 205, 214);
        if (shown.endsWith("OK") || shown.endsWith("ACCEPTED") || shown.endsWith("VERIFIED") || shown.endsWith("DONE"))
            c = Qt::white;
        p.setPen(c);
        p.drawText(QPointF(x, y), shown);
        // progress bars on the "DECRYPTING" and "V-CORE" lines
        if (chars == full.size() && (full.contains("DECRYPTING") || full.contains("V-CORE"))) {
            const double prog = clamp01((lt - full.size() * 9) / 500.0);
            const int blocks = 20;
            QString bar = " [";
            for (int b = 0; b < blocks; ++b)
                bar += b < prog * blocks ? QChar(0x2588) : QChar(0x2591);
            bar += QString("] %1%").arg(int(prog * 100), 3);
            p.drawText(QPointF(x + fm.horizontalAdvance(full), y), bar);
        }
        y += fm.height() * 1.5;
    }
    // blinking cursor
    if (int(local / 300) % 2 == 0) {
        p.setPen(Qt::white);
        p.drawText(QPointF(x, y), "_");
    }
    // thin frame
    p.setPen(QPen(QColor(255, 255, 255, 60), 1));
    p.setBrush(Qt::NoBrush);
    p.drawRect(QRectF(W * 0.05, H * 0.12, W * 0.9, H * 0.76));
    QFont small = mono;
    small.setPixelSize(qMax(10, int(H / 70)));
    p.setFont(small);
    p.setPen(QColor(255, 255, 255, 120));
    p.drawText(QPointF(W * 0.05, H * 0.12 - 8), "PCP-01 // SECURE BOOT");
    p.drawText(QPointF(W * 0.95 - QFontMetricsF(small).horizontalAdvance("ESC TO SKIP"), H * 0.88 + 18), "ESC TO SKIP");
}

void PlatinumActivation::paintEmblem(QPainter& p, double t)
{
    const double W = width(), H = height();
    const double local = t - 4200;  // 0 - 3200 (and it stays while the title runs)
    const QPointF c(W / 2, H * 0.44);
    const double ringR = H * 0.27;
    const double starR = H * 0.032;

    // rotating guide rings
    p.save();
    p.translate(c);
    for (int i = 0; i < 3; ++i) {
        p.save();
        p.rotate((i % 2 ? -1 : 1) * local / (14.0 + i * 6));
        QPen pen(QColor(255, 255, 255, 40 + i * 15), 1, i == 1 ? Qt::DashLine : Qt::SolidLine);
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);
        const double r = ringR * (1.25 + 0.12 * i) * ease(local / 900.0);
        p.drawEllipse(QPointF(0, 0), r, r);
        p.restore();
    }
    p.restore();

    // twelve stars spiral in, one after another
    p.setPen(Qt::NoPen);
    for (int i = 0; i < 12; ++i) {
        const double st = (local - i * 110) / 900.0;
        if (st <= 0)
            continue;
        const double k = ease(st);
        const double finalA = -M_PI / 2 + i * M_PI / 6;
        const double a = finalA + (1 - k) * 2.6;
        const double r = ringR + (1 - k) * qMax(W, H) * 0.8;
        const QPointF pos(c.x() + qCos(a) * r, c.y() + qSin(a) * r);
        // trail
        for (int tr = 1; tr <= 5 && k < 1; ++tr) {
            const double kk = ease(st - tr * 0.03);
            const double aa = finalA + (1 - kk) * 2.6;
            const double rr = ringR + (1 - kk) * qMax(W, H) * 0.8;
            p.setBrush(QColor(255, 255, 255, 40 - tr * 7));
            p.drawPath(sixStar(QPointF(c.x() + qCos(aa) * rr, c.y() + qSin(aa) * rr), starR * (1 - tr * 0.1)));
        }
        p.setBrush(Qt::white);
        p.drawPath(sixStar(pos, starR));
        // spark when it locks in
        if (st > 1 && st < 1.35) {
            const double s = (st - 1) / 0.35;
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(QColor(255, 255, 255, int(200 * (1 - s))), 1.5));
            p.drawEllipse(pos, starR * (1 + 2 * s), starR * (1 + 2 * s));
            p.setPen(Qt::NoPen);
        }
    }

    // the V slams in after the ring is complete
    const double vt = (local - 2300) / 380.0;
    if (vt > 0 && !m_vmark.isNull()) {
        const double k = ease(vt);
        const double scale = 3.0 - 2.0 * k;
        const double h = ringR * 1.15 * scale;
        const double w = h * m_vmark.width() / m_vmark.height();
        p.setOpacity(clamp01(vt * 1.5));
        p.drawImage(QRectF(c.x() - w / 2 + ringR * 0.04, c.y() - h / 2, w, h), m_vmark);
        p.setOpacity(1);
        // impact flash + shockwave
        if (vt > 1 && vt < 2.2) {
            const double s = (vt - 1) / 1.2;
            p.setPen(QPen(QColor(255, 255, 255, int(230 * (1 - s))), 3 * (1 - s) + 0.5));
            p.setBrush(Qt::NoBrush);
            p.drawEllipse(c, ringR * (0.6 + 1.6 * ease(s)), ringR * (0.6 + 1.6 * ease(s)));
            p.fillRect(rect(), QColor(255, 255, 255, int(120 * (1 - ease(s * 3)))));
        }
    }
}

void PlatinumActivation::paintTitle(QPainter& p, double t)
{
    const double W = width(), H = height();
    const double local = t - 7400;
    const QString line1 = "PLATINUM CHIP PROTOCOL";
    const QString line2 = "ENGAGED";
    QFont f = font();
    f.setPixelSize(int(H * 0.06));
    f.setWeight(QFont::Black);
    f.setLetterSpacing(QFont::AbsoluteSpacing, H * 0.012);
    p.setFont(f);
    QFontMetricsF fm(f);
    const int n1 = qMin<int>(line1.size(), int(local / 38));
    const QString s1 = line1.left(n1);
    const double y1 = H * 0.83;
    QLinearGradient silver(0, y1 - fm.ascent(), 0, y1);
    silver.setColorAt(0, QColor(255, 255, 255));
    silver.setColorAt(0.6, QColor(200, 205, 214));
    silver.setColorAt(1, QColor(140, 146, 158));
    p.setPen(QPen(QBrush(silver), 1));
    p.drawText(QPointF(W / 2 - fm.horizontalAdvance(line1) / 2, y1), s1);

    if (local > line1.size() * 38 + 200) {
        QFont f2 = f;
        f2.setPixelSize(int(H * 0.03));
        f2.setLetterSpacing(QFont::AbsoluteSpacing, H * 0.03);
        p.setFont(f2);
        QFontMetricsF fm2(f2);
        const double k = ease((local - line1.size() * 38 - 200) / 400.0);
        p.setPen(QColor(255, 255, 255, int(255 * k)));
        p.drawText(QPointF(W / 2 - fm2.horizontalAdvance(line2) / 2, y1 + fm2.height() * 1.4), line2);
        // version
        QFont f3 = font();
        f3.setPixelSize(11);
        f3.setLetterSpacing(QFont::AbsoluteSpacing, 2);
        p.setFont(f3);
        p.setPen(QColor(255, 255, 255, int(120 * k)));
        const QString v = BuildConfig.BRTHRHD_VERSION.toUpper() + "  //  PLATINUM EDITION";
        p.drawText(QPointF(W / 2 - QFontMetricsF(f3).horizontalAdvance(v) / 2, H - 24), v);
    }
    // horizontal light streaks across the title
    for (int i = 0; i < 3; ++i) {
        const double k = std::fmod((local + i * 420) / 1300.0, 1.0);
        const double x = -W * 0.3 + k * W * 1.6;
        QLinearGradient g(x - 160, 0, x + 160, 0);
        g.setColorAt(0, QColor(255, 255, 255, 0));
        g.setColorAt(0.5, QColor(255, 255, 255, 60));
        g.setColorAt(1, QColor(255, 255, 255, 0));
        p.fillRect(QRectF(0, y1 - fm.ascent() - 4 + i * 3, W, 2), g);
    }
}

void PlatinumActivation::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    const double t = m_clock.elapsed() + m_offset;
    const double W = width(), H = height();

    // last part of the finale: only a fading white frame around a growing hole, the new interface shows through
    if (t > kFinale + (kTotal - kFinale) * 0.3) {
        const double k = (t - kFinale) / double(kTotal - kFinale);
        const double r = easeIn((k - 0.3) / 0.7) * qMax(W, H);
        QPainterPath all;
        all.addRect(rect());
        QPainterPath hole;
        hole.addEllipse(QPointF(W / 2, H / 2), r, r);
        p.fillPath(all.subtracted(hole), QColor(255, 255, 255, int(255 * (1 - (k - 0.3) / 0.7))));
        return;
    }

    if (t < 1400) {
        p.fillRect(rect(), Qt::black);
        paintGlitch(p, t);
        return;
    }

    // black stage with a faint grid and vignette
    p.fillRect(rect(), QColor(3, 3, 4));
    p.setPen(QPen(QColor(255, 255, 255, 9), 1));
    for (double x = std::fmod(t / 30, 40); x < W; x += 40)
        p.drawLine(QPointF(x, 0), QPointF(x, H));
    for (double y = 0; y < H; y += 40)
        p.drawLine(QPointF(0, y), QPointF(W, y));

    if (t < 4200) {
        paintBoot(p, t);
    } else {
        // boot text fades out as the emblem builds
        if (t < 4600) {
            p.setOpacity(1 - (t - 4200) / 400.0);
            paintBoot(p, t);
            p.setOpacity(1);
        }
        paintEmblem(p, t);
        if (t > 7400)
            paintTitle(p, t);
    }

    // scanlines
    p.setPen(QColor(0, 0, 0, 50));
    for (int y = 0; y < H; y += 3)
        p.drawLine(0, y, W, y);
    QRadialGradient v(QPointF(W / 2, H / 2), qMax(W, H) * 0.75);
    v.setColorAt(0.5, QColor(0, 0, 0, 0));
    v.setColorAt(1, QColor(0, 0, 0, 200));
    p.fillRect(rect(), v);

    // finale: white flash
    if (t > kFinale) {
        const double k = (t - kFinale) / double(kTotal - kFinale);
        p.fillRect(rect(), QColor(255, 255, 255, int(255 * ease(k / 0.3))));
    }
}
