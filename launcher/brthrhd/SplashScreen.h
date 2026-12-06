// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  Animated loading screen
 */

#pragma once

#include <QElapsedTimer>
#include <QImage>
#include <QTimer>
#include <QWidget>

class QEventLoop;

class SplashScreen : public QWidget {
    Q_OBJECT
   public:
    /** tier: 0 standard, 1 Tungsten, 2 Platinum (see Platinum::Tier). */
    explicit SplashScreen(int tier, QWidget* parent = nullptr);

    /** Shows the loading screen and returns once it has played (or was skipped with a click / key). */
    static void play(int tier);

   protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;

   private:
    void finish();
    QString status(double progress) const;

    bool m_platinum;
    bool m_tungsten;
    QImage m_art;
    QElapsedTimer m_clock;
    QTimer m_frame;
    QEventLoop* m_loop = nullptr;
    qint64 m_skipAt = -1;
};
