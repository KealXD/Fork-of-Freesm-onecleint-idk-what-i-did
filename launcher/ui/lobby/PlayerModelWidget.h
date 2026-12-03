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

#pragma once

#include <QElapsedTimer>
#include <QImage>
#include <QTimer>
#include <QVector3D>
#include <QWidget>

/**
 * A small software 3D renderer for a Minecraft-style player skin.
 * Unlike an OpenGL window it is transparent, so it sits directly on the lobby background.
 * Drag to rotate; when animation is on the model idles and slowly turns.
 */
class PlayerModelWidget : public QWidget {
    Q_OBJECT
   public:
    explicit PlayerModelWidget(QWidget* parent = nullptr);

    void setSkin(const QImage& skin, bool slim);
    void setAnimated(bool animated);
    void setShadowColor(const QColor& color);
    QSize sizeHint() const override { return { 220, 340 }; }
    QSize minimumSizeHint() const override { return { 120, 200 }; }

   protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;
    void changeEvent(QEvent* event) override;

   private:
    struct Face {
        QVector3D corners[4];  // TL, TR, BR, BL in model space
        QImage texture;
        bool overlay = false;
    };
    struct Part {
        QList<Face> faces;
        QVector3D pivot;
        QVector3D center;
        float swing = 0;   // degrees of idle swing (around X)
        float spread = 0;  // degrees outward (around Z)
        float phase = 0;
    };

    void rebuild();
    void addBox(Part& part, const QImage& skin, int u, int v, int w, int h, int d, QVector3D min, QVector3D max, bool overlay, bool mirror);
    void updateTimer();

    QImage m_skin;
    bool m_slim = false;
    bool m_animated = true;
    QColor m_shadow = QColor(0, 0, 0, 90);
    QList<Part> m_parts;
    float m_yaw = -24;
    float m_pitch = 8;
    float m_userYaw = 0;
    bool m_dragging = false;
    QPoint m_lastMouse;
    QTimer m_timer;
    QElapsedTimer m_clock;
};
