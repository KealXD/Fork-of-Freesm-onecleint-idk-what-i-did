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
#include <cmath>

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

/** res: texture pixels per UV unit (HD wearables have bigger pictures than their UV layout). */
void addBox(QList<Quad>& out, const QImage& tex, int u, int v, int w, int h, int d, QVector3D mn, QVector3D mx, int res = 1)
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
        if (s.tw <= 0 || s.th <= 0 || (s.tx + s.tw) * res > tex.width() || (s.ty + s.th) * res > tex.height())
            continue;
        Quad q;
        q.texture = tex.copy(s.tx * res, s.ty * res, s.tw * res, s.th * res);
        // fully see-through faces (the cut-away parts of a feather sheet) needn't be drawn
        bool any = false;
        for (int y = 0; y < q.texture.height() && !any; y++)
            for (int x = 0; x < q.texture.width() && !any; x++)
                any = qAlpha(q.texture.pixel(x, y)) > 0;
        if (!any)
            continue;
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
    // HD capes (up to 4096x2048) keep their detail: the box UVs are in 64x32 units, res texture pixels each.
    // Past 16 per unit (1024x512) the lobby is too small to show more, so bigger ones are smoothly shrunk.
    const int res = qBound(1, tex.width() / 64, 16);
    if (tex.width() != 64 * res || tex.height() != 32 * res)
        tex = tex.scaled(64 * res, 32 * res, Qt::IgnoreAspectRatio, tex.width() > 64 * res ? Qt::SmoothTransformation : Qt::FastTransformation);
    Piece cape;
    addBox(cape.quads, tex, 0, 0, 10, 16, 1, QVector3D(-5, 8, -3.2f), QVector3D(5, 24, -2.2f), res);
    // turn it around, as the game does: the outside art faces away from the body
    QMatrix4x4 m;
    m.translate(0, 0, -2.7f);
    m.rotate(180, 0, 1, 0);
    m.translate(0, 0, 2.7f);
    for (auto& q : cape.quads)
        for (auto& c : q.c)
            c = m.map(c);
    cape.center = QVector3D(0, 16, -2.9f);
    cape.behindBody = true;
    // hinged at the top of the back; the bottom swings out behind
    cape.motion = Motion::Cape;
    cape.pivot = QVector3D(0, 24, -2.2f);
    out.append(cape);
}

Motion motionFor(const QJsonValue& v, QVector3D& amount, float& lag)
{
    amount = QVector3D();
    lag = 0;
    if (v.isObject()) {
        const auto o = v.toObject();
        amount = QVector3D(o.value("x").toDouble(), o.value("y").toDouble(), o.value("z").toDouble());
        lag = static_cast<float>(o.value("lag").toDouble());
        const QString type = o.value("type").toString("flap");
        if (type == "sway")
            return Motion::Sway;
        if (type == "spin")
            return Motion::Spin;
        if (type == "blade")
            return Motion::Blade;
        if (type == "pump")
            return Motion::Pump;
        return Motion::Flap;
    }
    const QString s = v.toString();
    if (s == "halo")
        return Motion::Halo;
    if (s == "twitch")
        return Motion::Twitch;
    if (s == "spin")
        return Motion::Spin;
    if (s == "flap_right")
        return Motion::LegacyFlapRight;
    if (s == "flap_left")
        return Motion::LegacyFlapLeft;
    if (s == "flutter_right")
        return Motion::FlutterRight;
    if (s == "flutter_left")
        return Motion::FlutterLeft;
    return Motion::None;
}

Attach attachFor(const QString& name, Attach fallback)
{
    if (name == "head")
        return Attach::Head;
    if (name == "body")
        return Attach::Body;
    if (name == "right_arm")
        return Attach::ArmR;
    if (name == "left_arm")
        return Attach::ArmL;
    if (name == "right_leg")
        return Attach::LegR;
    if (name == "left_leg")
        return Attach::LegL;
    return fallback;
}

/** The limb's pivot in Minecraft model space (PlayerModel's own offsets). */
QVector3D minecraftPivot(Attach attach)
{
    switch (attach) {
        case Attach::ArmR:
            return { -5, 2, 0 };
        case Attach::ArmL:
            return { 5, 2, 0 };
        case Attach::LegR:
            return { -1.9f, 12, 0 };
        case Attach::LegL:
            return { 1.9f, 12, 0 };
        default:
            return {};
    }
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
    const int size = w.value("texture").toInt(64);
    const int res = qMax(1, tex.width() / qMax(1, size));
    const float beat = static_cast<float>(w.value("beat").toDouble(1.6));
    const bool wholeGlow = w.value("glow").toBool();
    const bool afterimage = w.value("afterimage").toBool();
    const Attach defaultAttach = kind == "head" ? Attach::Head : Attach::Body;
    auto num = [](const QJsonArray& a, int i) { return static_cast<float>(a.at(i).toDouble()); };
    const int first = out.size();
    const auto parts = w.value("parts").toArray();
    for (int i = 0; i < parts.size(); i++) {
        const auto p = parts.at(i).toObject();
        const auto pivot = p.value("pivot").toArray();
        const auto rot = p.value("rot").toArray();
        Piece piece;
        piece.behindBody = kind == "back";
        piece.index = i;
        piece.beat = beat;
        const int parent = p.value("parent").toInt(-1);
        piece.parent = parent >= 0 && parent < i ? first + parent : -1;
        piece.attach = piece.parent >= 0 ? out[piece.parent].attach : attachFor(p.value("attach").toString(), defaultAttach);
        piece.onHead = piece.attach == Attach::Head;
        piece.glow = wholeGlow || p.value("glow").toBool();
        piece.afterimage = afterimage;
        piece.pivot = pivot.size() == 3 ? QVector3D(num(pivot, 0), num(pivot, 1), num(pivot, 2)) : QVector3D();
        piece.rot = rot.size() == 3 ? QVector3D(num(rot, 0), num(rot, 1), num(rot, 2)) : QVector3D();
        piece.motion = motionFor(p.value("anim"), piece.amount, piece.lag);
        for (const auto& cv : p.value("cubes").toArray()) {
            const auto c = cv.toObject();
            const auto uv = c.value("uv").toArray();
            const auto b = c.value("box").toArray();
            const float inf = static_cast<float>(c.value("inflate").toDouble());
            const float x = num(b, 0), y = num(b, 1), z = num(b, 2), bw = num(b, 3), bh = num(b, 4), bd = num(b, 5);
            // build the box with our axes (y and z flipped), then turn it back into the part's Minecraft frame
            QList<Quad> tmp;
            addBox(tmp, tex, uv.at(0).toInt(), uv.at(1).toInt(), qCeil(bw), qCeil(bh), qCeil(bd),
                   QVector3D(x - inf, -(y + bh) - inf, -(z + bd) - inf), QVector3D(x + bw + inf, -y + inf, -z + inf), res);
            for (auto& q : tmp) {
                for (auto& corner : q.c)
                    corner = QVector3D(corner.x(), -corner.y(), -corner.z());
                piece.quads.append(q);
            }
        }
        QVector3D sum;
        int n = 0;
        for (const auto& q : piece.quads)
            for (const auto& corner : q.c) {
                sum += corner;
                n++;
            }
        piece.center = n ? sum / static_cast<float>(n) : QVector3D();
        out.append(piece);  // kept even when empty: a bare joint still carries its children
    }
}

}  // namespace

bool shrinks(const QImage& tex, const QPolygonF& poly)
{
    if (tex.width() * tex.height() <= 256 || poly.size() < 3)
        return false;
    double area = 0;
    for (int i = 0; i < poly.size(); i++) {
        const QPointF& a = poly.at(i);
        const QPointF& b = poly.at((i + 1) % poly.size());
        area += a.x() * b.y() - b.x() * a.y();
    }
    return std::abs(area) / 2 < tex.width() * tex.height();
}

QList<Piece> build(const QString& cape, const QImage& capeImage, const QString& head, const QString& back, const QString& arms, const QString& legs)
{
    QList<Piece> out;
    if (!cape.isEmpty() || !capeImage.isNull())
        addCape(out, cape, capeImage);
    if (!head.isEmpty())
        addWearable(out, "head", head);
    if (!back.isEmpty())
        addWearable(out, "back", back);
    if (!arms.isEmpty())
        addWearable(out, "arms", arms);
    if (!legs.isEmpty())
        addWearable(out, "legs", legs);
    return out;
}

bool hasAfterimage(const QList<Piece>& pieces)
{
    for (const auto& p : pieces)
        if (p.afterimage)
            return true;
    return false;
}

namespace {
float wave(float phase)
{
    // WingBeat.wave in the mod: a quick downstroke, a slower recovery, eased at both ends
    constexpr float down = 0.38f;
    auto ease = [](float s) { return s * s * (3.0f - 2.0f * s); };
    const float p = phase - std::floor(phase);
    if (p < down)
        return 1.0f - 2.0f * ease(p / down);
    return -1.0f + 2.0f * ease((p - down) / (1.0f - down));
}
}  // namespace

QVector<QMatrix4x4> poses(const QList<Piece>& pieces, float t, float walk, float capeTilt, float deploy, float stride)
{
    // Minecraft model space (y down, front is -z, neck at the origin) to ours (y up from the feet, front is +z)
    QMatrix4x4 fromMinecraft;
    fromMinecraft.translate(0, 24, 0);
    fromMinecraft.scale(1, -1, -1);
    const float ticks = t * 20.0f;
    QVector<QMatrix4x4> out(pieces.size());
    QVector<QMatrix4x4> chain(pieces.size());  // Minecraft frame, before fromMinecraft
    for (int i = 0; i < pieces.size(); i++) {
        const Piece& p = pieces[i];
        if (p.motion == Motion::Cape) {
            // a gentle sway at rest; it lifts out behind while walking
            const float deg = 7.0f + 3.5f * qSin(t * 1.3f) + 1.5f * qSin(t * 3.1f) + walk * (22.0f + 4.0f * qSin(t * 7.0f));
            QMatrix4x4 m;
            m.translate(p.pivot);
            m.rotate(qMax(3.0f, deg - capeTilt), 1, 0, 0);
            m.translate(-p.pivot);
            out[i] = m;
            continue;
        }
        QVector3D offset = p.pivot;
        QVector3D rot = p.rot;  // degrees
        const float beat = ticks / qMax(2.0f, p.beat * 20.0f);
        switch (p.motion) {
            case Motion::Flap:
                rot += p.amount * (wave(beat - p.lag) * (1.0f + 0.35f * walk));
                break;
            case Motion::Sway:
                rot += p.amount * qSin((beat - p.lag) * 2.0f * float(M_PI));
                break;
            case Motion::Spin:
                rot.setY(rot.y() + (p.amount.y() == 0 ? qRadiansToDegrees(ticks * 0.6f) : ticks * p.amount.y()));
                break;
            case Motion::Halo:
                offset.setY(offset.y() + qSin(ticks * 0.08f) * 0.6f);
                rot.setY(rot.y() + qRadiansToDegrees(ticks * 0.03f));
                break;
            case Motion::Twitch:
                rot.setZ(rot.z() + qRadiansToDegrees(float(std::pow(qMax(0.0f, qSin(ticks * 0.05f + p.index)), 24)) * 0.25f) *
                                       (p.index == 0 ? -1.0f : 1.0f));
                break;
            case Motion::LegacyFlapRight:
            case Motion::LegacyFlapLeft: {
                const float a = qRadiansToDegrees((0.15f + 0.25f * walk) * (0.5f + 0.5f * qSin(ticks * (0.12f + 0.2f * walk))));
                rot.setY(rot.y() + (p.motion == Motion::LegacyFlapRight ? -a : a));
                break;
            }
            case Motion::FlutterRight:
            case Motion::FlutterLeft: {
                const float a = qRadiansToDegrees(0.35f * (0.5f + 0.5f * qSin(ticks * 0.45f)));
                rot.setY(rot.y() + (p.motion == Motion::FlutterRight ? -a : a));
                break;
            }
            case Motion::Blade:
                rot += p.amount * deploy;
                break;
            case Motion::Pump: {
                // as in the mod: with the stride (the left leg swings the other way), plus a slight idle hum
                const float side = p.attach == Attach::LegL || p.attach == Attach::ArmL ? -1.0f : 1.0f;
                rot += p.amount * (stride * side + 0.15f * qSin(ticks * 0.1f + p.index));
                break;
            }
            default:
                break;
        }
        QMatrix4x4 m;
        if (p.parent >= 0 && p.parent < i)
            m = chain[p.parent];
        else
            m.translate(minecraftPivot(p.attach));  // a limb piece starts from its limb's joint
        m.translate(offset);
        m.rotate(rot.z(), 0, 0, 1);
        m.rotate(rot.y(), 0, 1, 0);
        m.rotate(rot.x(), 1, 0, 0);
        chain[i] = m;
        out[i] = fromMinecraft * m;
    }
    return out;
}

}  // namespace CosmeticMesh
