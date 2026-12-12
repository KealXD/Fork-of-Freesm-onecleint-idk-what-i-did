// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  Cosmetics geometry shared by the lobby renderers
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

#include "CosmeticMesh.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMatrix4x4>
#include <QtMath>

#include "brthrhd/Cosmetics.h"

namespace CosmeticMesh {
namespace {

const QJsonObject& spec()
{
    static const QJsonObject s_spec = [] {
        QFile f(":/brthrhd/cosmetics/wearables.json");
        return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject();
    }();
    return s_spec;
}

/** Minecraft model space (y down, front is -z, neck at the origin) to ours. */
QVector3D fromMinecraft(const QVector3D& p)
{
    return { p.x(), 24.0f - p.y(), -p.z() };
}

void addBox(QList<Quad>& out, const QImage& tex, int u, int v, int w, int h, int d, QVector3D mn, QVector3D mx)
{
    const float x0 = mn.x(), y0 = mn.y(), z0 = mn.z();
    const float x1 = mx.x(), y1 = mx.y(), z1 = mx.z();
    struct Spec {
        int tx, ty, tw, th;
        QVector3D c[4];
    };
    const Spec specs[] = {
        { u + d, v + d, w, h, { { x0, y1, z1 }, { x1, y1, z1 }, { x1, y0, z1 }, { x0, y0, z1 } } },          // front
        { u + d + w + d, v + d, w, h, { { x1, y1, z0 }, { x0, y1, z0 }, { x0, y0, z0 }, { x1, y0, z0 } } },  // back
        { u, v + d, d, h, { { x0, y1, z0 }, { x0, y1, z1 }, { x0, y0, z1 }, { x0, y0, z0 } } },              // right side
        { u + d + w, v + d, d, h, { { x1, y1, z1 }, { x1, y1, z0 }, { x1, y0, z0 }, { x1, y0, z1 } } },      // left side
        { u + d, v, w, d, { { x0, y1, z0 }, { x1, y1, z0 }, { x1, y1, z1 }, { x0, y1, z1 } } },              // top
        { u + d + w, v, w, d, { { x0, y0, z1 }, { x1, y0, z1 }, { x1, y0, z0 }, { x0, y0, z0 } } },          // bottom
    };
    for (const auto& s : specs) {
        if (s.tw <= 0 || s.th <= 0 || s.tx + s.tw > tex.width() || s.ty + s.th > tex.height())
            continue;
        Quad q;
        q.texture = tex.copy(s.tx, s.ty, s.tw, s.th);
        for (int i = 0; i < 4; i++)
            q.c[i] = s.c[i];
        out.append(q);
    }
}

void addCape(QList<Piece>& out, const QString& id, const QImage& image)
{
    QImage tex = image.isNull() ? QImage(Cosmetics::capeTexturePath(id)) : image;
    if (tex.isNull())
        return;
    tex = tex.convertToFormat(QImage::Format_ARGB32);
    // drawn capes may be bigger than 64x32; the box UVs are in 64x32 units
    if (tex.width() != 64 || tex.height() != 32)
        tex = tex.scaled(64, 32, Qt::IgnoreAspectRatio, Qt::FastTransformation);
    Piece cape;
    addBox(cape.quads, tex, 0, 0, 10, 16, 1, QVector3D(-5, 8, -3.2f), QVector3D(5, 24, -2.2f));
    // turn it around, as the game does: the outside art faces away from the body
    QMatrix4x4 m;
    m.translate(0, 0, -2.7f);
    m.rotate(180, 0, 1, 0);
    m.translate(0, 0, 2.7f);
    for (auto& q : cape.quads)
        for (auto& c : q.c)
            c = m.map(c);
    cape.center = QVector3D(0, 16, -2.9f);
    // hinged at the top of the back; the bottom swings out behind
    cape.anim = Anim::Cape;
    cape.animPivot = QVector3D(0, 24, -2.2f);
    out.append(cape);
}

void addWearable(QList<Piece>& out, const QString& kind, const QString& id)
{
    const auto w = spec().value(kind).toObject().value(id).toObject();
    if (w.isEmpty())
        return;
    QImage tex(":/brthrhd/cosmetics/textures/" + kind + "/" + id + ".png");
    if (tex.isNull())
        return;
    tex = tex.convertToFormat(QImage::Format_ARGB32);
    auto num = [](const QJsonArray& a, int i) { return static_cast<float>(a.at(i).toDouble()); };
    for (const auto& pv : w.value("parts").toArray()) {
        const auto p = pv.toObject();
        const auto pivot = p.value("pivot").toArray();
        const auto rot = p.value("rot").toArray();
        // the part's pose, as Minecraft applies it: translate to the pivot, then rotate Z, Y, X
        QMatrix4x4 pose;
        if (pivot.size() == 3)
            pose.translate(num(pivot, 0), num(pivot, 1), num(pivot, 2));
        if (rot.size() == 3) {
            pose.rotate(num(rot, 2), 0, 0, 1);
            pose.rotate(num(rot, 1), 0, 1, 0);
            pose.rotate(num(rot, 0), 1, 0, 0);
        }
        Piece piece;
        piece.onHead = kind == "head";
        for (const auto& cv : p.value("cubes").toArray()) {
            const auto c = cv.toObject();
            const auto uv = c.value("uv").toArray();
            const auto b = c.value("box").toArray();
            const float inf = static_cast<float>(c.value("inflate").toDouble());
            const float x = num(b, 0), y = num(b, 1), z = num(b, 2), bw = num(b, 3), bh = num(b, 4), bd = num(b, 5);
            // build the box with our axes (y and z flipped), then pose it in Minecraft space
            QList<Quad> tmp;
            addBox(tmp, tex, uv.at(0).toInt(), uv.at(1).toInt(), qCeil(bw), qCeil(bh), qCeil(bd),
                   QVector3D(x - inf, -(y + bh) - inf, -(z + bd) - inf), QVector3D(x + bw + inf, -y + inf, -z + inf));
            for (auto& q : tmp) {
                for (auto& corner : q.c)
                    corner = fromMinecraft(pose.map(QVector3D(corner.x(), -corner.y(), -corner.z())));
                piece.quads.append(q);
            }
        }
        if (piece.quads.isEmpty())
            continue;
        QVector3D sum;
        int n = 0;
        for (const auto& q : piece.quads)
            for (const auto& corner : q.c) {
                sum += corner;
                n++;
            }
        piece.center = sum / static_cast<float>(n);
        // keep wearables just behind the body they sit on when sorting
        if (kind == "back")
            piece.center.setZ(qMin(piece.center.z(), -2.5f));
        const QString anim = p.value("anim").toString();
        piece.animPivot = fromMinecraft(pivot.size() == 3 ? QVector3D(num(pivot, 0), num(pivot, 1), num(pivot, 2)) : QVector3D());
        if (anim.startsWith("flap_"))
            piece.anim = Anim::WingFlap;
        else if (anim.startsWith("flutter_"))
            piece.anim = Anim::Flutter;
        else if (anim == "halo")
            piece.anim = Anim::Halo;
        piece.animSign = anim.endsWith("_left") ? -1.0f : 1.0f;
        out.append(piece);
    }
}

}  // namespace

QList<Piece> build(const QString& cape, const QImage& capeImage, const QString& head, const QString& back)
{
    QList<Piece> out;
    if (!cape.isEmpty() || !capeImage.isNull())
        addCape(out, cape, capeImage);
    if (!head.isEmpty())
        addWearable(out, "head", head);
    if (!back.isEmpty())
        addWearable(out, "back", back);
    return out;
}

float angle(Anim anim, float sign, float t, float walk)
{
    switch (anim) {
        case Anim::WingFlap:
            return sign * (8.0f + 8.0f * qSin(t * 2.4f));
        case Anim::Flutter:
            return sign * (10.0f + 10.0f * qSin(t * 9.0f));
        case Anim::Halo:
            return t * 34.0f;
        case Anim::Cape:
            // a gentle sway at rest; it lifts out behind while walking
            return 7.0f + 3.5f * qSin(t * 1.3f) + 1.5f * qSin(t * 3.1f) + walk * (22.0f + 4.0f * qSin(t * 7.0f));
        case Anim::None:
            break;
    }
    return 0;
}

}  // namespace CosmeticMesh
