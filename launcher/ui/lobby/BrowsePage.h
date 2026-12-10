// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  The lobby's Browse tab: search Modrinth for modpacks, mods, resource packs and shaders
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

#include <QHash>
#include <QJsonObject>
#include <QPixmap>
#include <QPointer>
#include <QSet>
#include <QTimer>
#include <QWidget>

#include "ui/lobby/LobbySettings.h"

class BaseInstance;
class InstanceTask;
class QAction;
class QComboBox;
class QGridLayout;
class QLabel;
class QLineEdit;
class QNetworkReply;
class QPushButton;
class QScrollArea;

/**
 * Browse, OneClient style: one page to find things on Modrinth without leaving the lobby.
 * Modpacks install as a new instance in one click; mods, resource packs and shaders are filtered to
 * the selected instance's Minecraft version and loader and go straight into it, with required
 * libraries (like Fabric API) added too and nothing installed twice.
 */
class BrowsePage : public QWidget {
    Q_OBJECT
   public:
    explicit BrowsePage(QWidget* parent = nullptr);

    void setLobbyStyle(const LobbyStyle& style);
    void setInstance(BaseInstance* instance);
    /** "More sources": the classic dialog with CurseForge, FTB, ATLauncher and Technic. */
    void setMoreSourcesAction(QAction* action);
    /** Called when the tab is shown: runs the first search. */
    void activate();

   signals:
    void toast(const QString& text);
    /** A modpack install, for the main window to run like any new instance. */
    void instanceTaskRequested(InstanceTask* task);
    /** (internal) install state or the selected instance changed: cards update their buttons */
    void buttonsChanged();

   protected:
    void resizeEvent(QResizeEvent* event) override;

   private:
    enum class Kind { Modpack, Mod, ResourcePack, Shader };

    void setKind(Kind kind);
    void search(bool append);
    void showResults(const QJsonArray& hits, bool append);
    QWidget* makeCard(const QJsonObject& hit);
    void relayout();
    void updateContext();
    void install(const QJsonObject& hit, QPushButton* button);
    void installModpack(const QJsonObject& hit, QPushButton* button);
    void installContent(const QJsonObject& hit, QPushButton* button);
    void loadIcon(const QString& url, QLabel* target);
    QNetworkReply* get(const QString& url);

    // what the selected instance can use
    QString m_mcVersion;
    QStringList m_loaders;  // Modrinth loader names, e.g. { "quilt", "fabric" }
    QString m_instanceName;
    QPointer<BaseInstance> m_instance;

    LobbyStyle m_style;
    Kind m_kind = Kind::Modpack;
    bool m_loaded = false;
    int m_offset = 0;
    int m_total = 0;
    QPointer<QNetworkReply> m_reply;
    QTimer m_searchTimer;

    QList<QPushButton*> m_kindButtons;
    QLineEdit* m_search = nullptr;
    QComboBox* m_sort = nullptr;
    QLabel* m_context = nullptr;
    QLabel* m_status = nullptr;
    QPushButton* m_moreSources = nullptr;
    bool m_hasMoreSources = false;
    QScrollArea* m_scroll = nullptr;
    QWidget* m_gridHost = nullptr;
    QGridLayout* m_grid = nullptr;
    QPushButton* m_loadMore = nullptr;
    QList<QWidget*> m_cards;
    int m_columns = 0;

    QHash<QString, QPixmap> m_icons;
    QHash<QString, QList<QPointer<QLabel>>> m_iconWaiters;
    QSet<QString> m_busy;  // project ids being installed
    QHash<QString, QString> m_done;  // project id -> instance id it went into ("" for modpacks)
};
