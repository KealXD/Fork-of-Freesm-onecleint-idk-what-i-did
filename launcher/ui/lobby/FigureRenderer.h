// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  The lit 3D character in the middle of the cyberware screen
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

#include <QImage>
#include <QList>
#include <QMatrix4x4>
#include <QThreadPool>
#include <QVector3D>
#include <vector>

#include "ui/lobby/CosmeticMesh.h"

/**
 * Draws one character with its cosmetics into an image: textured, with a depth buffer (so wings, plates and limbs
 * meet properly from any side), a warm key light, a red light from behind and a glow around neon parts.
 * It works on the CPU like the rest of the lobby, split over a few threads.
 */
class FigureRenderer {
   public:
    struct Camera {
        float yaw = 0;                 // degrees; 0 faces the viewer, 180 shows the back
        float pitch = 0;               // degrees; positive looks down
        float scale = 10;              // pixels per model unit at the target (the character is 32 units tall)
        QVector3D target{ 0, 16, 0 };  // the model point that lands on centre
        QPointF centre;                // in the image, in device-independent pixels
    };
    struct Pose {
        float time = 0;     // seconds, for everything that moves by itself
        float breathe = 0;  // -1..1
        float headYaw = 0;  // degrees
        float headPitch = 0;
        float deploy = 0;  // 0 folded .. 1 arm blades out
        float run = 0;     // 0 standing .. 1 sprinting on the spot
        float phase = 0;   // where in the stride, radians
        /** A bright line sweeping over the character: 0 at the top of the head, 1 at the feet; negative for none. */
        float scan = -1;
        /** Lights up what is worn in one place (a CosmeticMesh piece's slot, see setOutfit), 0..1. */
        int highlightSlot = -1;
        float highlight = 0;
    };
    struct Outfit {
        QString cape, head, back, arms, legs;
        bool operator==(const Outfit& o) const = default;
    };
    enum Worn { WornCape, WornHead, WornBack, WornArms, WornLegs };

    /** Where the work is split up; the thread calling render() takes part too. */
    explicit FigureRenderer(QThreadPool* pool = QThreadPool::globalInstance()) : m_pool(pool) {}

    void setSkin(const QImage& skin, bool slim);
    void setOutfit(const Outfit& outfit);
    const Outfit& outfit() const { return m_outfit; }
    bool isEmpty() const { return m_limbs.isEmpty(); }

    /**
     * A premultiplied picture of the character, cut out of a canvas of the given size (in device-independent pixels):
     * draw it at the point left in at. Null when none of it is on the canvas.
     */
    QImage render(const QSize& size, qreal dpr, const Camera& camera, const Pose& pose, QPointF& at);

    /** Where a model point (y up from the feet, front +z, the character's right -x) lands for a camera. */
    static QPointF project(const Camera& camera, const QVector3D& point);

   private:
    enum Limb { Head, Body, ArmR, ArmL, LegR, LegL, LimbCount };
    struct Face {
        QVector3D c[4];
        QList<QImage> mips;  // full size first
        int worn = -1;
        bool glow = false;
    };
    struct Group {
        int limb = -1;   // skin limb, or the limb a piece rides on (-1: none)
        int piece = -1;  // index into m_pieces, -1 for the skin itself
        QList<Face> faces;
    };
    struct Vertex {
        float x, y, k, u, v;
    };
    struct Triangle {
        Vertex v[3];
        const QImage* texture;
        int r, g, b;  // light, 256 = 1.0
        bool glow;
        float left, right, top, bottom, nearest;
    };
    /** A slice of rows one thread fills, and how far the character reaches sideways in it. */
    struct Band {
        int top = 0, bottom = 0;  // rows of the picture
        int left = 0, right = 0;  // supersampled columns
    };

    void rebuild();
    static QMatrix4x4 limbPose(int limb, const Pose& pose);
    void raster(const Band& band, quint32* colour, float* depth) const;

    QImage m_skin;
    bool m_slim = false;
    Outfit m_outfit;
    QList<Group> m_limbs;
    QList<Group> m_worn;
    QList<CosmeticMesh::Piece> m_pieces;
    QList<int> m_pieceSlot;

    // working buffers, kept between frames
    QThreadPool* m_pool;
    std::vector<Triangle> m_triangles;
    std::vector<float> m_near, m_wide, m_brightest;
    std::vector<quint8> m_lit;  // whether a pixel of the picture is a glowing part itself
    QImage m_out;
};
