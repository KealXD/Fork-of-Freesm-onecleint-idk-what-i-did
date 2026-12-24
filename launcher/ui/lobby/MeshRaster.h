// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  Textured quads with a depth buffer
 */

#pragma once

#include <QHash>
#include <QImage>
#include <QPointF>
#include <QRectF>
#include <vector>

/**
 * Draws the small textured faces a character is made of into a picture, each pixel showing whatever is nearest: armour
 * around an arm, a visor in a helmet and lights on a plate all come out right without sorting anything. Fill it with
 * quads, then ask for the picture. Works on the CPU, on one thread.
 */
class MeshRaster {
   public:
    struct Corner {
        QPointF at;  // on the widget, in device-independent pixels
        float inverse;  // one over the distance to the eye
    };

    /** Starts a picture of this part of the widget. */
    void begin(const QRectF& area, qreal dpr);
    /** Corners go round from the texture's top left. Faces turned away have to be left out by the caller. */
    void quad(const Corner (&corners)[4], const QImage& texture);
    /** The picture, premultiplied, to be drawn at origin(). Valid until the next begin(). */
    const QImage& finish();
    QPointF origin() const { return m_origin; }

   private:
    /** A texture at full size, half, a quarter...: whichever is about as fine as the screen gets used. */
    struct Texture {
        QList<QImage> levels;
        bool solid = true;  // nothing in it is see-through (holes don't count)
    };
    struct Quad {
        Corner c[4];
        const QImage* image;
        bool solid;
        float nearest;
    };
    struct Vertex {
        float x, y, k, u, v;
    };

    const Texture& textureOf(const QImage& image);
    void fill(const Quad& quad, bool glass);
    void triangle(const Vertex& a, const Vertex& b, const Vertex& c, const QImage& image, bool glass);

    QHash<qint64, Texture> m_textures;
    std::vector<Quad> m_quads;
    std::vector<float> m_depth;
    QImage m_image;
    QPointF m_origin;
    qreal m_dpr = 1;
};
