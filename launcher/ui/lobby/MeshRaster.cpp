// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  Textured quads with a depth buffer
 */

#include "MeshRaster.h"

#include <algorithm>
#include <cmath>

namespace {

QImage halved(const QImage& in)
{
    const int w = std::max(1, in.width() / 2), h = std::max(1, in.height() / 2);
    QImage out(w, h, QImage::Format_ARGB32_Premultiplied);
    for (int y = 0; y < h; y++) {
        const int y0 = std::min(in.height() - 1, y * 2), y1 = std::min(in.height() - 1, y * 2 + 1);
        const auto a = reinterpret_cast<const QRgb*>(in.constScanLine(y0));
        const auto b = reinterpret_cast<const QRgb*>(in.constScanLine(y1));
        const auto line = reinterpret_cast<QRgb*>(out.scanLine(y));
        for (int x = 0; x < w; x++) {
            const int x0 = std::min(in.width() - 1, x * 2), x1 = std::min(in.width() - 1, x * 2 + 1);
            const QRgb p[] = { a[x0], a[x1], b[x0], b[x1] };
            int s[4] = { 2, 2, 2, 2 };
            for (const QRgb q : p) {
                s[0] += qAlpha(q);
                s[1] += qRed(q);
                s[2] += qGreen(q);
                s[3] += qBlue(q);
            }
            line[x] = qRgba(s[1] / 4, s[2] / 4, s[3] / 4, s[0] / 4);
        }
    }
    return out;
}

bool isSolid(const QImage& image)
{
    for (int y = 0; y < image.height(); y++) {
        const auto line = reinterpret_cast<const QRgb*>(image.constScanLine(y));
        for (int x = 0; x < image.width(); x++)
            if (const int a = qAlpha(line[x]); a > 0 && a < 255)
                return false;
    }
    return true;
}

}  // namespace

const MeshRaster::Texture& MeshRaster::textureOf(const QImage& image)
{
    const auto found = m_textures.constFind(image.cacheKey());
    if (found != m_textures.constEnd())
        return *found;
    Texture t;
    t.levels << image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    while (std::max(t.levels.last().width(), t.levels.last().height()) > 2)
        t.levels << halved(t.levels.last());
    for (const auto& level : std::as_const(t.levels))
        t.solid = t.solid && isSolid(level);
    return *m_textures.insert(image.cacheKey(), t);
}

void MeshRaster::begin(const QRectF& area, qreal dpr)
{
    // on whole pixels, so the picture lands on the screen as it is
    const QRect pixels = QRectF(area.topLeft() * dpr, area.size() * dpr).toAlignedRect();
    m_dpr = dpr;
    m_origin = QPointF(pixels.topLeft()) / dpr;
    const QSize size = pixels.size().expandedTo({ 1, 1 });
    if (m_image.size() != size)
        m_image = QImage(size, QImage::Format_ARGB32_Premultiplied);
    m_image.setDevicePixelRatio(dpr);
    m_image.fill(Qt::transparent);
    m_depth.assign(static_cast<size_t>(size.width()) * static_cast<size_t>(size.height()), 0.0f);
    m_quads.clear();
    if (m_textures.size() > 6000)  // people have come and gone, or changed clothes a lot
        m_textures.clear();
}

void MeshRaster::quad(const Corner (&corners)[4], const QImage& texture)
{
    if (texture.isNull())
        return;
    const auto& t = textureOf(texture);
    double area = 0;
    Quad q{};
    for (int i = 0; i < 4; i++) {
        q.c[i] = { (corners[i].at - m_origin) * m_dpr, corners[i].inverse };
        q.nearest = std::max(q.nearest, corners[i].inverse);
    }
    for (int i = 0; i < 4; i++) {
        const auto &a = q.c[i].at, &b = q.c[(i + 1) % 4].at;
        area += a.x() * b.y() - b.x() * a.y();
    }
    area = std::abs(area) / 2;
    // texels for every pixel, lengthwise
    const double fine = std::sqrt(texture.width() * texture.height() / std::max(area, 0.01));
    const int level = fine > 1.5 ? static_cast<int>(std::lround(std::log2(fine))) : 0;
    q.image = &t.levels.at(std::min<int>(level, static_cast<int>(t.levels.size()) - 1));
    q.solid = t.solid;
    // the pictures are shared with the cache: keep them where they are until this one is finished
    m_quads.push_back(q);
}

const QImage& MeshRaster::finish()
{
    // near ones first, so little of what they hide gets coloured in; then what can be seen through, far ones first
    std::stable_sort(m_quads.begin(), m_quads.end(), [](const Quad& a, const Quad& b) { return a.nearest > b.nearest; });
    for (const auto& q : m_quads)
        fill(q, false);
    for (auto q = m_quads.rbegin(); q != m_quads.rend(); ++q)
        if (!q->solid)
            fill(*q, true);
    return m_image;
}

void MeshRaster::fill(const Quad& q, bool glass)
{
    const float w = static_cast<float>(q.image->width()), h = static_cast<float>(q.image->height());
    const float us[] = { 0, w, w, 0 }, vs[] = { 0, 0, h, h };
    Vertex v[4];
    for (int i = 0; i < 4; i++)
        v[i] = { static_cast<float>(q.c[i].at.x()), static_cast<float>(q.c[i].at.y()), q.c[i].inverse, us[i] * q.c[i].inverse,
                 vs[i] * q.c[i].inverse };
    triangle(v[0], v[1], v[2], *q.image, glass);
    triangle(v[0], v[2], v[3], *q.image, glass);
}

void MeshRaster::triangle(const Vertex& a, const Vertex& b, const Vertex& c, const QImage& image, bool glass)
{
    const float area = (b.x - a.x) * (c.y - a.y) - (c.x - a.x) * (b.y - a.y);
    if (std::abs(area) < 1e-4f)
        return;
    const int width = m_image.width(), height = m_image.height();
    const int top = std::max(0, static_cast<int>(std::ceil(std::min({ a.y, b.y, c.y }) - 0.5f)));
    const int bottom = std::min(height - 1, static_cast<int>(std::ceil(std::max({ a.y, b.y, c.y }) - 0.5f)) - 1);
    // how depth and texture position change along a row and from row to row
    const auto slope = [&](float fa, float fb, float fc, float& dx, float& dy) {
        dx = ((fb - fa) * (c.y - a.y) - (fc - fa) * (b.y - a.y)) / area;
        dy = ((fc - fa) * (b.x - a.x) - (fb - fa) * (c.x - a.x)) / area;
    };
    float kx, ky, ux, uy, vx, vy;
    slope(a.k, b.k, c.k, kx, ky);
    slope(a.u, b.u, c.u, ux, uy);
    slope(a.v, b.v, c.v, vx, vy);
    const Vertex* corners[] = { &a, &b, &c };
    const int tw = image.width(), th = image.height();
    const auto texels = reinterpret_cast<const QRgb*>(image.constBits());
    const auto pitch = static_cast<ptrdiff_t>(image.bytesPerLine() / 4);
    const auto bits = reinterpret_cast<QRgb*>(m_image.bits());
    const auto stride = static_cast<ptrdiff_t>(m_image.bytesPerLine() / 4);
    for (int y = top; y <= bottom; y++) {
        const float cy = static_cast<float>(y) + 0.5f;
        float left = 1e9f, right = -1e9f;
        for (int i = 0; i < 3; i++) {
            const Vertex &p = *corners[i], &q = *corners[(i + 1) % 3];
            if ((p.y <= cy) == (q.y <= cy))
                continue;
            const float x = p.x + (cy - p.y) / (q.y - p.y) * (q.x - p.x);
            left = std::min(left, x);
            right = std::max(right, x);
        }
        const int from = std::max(0, static_cast<int>(std::ceil(std::max(left, -1.0f) - 0.5f)));
        const int to = std::min(width - 1, static_cast<int>(std::ceil(std::min(right, static_cast<float>(width) + 1) - 0.5f)) - 1);
        if (from > to)
            continue;
        const float dx = static_cast<float>(from) + 0.5f - a.x, dy = cy - a.y;
        float k = a.k + dx * kx + dy * ky, u = a.u + dx * ux + dy * uy, v = a.v + dx * vx + dy * vy;
        float* depth = m_depth.data() + static_cast<ptrdiff_t>(y) * width;
        QRgb* line = bits + static_cast<ptrdiff_t>(y) * stride;
        for (int x = from; x <= to; x++, k += kx, u += ux, v += vx) {
            if (k <= depth[x])
                continue;
            const float d = 1.0f / k;
            const int s = std::clamp(static_cast<int>(u * d), 0, tw - 1), t = std::clamp(static_cast<int>(v * d), 0, th - 1);
            const QRgb p = texels[static_cast<ptrdiff_t>(t) * pitch + s];
            const int alpha = qAlpha(p);
            if (alpha == 255) {
                if (glass)
                    continue;
                depth[x] = k;
                line[x] = p;
            } else if (glass && alpha > 0) {
                const QRgb under = line[x];
                const int rest = 255 - alpha;
                const auto over = [rest](int top_, int below) { return std::min(255, top_ + (below * rest + 127) / 255); };
                line[x] = qRgba(over(qRed(p), qRed(under)), over(qGreen(p), qGreen(under)), over(qBlue(p), qBlue(under)),
                                over(alpha, qAlpha(under)));
            }
        }
    }
}
