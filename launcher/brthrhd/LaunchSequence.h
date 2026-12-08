// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  Launch sequences: animated start-ups that cover the launcher while the game boots
 *    Jet       - a fighter jet engine start, afterburner on take-off
 *    Cannon    - a stellar cannon drawing power from a captive star, fired when the game opens
 *    Elevator  - a climber riding a space elevator tether up to an orbital ring station
 *    Strike    - an orbital strike: TNT dropped from orbit onto a blocky target, detonated when the game opens
 */

#pragma once

#include <QElapsedTimer>
#include <QImage>
#include <QPointer>
#include <QVector3D>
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
    enum class Style { Jet, Cannon, Elevator, Strike };

    /** The style picked in Settings > Lobby > Launch sequence; false when the sequence is turned off. "random" picks one. */
    static bool configuredStyle(Style& style);
    static QString styleKey(Style style);
    static QString styleName(Style style);
    static QString styleDescription(Style style);

    /**
     * Covers `window` and plays the start-up while `instance` launches. Follows the real launch:
     * pre-flight while the launcher prepares (`controller`), engine spool-up once the game process runs,
     * afterburner and take-off when the game window is up. Esc or a click skips it; the launch carries on.
     */
    static void play(QWidget* window, BaseInstance* instance, Task* controller, Style style);
    /** Plays a made-up launch (about 12 seconds) over `window`, for the settings preview. */
    static void preview(QWidget* window, Style style);
    /** A still frame of the style mid-sequence, for the picker. */
    static QImage thumbnail(Style style, QSize size);

   protected:
    void paintEvent(QPaintEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

   private:
    LaunchSequence(QWidget* window, BaseInstance* instance, Task* controller, Style style);
    qint64 elapsed() const;
    void runDemo(qint64 now);
    double altitude() const;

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
    void paintWarp(QPainter& p, QPointF c);
    void paintCannon(QPainter& p, QPointF c, double R);
    void paintElevator(QPainter& p);
    void paintStrike(QPainter& p);
    void buildStrikeMap();
    void armStrike(qint64 now);
    void updateStrikeGround(double radius);
    void strikeCamera(QPointF& cam, double& scale, double& angle) const;
    double strikeLock() const;
    qint64 detonationAt(int charge) const;
    int deployedCharges() const;
    int takeoffLength() const;
    QPointF stationHub() const;
    void paintHud(QPainter& p);
    void paintChecklist(QPainter& p, QRectF area);
    void paintGauges(QPainter& p, QRectF area);
    void paintGauge(QPainter& p, QPointF c, double r, double value, const QString& name, const QString& readout, bool hot);
    void paintFinale(QPainter& p, QPointF c, double R, const QString& subtitle);

    QPointer<BaseInstance> m_instance;
    QPointer<Task> m_controller;
    QPointer<LogModel> m_log;

    Style m_style = Style::Jet;
    bool m_demo = false;
    qint64 m_fixedNow = -1;  // thumbnails: a frozen moment
    QString m_name, m_version, m_loader, m_liveLabel;
    QVector<QVector3D> m_stars;  // cannon: x, y in -1..1, depth; elevator: x, y in 0..1, parallax layer
    double m_altAtDock = 0;

    // orbital strike
    struct Charge {
        QPointF pos;  // map blocks
        int ring = 0;
        qint64 launched = -1;  // clock time it left the bay
    };
    struct Debris {
        QPointF origin, dir;
        double speed = 0, up = 0, spin = 0;
        int delay = 0;  // ms after the fire
        QColor colour;
    };
    QVector<Charge> m_charges;
    QVector<Debris> m_debris;
    QImage m_terrain, m_crater, m_groundBig, m_clouds;
    double m_groundRadius = -1;
    quint32 m_seed = 0;
    bool m_strikeDropped = false;
    QPoint m_gridCoords;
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
