// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  The moving part of the cosmetics screen: the backdrop, the lit platform, the character and its wires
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

#include "CyberwareScene.h"

#include <QElapsedTimer>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPolygonF>
#include <QRadialGradient>
#include <QRandomGenerator>
#include <QThread>
#include <QtConcurrentMap>
#include <algorithm>
#include <cmath>
#include <cstring>

#include "ui/lobby/CyberwareView.h"

using namespace CyberwareInk;

namespace {

const QString kSpine = QStringLiteral("chrono_spine");

/** Where a place's wire ends on the character. */
QVector3D anchorOf(int place)
{
    switch (place) {
        case CyberwareView::Head:
            return { -2.5f, 29.5f, 4 };
        case CyberwareView::Neural:
            return { -4.1f, 26.6f, -1 };
        case CyberwareView::Arms:
            return { -6.5f, 15, 2 };
        case CyberwareView::Legs:
            return { -2.2f, 5, 2 };
        case CyberwareView::Back:
            return { 4.2f, 21.5f, -2 };
        case CyberwareView::Trail:
            return { 4.0f, 15, -2 };
        default:
            return { 4.0f, 8.5f, -2 };
    }
}

/** The part of the character a place is about, for the brackets around it. */
void boundsOf(int place, QVector3D& low, QVector3D& high)
{
    switch (place) {
        case CyberwareView::Head:
            low = { -5, 23.5f, -5 }, high = { 5, 34, 5 };
            break;
        case CyberwareView::Neural:
            low = { -4.6f, 23.5f, -5 }, high = { 4.6f, 32.5f, 0 };
            break;
        case CyberwareView::Arms:
            low = { -9.5f, 11, -2.5f }, high = { 9.5f, 24.5f, 2.5f };
            break;
        case CyberwareView::Legs:
            low = { -4.5f, -0.5f, -2.5f }, high = { 4.5f, 12.5f, 2.5f };
            break;
        case CyberwareView::Cape:
            low = { -5, 7, -5 }, high = { 5, 24.5f, -2 };
            break;
        default:
            low = { -5, 11.5f, -4 }, high = { 5, 25, -1 };
            break;
    }
}

/** The colour of an afterimage taken at a moment (the same rainbow as in game). */
QColor ghostColour(float time)
{
    const float h = std::fmod(time, 0.7f) / 0.7f;
    const QColor c = QColor::fromHsvF(h, 1.0f, 1.0f);
    return QColor::fromRgbF(0.35f + 0.65f * c.redF(), 0.35f + 0.65f * c.greenF(), 0.35f + 0.65f * c.blueF());
}

/** The picture's opaque part in one colour, keeping a little of its light and shade. */
QImage tinted(const QImage& source, const QColor& colour, QPointF& at)
{
    int left = source.width(), right = -1, top = source.height(), bottom = -1;
    for (int y = 0; y < source.height(); y += 2) {
        const auto line = reinterpret_cast<const QRgb*>(source.constScanLine(y));
        int x = 0;
        while (x < source.width() && qAlpha(line[x]) < 200)
            x++;
        if (x == source.width())
            continue;
        left = std::min(left, x);
        x = source.width() - 1;
        while (qAlpha(line[x]) < 200)
            x--;
        right = std::max(right, x);
        top = std::min(top, y);
        bottom = y;
    }
    if (right < left)
        return {};
    const QRect box = QRect(QPoint(left, top), QPoint(right, bottom)).adjusted(-2, -2, 2, 2).intersected(source.rect());
    QImage out(box.size(), QImage::Format_ARGB32_Premultiplied);
    const int r = colour.red(), g = colour.green(), b = colour.blue();
    for (int y = 0; y < box.height(); y++) {
        const auto in = reinterpret_cast<const QRgb*>(source.constScanLine(box.top() + y)) + box.left();
        const auto line = reinterpret_cast<QRgb*>(out.scanLine(y));
        for (int x = 0; x < box.width(); x++) {
            const int a = qAlpha(in[x]);
            if (a < 200) {
                line[x] = 0;
                continue;
            }
            const int light = 130 + qGray(in[x]) / 2;
            line[x] = qRgba(std::min(a, r * light >> 8), std::min(a, g * light >> 8), std::min(a, b * light >> 8), a);
        }
    }
    out.setDevicePixelRatio(source.devicePixelRatio());
    at += QPointF(box.topLeft()) / source.devicePixelRatio();
    return out;
}

/** Those that reach into the rows from top to bottom: a thin line costs far more to work out than to look at. */
QList<QLineF> within(const QList<QLineF>& lines, qreal top, qreal bottom, qreal slack)
{
    QList<QLineF> out;
    for (const auto& line : lines)
        if (qMin(line.y1(), line.y2()) < bottom + slack && qMax(line.y1(), line.y2()) > top - slack)
            out << line;
    return out;
}

QList<QPolygonF> within(const QList<QPolygonF>& lines, qreal top, qreal bottom, qreal slack)
{
    QList<QPolygonF> out;
    for (const auto& line : lines) {
        const auto box = line.boundingRect();
        if (box.top() < bottom + slack && box.bottom() > top - slack)
            out << line;
    }
    return out;
}

/** How many afterimages are drawn anew in a frame while the view turns, and how many ms may go by before the last one starts. */
constexpr int kGhostsAFrame = 4;
constexpr qint64 kGhostTime = 5;

constexpr QPainter::RenderHints kHints = QPainter::Antialiasing | QPainter::SmoothPixmapTransform;

}  // namespace

struct CyberwareScene::Shared {
    struct Ring {
        QList<QPolygonF> lines;  // plain points: a QPainterPath changes inside when drawn, so threads can't share one
        QColor colour;
        qreal thick;
    };
    QList<Ring> rings[2];  // behind the character, in front of it
    QList<QLineF> ticks[2];
    QList<QLineF> minor, major;  // the dial's marks
    qreal appear = 0, dialRadius = 0, spin = 0;
    QPointF middle;  // where the character stands
};

CyberwareScene::CyberwareScene() : m_figure(&m_pool)
{
    // one core stays free for the interface
    m_pool.setMaxThreadCount(qBound(1, QThread::idealThreadCount() - 1, 6));
}

CyberwareScene::~CyberwareScene()
{
    m_pool.waitForDone();
}

// ---- the still parts ---------------------------------------------------------------------------------------------

void CyberwareScene::prepare(const Frame& f)
{
    if (m_size == f.size && m_dpr == f.dpr && !m_backdrop.isNull())
        return;
    m_size = f.size;
    m_dpr = f.dpr;
    m_ghosts.clear();
    const qreal w = f.size.width(), h = f.size.height(), u = f.u, dpr = f.dpr;
    const QRectF area(0, 0, w, h);
    m_backdrop = QImage((QSizeF(f.size) * dpr).toSize(), QImage::Format_RGB32);
    m_backdrop.setDevicePixelRatio(dpr);
    {
        QPainter b(&m_backdrop);
        b.setRenderHint(QPainter::Antialiasing);
        QLinearGradient base(0, 0, 0, h);
        base.setColorAt(0, QColor(0x10, 0x05, 0x09));
        base.setColorAt(0.55, QColor(0x1b, 0x07, 0x0c));
        base.setColorAt(1, QColor(0x0a, 0x04, 0x07));
        b.fillRect(area, base);
        // a fine measuring grid with a cross where the main lines meet
        const qreal step = 38 * u;
        const qreal ox = std::fmod(w / 2, step), oy = std::fmod(h / 2, step);
        b.setPen(QPen(QColor(255, 80, 74, 11), 1));
        for (qreal x = ox; x < w; x += step)
            b.drawLine(QPointF(x, 0), QPointF(x, h));
        for (qreal y = oy; y < h; y += step)
            b.drawLine(QPointF(0, y), QPointF(w, y));
        b.setPen(QPen(QColor(255, 92, 84, 42), 1));
        const qreal arm = 3.5 * u;
        for (qreal x = std::fmod(w / 2, step * 4); x < w; x += step * 4)
            for (qreal y = std::fmod(h / 2, step * 4); y < h; y += step * 4) {
                b.drawLine(QPointF(x - arm, y), QPointF(x + arm, y));
                b.drawLine(QPointF(x, y - arm), QPointF(x, y + arm));
            }
        // darker towards the corners
        QRadialGradient vignette(QPointF(w / 2, h / 2), std::hypot(w, h) / 2);
        vignette.setColorAt(0.45, QColor(0, 0, 0, 0));
        vignette.setColorAt(1, QColor(0, 0, 0, 165));
        b.fillRect(area, vignette);
        // film grain keeps the dark gradients from banding
        QImage grain(128, 128, QImage::Format_ARGB32_Premultiplied);
        QRandomGenerator random(77);
        for (int y = 0; y < 128; y++)
            for (int x = 0; x < 128; x++) {
                const int v = random.bounded(9);
                grain.setPixel(x, y, random.bounded(2) ? qRgba(v, v, v, v) : qRgba(0, 0, 0, v));
            }
        b.fillRect(area, QBrush(grain));
    }
    // the light behind the character
    const qreal radius = h * 0.62;
    m_light = QImage((QSizeF(radius * 2, h) * dpr).toSize().expandedTo({ 1, 1 }), QImage::Format_ARGB32_Premultiplied);
    m_light.setDevicePixelRatio(dpr);
    m_light.fill(Qt::transparent);
    {
        QPainter l(&m_light);
        QRadialGradient light(QPointF(radius, h * 0.47), radius);
        light.setColorAt(0, QColor(0xd8, 0x2a, 0x30, 118));
        light.setColorAt(0.4, QColor(0x92, 0x18, 0x22, 64));
        light.setColorAt(1, QColor(0x50, 0x0a, 0x12, 0));
        l.fillRect(QRectF(0, 0, radius * 2, h), light);
    }
    // the dial's circles
    const qreal half = h * 0.365 + 4 * u;
    m_dial = QImage((QSizeF(half, half) * 2 * dpr).toSize(), QImage::Format_ARGB32_Premultiplied);
    m_dial.setDevicePixelRatio(dpr);
    m_dial.fill(Qt::transparent);
    QPainter d(&m_dial);
    d.setRenderHint(QPainter::Antialiasing);
    d.translate(half, half);
    d.setPen(QPen(withAlpha(kRed, 0.20), 1 * u));
    d.drawEllipse(QPointF(), half - 4 * u, half - 4 * u);
    d.setPen(QPen(withAlpha(kRed, 0.22), 1 * u, Qt::DashLine));
    d.drawEllipse(QPointF(), half - 30 * u, half - 30 * u);
}

// ---- the character -----------------------------------------------------------------------------------------------

void CyberwareScene::renderFigure(const Frame& f)
{
    if (f.trailId != m_trailId) {
        m_trailId = f.trailId;
        m_ghosts.clear();
    }
    m_figureImage = {};
    m_figure.setSkin(f.skin, f.slim);
    m_figure.setOutfit(f.outfit);
    if (m_figure.isEmpty())
        return;
    // only the part of the screen the character can be in
    const qreal w = f.size.width(), h = f.size.height(), cx = f.camera.centre.x();
    const qreal half = qMax(h * 0.62, 24.0 * static_cast<qreal>(f.camera.scale));
    const qreal right = f.open > 0.5f ? qMin(w, f.panelLeft) : w;
    const QRect area = QRectF(QPointF(qMax(0.0, cx - half), 0), QPointF(qMin(right, cx + half), h)).toAlignedRect();
    if (area.width() < 8 || area.height() < 8)
        return;
    // very large or very sharp screens get a slightly softer picture rather than a slow one
    const qreal limit = f.running ? 0.9e6 : 1.5e6;
    const qreal dpr = qMin(f.dpr, qMax(0.75, std::sqrt(limit / (area.width() * static_cast<qreal>(area.height())))));
    auto camera = f.camera;
    camera.centre -= area.topLeft();
    if (f.trail)
        turnGhosts(f, area, dpr);
    m_figureImage = m_figure.render(area.size(), dpr, camera, f.pose, m_figureAt);
    if (m_figureImage.isNull())
        return;
    m_figureAt += area.topLeft();

    // afterimages: how the character looked a moment ago
    if (!f.trail)
        return;
    if (m_ghosts.empty() || f.time - m_ghosts.back().time >= 0.055f) {
        QPointF at = m_figureAt;
        QImage image = tinted(m_figureImage, ghostColour(f.time), at);
        if (!image.isNull())
            m_ghosts.push_back({ f.time, std::move(image), at, f.pose, f.camera });
    }
    while (!m_ghosts.empty() && f.time - m_ghosts.front().time > (f.surge ? 1.3f : 0.42f))
        m_ghosts.pop_front();
}

/**
 * Afterimages are pictures: moved and scaled they follow the view (see paintFigure), but once it has turned they show the
 * character from the wrong side, or lack what was off the edge. Those are drawn anew, the most outdated first and no more
 * than a few in a frame, so that turning the character stays smooth.
 */
void CyberwareScene::turnGhosts(const Frame& f, const QRect& area, qreal dpr)
{
    QElapsedTimer spent;
    spent.start();
    for (int i = 0; i < kGhostsAFrame && spent.elapsed() < kGhostTime; i++) {
        Ghost* worst = nullptr;
        float most = 1.5f;
        for (auto& ghost : m_ghosts) {
            const float zoom = 12 * std::abs(std::log(f.camera.scale / ghost.camera.scale));  // a quarter larger is like 2.7 degrees
            const float turn = std::abs(std::remainder(f.camera.yaw - ghost.camera.yaw, 360.0f));
            const float off = turn + std::abs(f.camera.pitch - ghost.camera.pitch) + zoom;
            if (off > most)
                most = off, worst = &ghost;
        }
        if (!worst)
            return;
        auto camera = f.camera;
        camera.centre -= area.topLeft();
        QPointF at;
        const QImage picture = m_figure.render(area.size(), dpr * 0.5, camera, worst->pose, at);
        at += area.topLeft();
        worst->image = picture.isNull() ? QImage() : tinted(picture, ghostColour(worst->time), at);
        worst->at = at;
        worst->camera = f.camera;
    }
}

void CyberwareScene::paintFigure(QPainter& p, const Frame& f) const
{
    if (m_figureImage.isNull())
        return;
    if (f.trail) {
        const float life = f.surge ? 1.3f : 0.42f, swell = f.surge ? 0.12f : 0.0f, start = f.surge ? 0.62f : 0.48f;
        const float pace = f.surge ? 24.0f : 27.0f;  // model units a second
        const QPointF back = FigureRenderer::project(f.camera, { 0, 16, -1 }) - FigureRenderer::project(f.camera, { 0, 16, 0 });
        for (const auto& ghost : m_ghosts) {
            const float age = f.time - ghost.time, share = age / life;
            if (age <= 0.02f || ghost.image.isNull())
                continue;
            const QSizeF size = QSizeF(ghost.image.size()) / ghost.image.devicePixelRatio();
            const qreal grow = 1 + swell * share;
            const QPointF shift = back * (pace * age);
            // where the view has it now: around the same point of the character, at today's size
            const qreal zoom = static_cast<qreal>(f.camera.scale / ghost.camera.scale);
            const QPointF corner = FigureRenderer::project(f.camera, ghost.camera.target) + (ghost.at - ghost.camera.centre) * zoom;
            const QSizeF shown = size * zoom;
            const qreal strength = start * (1 - share) * (1 - share) * f.pose.run;
            if (strength < 0.004)
                continue;
            p.setOpacity(strength);
            p.drawImage(QRectF(corner + shift - QPointF(shown.width(), shown.height()) * (grow - 1) / 2, shown * grow), ghost.image);
        }
    }
    // flickers on like a projection
    const qreal appear = smooth(f.boot * 2.2);
    const bool skip = f.animated && f.boot < 0.35f && static_cast<int>(f.boot * 40) % 3 == 0;
    p.setOpacity(skip ? appear * 0.4 : appear);
    p.drawImage(m_figureAt, m_figureImage);
    p.setOpacity(1);
}

// ---- the stage ---------------------------------------------------------------------------------------------------

void CyberwareScene::paintStage(QPainter& p, const Frame& f, const Shared& s, bool front, qreal top, qreal bottom) const
{
    const qreal u = f.u, h = f.size.height();
    p.setBrush(Qt::NoBrush);
    p.setOpacity(s.appear);
    if (!front) {
        // a dial behind the character
        const QPointF centre(f.camera.centre.x(), h * 0.5);
        const qreal half = m_dial.deviceIndependentSize().width() / 2 * (0.9 + 0.1 * s.appear);
        if (s.appear >= 1)
            p.drawImage(QPointF(qRound((centre.x() - half) * f.dpr), qRound((centre.y() - half) * f.dpr)) / f.dpr, m_dial);
        else
            p.drawImage(QRectF(centre - QPointF(half, half), QSizeF(half, half) * 2), m_dial);
        p.setPen(QPen(withAlpha(kRed, 0.24), 1.0 * u));
        p.drawLines(within(s.minor, top, bottom, 4 * u));
        p.setPen(QPen(withAlpha(kRed, 0.62), 1.6 * u));
        p.drawLines(within(s.major, top, bottom, 4 * u));
        const qreal r = s.dialRadius + 12 * u;
        p.setPen(QPen(withAlpha(kRed, 0.6), 2.2 * u, Qt::SolidLine, Qt::FlatCap));
        for (int i = 0; i < 3; i++)
            p.drawArc(QRectF(centre.x() - r, centre.y() - r, 2 * r, 2 * r), qRound((-s.spin * 2.2 + i * 120) * 16),
                      qRound(38 * 16 * s.appear));

        // the pool of light the character stands in
        p.save();
        p.translate(s.middle);
        p.scale(1, qMax(0.04, std::abs(std::sin(qDegreesToRadians(static_cast<double>(f.camera.pitch))))));
        const qreal rx = 12.2 * f.camera.scale;
        QRadialGradient pool(QPointF(), rx * 1.25);
        pool.setColorAt(0, QColor(0xff, 0x5a, 0x50, 150));
        pool.setColorAt(0.55, QColor(0xc8, 0x26, 0x2c, 70));
        pool.setColorAt(1, QColor(0x80, 0x10, 0x18, 0));
        p.setPen(Qt::NoPen);
        p.setBrush(pool);
        p.drawEllipse(QPointF(), rx * 1.25, rx * 1.25);
        p.restore();
    }
    // the platform: rings lying on the floor
    p.setBrush(Qt::NoBrush);
    for (const auto& ring : s.rings[front]) {
        p.setPen(QPen(withAlpha(ring.colour, 0.22), ring.thick * 4 * u, Qt::SolidLine, Qt::FlatCap));
        for (const auto& line : within(ring.lines, top, bottom, 8 * u))
            p.drawPolyline(line);
        p.setPen(QPen(ring.colour, ring.thick * u, Qt::SolidLine, Qt::FlatCap));
        for (const auto& line : within(ring.lines, top, bottom, 8 * u))
            p.drawPolyline(line);
    }
    p.setPen(QPen(withAlpha(kRed, 0.7), 1.3 * u));
    p.drawLines(within(s.ticks[front], top, bottom, 4 * u));
    p.setOpacity(1);
}

// ---- the wires ---------------------------------------------------------------------------------------------------

void CyberwareScene::paintWire(QPainter& p, const Frame& f, int place, qreal amount) const
{
    if (amount <= 0)
        return;
    const qreal u = f.u;
    const auto& wire = f.wires[static_cast<size_t>(place)];
    const bool left = place < kLeftPlaces;
    const QRectF& tile = wire.tile;
    const qreal hover = wire.heat;
    const QPointF end = FigureRenderer::project(f.camera, anchorOf(place));
    const QPointF start(left ? tile.right() : tile.left(), tile.center().y());
    // straight out of the tile, then at an angle to the body
    const qreal dx = std::abs(end.x() - start.x()), dy = std::abs(end.y() - start.y());
    const qreal run = qMax(14 * u, dx - qMin(dy, dx * 0.62));
    const QPointF elbow(start.x() + (left ? run : -run), start.y());
    const QPolygonF line{ start, elbow, end };
    const qreal l1 = QLineF(start, elbow).length(), l2 = QLineF(elbow, end).length(), total = l1 + l2;
    auto along = [&](qreal t) {
        const qreal d = t * total;
        return d <= l1 ? QLineF(start, elbow).pointAt(l1 > 0 ? d / l1 : 0) : QLineF(elbow, end).pointAt(l2 > 0 ? (d - l1) / l2 : 0);
    };
    QPolygonF drawn{ start };
    if (amount * total > l1)
        drawn << elbow;
    drawn << along(amount);
    const QColor colour = mix(wire.filled ? kYellow : kRed, kCyan, hover);
    // pointing at one place quiets the others
    qreal others = 0;
    for (int i = 0; i < kPlaces; i++)
        if (i != place)
            others = qMax(others, static_cast<qreal>(f.wires[static_cast<size_t>(i)].heat));
    p.save();
    p.setOpacity(p.opacity() * (1 - 0.72 * others * (1 - hover)));
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(QColor(0x08, 0x02, 0x04, 150), 4.0 * u, Qt::SolidLine, Qt::FlatCap, Qt::MiterJoin));
    p.drawPolyline(drawn);
    if (hover > 0) {
        p.setPen(QPen(withAlpha(kCyan, 0.18 * hover), 6 * u, Qt::SolidLine, Qt::FlatCap, Qt::MiterJoin));
        p.drawPolyline(drawn);
    }
    p.setPen(QPen(withAlpha(colour, 0.62 + 0.38 * hover), 1.3 * u, Qt::SolidLine, Qt::FlatCap, Qt::MiterJoin));
    p.drawPolyline(drawn);
    // plug at the tile
    p.setPen(Qt::NoPen);
    p.setBrush(colour);
    p.drawRect(QRectF(start.x() - (left ? 0 : 4 * u), start.y() - 7 * u, 4 * u, 14 * u));
    if (amount < 1) {
        p.restore();
        return;
    }
    // a signal travelling down it
    const qreal t = std::fmod(f.time * (0.35 + 0.5 * hover) + place * 0.37, 1.8);
    if (f.animated && t < 1) {
        const QPointF at = along(t);
        p.setBrush(withAlpha(colour, 0.25));
        p.drawEllipse(at, 5 * u, 5 * u);
        p.setBrush(mix(colour, Qt::white, 0.5));
        p.drawEllipse(at, 1.9 * u, 1.9 * u);
    }
    // the socket
    const qreal beat = f.animated ? 0.5 + 0.5 * std::sin(f.time * 2.4 + place) : 0.5;
    p.setBrush(QColor(0x10, 0x04, 0x07, 215));
    p.setPen(QPen(colour, 1.5 * u));
    p.drawEllipse(end, 5.6 * u, 5.6 * u);
    p.setPen(Qt::NoPen);
    p.setBrush(colour);
    p.drawEllipse(end, 2.3 * u, 2.3 * u);
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(withAlpha(colour, 0.45 * (1 - beat) + 0.3 * hover), 1.1 * u));
    p.drawEllipse(end, (7 + 6 * beat) * u, (7 + 6 * beat) * u);
    p.restore();
}

void CyberwareScene::paintBracket(QPainter& p, const Frame& f, int place, qreal amount) const
{
    if (amount <= 0.01)
        return;
    const qreal u = f.u;
    QVector3D low, high;
    boundsOf(place, low, high);
    QRectF box;
    for (int i = 0; i < 8; i++) {
        const QPointF at =
            FigureRenderer::project(f.camera, { i & 1 ? high.x() : low.x(), i & 2 ? high.y() : low.y(), i & 4 ? high.z() : low.z() });
        box = i == 0 ? QRectF(at, QSizeF(0.01, 0.01)) : box.united(QRectF(at, QSizeF(0.01, 0.01)));
    }
    const qreal out = (4 + 16 * (1 - amount)) * u;
    box.adjust(-out, -out, out, out);
    const qreal arm = qMin(18 * u, qMin(box.width(), box.height()) / 3);
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(withAlpha(kCyan, amount), 2 * u, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
    auto corner = [&](QPointF at, qreal sx, qreal sy) {
        p.drawPolyline(QPolygonF{ at + QPointF(sx * arm, 0), at, at + QPointF(0, sy * arm) });
    };
    corner(box.topLeft(), 1, 1);
    corner(box.topRight(), -1, 1);
    corner(box.bottomLeft(), 1, -1);
    corner(box.bottomRight(), -1, -1);
}

/** An implant can't be seen, so its page shows where it sits: contacts under the skull and leads down the spine. */
void CyberwareScene::paintImplant(QPainter& p, const Frame& f) const
{
    if (f.implant <= 0.01f)
        return;
    // the leads along the back of the head and body; those off the middle are on both sides
    static const std::array<QList<QVector3D>, 5> kLeads{ {
        { { 0, 27.1f, -4.3f }, { 0, 30.6f, -4.3f } },
        { { 0, 24.9f, -4.3f }, { 0, 24, -2.4f }, { 0, 15.5f, -2.4f } },
        { { 0.8f, 26.8f, -4.3f }, { 1.9f, 27.9f, -4.3f }, { 1.9f, 29.6f, -4.3f } },
        { { 1.1f, 26, -4.3f }, { 3.2f, 26, -4.3f }, { 4.3f, 26.8f, -3.4f }, { 4.3f, 27.6f, -1.2f } },
        { { 0.8f, 25.2f, -4.3f }, { 1.5f, 24.4f, -4.3f }, { 1.5f, 23.4f, -2.4f }, { 2.6f, 22.2f, -2.4f }, { 2.6f, 19.5f, -2.4f } },
    } };
    const qreal u = f.u, k = f.camera.scale;
    const QColor& colour = f.implantColour;
    const QPointF c = FigureRenderer::project(f.camera, { 0, 26, -4.3f });
    p.save();
    p.setOpacity(f.implant * (f.implantLive ? 1.0 : 0.55));
    if (f.implantLive) {
        QRadialGradient glow(c, 5.5 * k);
        glow.setColorAt(0, withAlpha(colour, 0.34));
        glow.setColorAt(0.5, withAlpha(colour, 0.10));
        glow.setColorAt(1, withAlpha(colour, 0));
        p.setPen(Qt::NoPen);
        p.setBrush(glow);
        p.drawEllipse(c, 5.5 * k, 5.5 * k);
    }
    for (size_t i = 0; i < kLeads.size(); i++) {
        for (const float side : { 1.0f, -1.0f }) {
            if (side < 0 && kLeads[i].first().x() == 0)
                continue;
            QPolygonF line;
            for (const auto& at : kLeads[i])
                line << FigureRenderer::project(f.camera, { at.x() * side, at.y(), at.z() });
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(QColor(0x08, 0x02, 0x04, 150), 4 * u, Qt::SolidLine, Qt::FlatCap, Qt::MiterJoin));
            p.drawPolyline(line);
            p.setPen(QPen(withAlpha(colour, 0.85), 1.5 * u, Qt::SolidLine, Qt::FlatCap, Qt::MiterJoin));
            p.drawPolyline(line);
            p.setPen(Qt::NoPen);
            p.setBrush(colour);
            p.drawEllipse(line.last(), 2.6 * u, 2.6 * u);
            // signals running out along the leads
            const float t = std::fmod(f.time * 0.55f + static_cast<float>(i) * 0.21f, 1.4f);
            if (!f.implantLive || !f.animated || t >= 1)
                continue;
            const float step = t * static_cast<float>(line.size() - 1);
            const auto from = qMin(static_cast<qsizetype>(step), line.size() - 2);
            const QPointF at = QLineF(line[from], line[from + 1]).pointAt(step - static_cast<float>(from));
            p.setBrush(withAlpha(colour, 0.3));
            p.drawEllipse(at, 4.5 * u, 4.5 * u);
            p.setBrush(mix(colour, Qt::white, 0.6));
            p.drawEllipse(at, 1.8 * u, 1.8 * u);
        }
    }
    p.setPen(QPen(colour, 1.8 * u));
    p.setBrush(QColor(0x10, 0x04, 0x07, 230));
    p.drawEllipse(c, 1.15 * k, 1.15 * k);
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(withAlpha(colour, 0.8), 1.3 * u));
    p.drawEllipse(c, 0.62 * k, 0.62 * k);
    p.setPen(Qt::NoPen);
    p.setBrush(colour);
    p.drawEllipse(c, 0.3 * k, 0.3 * k);
    if (f.implantLive) {
        const qreal beat = f.animated ? std::fmod(f.time * 0.8f, 1.0f) : 0.4;
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(withAlpha(colour, 0.55 * (1 - beat)), 1.2 * u));
        p.drawEllipse(c, (1.15 + 1.9 * beat) * k, (1.15 + 1.9 * beat) * k);
    }
    p.restore();
}

// ---- one frame ---------------------------------------------------------------------------------------------------

void CyberwareScene::paint(QPainter& p, const Frame& f, const Shared& shared, qreal top, qreal bottom) const
{
    const qreal w = f.size.width(), h = f.size.height(), u = f.u;
    // the light behind the character, breathing slowly
    const qreal pulse = f.animated ? 0.5 + 0.5 * std::sin(f.time * 0.9) : 0.5;
    p.setOpacity(smooth(f.boot * 1.4) * (0.9 + 0.1 * pulse));
    p.drawImage(QPointF(qRound((f.camera.centre.x() - h * 0.62) * f.dpr) / f.dpr, 0), m_light);
    p.setOpacity(1);

    if (shared.appear > 0)
        paintStage(p, f, shared, false, top, bottom);
    paintFigure(p, f);
    if (shared.appear > 0)
        paintStage(p, f, shared, true, top, bottom);

    paintImplant(p, f);

    const qreal home = qBound(0.0, 1 - f.open * 1.8, 1.0), panel = smooth((f.open - 0.25) / 0.75);
    if (home > 0) {
        for (int i = 0; i < kPlaces; i++)
            paintBracket(p, f, i, f.wires[static_cast<size_t>(i)].bracket);
        for (int i = 0; i < kPlaces; i++)
            if (f.wires[static_cast<size_t>(i)].shown)
                paintWire(p, f, i, easeOut((f.boot - 0.55 - i * 0.05) / 0.55) * smooth(home * 1.6 - 0.6));
    }
    if (panel > 0) {
        // the character goes dark behind the list, and behind the other places
        QLinearGradient shade(f.panelLeft - 70 * u, 0, f.panelLeft - 6 * u, 0);
        shade.setColorAt(0, QColor(0x0d, 0x04, 0x07, 0));
        shade.setColorAt(1, QColor(0x0d, 0x04, 0x07, qRound(252 * panel)));
        p.fillRect(QRectF(f.panelLeft - 70 * u, 0, 64 * u, h), shade);
        p.fillRect(QRectF(f.panelLeft - 6 * u, 0, w - f.panelLeft + 6 * u, h), QColor(0x0d, 0x04, 0x07, qRound(252 * panel)));
        QLinearGradient edge(0, 0, f.tabsRight + 46 * u, 0);
        edge.setColorAt(0.3, QColor(0x0b, 0x04, 0x07, qRound(205 * panel)));
        edge.setColorAt(1, QColor(0x0b, 0x04, 0x07, 0));
        p.fillRect(QRectF(0, 0, f.tabsRight + 46 * u, h), edge);
    }

    // top and bottom, behind the words
    p.setOpacity(smooth(f.boot * 2.4));
    QLinearGradient ceiling(0, 0, 0, 78 * u);
    ceiling.setColorAt(0, QColor(0x08, 0x03, 0x05, 210));
    ceiling.setColorAt(1, QColor(0x08, 0x03, 0x05, 0));
    p.fillRect(QRectF(0, 0, w, 78 * u), ceiling);
    QLinearGradient floor(0, h - 86 * u, 0, h);
    floor.setColorAt(0, QColor(0x08, 0x03, 0x05, 0));
    floor.setColorAt(0.5, QColor(0x08, 0x03, 0x05, 205));
    floor.setColorAt(1, QColor(0x08, 0x03, 0x05, 235));
    p.fillRect(QRectF(0, h - 86 * u, w, 86 * u), floor);
    p.setOpacity(1);
}

QImage CyberwareScene::render(const Frame& f)
{
    prepare(f);
    renderFigure(f);

    Shared shared;
    shared.appear = easeOut((f.boot - 0.1) / 0.8);
    if (shared.appear > 0) {
        const qreal u = f.u;
        const QPointF centre(f.camera.centre.x(), f.size.height() * 0.5);
        const qreal r = shared.dialRadius = f.size.height() * 0.365 * (0.9 + 0.1 * shared.appear);
        shared.spin = f.time * 3.0;
        for (int i = 0; i < 120; i++) {
            const qreal a = qDegreesToRadians(shared.spin + i * 3);
            const QPointF way(std::sin(a), -std::cos(a));
            (i % 10 == 0 ? shared.major : shared.minor)
                << QLineF(centre + way * (r - 5 * u), centre + way * (r - (i % 10 == 0 ? 16 : 10) * u));
        }
        shared.middle = FigureRenderer::project(f.camera, { 0, 0, 0 });
        const qreal turn = f.time * 0.22;
        auto on = [&](qreal angle, qreal radius) {
            return FigureRenderer::project(
                f.camera, { static_cast<float>(std::cos(angle) * radius), 0, static_cast<float>(std::sin(angle) * radius) });
        };
        const float yaw = qDegreesToRadians(f.camera.yaw);
        auto isFront = [&](qreal angle) { return -std::cos(angle) * std::sin(yaw) + std::sin(angle) * std::cos(yaw) > 0; };
        for (const bool front : { false, true }) {
            auto ring = [&](qreal radius, const QColor& colour, qreal thick, int parts, qreal gapShare, qreal offset) {
                QList<QPolygonF> lines;
                for (int part = 0; part < parts; part++) {
                    const qreal span = 2 * M_PI / parts;
                    const int steps = qMax(2, 96 / parts);
                    bool pen = false;
                    for (int i = 0; i <= steps; i++) {
                        const qreal a = offset + part * span + span * (1 - gapShare) * i / steps;
                        if (isFront(a) != front) {
                            pen = false;
                            continue;
                        }
                        const QPointF at = on(a, radius);
                        if (!pen)
                            lines.emplace_back();
                        lines.last() << at;
                        pen = true;
                    }
                }
                shared.rings[front] << Shared::Ring{ lines, colour, thick };
            };
            ring(12.2, withAlpha(kRed, 0.95), 1.8, 1, 0, 0);
            ring(13.6, withAlpha(kRed, 0.55), 1.2, 6, 0.3, turn);
            ring(9.4, withAlpha(kRed, 0.35), 1.0, 24, 0.5, -turn * 1.6);
            for (int i = 0; i < 48; i++) {
                const qreal a = -turn + i * 2 * M_PI / 48;
                if (isFront(a) == front)
                    shared.ticks[front] << QLineF(on(a, 14.6), on(a, i % 4 == 0 ? 16.2 : 15.3));
            }
        }
    }

    QImage* out = &m_out[0];
    for (auto& candidate : m_out)
        if (candidate.isNull() || candidate.isDetached())
            out = &candidate;
    if (out->size() != m_backdrop.size() || !out->isDetached())
        *out = QImage(m_backdrop.size(), QImage::Format_RGB32);
    out->setDevicePixelRatio(1);
    uchar* bits = out->bits();  // detached once, before the threads
    const qsizetype stride = out->bytesPerLine();
    const int w = out->width(), h = out->height();
    QList<QPair<int, int>> strips;
    const int count = qMin(h, m_pool.maxThreadCount() > 1 ? m_pool.maxThreadCount() * 2 : 1);
    for (int i = 0; i < count; i++)
        strips << qMakePair(h * i / count, h * (i + 1) / count);
    QtConcurrent::blockingMap(&m_pool, strips, [&](const QPair<int, int>& rows) {
        for (int y = rows.first; y < rows.second; y++)
            std::memcpy(bits + y * stride, m_backdrop.constScanLine(y), static_cast<size_t>(w) * 4);
        QImage strip(bits + rows.first * stride, w, rows.second - rows.first, stride, QImage::Format_RGB32);
        QPainter p(&strip);
        p.setRenderHints(kHints);
        p.translate(0, -rows.first);
        p.scale(f.dpr, f.dpr);
        paint(p, f, shared, rows.first / f.dpr, rows.second / f.dpr);
    });
    out->setDevicePixelRatio(f.dpr);
    return *out;
}

CyberwareScene::Cards CyberwareScene::renderCards(QThreadPool* pool,
                                                  const QImage& skin,
                                                  bool slim,
                                                  const FigureRenderer::Outfit& outfit,
                                                  const QSize& card,
                                                  qreal dpr)
{
    FigureRenderer figure(pool);
    figure.setSkin(skin, slim);
    figure.setOutfit({ {}, outfit.head, kSpine, outfit.arms, outfit.legs });
    auto picture = [&](const QSize& size, int ghosts, qreal every, qreal swell, qreal strength, float tall, float shift) {
        QImage out((QSizeF(size) * dpr).toSize(), QImage::Format_ARGB32_Premultiplied);
        out.setDevicePixelRatio(dpr);
        out.fill(Qt::transparent);
        QPainter p(&out);
        p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
        FigureRenderer::Camera cam;
        cam.yaw = 66;
        cam.pitch = 5;
        cam.scale = static_cast<float>(size.height()) / tall;
        cam.target = { 0, 16, 0 };
        cam.centre = { size.width() * static_cast<qreal>(shift), size.height() * 0.52 };
        FigureRenderer::Pose pose;
        pose.run = 1;
        // tall headwear has to fit too: see how high it reaches with room to spare, and step back if that is too high
        {
            auto roomy = cam;
            roomy.centre.ry() += size.height();
            pose.phase = 0;  // the top of the bounce
            QPointF at;
            if (!figure.render(size + QSize(0, size.height()), 0.5, roomy, pose, at).isNull()) {
                const qreal tallest = roomy.centre.y() - at.y() - 1.6 * static_cast<qreal>(cam.scale);  // less some of the glow's margin
                cam.scale *= static_cast<float>(qMin(1.0, cam.centre.y() / qMax(1.0, tallest)));
            }
        }
        const QPointF back = FigureRenderer::project(cam, { 0, 16, -1 }) - FigureRenderer::project(cam, { 0, 16, 0 });
        for (int i = ghosts; i >= 0; i--) {
            pose.phase = 1.1f - static_cast<float>(i) * 0.62f;
            pose.time = 2.0f;
            QPointF at;
            const QImage image = figure.render(size, dpr, cam, pose, at);
            if (i == 0) {
                p.setOpacity(1);
                p.drawImage(at, image);
                break;
            }
            const QImage ghost = tinted(image, ghostColour(static_cast<float>(i) * 0.075f + 0.32f), at);
            const qreal share = static_cast<qreal>(i) / (ghosts + 1), grow = 1 + swell * share;
            const QSizeF gs = QSizeF(ghost.size()) / dpr;
            p.setOpacity(strength * (1 - share) * (1 - share * 0.6));
            p.drawImage(QRectF(at + back * (every * i) - QPointF(gs.width(), gs.height()) * (grow - 1) / 2, gs * grow), ghost);
        }
        return out;
    };
    return { picture(card, 4, 3.0, 0, 0.62, 38, 0.64f), picture(card, 12, 2.6, 0.14, 0.82, 38, 0.74f),
             picture({ 192, 192 }, 4, 4.6, 0, 0.8, 37, 0.66f) };
}
