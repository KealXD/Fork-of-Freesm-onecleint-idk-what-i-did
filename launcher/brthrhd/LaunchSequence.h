// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  Launch sequence: a jet engine start-up that covers the launcher while the game boots
 */

#pragma once

#include <QElapsedTimer>
#include <QImage>
#include <QPointer>
#include <QTimer>
#include <QVector>
#include <QWidget>

class BaseInstance;
class LaunchTask;
class LogModel;
class Task;

class LaunchSequence : public QWidget {
    Q_OBJECT
   public:
    /**
     * Covers `window` and plays the start-up while `instance` launches. Follows the real launch:
     * pre-flight while the launcher prepares (`controller`), engine spool-up once the game process runs,
     * afterburner and take-off when the game window is up. Esc or a click skips it; the launch carries on.
     */
    static void play(QWidget* window, BaseInstance* instance, Task* controller);

   protected:
    void paintEvent(QPaintEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

   private:
    LaunchSequence(QWidget* window, BaseInstance* instance, Task* controller);

    enum class Stage { Preflight, Ignition, Takeoff, Abort };
    struct Line {
        QString label;
        QString value;
        qint64 at;  // ms on the clock when it starts typing
        bool warn = false;
        bool live = false;  // value still changing (blinks)
    };

    void tick();
    void onLaunchTask(LaunchTask* task);
    void onLogLine(const QString& line);
    void ignite();
    void takeoff();
    void abort(const QString& reason);
    void skip();
    void addLine(const QString& label, const QString& value, bool warn = false, bool live = false);
    double stageTime() const;

    void paintRunway(QPainter& p, double speed);
    void paintJet(QPainter& p, QPointF c, double R);
    void paintHud(QPainter& p);
    void paintChecklist(QPainter& p, QRectF area);
    void paintGauges(QPainter& p, QRectF area);
    void paintGauge(QPainter& p, QPointF c, double r, double value, const QString& name, const QString& readout, bool hot);
    void paintFinale(QPainter& p, QPointF c, double R);

    QPointer<BaseInstance> m_instance;
    QPointer<Task> m_controller;
    QPointer<LogModel> m_log;

    int m_tier = 0;
    QColor m_hud, m_flame, m_flameCore, m_accent;
    QString m_brand, m_callsign;
    QImage m_emblem;

    Stage m_stage = Stage::Preflight;
    qint64 m_stageStart = 0;
    QElapsedTimer m_clock;
    qint64 m_last = 0;
    QTimer m_frame;
    QVector<Line> m_lines;
    int m_preflightLine = -1;
    QString m_status;
    QString m_abortReason;
    int m_mods = -1;

    double m_spool = 0;   // 0..1, engine speed shown
    double m_target = 0;  // where the engine is heading
    double m_fanAngle = 0;
    double m_runway = 0;
    qint64 m_fadeFrom = -1;  // clock time the fade-out started
    int m_fadeLength = 700;
};
