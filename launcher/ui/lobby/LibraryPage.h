// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  The lobby's Library tab: every instance as a card grid, in the lobby's own look
 */

#pragma once

#include <QList>
#include <QTimer>
#include <QWidget>

#include "ui/lobby/LobbySettings.h"

class QAction;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QListWidgetItem;

class LibraryPage : public QWidget {
    Q_OBJECT
   public:
    explicit LibraryPage(QWidget* parent = nullptr);

    void setLobbyStyle(const LobbyStyle& style);
    /** Actions shown in a card's right-click menu (they act on the selected instance). */
    void setInstanceActions(const QList<QAction*>& actions) { m_instanceActions = actions; }
    /** Actions for the buttons at the top: new instance, import, browse, classic view. */
    void setHeaderActions(QAction* add, QAction* import, QAction* browse, QAction* classic);
    void setCurrentInstance(const QString& id);

   signals:
    void selectInstanceRequested(const QString& id);
    void launchRequested(const QString& id);

   private:
    void populate();
    void applyFilter();
    void scheduleRefresh() { m_refresh.start(); }

    LobbyStyle m_style;
    QString m_current;
    QList<QAction*> m_instanceActions;
    QLabel* m_count = nullptr;
    QLineEdit* m_search = nullptr;
    QComboBox* m_group = nullptr;
    QComboBox* m_sort = nullptr;
    QListWidget* m_list = nullptr;
    QWidget* m_headerButtons = nullptr;
    QLabel* m_empty = nullptr;
    QTimer m_refresh;
};
