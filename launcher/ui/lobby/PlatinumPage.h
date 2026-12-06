// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  The "Platinum Chip Protocol" lobby tab: access code lock + the unlocked feature hub
 */

#pragma once

#include <QElapsedTimer>
#include <QPointer>
#include <QTimer>
#include <QWidget>

#include "ui/lobby/LobbySettings.h"

class BaseInstance;
class QLabel;
class QLineEdit;
class QPushButton;
class QStackedWidget;

/** Animated platinum chip: idle scan, red flash on a wrong code, white burst when access is granted. */
class PlatinumChip : public QWidget {
    Q_OBJECT
   public:
    enum class State { Idle, Denied, Granted, Engaged };
    explicit PlatinumChip(QWidget* parent = nullptr);
    void setState(State state);
    QSize sizeHint() const override { return { 260, 260 }; }

   protected:
    void paintEvent(QPaintEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;

   private:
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
    /** Shows the lock or the hub, matching the current mode. */
    void refresh();

   signals:
    void toast(const QString& text);

   private:
    QWidget* buildLock();
    QWidget* buildHub();
    void tryCode();
    void shake(QWidget* w);
    QWidget* featureCard(const QString& title, const QString& text, const QString& button, std::function<void()> action);

    LobbyStyle m_style;
    QPointer<BaseInstance> m_instance;
    QStackedWidget* m_stack = nullptr;
    PlatinumChip* m_chip = nullptr;
    PlatinumChip* m_hubChip = nullptr;
    QLineEdit* m_code = nullptr;
    QPushButton* m_engage = nullptr;
    QLabel* m_status = nullptr;
    int m_attempts = 0;
    bool m_granting = false;  // the access-granted animation is playing
};
