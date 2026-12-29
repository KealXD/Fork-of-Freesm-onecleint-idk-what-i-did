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

#pragma once

#include <QColor>
#include <QImage>
#include <QRectF>
#include <QThreadPool>
#include <QtMath>
#include <array>
#include <deque>

#include "ui/lobby/FigureRenderer.h"

class QPainter;

/** The colours and curves the cosmetics screen is drawn with. */
namespace CyberwareInk {
inline const QColor kRed(0xff, 0x4d, 0x45);
inline const QColor kRedDim(0x8c, 0x2f, 0x31);
inline const QColor kLine(0x55, 0x1f, 0x24);
inline const QColor kCyan(0x5e, 0xf6, 0xff);
inline const QColor kYellow(0xfc, 0xee, 0x0a);
inline const QColor kText(0xf6, 0xe4, 0xdf);
inline const QColor kMuted(0xb9, 0x86, 0x81);
inline const QColor kInk(0x12, 0x06, 0x09);

inline QColor withAlpha(QColor c, qreal a)
{
    c.setAlphaF(static_cast<float>(qBound(0.0, a * c.alphaF(), 1.0)));
    return c;
}

inline QColor mix(const QColor& a, const QColor& b, qreal t)
{
    t = qBound(0.0, t, 1.0);
    return QColor::fromRgbF(
        static_cast<float>(a.redF() + (b.redF() - a.redF()) * t), static_cast<float>(a.greenF() + (b.greenF() - a.greenF()) * t),
        static_cast<float>(a.blueF() + (b.blueF() - a.blueF()) * t), static_cast<float>(a.alphaF() + (b.alphaF() - a.alphaF()) * t));
}

inline qreal smooth(qreal t)
{
    t = qBound(0.0, t, 1.0);
    return t * t * (3 - 2 * t);
}

/** Fast out of the gate, soft landing. */
inline qreal easeOut(qreal t)
{
    t = 1 - qBound(0.0, t, 1.0);
    return 1 - t * t * t;
}
}  // namespace CyberwareInk

/**
 * Everything on the cosmetics screen that never holds still, drawn into one picture. It knows nothing of the widget:
 * each frame comes as a plain description, so it can be drawn on another thread while the interface stays free, and
 * the work is split into strips over a few threads. Only one frame can be drawn at a time.
 */
class CyberwareScene {
   public:
    static constexpr int kPlaces = 7;
    /** How many of them are down the left side of the character; the others are down the right. */
    static constexpr int kLeftPlaces = 4;

    struct Frame {
        QSize size;
        qreal dpr = 1;
        qreal u = 1;  // one design unit in pixels
        float time = 0;
        float boot = 0;  // seconds since the screen came up
        float open = 0;  // 0 home .. 1 a place's panel
        bool animated = true;

        FigureRenderer::Camera camera;
        FigureRenderer::Pose pose;
        FigureRenderer::Outfit outfit;
        QImage skin;
        bool slim = false;
        qreal tabsRight = 0, panelLeft = 0;

        bool running = false;  // on the afterimages' page
        bool trail = false;    // leaving them behind
        bool surge = false;
        float implant = 0;  // how far the neural implant is lit up (it can't be seen on the character itself)
        QColor implantColour;
        bool implantLive = false;

        int trailId = 0;  // a different number starts over with an empty trail

        struct Wire {
            bool shown = true;
            QRectF tile;
            float heat = 0;
            float bracket = 0;
            bool filled = false;
        };
        std::array<Wire, kPlaces> wires;
    };

    /** The pictures on the afterimages' page. */
    struct Cards {
        QImage classic, surge, icon;
    };

    CyberwareScene();
    ~CyberwareScene();

    /** The frame, opaque, at frame.size * frame.dpr. */
    QImage render(const Frame& frame);
    static Cards renderCards(QThreadPool* pool,
                             const QImage& skin,
                             bool slim,
                             const FigureRenderer::Outfit& outfit,
                             const QSize& size,
                             qreal dpr);

    QThreadPool* pool() { return &m_pool; }

   private:
    struct Ghost {
        float time;
        QImage image;
        QPointF at;
        // what it was drawn from and with, to put it in its place again when the view has moved since
        FigureRenderer::Pose pose;
        FigureRenderer::Camera camera;
    };
    /** What a frame's strips share, worked out once. */
    struct Shared;

    void prepare(const Frame& f);
    void renderFigure(const Frame& f);
    void turnGhosts(const Frame& f, const QRect& area, qreal dpr);
    /** Draws the rows from top to bottom; what lies outside them doesn't have to be cut off neatly. */
    void paint(QPainter& p, const Frame& f, const Shared& shared, qreal top, qreal bottom) const;
    void paintStage(QPainter& p, const Frame& f, const Shared& shared, bool front, qreal top, qreal bottom) const;
    void paintFigure(QPainter& p, const Frame& f) const;
    void paintWire(QPainter& p, const Frame& f, int place, qreal amount) const;
    void paintImplant(QPainter& p, const Frame& f) const;
    void paintBracket(QPainter& p, const Frame& f, int place, qreal amount) const;

    QThreadPool m_pool;
    FigureRenderer m_figure;
    QImage m_figureImage;
    QPointF m_figureAt;
    std::deque<Ghost> m_ghosts;
    int m_trailId = 0;

    // drawn once for a size
    QSize m_size;
    qreal m_dpr = 0;
    QImage m_backdrop, m_light, m_dial;
    std::array<QImage, 3> m_out;  // one on screen, one on its way there, one being drawn
};
