// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  Lobby view: you and your party standing together in a small 3D scene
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

#include <QElapsedTimer>
#include <QImage>
#include <QMatrix4x4>
#include <QPointer>
#include <QTimer>
#include <QVector3D>
#include <QWidget>

#include <memory>

#include "ui/lobby/MeshRaster.h"

/**
 * The lobby's stage: your character and, when you're in a party, everyone else in it, standing
 * together like OneClient's main menu. Software-rendered so it stays transparent over the lobby background.
 *
 * The characters are loose-limbed: limbs are springs that react to movement, so you can pick someone up
 * by dragging them, swing them around and throw them, and they flop down and walk back to their spot.
 * Party members who join walk in and wave; people who leave walk off. Heads follow the mouse.
 * Drag the empty stage to turn the camera; click a character to make them wave and hop.
 */
class LobbyScene : public QWidget {
    Q_OBJECT
   public:
    struct Member {
        QString id;
        QString name;
        QImage skin;
        bool slim = false;
        bool me = false;
        bool leader = false;
        bool online = true;
        QString status;  // shown in the tooltip
        // BRTHRHD Cosmetics they wear (ids; empty for none)
        QString cape, head, back, arms, legs;
    };

    explicit LobbyScene(QWidget* parent = nullptr);
    ~LobbyScene() override;

    /** Everyone on the stage; the entry with me = true stands in front, the rest around them. */
    void setMembers(const QList<Member>& members);
    void setAnimated(bool animated);
    void setShadowColor(const QColor& color);
    void setAccent(const QColor& color);

    QSize sizeHint() const override { return { 260, 340 }; }
    QSize minimumSizeHint() const override { return { 140, 200 }; }

   protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;
    void changeEvent(QEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

   public:
    struct Actor;  // defined in the .cpp

   private:
    void tick();
    void step(float dt);
    void updateTimer();
    void layoutSlots(bool snap);
    void cameraTargets(float& distance, QVector3D& center, float& pitch) const;
    void snapCamera();
    bool settled() const;
    QMatrix4x4 viewMatrix() const;
    float focalLength() const;
    QPointF project(const QVector3D& cameraSpace) const;
    /** Where the mouse ray meets the vertical plane through `through` that faces the camera. */
    QVector3D unproject(const QPointF& screen, const QVector3D& through) const;
    Actor* actorAt(const QPointF& pos) const;
    /** Shows the window-wide overlay while the group is drawn on it (see paintEvent), hides it otherwise. */
    void syncOverlay();
    void paintTags(QPainter& painter);

   public:
    void paintOverlay(QPainter& painter, const QPoint& offset) const;

   private:
    // Whoever you're carrying (or who's flying off the stage) is drawn on a transparent widget over the
    // whole window, so they pass in front of the cards and panels instead of being clipped at our edge.
    QPointer<QWidget> m_overlay;
    // Drawn into a plain image (not a QPicture: replaying one goes wrong under fractional display scaling on
    // Windows and smeared enlarged copies of the characters over the side panels). Covers just the group; its
    // top-left corner is at m_overlayOrigin in our coordinates.
    QImage m_overlayImage;
    MeshRaster m_raster;
    QPoint m_overlayOrigin;
    bool m_overlayActive = false;

    std::vector<std::unique_ptr<Actor>> m_actors;
    bool m_animated = true;
    bool m_initialised = false;
    QColor m_shadow = QColor(0, 0, 0, 90);
    QColor m_accent = QColor(120, 140, 255);

    // camera
    float m_orbit = 0;  // degrees, user-controlled
    float m_orbitVel = 0;
    float m_pitch = 7;
    float m_distance = 90;
    float m_distanceVel = 0;
    QVector3D m_center = QVector3D(0, 17, 0);
    QVector3D m_centerVel;
    float m_idleOrbitTime = 0;  // seconds since the user last turned the camera

    // input
    enum class Drag { None, Pending, Orbit, Hold };
    Drag m_drag = Drag::None;
    QPointF m_pressPos;
    QPointF m_lastMouse;
    QPointF m_mouse;
    bool m_mouseInside = false;
    Actor* m_pressed = nullptr;
    Actor* m_held = nullptr;
    QVector3D m_holdTarget;
    QString m_hoverId;

    QTimer m_timer;
    QElapsedTimer m_clock;
    qint64 m_lastTick = 0;
    float m_time = 0;
};
