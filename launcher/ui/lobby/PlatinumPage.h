// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  The "Special Access Protocols" lobby tab: Tungsten Cube Protocol (left) and Platinum Chip Protocol (right)
 */

#pragma once

#include <QElapsedTimer>
#include <QPointer>
#include <QTimer>
#include <QWidget>

#include <functional>

#include "ui/lobby/LobbySettings.h"

class BaseInstance;
class QCheckBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QStackedWidget;

/** Animated emblem of a protocol: idle scan, red flash on a wrong code, burst when access is granted. */
class ProtocolBadge : public QWidget {
    Q_OBJECT
   public:
    enum class State { Idle, Denied, Granted, Engaged, Included };
    enum class Kind { Chip, Cube };
    explicit ProtocolBadge(Kind kind, QWidget* parent = nullptr);
    void setState(State state);
    QSize sizeHint() const override { return { 220, 200 }; }

   protected:
    void paintEvent(QPaintEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;

   private:
    void paintChip(QPainter& p, QRectF area, QColor glow, double t, double since);
    void paintCube(QPainter& p, QRectF area, QColor glow, double t, double since);

    Kind m_kind;
    State m_state = State::Idle;
    QElapsedTimer m_clock;
    qint64 m_stateAt = 0;
    QTimer m_frame;
};

class PlatinumPage : public QWidget {
    Q_OBJECT
   public:
    explicit PlatinumPage(QWidget* parent = nullptr);

    void setInstance(BaseInstance* instance) { m_instance = instance; }
    void setLobbyStyle(const LobbyStyle& style) { m_style = style; }
    /** Shows each protocol's lock or tools, matching the current mode. */
    void refresh();

    void openSkinStudio();
    void openModConfig();

   signals:
    void toast(const QString& text);

   private:
    struct Column {
        ProtocolBadge* badge = nullptr;
        QLabel* state = nullptr;
        QStackedWidget* stack = nullptr;  // 0 lock, 1 tools, 2 included in Platinum
        QLineEdit* code = nullptr;
        QPushButton* engage = nullptr;
        QLabel* status = nullptr;
        int attempts = 0;
    };
    QWidget* buildColumn(Column& c, bool platinum);
    void tryCode(bool platinum);
    void shake(QWidget* w);

    LobbyStyle m_style;
    QPointer<BaseInstance> m_instance;
    Column m_tungsten;
    Column m_platinum;
    QCheckBox* m_splash = nullptr;
    bool m_granting = false;  // an activation sequence is playing
};
