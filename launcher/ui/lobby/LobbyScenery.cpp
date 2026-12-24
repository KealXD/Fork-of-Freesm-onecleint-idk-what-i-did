// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  Lobby view: painted scenery backgrounds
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

#include "LobbyScenery.h"

#include <QCoreApplication>
#include <QLinearGradient>
#include <QPainter>
#include <QRadialGradient>
#include <QtMath>

#include <random>

namespace {
/** Smooth hills from a few sines: deterministic, so the scene doesn't change between repaints. */
float hill(float x, float seed)
{
    return 0.5f * qSin(x * 1.3f + seed) + 0.3f * qSin(x * 3.1f + seed * 2.1f) + 0.2f * qSin(x * 7.3f + seed * 3.7f);
}

struct Ctx {
    QPainter& p;
    int w, h;
    int b;  // block size in pixels
};

int snap(const Ctx& c, float v)
{
    return static_cast<int>(qFloor(v / c.b)) * c.b;
}

void sky(Ctx& c, const QList<QPair<qreal, QColor>>& stops)
{
    QLinearGradient g(0, 0, 0, c.h);
    for (const auto& [at, color] : stops)
        g.setColorAt(at, color);
    c.p.fillRect(0, 0, c.w, c.h, g);
}

void glow(Ctx& c, QPointF at, qreal radius, QColor color)
{
    QRadialGradient g(at, radius);
    g.setColorAt(0, color);
    color.setAlpha(0);
    g.setColorAt(1, color);
    c.p.setRenderHint(QPainter::Antialiasing, true);
    c.p.setPen(Qt::NoPen);
    c.p.setBrush(g);
    c.p.drawEllipse(at, radius, radius);
    c.p.setRenderHint(QPainter::Antialiasing, false);
}

/** A ridge of block columns; returns the top of every column (for putting things on it). */
QList<int> ridge(Ctx& c, float base, float amp, float seed, float scale, QColor body, QColor top = QColor())
{
    QList<int> tops;
    for (int x = 0; x < c.w; x += c.b) {
        const float t = static_cast<float>(x) / c.w * scale;
        const int y = snap(c, c.h * (base - amp * hill(t, seed)));
        c.p.fillRect(x, y, c.b, c.h - y, body);
        if (top.isValid())
            c.p.fillRect(x, y, c.b, c.b, top);
        tops << y;
    }
    return tops;
}

void stars(Ctx& c, int count, float maxY, unsigned seed, QColor tint)
{
    std::mt19937 rng(seed);
    std::uniform_real_distribution<float> u(0, 1);
    for (int i = 0; i < count; i++) {
        const int x = static_cast<int>(u(rng) * c.w);
        const int y = static_cast<int>(u(rng) * c.h * maxY);
        const int s = u(rng) < 0.15f ? qMax(2, c.b / 3) : qMax(1, c.b / 5);
        QColor col = tint;
        col.setAlpha(static_cast<int>(90 + u(rng) * 165));
        c.p.fillRect(x, y, s, s, col);
    }
}

void cloud(Ctx& c, int x, int y, int blocks, QColor color, QColor under)
{
    // a flat, blocky cloud: a long row with a shorter row on top
    const int b = c.b;
    c.p.fillRect(x, y, blocks * b, b * 2, color);
    c.p.fillRect(x + b * 2, y - b, (blocks - 4) * b, b, color);
    c.p.fillRect(x + b, y + b * 2, (blocks - 2) * b, b / 2, under);
}

void pine(Ctx& c, int x, int ground, int size, QColor color)
{
    const int b = c.b;
    c.p.fillRect(x + size * b / 2 - b / 2, ground - b * 2, b, b * 2, color);
    for (int row = 0; row < size; row++) {
        const int width = (size - row) * b;
        c.p.fillRect(x + (size * b - width) / 2, ground - b * 2 - (row + 1) * b, width, b, color);
    }
}

void cherryTree(Ctx& c, int x, int ground, unsigned seed)
{
    std::mt19937 rng(seed);
    std::uniform_int_distribution<int> d(0, 2);
    const int b = c.b;
    const QColor trunk(92, 58, 46);
    const QColor pinks[] = { QColor(244, 167, 198), QColor(248, 196, 218), QColor(233, 143, 182) };
    c.p.fillRect(x, ground - b * 5, b, b * 5, trunk);
    c.p.fillRect(x + b, ground - b * 4, b, b, trunk);
    for (int row = 0; row < 3; row++) {
        for (int col = -3 + (row == 2 ? 1 : 0); col <= 3 - (row == 2 ? 1 : 0); col++)
            c.p.fillRect(x + col * b, ground - b * (6 + row), b, b, pinks[d(rng)]);
    }
}

void island(Ctx& c, int cx, int top, int halfBlocks, QColor face, QColor side, unsigned seed)
{
    // a floating island: flat top, tapering underside
    std::mt19937 rng(seed);
    std::uniform_int_distribution<int> jitter(0, 1);
    const int b = c.b;
    int half = halfBlocks;
    int y = top;
    c.p.fillRect(cx - half * b, y, half * 2 * b, b, face);
    y += b;
    while (half > 0) {
        c.p.fillRect(cx - half * b, y, half * 2 * b, b, side);
        half -= 1 + jitter(rng);
        y += b;
    }
}

void paintSunset(Ctx& c)
{
    sky(c, { { 0, QColor(36, 26, 74) }, { 0.3, QColor(122, 59, 120) }, { 0.45, QColor(224, 105, 122) }, { 0.56, QColor(247, 163, 92) } });
    glow(c, QPointF(c.w * 0.62, c.h * 0.46), c.h * 0.45, QColor(255, 196, 120, 150));
    const int sun = snap(c, c.h * 0.15);
    c.p.fillRect(snap(c, c.w * 0.62) - sun / 2, snap(c, c.h * 0.46) - sun / 2, sun, sun, QColor(255, 222, 150));
    cloud(c, snap(c, c.w * 0.08), snap(c, c.h * 0.2), 12, QColor(246, 182, 170, 170), QColor(190, 110, 140, 150));
    cloud(c, snap(c, c.w * 0.5), snap(c, c.h * 0.12), 16, QColor(246, 182, 170, 140), QColor(190, 110, 140, 130));
    cloud(c, snap(c, c.w * 0.82), snap(c, c.h * 0.3), 9, QColor(250, 200, 170, 160), QColor(200, 120, 130, 140));
    ridge(c, 0.5f, 0.08f, 1.0f, 2.2f, QColor(138, 74, 122));
    ridge(c, 0.56f, 0.06f, 3.0f, 3.0f, QColor(90, 47, 94));
    const auto tops = ridge(c, 0.64f, 0.03f, 5.0f, 4.0f, QColor(42, 24, 56), QColor(64, 44, 84));
    for (int i = 3; i < tops.size(); i += 11)
        pine(c, i * c.b, tops[i], 4, QColor(30, 16, 40));
}

void paintNight(Ctx& c)
{
    sky(c, { { 0, QColor(3, 6, 18) }, { 0.35, QColor(11, 20, 48) }, { 0.55, QColor(26, 42, 85) } });
    stars(c, 260, 0.55f, 7, QColor(235, 240, 255));
    const int moon = snap(c, c.h * 0.1);
    const int mx = snap(c, c.w * 0.2), my = snap(c, c.h * 0.16);
    glow(c, QPointF(mx + moon / 2, my + moon / 2), moon * 2.2, QColor(200, 210, 255, 70));
    c.p.fillRect(mx, my, moon, moon, QColor(236, 234, 219));
    c.p.fillRect(mx + moon / 5, my + moon / 4, moon / 4, moon / 4, QColor(205, 203, 190));
    c.p.fillRect(mx + moon * 3 / 5, my + moon * 3 / 5, moon / 5, moon / 5, QColor(205, 203, 190));
    ridge(c, 0.48f, 0.08f, 2.0f, 2.0f, QColor(20, 33, 63));
    const auto mid = ridge(c, 0.55f, 0.06f, 4.0f, 3.2f, QColor(13, 23, 48));
    for (int i = 6; i < mid.size(); i += 9)
        pine(c, i * c.b, mid[i], 3, QColor(10, 18, 38));
    const auto tops = ridge(c, 0.64f, 0.03f, 6.0f, 4.5f, QColor(7, 13, 29), QColor(12, 22, 44));
    for (int i = 2; i < tops.size(); i += 7)
        pine(c, i * c.b, tops[i], 5, QColor(5, 9, 22));
}

void paintCherry(Ctx& c)
{
    sky(c, { { 0, QColor(120, 186, 245) }, { 0.32, QColor(190, 224, 255) }, { 0.52, QColor(255, 225, 238) } });
    glow(c, QPointF(c.w * 0.82, c.h * 0.12), c.h * 0.3, QColor(255, 255, 240, 170));
    cloud(c, snap(c, c.w * 0.12), snap(c, c.h * 0.16), 14, QColor(255, 255, 255, 220), QColor(220, 230, 245, 200));
    cloud(c, snap(c, c.w * 0.55), snap(c, c.h * 0.26), 10, QColor(255, 255, 255, 200), QColor(220, 230, 245, 180));
    ridge(c, 0.49f, 0.07f, 1.5f, 2.0f, QColor(156, 199, 160));
    const auto mid = ridge(c, 0.55f, 0.05f, 3.5f, 3.0f, QColor(118, 178, 122), QColor(138, 196, 136));
    for (int i = 4; i < mid.size(); i += 13)
        cherryTree(c, i * c.b, mid[i], 11 + i);
    const auto tops = ridge(c, 0.64f, 0.03f, 5.5f, 4.0f, QColor(84, 148, 90), QColor(106, 170, 104));
    for (int i = 9; i < tops.size(); i += 17)
        cherryTree(c, i * c.b, tops[i], 31 + i);
    // falling petals
    std::mt19937 rng(5);
    std::uniform_real_distribution<float> u(0, 1);
    for (int i = 0; i < 90; i++)
        c.p.fillRect(static_cast<int>(u(rng) * c.w), static_cast<int>(u(rng) * c.h * 0.9), qMax(2, c.b / 3), qMax(2, c.b / 3),
                     QColor(244, 167, 198, 200));
}

void paintNether(Ctx& c)
{
    sky(c, { { 0, QColor(18, 3, 3) }, { 0.32, QColor(58, 10, 6) }, { 0.55, QColor(122, 28, 10) } });
    // stalactites hanging from the ceiling
    std::mt19937 rng(3);
    std::uniform_real_distribution<float> u(0, 1);
    for (int x = 0; x < c.w; x += c.b) {
        const int len = snap(c, c.h * (0.03f + 0.1f * qMax(0.0f, hill(static_cast<float>(x) / c.w * 5, 9.0f) + 0.2f) * u(rng)));
        c.p.fillRect(x, 0, c.b, len + c.b, QColor(40, 7, 7));
    }
    glow(c, QPointF(c.w * 0.5, c.h * 0.75), c.h * 0.6, QColor(255, 110, 30, 110));
    ridge(c, 0.46f, 0.09f, 2.5f, 2.5f, QColor(74, 14, 12));
    ridge(c, 0.54f, 0.06f, 4.5f, 3.5f, QColor(51, 9, 8));
    // the lava sea
    const int lava = snap(c, c.h * 0.6);
    QLinearGradient g(0, lava, 0, c.h);
    g.setColorAt(0, QColor(255, 150, 40));
    g.setColorAt(1, QColor(214, 60, 10));
    c.p.fillRect(0, lava, c.w, c.h - lava, g);
    for (int i = 0; i < 60; i++)
        c.p.fillRect(snap(c, u(rng) * c.w), snap(c, lava + u(rng) * (c.h - lava)), c.b, c.b, QColor(255, 200, 80, 120));
    // the netherrack ledge the players stand on, with the lava below it
    for (int x = 0; x < c.w; x += c.b) {
        const float t = static_cast<float>(x) / c.w;
        const int y = snap(c, c.h * (0.64f - 0.02f * hill(t * 6, 7.0f)));
        const bool ledge = qAbs(t - 0.3f) < 0.3f + 0.04f * hill(t * 9, 2.0f);
        if (ledge) {
            c.p.fillRect(x, y, c.b, c.h - y, QColor(36, 6, 6));
            c.p.fillRect(x, y, c.b, c.b, QColor(66, 14, 12));
        }
    }
    // embers
    for (int i = 0; i < 70; i++)
        c.p.fillRect(static_cast<int>(u(rng) * c.w), static_cast<int>(u(rng) * c.h * 0.8), qMax(2, c.b / 3), qMax(2, c.b / 3),
                     QColor(255, 160, 60, static_cast<int>(80 + u(rng) * 150)));
}

void paintEnd(Ctx& c)
{
    sky(c, { { 0, QColor(5, 3, 10) }, { 0.55, QColor(18, 10, 32) }, { 1, QColor(30, 18, 51) } });
    stars(c, 200, 1.0f, 11, QColor(225, 205, 255));
    const QColor face(220, 214, 160), side(184, 176, 122);
    island(c, snap(c, c.w * 0.15), snap(c, c.h * 0.3), 5, face, side, 1);
    island(c, snap(c, c.w * 0.86), snap(c, c.h * 0.22), 4, face, side, 2);
    island(c, snap(c, c.w * 0.62), snap(c, c.h * 0.36), 3, face, side, 3);
    // the main island the players stand on, with obsidian pillars and crystals
    const int top = snap(c, c.h * 0.64);
    const int half = c.w / c.b / 2 + 2;
    island(c, c.w / 2, top, half, face, QColor(150, 143, 98), 4);
    const float pillars[] = { 0.08f, 0.24f, 0.78f, 0.93f };
    for (int i = 0; i < 4; i++) {
        const int px = snap(c, c.w * pillars[i]);
        const int ph = snap(c, c.h * (0.22f + 0.06f * (i % 2)));
        c.p.fillRect(px, top - ph, c.b * 3, ph, QColor(46, 30, 68));
        c.p.fillRect(px, top - ph, c.b, ph, QColor(66, 46, 96));
        glow(c, QPointF(px + c.b * 1.5, top - ph - c.b), c.b * 4, QColor(200, 140, 255, 140));
        c.p.fillRect(px + c.b, top - ph - c.b * 2, c.b, c.b, QColor(240, 200, 255));
    }
}
}  // namespace

namespace LobbyScenery {
QStringList ids()
{
    return { "sunset", "night", "cherry", "nether", "end" };
}

QString title(const QString& id)
{
    if (id == "sunset")
        return QCoreApplication::translate("LobbyScenery", "Sunset hills");
    if (id == "night")
        return QCoreApplication::translate("LobbyScenery", "Starry night");
    if (id == "cherry")
        return QCoreApplication::translate("LobbyScenery", "Cherry grove");
    if (id == "nether")
        return QCoreApplication::translate("LobbyScenery", "Nether");
    if (id == "end")
        return QCoreApplication::translate("LobbyScenery", "The End");
    return id;
}

bool isScenery(const QString& id)
{
    return ids().contains(id);
}

void paint(QPainter& painter, const QRect& rect, const QString& id)
{
    painter.save();
    painter.translate(rect.topLeft());
    painter.setRenderHint(QPainter::Antialiasing, false);
    Ctx c{ painter, rect.width(), rect.height(), qMax(3, rect.height() / 48) };
    if (id == "sunset")
        paintSunset(c);
    else if (id == "night")
        paintNight(c);
    else if (id == "cherry")
        paintCherry(c);
    else if (id == "nether")
        paintNether(c);
    else if (id == "end")
        paintEnd(c);
    QLinearGradient shade(0, c.h * 0.62, 0, c.h);
    shade.setColorAt(0, QColor(0, 0, 0, 0));
    shade.setColorAt(1, QColor(0, 0, 0, id == "cherry" ? 70 : 120));
    painter.fillRect(0, static_cast<int>(c.h * 0.62), c.w, c.h, shade);
    painter.restore();
}

QPixmap thumbnail(const QString& id, const QSize& size)
{
    QPixmap pm(size);
    pm.fill(Qt::black);
    QPainter p(&pm);
    paint(p, QRect(QPoint(0, 0), size), id);
    return pm;
}
}  // namespace LobbyScenery
