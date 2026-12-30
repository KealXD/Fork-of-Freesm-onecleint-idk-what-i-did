// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  Animated loading screen
 */

#include "SplashScreen.h"

#include <QEventLoop>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QPainter>
#include <QPainterPath>
#include <QRandomGenerator>
#include <QScreen>
#include <QtMath>

#include "BuildConfig.h"
#include "brthrhd/AutoUpdater.h"
#include "brthrhd/Platinum.h"

namespace {
constexpr int kDuration = 3000;  // ms, whole animation
constexpr int kFadeOut = 350;    // ms, last part

double clamp01(double v)
{
    return qBound(0.0, v, 1.0);
}
double easeOutCubic(double t)
{
    t = clamp01(t);
    return 1 - qPow(1 - t, 3);
}
double easeInOut(double t)
{
    t = clamp01(t);
    return t < 0.5 ? 4 * t * t * t : 1 - qPow(-2 * t + 2, 3) / 2;
}
}  // namespace

SplashScreen::SplashScreen(int tier, QWidget* parent)
    : QWidget(parent, Qt::SplashScreen | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint), m_platinum(tier == 2), m_tungsten(tier == 1)
{
    setAttribute(Qt::WA_DeleteOnClose, false);
    setAttribute(Qt::WA_OpaquePaintEvent);
    setCursor(Qt::PointingHandCursor);
    setWindowTitle(BuildConfig.LAUNCHER_DISPLAYNAME);
    m_art = Platinum::splashArt(Platinum::Tier(tier));

    QSize size(960, 540);
    if (auto screen = QGuiApplication::primaryScreen()) {
        const auto avail = screen->availableGeometry();
        if (avail.width() < 1100)
            size = QSize(avail.width() * 8 / 10, avail.width() * 8 / 10 * 9 / 16);
        setFixedSize(size);
        move(avail.center() - QPoint(size.width() / 2, size.height() / 2));
    } else {
        setFixedSize(size);
    }

    m_frame.setInterval(16);
    connect(&m_frame, &QTimer::timeout, this, [this] {
        update();
        const qint64 t = m_clock.elapsed();
        if (t >= kDuration || (m_skipAt >= 0 && t >= m_skipAt + kFadeOut))
            finish();
    });
}

void SplashScreen::play(int tier)
{
    SplashScreen splash(tier);
    QEventLoop loop;
    splash.m_loop = &loop;
    splash.show();
    splash.raise();
    splash.m_clock.start();
    splash.m_frame.start();
    loop.exec(QEventLoop::ExcludeSocketNotifiers);
    splash.hide();
}

void SplashScreen::finish()
{
    m_frame.stop();
    if (m_loop)
        m_loop->quit();
}

void SplashScreen::mousePressEvent(QMouseEvent*)
{
    if (m_skipAt < 0)
        m_skipAt = m_clock.elapsed();
}

void SplashScreen::keyPressEvent(QKeyEvent*)
{
    if (m_skipAt < 0)
        m_skipAt = m_clock.elapsed();
}

QString SplashScreen::status(double p) const
{
    if (m_platinum) {
        if (p < 0.25)
            return tr("PLATINUM CHIP DETECTED");
        if (p < 0.5)
            return tr("VERIFYING NOVASTAR SIGNATURE");
        if (p < 0.75)
            return tr("UNLOCKING PROTOCOL MODULES");
        if (p < 0.98)
            return tr("SYNCING BROTHERHOOD NETWORK");
        return tr("PROTOCOL ENGAGED");
    }
    if (m_tungsten) {
        if (p < 0.25)
            return tr("TUNGSTEN CUBE DETECTED");
        if (p < 0.5)
            return tr("CHECKING FEDERAL CREDENTIALS");
        if (p < 0.75)
            return tr("COUNTING THE VOTES");
        if (p < 0.98)
            return tr("SYNCING BROTHERHOOD NETWORK");
        return tr("SLAVA VLADISTAN");
    }
    if (p < 0.25)
        return tr("INITIALISING CORE");
    if (p < 0.5)
        return tr("LOADING INSTANCES");
    if (p < 0.75)
        return tr("CONNECTING TO THE BROTHERHOOD");
    if (p < 0.98)
        return tr("PREPARING LOBBY");
    return tr("READY");
}

void SplashScreen::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    const double W = width(), H = height();
    const double t = m_clock.isValid() ? m_clock.elapsed() : 0;
    const double total = m_skipAt >= 0 ? qMin<double>(kDuration, m_skipAt + kFadeOut) : kDuration;
    const double fadeStart = total - kFadeOut;
    const double progress = m_skipAt >= 0 ? 1.0 : easeInOut(t / (kDuration - kFadeOut - 150));

    // accent colours: blood red + gold, or platinum white
    const QColor accent = m_platinum ? QColor(235, 238, 245) : m_tungsten ? QColor(90, 140, 240) : QColor(220, 30, 30);
    const QColor accent2 = m_platinum ? QColor(160, 168, 182) : m_tungsten ? QColor(220, 230, 250) : QColor(255, 196, 0);

    p.fillRect(rect(), Qt::black);

    // --- artwork: fades in and slowly pushes in, with a slight shake when the title slams in
    const double intro = easeOutCubic(t / 900.0);
    double zoom = 1.18 - 0.12 * easeOutCubic(t / 2600.0);
    QPointF shake;
    if (t > 900 && t < 1150) {
        const double k = 1 - (t - 900) / 250.0;
        auto* rng = QRandomGenerator::global();
        shake = QPointF((rng->bounded(2.0) - 1) * 6 * k, (rng->bounded(2.0) - 1) * 6 * k);
    }
    if (!m_art.isNull()) {
        const double scale = qMax(W / m_art.width(), H / m_art.height()) * zoom;
        const QSizeF s(m_art.width() * scale, m_art.height() * scale);
        const QRectF target(QPointF((W - s.width()) / 2, (H - s.height()) / 2 - H * 0.08) + shake, s);
        p.setOpacity(intro);
        p.drawImage(target, m_art);
        p.setOpacity(1);
    }

    // --- pulsing glow behind the emblem
    const QPointF centre(W / 2 + shake.x(), H * 0.42 + shake.y());
    const double pulse = 0.55 + 0.45 * qSin(t / 260.0);
    {
        QRadialGradient g(centre, H * 0.42);
        QColor c = accent;
        c.setAlphaF(0.32 * pulse * intro);
        g.setColorAt(0, c);
        c.setAlphaF(0);
        g.setColorAt(1, c);
        p.setCompositionMode(QPainter::CompositionMode_Screen);
        p.fillRect(rect(), g);
        p.setCompositionMode(QPainter::CompositionMode_SourceOver);
    }

    // --- shockwave ring when the title lands
    if (t > 880 && t < 1700) {
        const double k = (t - 880) / 820.0;
        QColor ring = accent2;
        ring.setAlphaF(0.75 * (1 - k));
        p.setPen(QPen(ring, 3 * (1 - k) + 0.5));
        p.setBrush(Qt::NoBrush);
        const double r = H * (0.1 + 0.75 * easeOutCubic(k));
        p.drawEllipse(centre, r, r);
    }

    // --- diagonal light sweep
    {
        const double k = (t - 1100) / 900.0;
        if (k > 0 && k < 1) {
            const double x = -W * 0.4 + k * W * 1.8;
            QLinearGradient sweep(QPointF(x - 120, 0), QPointF(x + 120, H * 0.3));
            sweep.setColorAt(0, QColor(255, 255, 255, 0));
            sweep.setColorAt(0.5, QColor(255, 255, 255, 70));
            sweep.setColorAt(1, QColor(255, 255, 255, 0));
            p.setCompositionMode(QPainter::CompositionMode_Screen);
            p.fillRect(rect(), sweep);
            p.setCompositionMode(QPainter::CompositionMode_SourceOver);
        }
    }

    // --- vignette + bottom fade for the text
    {
        QRadialGradient v(QPointF(W / 2, H / 2), qMax(W, H) * 0.75);
        v.setColorAt(0.55, QColor(0, 0, 0, 0));
        v.setColorAt(1, QColor(0, 0, 0, 210));
        p.fillRect(rect(), v);
        QLinearGradient bottom(0, H * 0.55, 0, H);
        bottom.setColorAt(0, QColor(0, 0, 0, 0));
        bottom.setColorAt(1, QColor(0, 0, 0, 235));
        p.fillRect(rect(), bottom);
    }

    // --- scanlines
    p.setPen(QColor(0, 0, 0, 38));
    for (int y = 0; y < H; y += 3)
        p.drawLine(0, y, W, y);

    // --- HUD corner brackets
    {
        const double k = easeOutCubic((t - 300) / 600.0);
        QColor c = accent2;
        c.setAlphaF(0.85 * k);
        p.setPen(QPen(c, 2));
        const double m = 18, L = 34 * k;
        auto corner = [&](double x, double y, double dx, double dy) {
            p.drawLine(QPointF(x, y), QPointF(x + dx * L, y));
            p.drawLine(QPointF(x, y), QPointF(x, y + dy * L));
        };
        corner(m, m, 1, 1);
        corner(W - m, m, -1, 1);
        corner(m, H - m, 1, -1);
        corner(W - m, H - m, -1, -1);
    }

    // --- title: slams in at ~0.9 s, letters with a little flicker
    const QString title = "BRTHRHD";
    const QString sub = m_platinum ? tr("PLATINUM CHIP PROTOCOL") : m_tungsten ? tr("TUNGSTEN CUBE PROTOCOL") : tr("CLIENT  //  BROTHERHOOD");
    {
        QFont f = font();
        f.setPixelSize(int(H * 0.115));
        f.setWeight(QFont::Black);
        f.setLetterSpacing(QFont::AbsoluteSpacing, H * 0.03);
        const double land = clamp01((t - 650) / 260.0);
        const double scale = 1.9 - 0.9 * easeOutCubic(land);
        p.save();
        p.translate(W / 2, H * 0.775);
        p.scale(scale, scale);
        p.setFont(f);
        const QFontMetricsF fm(f);
        const double tw = fm.horizontalAdvance(title);
        // glow copies
        for (int i = 3; i >= 1; --i) {
            QColor g = accent;
            g.setAlphaF(0.14 * land * pulse);
            p.setPen(g);
            p.drawText(QPointF(-tw / 2 + i, i * 0.5), title);
            p.drawText(QPointF(-tw / 2 - i, -i * 0.5), title);
        }
        QColor white(255, 255, 255);
        const bool flicker = t > 900 && t < 1300 && (int(t / 45) % 5 == 0);
        white.setAlphaF(land * (flicker ? 0.45 : 1.0));
        p.setPen(white);
        p.drawText(QPointF(-tw / 2, 0), title);
        p.restore();

        QFont sf = font();
        sf.setPixelSize(int(H * 0.028));
        sf.setWeight(QFont::DemiBold);
        sf.setLetterSpacing(QFont::AbsoluteSpacing, H * 0.012);
        p.setFont(sf);
        const QFontMetricsF sfm(sf);
        const int shown = int(sub.size() * clamp01((t - 1000) / 600.0));
        QColor sc = accent2;
        sc.setAlphaF(clamp01((t - 1000) / 300.0));
        p.setPen(sc);
        p.drawText(QPointF(W / 2 - sfm.horizontalAdvance(sub) / 2, H * 0.775 + H * 0.05), sub.left(shown));
    }

    // --- the last version there is for this system: stamped across the top
    if (AutoUpdater::discontinued()) {
        const double in = easeOutCubic((t - 1150) / 260.0);
        const QString word = tr("DISCONTINUED");
        QFont df = font();
        df.setPixelSize(int(H * 0.085));
        df.setWeight(QFont::Black);
        df.setLetterSpacing(QFont::AbsoluteSpacing, H * 0.012);
        const double dw = QFontMetricsF(df).horizontalAdvance(word);
        QFont nf = font();
        nf.setPixelSize(int(H * 0.028));
        nf.setWeight(QFont::DemiBold);
        const QString line = AutoUpdater::discontinuedText();
        const double bw = qMax(dw, QFontMetricsF(nf).horizontalAdvance(line)) + H * 0.08;
        const QRectF box(-bw / 2, -H * 0.085, bw, H * 0.17);
        p.save();
        p.setOpacity(in);
        p.translate(W / 2, H * 0.13);
        p.scale(1.5 - 0.5 * in, 1.5 - 0.5 * in);
        p.setPen(QPen(Qt::white, H * 0.006));
        p.setBrush(QColor(163, 21, 21, 240));
        p.drawRoundedRect(box, H * 0.012, H * 0.012);
        p.setFont(df);
        p.drawText(box.adjusted(H * 0.012, 0, 0, -H * 0.05), Qt::AlignCenter, word);
        p.setFont(nf);
        p.drawText(box.adjusted(0, H * 0.1, 0, 0), Qt::AlignCenter, line);
        p.restore();
    }

    // --- progress bar + status
    {
        const double barW = W * 0.5, barH = 3;
        const QRectF bar(W / 2 - barW / 2, H - 46, barW, barH);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(255, 255, 255, 30));
        p.drawRect(bar);
        QRectF fill = bar;
        fill.setWidth(barW * progress);
        QLinearGradient lg(fill.topLeft(), fill.topRight());
        lg.setColorAt(0, accent2);
        lg.setColorAt(1, accent);
        p.setBrush(lg);
        p.drawRect(fill);
        // glowing head
        QRadialGradient head(QPointF(fill.right(), fill.center().y()), 14);
        QColor hc = accent;
        hc.setAlpha(180);
        head.setColorAt(0, hc);
        hc.setAlpha(0);
        head.setColorAt(1, hc);
        p.setBrush(head);
        p.drawEllipse(QPointF(fill.right(), fill.center().y()), 14, 14);

        QFont mf("monospace");
        mf.setStyleHint(QFont::Monospace);
        mf.setPixelSize(11);
        mf.setLetterSpacing(QFont::AbsoluteSpacing, 1.5);
        p.setFont(mf);
        p.setPen(QColor(255, 255, 255, 170));
        const bool blink = int(t / 400) % 2 == 0;
        p.drawText(QPointF(bar.left(), bar.top() - 9), status(progress) + (blink ? " _" : "  "));
        const QString pct = QString("%1%").arg(int(progress * 100), 3, 10, QChar(' '));
        p.drawText(QPointF(bar.right() - QFontMetricsF(mf).horizontalAdvance(pct), bar.top() - 9), pct);
        p.setPen(QColor(255, 255, 255, 70));
        p.drawText(QPointF(bar.left(), bar.bottom() + 18), tr("CLICK TO SKIP"));
        // version line
        const QString version = BuildConfig.BRTHRHD_VERSION.toUpper();
        QColor vc = accent2;
        vc.setAlphaF(0.9 * clamp01((t - 1300) / 400.0));
        p.setPen(vc);
        p.drawText(QPointF(bar.right() - QFontMetricsF(mf).horizontalAdvance(version), bar.bottom() + 18), version);
    }

    // --- fade in from / out to black
    double black = 1 - clamp01(t / 250.0);
    if (t > fadeStart)
        black = qMax(black, clamp01((t - fadeStart) / kFadeOut));
    if (black > 0)
        p.fillRect(rect(), QColor(0, 0, 0, int(255 * black)));
}
