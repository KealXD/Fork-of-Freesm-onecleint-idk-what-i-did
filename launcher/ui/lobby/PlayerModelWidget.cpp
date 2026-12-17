// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Freesm Launcher - Minecraft Launcher
 *  Lobby view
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

#include "PlayerModelWidget.h"

#include "CosmeticMesh.h"

#include <QFile>
#include <cmath>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <QMatrix4x4>
#include <QMouseEvent>
#include <QPainter>
#include <QPolygonF>
#include <QtMath>
#include <algorithm>

namespace {
QImage region(const QImage& skin, int x, int y, int w, int h, bool mirror)
{
    if (w <= 0 || h <= 0 || x + w > skin.width() || y + h > skin.height())
        return {};
    QImage img = skin.copy(x, y, w, h);
    return mirror ? img.flipped(Qt::Horizontal) : img;
}

bool hasTransparency(const QImage& img)
{
    for (int y = 0; y < img.height(); y++) {
        for (int x = 0; x < img.width(); x++) {
            if (qAlpha(img.pixel(x, y)) < 255)
                return true;
        }
    }
    return false;
}
}  // namespace

PlayerModelWidget::PlayerModelWidget(QWidget* parent) : QWidget(parent)
{
    setAttribute(Qt::WA_TranslucentBackground);
    setCursor(Qt::OpenHandCursor);
    setToolTip(tr("Drag to turn your character"));
    m_timer.setInterval(33);
    connect(&m_timer, &QTimer::timeout, this, qOverload<>(&QWidget::update));
    m_clock.start();
    // the idle animation is software-rendered: never let it compete with the game for CPU time.
    // It only runs while the launcher window is focused (the game window has focus while playing).
    connect(qApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState) { updateTimer(); });
}

void PlayerModelWidget::setSkin(const QImage& skin, bool slim)
{
    if (skin.isNull())
        return;
    if (skin == m_skin && slim == m_slim)
        return;
    m_skin = skin.convertToFormat(QImage::Format_ARGB32);
    m_slim = slim;
    rebuild();
    update();
}

void PlayerModelWidget::setView(float yaw, float pitch, float zoom, float centre)
{
    m_yaw = yaw;
    m_pitch = pitch;
    m_zoom = zoom;
    m_centre = centre;
    m_userYaw = 0;
    update();
}

void PlayerModelWidget::setCapeImage(const QImage& texture)
{
    m_capeImage = texture;
    rebuild();
    update();
}

void PlayerModelWidget::setCosmetics(const QString& cape, const QString& head, const QString& back, const QString& arms, const QString& legs)
{
    if (cape == m_cape && head == m_head && back == m_back && arms == m_arms && legs == m_legs)
        return;
    m_cape = cape;
    m_head = head;
    m_back = back;
    m_arms = arms;
    m_legs = legs;
    rebuild();
    update();
}

void PlayerModelWidget::addCosmetics()
{
    m_cosmetics = CosmeticMesh::build(m_cape, m_capeImage, m_head, m_back, m_arms, m_legs);
    for (int i = 0; i < m_cosmetics.size(); i++) {
        const auto& piece = m_cosmetics[i];
        if (piece.quads.isEmpty())
            continue;
        Part part;
        for (const auto& q : piece.quads) {
            Face f;
            for (int i = 0; i < 4; i++)
                f.corners[i] = q.c[i];
            f.texture = q.texture;
            part.faces.append(f);
        }
        part.center = piece.center;
        part.cosmetic = i;
        part.behindBody = piece.behindBody;
        // rebuild() adds head, body, right arm, left arm, right leg, left leg in that order
        switch (piece.attach) {
            case CosmeticMesh::Attach::ArmR:
                part.limb = 2;
                break;
            case CosmeticMesh::Attach::ArmL:
                part.limb = 3;
                break;
            case CosmeticMesh::Attach::LegR:
                part.limb = 4;
                break;
            case CosmeticMesh::Attach::LegL:
                part.limb = 5;
                break;
            default:
                break;
        }
        m_parts.append(part);
    }
}

void PlayerModelWidget::setAnimated(bool animated)
{
    m_animated = animated;
    updateTimer();
    update();
}

void PlayerModelWidget::setShadowColor(const QColor& color)
{
    m_shadow = color;
    update();
}

void PlayerModelWidget::updateTimer()
{
    const auto win = window();
    const bool focused = QGuiApplication::applicationState() == Qt::ApplicationActive && win && win->isActiveWindow() &&
                         !(win->windowState() & Qt::WindowMinimized);
    if (m_animated && isVisible() && focused)
        m_timer.start();
    else
        m_timer.stop();
}

void PlayerModelWidget::showEvent(QShowEvent* event)
{
    QWidget::showEvent(event);
    updateTimer();
}

void PlayerModelWidget::changeEvent(QEvent* event)
{
    QWidget::changeEvent(event);
    // sent to every widget of a window when it gains or loses focus
    if (event->type() == QEvent::ActivationChange)
        updateTimer();
}

void PlayerModelWidget::hideEvent(QHideEvent* event)
{
    QWidget::hideEvent(event);
    m_timer.stop();
}

void PlayerModelWidget::addBox(Part& part,
                               const QImage& skin,
                               int u,
                               int v,
                               int w,
                               int h,
                               int d,
                               QVector3D mn,
                               QVector3D mx,
                               bool overlay,
                               bool mirror)
{
    const float x0 = mn.x(), y0 = mn.y(), z0 = mn.z();
    const float x1 = mx.x(), y1 = mx.y(), z1 = mx.z();
    // front faces +Z (towards the viewer); the character's right side is -X
    struct Spec {
        int tx, ty, tw, th;
        QVector3D c[4];
    };
    Spec specs[] = {
        { u + d, v + d, w, h, { { x0, y1, z1 }, { x1, y1, z1 }, { x1, y0, z1 }, { x0, y0, z1 } } },          // front
        { u + d + w + d, v + d, w, h, { { x1, y1, z0 }, { x0, y1, z0 }, { x0, y0, z0 }, { x1, y0, z0 } } },  // back
        { u, v + d, d, h, { { x0, y1, z0 }, { x0, y1, z1 }, { x0, y0, z1 }, { x0, y0, z0 } } },              // right side
        { u + d + w, v + d, d, h, { { x1, y1, z1 }, { x1, y1, z0 }, { x1, y0, z0 }, { x1, y0, z1 } } },      // left side
        { u + d, v, w, d, { { x0, y1, z0 }, { x1, y1, z0 }, { x1, y1, z1 }, { x0, y1, z1 } } },              // top
        { u + d + w, v, w, d, { { x0, y0, z1 }, { x1, y0, z1 }, { x1, y0, z0 }, { x0, y0, z0 } } },          // bottom
    };
    if (mirror) {
        // legacy 64x32 skins reuse the right limb texture for the left limb, mirrored
        std::swap(specs[2].tx, specs[3].tx);
    }
    for (const auto& s : specs) {
        Face f;
        f.texture = region(skin, s.tx, s.ty, s.tw, s.th, mirror);
        if (f.texture.isNull())
            continue;
        if (overlay && !hasTransparency(f.texture) &&
            f.texture.pixel(0, 0) == f.texture.pixel(f.texture.width() - 1, f.texture.height() - 1)) {
            // fully painted, uniform overlay faces are almost always junk on old skins
            continue;
        }
        for (int i = 0; i < 4; i++)
            f.corners[i] = s.c[i];
        f.overlay = overlay;
        part.faces.append(f);
    }
}

void PlayerModelWidget::rebuild()
{
    m_parts.clear();
    m_cosmetics.clear();
    if (m_skin.isNull())
        return;
    const bool modern = m_skin.height() >= 64;
    const int armW = m_slim ? 3 : 4;
    const float inflateHead = 0.5f;
    const float inflate = 0.25f;

    auto grow = [](QVector3D mn, QVector3D mx, float by, QVector3D& omn, QVector3D& omx) {
        omn = mn - QVector3D(by, by, by);
        omx = mx + QVector3D(by, by, by);
    };
    QVector3D omn, omx;

    // head
    {
        Part head;
        QVector3D mn(-4, 24, -4), mx(4, 32, 4);
        addBox(head, m_skin, 0, 0, 8, 8, 8, mn, mx, false, false);
        grow(mn, mx, inflateHead, omn, omx);
        addBox(head, m_skin, 32, 0, 8, 8, 8, omn, omx, true, false);
        head.pivot = QVector3D(0, 24, 0);
        head.center = QVector3D(0, 28, 0);
        m_parts.append(head);
    }
    // body
    {
        Part body;
        QVector3D mn(-4, 12, -2), mx(4, 24, 2);
        addBox(body, m_skin, 16, 16, 8, 12, 4, mn, mx, false, false);
        if (modern) {
            grow(mn, mx, inflate, omn, omx);
            addBox(body, m_skin, 16, 32, 8, 12, 4, omn, omx, true, false);
        }
        body.center = QVector3D(0, 18, 0);
        m_parts.append(body);
    }
    // right arm (viewer's left)
    {
        Part arm;
        QVector3D mn(-4 - armW, 12, -2), mx(-4, 24, 2);
        addBox(arm, m_skin, 40, 16, armW, 12, 4, mn, mx, false, false);
        if (modern) {
            grow(mn, mx, inflate, omn, omx);
            addBox(arm, m_skin, 40, 32, armW, 12, 4, omn, omx, true, false);
        }
        arm.pivot = QVector3D(-4 - armW / 2.0f, 22, 0);
        arm.center = QVector3D(-4 - armW / 2.0f, 18, 0);
        arm.swing = 6;
        arm.spread = -5;
        arm.phase = 0;
        m_parts.append(arm);
    }
    // left arm
    {
        Part arm;
        QVector3D mn(4, 12, -2), mx(4 + armW, 24, 2);
        if (modern) {
            addBox(arm, m_skin, 32, 48, armW, 12, 4, mn, mx, false, false);
            grow(mn, mx, inflate, omn, omx);
            addBox(arm, m_skin, 48, 48, armW, 12, 4, omn, omx, true, false);
        } else {
            addBox(arm, m_skin, 40, 16, armW, 12, 4, mn, mx, false, true);
        }
        arm.pivot = QVector3D(4 + armW / 2.0f, 22, 0);
        arm.center = QVector3D(4 + armW / 2.0f, 18, 0);
        arm.swing = 6;
        arm.spread = 5;
        arm.phase = static_cast<float>(M_PI);
        m_parts.append(arm);
    }
    // right leg
    {
        Part leg;
        QVector3D mn(-4, 0, -2), mx(0, 12, 2);
        addBox(leg, m_skin, 0, 16, 4, 12, 4, mn, mx, false, false);
        if (modern) {
            grow(mn, mx, inflate, omn, omx);
            addBox(leg, m_skin, 0, 32, 4, 12, 4, omn, omx, true, false);
        }
        leg.center = QVector3D(-2, 6, 0);
        m_parts.append(leg);
    }
    // left leg
    {
        Part leg;
        QVector3D mn(0, 0, -2), mx(4, 12, 2);
        if (modern) {
            addBox(leg, m_skin, 16, 48, 4, 12, 4, mn, mx, false, false);
            grow(mn, mx, inflate, omn, omx);
            addBox(leg, m_skin, 0, 48, 4, 12, 4, omn, omx, true, false);
        } else {
            addBox(leg, m_skin, 0, 16, 4, 12, 4, mn, mx, false, true);
        }
        leg.center = QVector3D(2, 6, 0);
        m_parts.append(leg);
    }
    addCosmetics();
}

void PlayerModelWidget::paintEvent(QPaintEvent*)
{
    if (m_parts.isEmpty())
        return;
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, false);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, false);

    const float t = static_cast<float>(m_clock.elapsed()) / 1000.0f;
    float yaw = m_yaw + m_userYaw;
    if (m_animated && !m_dragging)
        yaw += 22.0f * qSin(t * 0.45f);
    const float breathe = m_animated ? qSin(t * 1.6f) : 0.0f;

    QMatrix4x4 view;
    view.rotate(m_pitch, 1, 0, 0);
    view.rotate(yaw, 0, 1, 0);
    view.translate(0, -16, 0);  // rotate around the middle of the body

    // fit the 32 px tall model (plus some room for the inflated layers) into the widget
    // a hat needs room above the head, wings beside the body
    const bool tall = !m_head.isEmpty();
    const float scale = m_zoom * qMin(static_cast<float>(height()) / (tall ? 44.0f : 40.0f),
                                      static_cast<float>(width()) / (m_back.isEmpty() ? 24.0f : 30.0f));
    const float camera = 70.0f;
    const QPointF origin(width() / 2.0, height() / 2.0 + scale * (m_centre >= 0 ? m_centre - 16.0f : (tall ? 3.5f : 1.5f)));

    auto project = [&](const QVector3D& v) {
        const float persp = camera / (camera - v.z());
        return QPointF(origin.x() + v.x() * scale * persp, origin.y() - v.y() * scale * persp);
    };

    // ground shadow
    {
        QRadialGradient shadow(QPointF(0, 0), 1.0);
        shadow.setColorAt(0, m_shadow);
        shadow.setColorAt(1, QColor(m_shadow.red(), m_shadow.green(), m_shadow.blue(), 0));
        const QPointF feet = project(view.map(QVector3D(0, 0, 0)));
        painter.save();
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.translate(feet);
        painter.scale(scale * 9, scale * 2.6);
        painter.setPen(Qt::NoPen);
        painter.setBrush(shadow);
        painter.drawEllipse(QPointF(0, 0), 1.0, 1.0);
        painter.restore();
    }

    struct Drawable {
        float depth;
        int order;
        const Face* face;
        QPolygonF poly;
    };
    struct PartDraw {
        float depth;
        QList<Drawable> faces;
    };
    QList<PartDraw> parts;
    // arm blades flick out now and then (and stay out on a still picture, which shows them best)
    float deploy = 1;
    if (m_animated) {
        const float cycle = std::fmod(t, 6.0f);
        deploy = qBound(0.0f, qMin((cycle - 3.0f) / 0.18f, (5.4f - cycle) / 0.4f), 1.0f);
    }
    const auto cosmeticPoses = CosmeticMesh::poses(m_cosmetics, m_animated ? t : 0.0f, 0, 0, deploy);
    auto limbPose = [&](const Part& limb) {
        QMatrix4x4 m;
        if (limb.swing != 0.0f || limb.spread != 0.0f) {
            m.translate(limb.pivot);
            m.rotate(limb.spread, 0, 0, 1);
            m.rotate(limb.swing * breathe * (limb.phase > 0 ? -0.5f : 0.5f), 1, 0, 0);
            m.translate(-limb.pivot);
        }
        return m;
    };
    for (const auto& part : m_parts) {
        QMatrix4x4 local;
        if (part.cosmetic >= 0 && part.cosmetic < cosmeticPoses.size()) {
            if (part.limb >= 0 && part.limb < m_parts.size())
                local = limbPose(m_parts[part.limb]);
            local = local * cosmeticPoses[part.cosmetic];
        } else {
            local = limbPose(part);
        }
        const QMatrix4x4 m = view * local;
        PartDraw pd;
        QVector3D center = local.map(part.center);
        if (part.behindBody)
            center.setZ(qMin(center.z(), -2.5f));
        pd.depth = view.map(center).z();
        for (const auto& face : part.faces) {
            QVector3D c[4];
            for (int i = 0; i < 4; i++)
                c[i] = m.map(face.corners[i]);
            const QVector3D normal = QVector3D::crossProduct(c[3] - c[0], c[1] - c[0]);
            const QVector3D centerPoint = (c[0] + c[2]) * 0.5f;
            const QVector3D toCamera = QVector3D(0, 0, camera) - centerPoint;
            if (QVector3D::dotProduct(normal, toCamera) <= 0)
                continue;  // facing away
            Drawable dr;
            dr.depth = centerPoint.z();
            dr.order = face.overlay ? 1 : 0;
            dr.face = &face;
            dr.poly << project(c[0]) << project(c[1]) << project(c[2]) << project(c[3]);
            pd.faces.append(dr);
        }
        std::sort(pd.faces.begin(), pd.faces.end(), [](const Drawable& a, const Drawable& b) {
            if (a.order != b.order)
                return a.order < b.order;
            return a.depth < b.depth;
        });
        parts.append(pd);
    }
    std::sort(parts.begin(), parts.end(), [](const PartDraw& a, const PartDraw& b) { return a.depth < b.depth; });

    for (const auto& pd : parts) {
        for (const auto& dr : pd.faces) {
            const QImage& tex = dr.face->texture;
            QPolygonF source;
            source << QPointF(0, 0) << QPointF(tex.width(), 0) << QPointF(tex.width(), tex.height()) << QPointF(0, tex.height());
            QTransform transform;
            if (!QTransform::quadToQuad(source, dr.poly, transform))
                continue;
            painter.save();
            painter.setTransform(transform);
            // pixel art stays crisp when enlarged; HD textures drawn smaller than they are get filtered instead of speckling
            painter.setRenderHint(QPainter::SmoothPixmapTransform, CosmeticMesh::shrinks(tex, dr.poly));
            painter.drawImage(QPointF(0, 0), tex);
            painter.restore();
        }
    }
}

void PlayerModelWidget::mousePressEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton) {
        m_dragging = true;
        m_lastMouse = event->position().toPoint();
        setCursor(Qt::ClosedHandCursor);
    }
}

void PlayerModelWidget::mouseMoveEvent(QMouseEvent* event)
{
    if (!m_dragging)
        return;
    const auto pos = event->position().toPoint();
    m_userYaw += static_cast<float>(pos.x() - m_lastMouse.x()) * 0.8f;
    m_pitch = qBound(-35.0f, m_pitch - static_cast<float>(pos.y() - m_lastMouse.y()) * 0.4f, 25.0f);
    m_lastMouse = pos;
    update();
}

void PlayerModelWidget::mouseReleaseEvent(QMouseEvent*)
{
    m_dragging = false;
    setCursor(Qt::OpenHandCursor);
}
