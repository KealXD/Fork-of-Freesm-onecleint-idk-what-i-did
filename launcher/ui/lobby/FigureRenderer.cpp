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

#include "FigureRenderer.h"

#include <QtConcurrentMap>
#include <QtMath>
#include <algorithm>
#include <cmath>

namespace {

/** Distance of the camera from the target, in model units: a long lens, so nothing looks bulging up close. */
constexpr float kCamera = 110.0f;

struct BoxFace {
    int tx, ty, tw, th;
    QVector3D c[4];
};

QList<BoxFace> boxFaces(int u, int v, int w, int h, int d, QVector3D mn, QVector3D mx)
{
    const float x0 = mn.x(), y0 = mn.y(), z0 = mn.z();
    const float x1 = mx.x(), y1 = mx.y(), z1 = mx.z();
    return {
        { u + d, v + d, w, h, { { x0, y1, z1 }, { x1, y1, z1 }, { x1, y0, z1 }, { x0, y0, z1 } } },          // front
        { u + d + w + d, v + d, w, h, { { x1, y1, z0 }, { x0, y1, z0 }, { x0, y0, z0 }, { x1, y0, z0 } } },  // back
        { u, v + d, d, h, { { x0, y1, z0 }, { x0, y1, z1 }, { x0, y0, z1 }, { x0, y0, z0 } } },              // right side
        { u + d + w, v + d, d, h, { { x1, y1, z1 }, { x1, y1, z0 }, { x1, y0, z0 }, { x1, y0, z1 } } },      // left side
        { u + d, v, w, d, { { x0, y1, z0 }, { x1, y1, z0 }, { x1, y1, z1 }, { x0, y1, z1 } } },              // top
        { u + d + w, v, w, d, { { x0, y0, z1 }, { x1, y0, z1 }, { x1, y0, z0 }, { x0, y0, z0 } } },          // bottom
    };
}

bool anyVisible(const QImage& image)
{
    for (int y = 0; y < image.height(); y++) {
        const auto line = reinterpret_cast<const QRgb*>(image.constScanLine(y));
        for (int x = 0; x < image.width(); x++)
            if (qAlpha(line[x]) > 25)
                return true;
    }
    return false;
}

bool uniformOpaque(const QImage& image)
{
    const QRgb first = image.pixel(0, 0);
    if (qAlpha(first) < 255)
        return false;
    for (int y = 0; y < image.height(); y++) {
        const auto line = reinterpret_cast<const QRgb*>(image.constScanLine(y));
        for (int x = 0; x < image.width(); x++)
            if (line[x] != first)
                return false;
    }
    return true;
}

/** Halved copies for textures drawn smaller than they are, so fine detail doesn't sparkle. */
QList<QImage> mipChain(QImage image)
{
    QList<QImage> out{ image };
    while (image.width() >= 8 && image.height() >= 8 && out.size() < 5) {
        image = image.scaled(image.width() / 2, image.height() / 2, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                    .convertToFormat(QImage::Format_ARGB32);
        out << image;
    }
    return out;
}

const QVector3D kKey = QVector3D(-0.55f, 0.75f, 0.75f).normalized();
const QVector3D kFill = QVector3D(0.6f, 0.1f, 0.8f).normalized();
const QVector3D kRim = QVector3D(0.95f, 0.25f, -0.45f).normalized();

QMatrix4x4 viewMatrix(const FigureRenderer::Camera& camera)
{
    QMatrix4x4 view;
    view.rotate(camera.pitch, 1, 0, 0);
    view.rotate(camera.yaw, 0, 1, 0);
    view.translate(-camera.target);
    return view;
}

/** Three box blurs in a row: close to a Gaussian, and cheap at any radius. */
void blur(std::vector<float>& a, int w, int h, int channels, int radius)
{
    std::vector<float> line(static_cast<size_t>(std::max(w, h)));
    auto pass = [&](int count, int length, int stride, int step, int offset) {
        for (int i = 0; i < count; i++) {
            float* base = a.data() + offset + static_cast<ptrdiff_t>(i) * step;
            float sum = 0;
            for (int j = 0; j < length; j++)
                line[static_cast<size_t>(j)] = base[static_cast<ptrdiff_t>(j) * stride];
            for (int j = 0; j <= radius && j < length; j++)
                sum += line[static_cast<size_t>(j)];
            const float scale = 1.0f / static_cast<float>(2 * radius + 1);
            for (int j = 0; j < length; j++) {
                base[static_cast<ptrdiff_t>(j) * stride] = sum * scale;
                if (j + radius + 1 < length)
                    sum += line[static_cast<size_t>(j + radius + 1)];
                if (j - radius >= 0)
                    sum -= line[static_cast<size_t>(j - radius)];
            }
        }
    };
    for (int c = 0; c < channels; c++)
        for (int i = 0; i < 2; i++) {
            pass(h, w, channels, w * channels, c);
            pass(w, h, w * channels, channels, c);
        }
}

}  // namespace

QPointF FigureRenderer::project(const Camera& camera, const QVector3D& point)
{
    const QVector3D v = viewMatrix(camera).map(point);
    const float k = camera.scale * kCamera / (kCamera - v.z());
    return { camera.centre.x() + v.x() * k, camera.centre.y() - v.y() * k };
}

void FigureRenderer::setSkin(const QImage& skin, bool slim)
{
    if (skin.isNull() || (skin == m_skin && slim == m_slim))
        return;
    m_skin = skin;
    m_slim = slim;
    rebuild();
}

void FigureRenderer::setOutfit(const Outfit& outfit)
{
    if (outfit == m_outfit)
        return;
    m_outfit = outfit;
    m_pieces.clear();
    m_pieceSlot.clear();
    m_worn.clear();
    // one place at a time, so each piece knows where it is worn
    const struct {
        int slot;
        QString cape, head, back, arms, legs;
    } parts[] = {
        { WornCape, outfit.cape, {}, {}, {}, {} }, { WornHead, {}, outfit.head, {}, {}, {} }, { WornBack, {}, {}, outfit.back, {}, {} },
        { WornArms, {}, {}, {}, outfit.arms, {} }, { WornLegs, {}, {}, {}, {}, outfit.legs },
    };
    for (const auto& p : parts) {
        const int first = m_pieces.size();
        for (auto piece : CosmeticMesh::build(p.cape, {}, p.head, p.back, p.arms, p.legs)) {
            if (piece.parent >= 0)
                piece.parent += first;
            m_pieces << piece;
            m_pieceSlot << p.slot;
        }
    }
    for (int i = 0; i < m_pieces.size(); i++) {
        auto& piece = m_pieces[i];
        Group group;
        group.piece = i;
        switch (piece.attach) {
            case CosmeticMesh::Attach::Head:
                group.limb = Head;
                break;
            case CosmeticMesh::Attach::ArmR:
                group.limb = ArmR;
                break;
            case CosmeticMesh::Attach::ArmL:
                group.limb = ArmL;
                break;
            case CosmeticMesh::Attach::LegR:
                group.limb = LegR;
                break;
            case CosmeticMesh::Attach::LegL:
                group.limb = LegL;
                break;
            default:
                break;
        }
        for (const auto& q : piece.quads) {
            Face face;
            for (int c = 0; c < 4; c++)
                face.c[c] = q.c[c];
            face.mips = mipChain(q.texture);
            face.worn = m_pieceSlot[i];
            face.glow = piece.glow;
            group.faces << face;
        }
        piece.quads.clear();  // only the joints are needed from here on
        if (!group.faces.isEmpty())
            m_worn << group;
    }
}

void FigureRenderer::rebuild()
{
    m_limbs.clear();
    QImage skin = m_skin.convertToFormat(QImage::Format_ARGB32);
    const int res = skin.width() / 64;
    if (res < 1)
        return;
    const bool modern = skin.height() >= 64 * res;
    const int arm = m_slim ? 3 : 4;
    auto box = [&](Group& group, int u, int v, int w, int h, int d, QVector3D mn, QVector3D mx, float inflate, bool mirror = false) {
        const QVector3D grow(inflate, inflate, inflate);
        auto faces = boxFaces(u, v, w, h, d, mn - grow, mx + grow);
        if (mirror)  // legacy 64x32 skins reuse the right limb, mirrored, for the left one
            std::swap(faces[2].tx, faces[3].tx);
        for (const auto& f : faces) {
            QImage picture = skin.copy(f.tx * res, f.ty * res, f.tw * res, f.th * res);
            if (mirror)
                picture = picture.mirrored(true, false);
            if (inflate > 0) {
                // a fully painted, one-colour outer layer is almost always junk on old skins
                if (!anyVisible(picture) || uniformOpaque(picture))
                    continue;
            } else {
                // Minecraft draws the inner layer solid
                for (int y = 0; y < picture.height(); y++) {
                    auto line = reinterpret_cast<QRgb*>(picture.scanLine(y));
                    for (int x = 0; x < picture.width(); x++)
                        line[x] |= 0xff000000u;
                }
            }
            Face face;
            std::copy(std::begin(f.c), std::end(f.c), std::begin(face.c));
            face.mips = { picture };
            group.faces << face;
        }
    };
    const float armX = -4.0f - static_cast<float>(arm);
    Group limbs[LimbCount];
    for (int i = 0; i < LimbCount; i++)
        limbs[i].limb = i;
    box(limbs[Head], 0, 0, 8, 8, 8, { -4, 24, -4 }, { 4, 32, 4 }, 0);
    box(limbs[Head], 32, 0, 8, 8, 8, { -4, 24, -4 }, { 4, 32, 4 }, 0.5f);
    box(limbs[Body], 16, 16, 8, 12, 4, { -4, 12, -2 }, { 4, 24, 2 }, 0);
    box(limbs[ArmR], 40, 16, arm, 12, 4, { armX, 12, -2 }, { -4, 24, 2 }, 0);
    box(limbs[LegR], 0, 16, 4, 12, 4, { -4, 0, -2 }, { 0, 12, 2 }, 0);
    if (modern) {
        box(limbs[Body], 16, 32, 8, 12, 4, { -4, 12, -2 }, { 4, 24, 2 }, 0.25f);
        box(limbs[ArmR], 40, 32, arm, 12, 4, { armX, 12, -2 }, { -4, 24, 2 }, 0.25f);
        box(limbs[ArmL], 32, 48, arm, 12, 4, { 4, 12, -2 }, { -armX, 24, 2 }, 0);
        box(limbs[ArmL], 48, 48, arm, 12, 4, { 4, 12, -2 }, { -armX, 24, 2 }, 0.25f);
        box(limbs[LegR], 0, 32, 4, 12, 4, { -4, 0, -2 }, { 0, 12, 2 }, 0.25f);
        box(limbs[LegL], 16, 48, 4, 12, 4, { 0, 0, -2 }, { 4, 12, 2 }, 0);
        box(limbs[LegL], 0, 48, 4, 12, 4, { 0, 0, -2 }, { 4, 12, 2 }, 0.25f);
    } else {
        box(limbs[ArmL], 40, 16, arm, 12, 4, { 4, 12, -2 }, { -armX, 24, 2 }, 0, true);
        box(limbs[LegL], 0, 16, 4, 12, 4, { 0, 0, -2 }, { 4, 12, 2 }, 0, true);
    }
    for (const auto& limb : limbs)
        m_limbs << limb;
}

QMatrix4x4 FigureRenderer::limbPose(int limb, const Pose& pose)
{
    QMatrix4x4 m;
    const float stride = pose.run * std::sin(pose.phase);
    if (limb == ArmR || limb == ArmL) {
        const float side = limb == ArmR ? -1.0f : 1.0f;
        const QVector3D pivot(side * 5.5f, 22, 0);
        m.translate(pivot + QVector3D(side * 0.06f, 0, 0));  // a hair off the body, so the two never share a surface
        m.rotate(side * (5.0f + 0.8f * pose.breathe), 0, 0, 1);
        m.rotate(-side * 2.5f * pose.breathe - side * stride * 52.0f, 1, 0, 0);
        m.translate(-pivot);
    } else if (limb == LegR || limb == LegL) {
        const float side = limb == LegR ? -1.0f : 1.0f;
        const QVector3D pivot(side * 2.0f, 12, 0);
        m.translate(pivot);
        m.rotate(side * stride * 46.0f, 1, 0, 0);
        m.translate(-pivot);
    } else if (limb == Head) {
        const QVector3D pivot(0, 24, 0);
        m.translate(pivot);
        m.rotate(pose.headYaw, 0, 1, 0);
        m.rotate(pose.headPitch, 1, 0, 0);
        m.translate(-pivot);
    }
    return m;
}

void FigureRenderer::raster(const std::vector<Triangle>& triangles, int bandTop, int bandBottom)
{
    for (const auto& t : triangles) {
        const Vertex &a = t.v[0], &b = t.v[1], &c = t.v[2];
        const float area = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
        if (std::abs(area) < 1e-5f)
            continue;
        const int y0 = std::max(bandTop, static_cast<int>(std::floor(std::min({ a.y, b.y, c.y }))));
        const int y1 = std::min(bandBottom, static_cast<int>(std::ceil(std::max({ a.y, b.y, c.y }))) + 1);
        const int x0 = std::max(0, static_cast<int>(std::floor(std::min({ a.x, b.x, c.x }))));
        const int x1 = std::min(m_w, static_cast<int>(std::ceil(std::max({ a.x, b.x, c.x }))) + 1);
        if (y0 >= y1 || x0 >= x1)
            continue;
        const float inv = 1.0f / area;
        const float dbx = (c.y - a.y) * inv, dcx = -(b.y - a.y) * inv;
        const int tw = t.texture->width(), th = t.texture->height();
        const auto bits = reinterpret_cast<const QRgb*>(t.texture->constBits());
        const int stride = static_cast<int>(t.texture->bytesPerLine() / 4);
        for (int y = y0; y < y1; y++) {
            const float py = static_cast<float>(y) + 0.5f - a.y;
            const float px = static_cast<float>(x0) + 0.5f - a.x;
            float wb = (px * (c.y - a.y) - py * (c.x - a.x)) * inv;
            float wc = ((b.x - a.x) * py - (b.y - a.y) * px) * inv;
            size_t at = static_cast<size_t>(y) * static_cast<size_t>(m_w) + static_cast<size_t>(x0);
            for (int x = x0; x < x1; x++, at++, wb += dbx, wc += dcx) {
                const float wa = 1.0f - wb - wc;
                // a hair of overlap closes the seam between a quad's two halves
                if (wa < -1e-4f || wb < -1e-4f || wc < -1e-4f)
                    continue;
                const float k = wa * a.k + wb * b.k + wc * c.k;
                if (k <= m_depth[at])
                    continue;
                const float w = 1.0f / k;
                const int u = qBound(0, static_cast<int>((wa * a.k * a.u + wb * b.k * b.u + wc * c.k * c.u) * w), tw - 1);
                const int v = qBound(0, static_cast<int>((wa * a.k * a.v + wb * b.k * b.v + wc * c.k * c.v) * w), th - 1);
                const QRgb texel = bits[v * stride + u];
                if (qAlpha(texel) < 90)
                    continue;
                m_depth[at] = k;
                m_colour[at] = qRgb(std::min(255, qRed(texel) * t.r >> 8), std::min(255, qGreen(texel) * t.g >> 8),
                                    std::min(255, qBlue(texel) * t.b >> 8));
                m_glow[at] = t.glow ? 1 : 0;
            }
        }
    }
}

QImage FigureRenderer::render(const QSize& size, qreal dpr, const Camera& camera, const Pose& pose, QPointF& at)
{
    at = {};
    if (m_limbs.isEmpty())
        return {};

    // supersampled twice each way, also on sharp screens: pixel edges are what this character is made of
    constexpr int ss = 2;
    // ---- geometry
    QMatrix4x4 view = viewMatrix(camera);
    if (pose.run > 0) {  // leaning into it, with a bounce per step
        view.translate(0, pose.run * 0.9f * std::abs(std::cos(pose.phase)), 0);
        view.rotate(9.0f * pose.run, 1, 0, 0);
    }
    const float toPixels = static_cast<float>(dpr) * ss;
    const float cx = static_cast<float>(camera.centre.x()) * toPixels, cy = static_cast<float>(camera.centre.y()) * toPixels;
    std::vector<Triangle> triangles;
    triangles.reserve(4096);
    auto add = [&](const Face& face, const QMatrix4x4& m) {
        QVector3D c[4];
        for (int i = 0; i < 4; i++)
            c[i] = m.map(face.c[i]);
        QVector3D normal = QVector3D::crossProduct(c[3] - c[0], c[1] - c[0]);
        const QVector3D middle = (c[0] + c[2]) * 0.5f;
        if (QVector3D::dotProduct(normal, QVector3D(0, 0, kCamera) - middle) <= 0)
            return;  // faces away
        normal.normalize();
        Vertex v[4];
        const QImage& full = face.mips.first();
        for (int i = 0; i < 4; i++) {
            const float k = kCamera / (kCamera - c[i].z());
            v[i] = { cx + c[i].x() * camera.scale * toPixels * k, cy - c[i].y() * camera.scale * toPixels * k, k, 0, 0 };
        }
        // the copy whose pixels come closest to the screen's
        float drawn = 0;
        for (int i = 0; i < 4; i++)
            drawn += v[i].x * v[(i + 1) % 4].y - v[(i + 1) % 4].x * v[i].y;
        drawn = std::max(1.0f, std::abs(drawn) / 2);
        const float ratio = static_cast<float>(full.width() * full.height()) / drawn;
        const int level = qBound(0, static_cast<int>(std::floor(0.5f * std::log2(std::max(1.0f, ratio)) + 0.25f)), static_cast<int>(face.mips.size()) - 1);
        const QImage& texture = face.mips.at(level);
        const float tw = static_cast<float>(texture.width()), th = static_cast<float>(texture.height());
        const float us[4] = { 0, tw, tw, 0 }, vs[4] = { 0, 0, th, th };
        for (int i = 0; i < 4; i++) {
            v[i].u = us[i];
            v[i].v = vs[i];
        }
        float r, g, b;
        const float key = std::max(0.0f, QVector3D::dotProduct(normal, kKey));
        if (face.glow) {
            r = g = b = 0.88f + 0.14f * key;
        } else {
            const float fill = 0.18f * std::max(0.0f, QVector3D::dotProduct(normal, kFill));
            const float rim = 0.80f * std::max(0.0f, QVector3D::dotProduct(normal, kRim));
            const float base = 0.42f + 0.72f * key;
            r = base + fill * 0.6f + rim;
            g = base * 0.97f + fill * 0.8f + rim * 0.22f;
            b = base * 0.94f + fill + rim * 0.18f;
        }
        if (face.worn >= 0 && face.worn == pose.highlightSlot) {
            r *= 1 + 0.25f * pose.highlight;
            g *= 1 + 0.45f * pose.highlight;
            b *= 1 + 0.50f * pose.highlight;
        }
        const int ir = static_cast<int>(r * 256), ig = static_cast<int>(g * 256), ib = static_cast<int>(b * 256);
        triangles.push_back({ { v[0], v[1], v[2] }, &texture, ir, ig, ib, face.glow });
        triangles.push_back({ { v[0], v[2], v[3] }, &texture, ir, ig, ib, face.glow });
    };
    for (const auto& limb : std::as_const(m_limbs)) {
        const QMatrix4x4 m = view * limbPose(limb.limb, pose);
        for (const auto& face : limb.faces)
            add(face, m);
    }
    const auto poses = CosmeticMesh::poses(m_pieces, pose.time, pose.run, 9.0f * pose.run, pose.deploy, pose.run * std::sin(pose.phase));
    for (const auto& worn : std::as_const(m_worn)) {
        const QMatrix4x4 m = view * limbPose(worn.limb, pose) * poses[worn.piece];
        for (const auto& face : worn.faces)
            add(face, m);
    }

    // ---- only as much picture as the character covers, with room for its glow
    bool anyGlow = false;
    float left = 1e9f, top = 1e9f, right = -1e9f, bottom = -1e9f;
    for (const auto& t : triangles) {
        anyGlow = anyGlow || t.glow;
        for (const auto& v : t.v) {
            left = std::min(left, v.x);
            right = std::max(right, v.x);
            top = std::min(top, v.y);
            bottom = std::max(bottom, v.y);
        }
    }
    const float spill = anyGlow ? camera.scale * static_cast<float>(dpr) * 2.4f + 8 : 3;
    const int fullW = std::max(1, qRound(size.width() * dpr)), fullH = std::max(1, qRound(size.height() * dpr));
    const int fromX = qBound(0, static_cast<int>(left / ss - spill), fullW), toX = qBound(0, static_cast<int>(right / ss + spill), fullW);
    const int fromY = qBound(0, static_cast<int>(top / ss - spill), fullH), toY = qBound(0, static_cast<int>(bottom / ss + spill), fullH);
    const int outW = toX - fromX, outH = toY - fromY;
    if (triangles.empty() || outW < 2 || outH < 2)
        return {};
    for (auto& t : triangles)
        for (auto& v : t.v) {
            v.x -= static_cast<float>(fromX * ss);
            v.y -= static_cast<float>(fromY * ss);
        }
    at = QPointF(fromX, fromY) / dpr;
    QImage out(outW, outH, QImage::Format_ARGB32_Premultiplied);
    out.setDevicePixelRatio(dpr);
    m_w = outW * ss;
    m_h = outH * ss;
    const size_t total = static_cast<size_t>(m_w) * static_cast<size_t>(m_h);
    if (m_colour.size() < total) {
        m_colour.resize(total);
        m_depth.resize(total);
        m_glow.resize(total);
    }

    // ---- fill and resolve, a band of rows per task
    const float headTop = static_cast<float>(project(camera, { 0, 34, 0 }).y()) * static_cast<float>(dpr) - static_cast<float>(fromY);
    const float feet = static_cast<float>(project(camera, { 0, 0, 0 }).y()) * static_cast<float>(dpr) - static_cast<float>(fromY);
    const float scanY = pose.scan >= 0 ? headTop + (feet - headTop) * pose.scan : -1e6f;
    const int edge = std::max(1, qRound(1.4 * dpr * ss));
    const int gw = outW / 4 + 1, gh = outH / 4 + 1;
    std::vector<float> glow(static_cast<size_t>(gw) * static_cast<size_t>(gh) * 3, 0.0f);
    QList<int> bands;
    constexpr int bandCount = 8;
    for (int i = 0; i < bandCount; i++)
        bands << i;
    auto rowsOf = [outH](int band) { return std::pair{ outH * band / bandCount, outH * (band + 1) / bandCount }; };
    QtConcurrent::blockingMap(bands, [&](int band) {
        const auto [top, bottom] = rowsOf(band);
        const auto from = static_cast<ptrdiff_t>(top) * ss * m_w, to = static_cast<ptrdiff_t>(bottom) * ss * m_w;
        std::fill(m_colour.begin() + from, m_colour.begin() + to, 0u);
        std::fill(m_depth.begin() + from, m_depth.begin() + to, 0.0f);
        std::fill(m_glow.begin() + from, m_glow.begin() + to, quint8(0));
        raster(triangles, top * ss, bottom * ss);
    });
    const int outStride = static_cast<int>(out.bytesPerLine() / 4);
    const auto outBits = reinterpret_cast<QRgb*>(out.bits());  // detached once, before the threads
    QtConcurrent::blockingMap(bands, [&](int band) {
        const auto [top, bottom] = rowsOf(band);
        for (int y = top; y < bottom; y++) {
            QRgb* line = outBits + static_cast<ptrdiff_t>(y) * outStride;
            // darker towards the feet, as if lit from above
            const float down = qBound(0.0f, (static_cast<float>(y) - headTop) / std::max(1.0f, feet - headTop), 1.0f);
            const int fade = static_cast<int>(256 * (1.0f - 0.26f * down));
            const float scanDistance = std::abs(static_cast<float>(y) - scanY) / static_cast<float>(dpr);
            const int scan = scanDistance < 26 ? static_cast<int>(150 * std::pow(1 - scanDistance / 26, 3.0f)) + (scanDistance < 1.2f ? 90 : 0) : 0;
            for (int x = 0; x < outW; x++) {
                int r = 0, g = 0, b = 0, a = 0;
                for (int sy = 0; sy < ss; sy++) {
                    const size_t row = static_cast<size_t>(y * ss + sy) * static_cast<size_t>(m_w);
                    for (int sx = 0; sx < ss; sx++) {
                        const int px = x * ss + sx;
                        const quint32 c = m_colour[row + static_cast<size_t>(px)];
                        if (!c)
                            continue;
                        int cr = qRed(c), cg = qGreen(c), cb = qBlue(c);
                        if (!m_glow[row + static_cast<size_t>(px)]) {
                            cr = cr * fade >> 8;
                            cg = cg * fade >> 8;
                            cb = cb * fade >> 8;
                            // light catching the outline: red on the right, a cool edge on the left
                            if (px + edge >= m_w || !m_colour[row + static_cast<size_t>(px + edge)]) {
                                cr = std::min(255, cr + 120);
                                cg = std::min(255, cg + 26);
                                cb = std::min(255, cb + 22);
                            } else if (px < edge || !m_colour[row + static_cast<size_t>(px - edge)]) {
                                cr = std::min(255, cr + 34);
                                cg = std::min(255, cg + 44);
                                cb = std::min(255, cb + 52);
                            }
                        }
                        r += cr + scan / 3;
                        g += cg + scan;
                        b += cb + scan;
                        a += 255;
                    }
                }
                constexpr int n = ss * ss;
                a /= n;
                line[x] = qRgba(std::min(a, r / n), std::min(a, g / n), std::min(a, b / n), a);
            }
        }
    });

    // ---- glow around neon parts, blurred at a quarter of the size
    if (anyGlow) {
        for (int y = 0; y < outH * ss; y += 2)
            for (int x = 0; x < m_w; x += 2) {
                const size_t at = static_cast<size_t>(y) * static_cast<size_t>(m_w) + static_cast<size_t>(x);
                if (!m_glow[at])
                    continue;
                const quint32 c = m_colour[at];
                const size_t cell = (static_cast<size_t>(y / (4 * ss)) * static_cast<size_t>(gw) + static_cast<size_t>(x / (4 * ss))) * 3;
                constexpr float share = 1.0f / 16.0f;
                glow[cell] += static_cast<float>(qRed(c)) * share;
                glow[cell + 1] += static_cast<float>(qGreen(c)) * share;
                glow[cell + 2] += static_cast<float>(qBlue(c)) * share;
            }
        const float unit = camera.scale * static_cast<float>(dpr) / 4;  // glow pixels per model unit
        auto wide = glow;
        blur(glow, gw, gh, 3, std::max(1, qRound(unit * 0.25f)));
        blur(wide, gw, gh, 3, std::max(2, qRound(unit * 1.1f)));
        for (size_t i = 0; i < glow.size(); i++)
            glow[i] = glow[i] * 0.55f + wide[i] * 0.85f;
        QtConcurrent::blockingMap(bands, [&](int band) {
            const auto [top, bottom] = rowsOf(band);
            for (int y = top; y < bottom; y++) {
                QRgb* line = outBits + static_cast<ptrdiff_t>(y) * outStride;
                const float fy = qBound(0.0f, (static_cast<float>(y) - 1.5f) / 4, static_cast<float>(gh - 2));
                const int iy = static_cast<int>(fy);
                const float ty = fy - static_cast<float>(iy);
                for (int x = 0; x < outW; x++) {
                    const float fx = qBound(0.0f, (static_cast<float>(x) - 1.5f) / 4, static_cast<float>(gw - 2));
                    const int ix = static_cast<int>(fx);
                    const float tx = fx - static_cast<float>(ix);
                    const size_t c00 = (static_cast<size_t>(iy) * static_cast<size_t>(gw) + static_cast<size_t>(ix)) * 3;
                    const size_t c10 = c00 + static_cast<size_t>(gw) * 3;
                    int rgb[3];
                    int most = 0;
                    for (size_t c = 0; c < 3; c++) {
                        const float upper = glow[c00 + c] * (1 - tx) + glow[c00 + 3 + c] * tx;
                        const float lower = glow[c10 + c] * (1 - tx) + glow[c10 + 3 + c] * tx;
                        rgb[c] = static_cast<int>(upper * (1 - ty) + lower * ty);
                        most = std::max(most, rgb[c]);
                    }
                    if (most < 2)
                        continue;
                    // the lit part keeps its own colour; the glow falls on what's around it
                    const size_t at = static_cast<size_t>(y * ss) * static_cast<size_t>(m_w) + static_cast<size_t>(x * ss);
                    if (m_glow[at])
                        for (int& v : rgb)
                            v /= 5;
                    const QRgb p = line[x];
                    const int a = std::min(255, std::max(qAlpha(p), std::min(255, most)));
                    line[x] = qRgba(std::min(a, qRed(p) + rgb[0]), std::min(a, qGreen(p) + rgb[1]), std::min(a, qBlue(p) + rgb[2]), a);
                }
            }
        });
    }
    return out;
}
