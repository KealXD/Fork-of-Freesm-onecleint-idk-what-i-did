// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  The one-time cinematics that play when a Special Access Protocol is engaged
 */

#pragma once

#include <QElapsedTimer>
#include <QImage>
#include <QPolygonF>
#include <QTimer>
#include <QVector>
#include <QWidget>

#include <functional>

class ProtocolActivation : public QWidget {
    Q_OBJECT
   public:
    enum class Mode {
        Platinum,  // standard -> Platinum
        Tungsten,  // standard -> Tungsten
        Upgrade,   // Tungsten -> Platinum: the Tungsten cube is broken up and replaced
    };
    /** Covers the window and plays the sequence. switchOver runs while the screen is covered. */
    static void play(QWidget* window, Mode mode, std::function<void()> switchOver, std::function<void()> done);

   protected:
    void paintEvent(QPaintEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

   private:
    ProtocolActivation(QWidget* window, Mode mode, std::function<void()> switchOver, std::function<void()> done);
    void tick();

    void paintPlatinum(QPainter& p, double t);
    void paintTungsten(QPainter& p, double t);
    void paintUpgrade(QPainter& p, double t);

    void paintGlitch(QPainter& p, double local, double duration, QColor tint);
    void paintAlarm(QPainter& p, double local);
    void paintTerminal(QPainter& p, double local, double duration, const QStringList& lines, const QString& header, QColor text);
    void paintGrid(QPainter& p, double t, QColor line);
    void paintEmblem(QPainter& p, double local, double stagger, double fly, double vAt);
    void paintFlag(QPainter& p, double local);
    void paintSealBreak(QPainter& p, double local);
    void paintShards(QPainter& p, double local);
    void paintTitle(QPainter& p, double local, const QString& line1, const QString& line2, const QString& footer, QColor top,
                    QColor bottom, QColor accent);
    void paintUpgradeTitle(QPainter& p, double local);
    void paintScanlines(QPainter& p);
    void paintFinale(QPainter& p, double t, QColor flash);
    QRectF sealRect() const;

    struct Shard {
        QPolygonF poly;  // in seal coordinates (0..1)
        QPointF centre;
        QPointF dir;
        double spin;
        double speed;
    };

    Mode m_mode;
    int m_total;
    int m_switchAt;
    int m_finale;
    QImage m_snapshot;
    QImage m_vmark;
    QImage m_seal;
    QVector<Shard> m_shards;
    QVector<QPolygonF> m_cracks;  // in seal coordinates (0..1), from the centre outwards
    QElapsedTimer m_clock;
    QTimer m_frame;
    std::function<void()> m_switchOver;
    std::function<void()> m_done;
    bool m_switched = false;
    qint64 m_offset = 0;  // Esc jumps to the finale
};
