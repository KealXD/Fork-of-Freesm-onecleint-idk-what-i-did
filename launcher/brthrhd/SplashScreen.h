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
    explicit SplashScreen(bool platinum, QWidget* parent = nullptr);

    /** Shows the loading screen and returns once it has played (or was skipped with a click / key). */
    static void play(bool platinum);

   protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;

   private:
    void finish();
    QString status(double progress) const;

    bool m_platinum;
    QImage m_art;
    QElapsedTimer m_clock;
    QTimer m_frame;
    QEventLoop* m_loop = nullptr;
    qint64 m_skipAt = -1;
};
