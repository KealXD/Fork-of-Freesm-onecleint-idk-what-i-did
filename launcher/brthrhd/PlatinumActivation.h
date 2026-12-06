// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  The one-time cinematic that plays when the Platinum Chip Protocol is engaged
 */

#pragma once

#include <QElapsedTimer>
#include <QImage>
#include <QTimer>
#include <QWidget>

#include <functional>

class PlatinumActivation : public QWidget {
    Q_OBJECT
   public:
    /** Covers the window and plays the sequence. switchOver runs mid-way (hidden behind the overlay). */
    static void play(QWidget* window, std::function<void()> switchOver, std::function<void()> done);

   protected:
    void paintEvent(QPaintEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

   private:
    PlatinumActivation(QWidget* window, std::function<void()> switchOver, std::function<void()> done);
    void tick();
    void paintGlitch(QPainter& p, double t);
    void paintBoot(QPainter& p, double t);
    void paintEmblem(QPainter& p, double t);
    void paintTitle(QPainter& p, double t);

    QImage m_snapshot;
    QImage m_vmark;
    QElapsedTimer m_clock;
    QTimer m_frame;
    std::function<void()> m_switchOver;
    std::function<void()> m_done;
    bool m_switched = false;
    qint64 m_offset = 0;  // Esc jumps to the finale
};
