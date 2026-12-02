// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Freesm Launcher - Minecraft Launcher
 *  Lobby / party support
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
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QString>

#include "party/PartyTypes.h"

class BaseInstance;
class LaunchTask;
class LogModel;

/**
 * Watches running instances and reads their game log to learn what the player is doing:
 * which server they joined, whether they are in singleplayer and whether they opened their world to LAN.
 * The party client turns this into presence updates and world hosting.
 */
class GameActivityMonitor : public QObject {
    Q_OBJECT
   public:
    struct Activity {
        bool running = false;
        QString instanceId;
        PartyInstanceInfo instance;
        QString server;  // "host[:port]" of the multiplayer server, empty otherwise
        bool singleplayer = false;
        bool viaTunnel = false;  // connected to a friend's world through the party relay
        int lanPort = 0;         // > 0 while the integrated server is open to LAN
    };

    /** What a single game log line tells us. */
    struct LogEvent {
        enum Type { None, ServerJoin, Singleplayer, LanOpened, ServerStopped };
        Type type = None;
        QString host;
        int port = 0;
    };

    explicit GameActivityMonitor(QObject* parent = nullptr);

    /** Recognises the lines we care about across Minecraft versions (plain and log4j XML formatted). */
    static LogEvent parseLogLine(const QString& line);

    /** Activity of the most recently active running instance (running == false when nothing runs). */
    Activity current() const;
    bool anyRunning() const;

    /** Parses one log line of the given instance. Public so it can be unit tested. */
    void processLine(const QString& instanceId, const QString& line);

    /** Remembers a server in the "recent servers" list used by Quick Play. */
    static void rememberServer(const QString& address, const QString& instanceId);

   signals:
    void activityChanged();
    void serverJoined(const QString& instanceId, const QString& address);
    void lanWorldOpened(const QString& instanceId, int port);
    void lanWorldClosed(const QString& instanceId);
    void gameStopped(const QString& instanceId);

   private:
    void rescanInstances();
    void watchInstance(BaseInstance* instance);
    void onLaunchTaskChanged(BaseInstance* instance, LaunchTask* task);
    void onRunningChanged(BaseInstance* instance, bool running);
    void setLanPort(Activity& activity, int port);

    QHash<QString, Activity> m_activities;
    QString m_currentId;
    QSet<BaseInstance*> m_watched;
    QHash<QString, QPointer<LogModel>> m_logs;
};
