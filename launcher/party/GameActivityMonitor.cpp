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

#include "GameActivityMonitor.h"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

#include "Application.h"
#include "BaseInstance.h"
#include "InstanceList.h"
#include "launch/LaunchTask.h"
#include "launch/LogModel.h"
#include "settings/SettingsObject.h"

namespace {
bool isLoopback(const QString& host)
{
    auto h = host.toLower();
    return h == "localhost" || h == "0.0.0.0" || h == "::1" || h.startsWith("127.");
}
}  // namespace

GameActivityMonitor::GameActivityMonitor(QObject* parent) : QObject(parent)
{
    auto instances = APPLICATION->instances();
    connect(instances, &InstanceList::rowsInserted, this, &GameActivityMonitor::rescanInstances);
    connect(instances, &InstanceList::modelReset, this, &GameActivityMonitor::rescanInstances);
    connect(instances, &InstanceList::dataIsInvalid, this, &GameActivityMonitor::rescanInstances);
    rescanInstances();
}

void GameActivityMonitor::rescanInstances()
{
    auto instances = APPLICATION->instances();
    for (int i = 0; i < instances->count(); i++)
        watchInstance(instances->at(i));
}

void GameActivityMonitor::watchInstance(BaseInstance* instance)
{
    if (!instance || m_watched.contains(instance))
        return;
    m_watched.insert(instance);
    connect(instance, &QObject::destroyed, this, [this, instance] { m_watched.remove(instance); });
    connect(instance, &BaseInstance::launchTaskChanged, this, [this, instance](LaunchTask* task) { onLaunchTaskChanged(instance, task); });
    connect(instance, &BaseInstance::runningStatusChanged, this, [this, instance](bool running) { onRunningChanged(instance, running); });
}

void GameActivityMonitor::onLaunchTaskChanged(BaseInstance* instance, LaunchTask* task)
{
    const auto id = instance->id();
    if (auto old = m_logs.value(id))
        disconnect(old, nullptr, this, nullptr);
    m_logs.remove(id);
    if (!task)
        return;

    auto& activity = m_activities[id];
    activity = Activity{};
    activity.instanceId = id;
    activity.instance = PartyInstanceInfo::fromInstance(instance);
    // the instance already said so, when this task was made
    activity.running = instance->isRunning();

    auto model = task->getLogModel();
    if (!model)
        return;
    LogModel* raw = model.get();
    m_logs.insert(id, raw);
    connect(raw, &QAbstractItemModel::rowsInserted, this, [this, id, raw](const QModelIndex&, int first, int last) {
        for (int row = first; row <= last; row++)
            processLine(id, raw->data(raw->index(row, 0), Qt::DisplayRole).toString());
    });
}

void GameActivityMonitor::onRunningChanged(BaseInstance* instance, bool running)
{
    const auto id = instance->id();
    auto& activity = m_activities[id];
    activity.instanceId = id;
    if (activity.instance.isEmpty())
        activity.instance = PartyInstanceInfo::fromInstance(instance);
    if (running) {
        activity.running = true;
        m_currentId = id;
        emit activityChanged();
        return;
    }
    const bool hadLan = activity.lanPort > 0;
    m_activities.remove(id);
    if (m_currentId == id) {
        m_currentId.clear();
        for (auto it = m_activities.cbegin(); it != m_activities.cend(); ++it) {
            if (it->running) {
                m_currentId = it.key();
                break;
            }
        }
    }
    if (hadLan)
        emit lanWorldClosed(id);
    emit gameStopped(id);
    emit activityChanged();
}

void GameActivityMonitor::setLanPort(Activity& activity, int port)
{
    if (activity.lanPort == port)
        return;
    const bool wasOpen = activity.lanPort > 0;
    activity.lanPort = port;
    if (port > 0)
        emit lanWorldOpened(activity.instanceId, port);
    else if (wasOpen)
        emit lanWorldClosed(activity.instanceId);
}

GameActivityMonitor::LogEvent GameActivityMonitor::parseLogLine(const QString& line)
{
    // "[Render thread/INFO]: Connecting to mc.example.net, 25565" (all versions since ~1.7)
    static const QRegularExpression connectingRe(QStringLiteral("Connecting to ([^\\s,]+), ?(\\d{1,5})\\s*$"));
    // integrated server opened to LAN: 1.13+ "Started serving on 51234", older "Started on 51234". The game logs this from
    // the thread that pressed "Open to LAN" (Render thread, "Client thread" before 1.13), some versions from the server
    // thread. Unlike the chat message below it is never translated, so it also works when the game isn't in English.
    static const QRegularExpression serverLanRe(
        QStringLiteral("(?:Server|Render|Client) thread/INFO\\].*: Started (?:serving )?on (\\d{2,5})\\s*$"));
    // ...and the system chat message "Local game hosted on port 51234" (player messages have "<name>" in front)
    static const QRegularExpression chatLanRe(QStringLiteral("\\[CHAT\\] Local game hosted on port (\\d{2,5})"));
    static const QRegularExpression singleplayerRe(QStringLiteral("Starting integrated minecraft server version"));
    static const QRegularExpression stopServerRe(
        QStringLiteral("Server thread/INFO\\].*: (?:Stopping server|Stopping singleplayer server)"));

    LogEvent event;
    // fast path: almost every log line is irrelevant, skip the regexes for them (games can log thousands of lines)
    if (!line.contains(QLatin1String("Connecting to")) && !line.contains(QLatin1String("Started")) &&
        !line.contains(QLatin1String("Starting integrated")) && !line.contains(QLatin1String("Stopping")) &&
        !line.contains(QLatin1String("Local game hosted")))
        return event;
    auto lanPort = [&event](const QRegularExpressionMatch& m) {
        const int port = m.captured(1).toInt();
        if (port > 0 && port < 65536) {
            event.type = LogEvent::LanOpened;
            event.port = port;
        }
    };
    // anything in chat can be typed by other players: only the system LAN message is trusted there
    if (line.contains(QStringLiteral("[CHAT]"))) {
        if (auto m = chatLanRe.match(line); m.hasMatch())
            lanPort(m);
        return event;
    }
    if (auto m = connectingRe.match(line); m.hasMatch()) {
        event.type = LogEvent::ServerJoin;
        event.host = m.captured(1);
        event.port = m.captured(2).toInt();
    } else if (singleplayerRe.match(line).hasMatch()) {
        event.type = LogEvent::Singleplayer;
    } else if (auto m2 = serverLanRe.match(line); m2.hasMatch()) {
        lanPort(m2);
    } else if (stopServerRe.match(line).hasMatch()) {
        event.type = LogEvent::ServerStopped;
    }
    return event;
}

void GameActivityMonitor::processLine(const QString& instanceId, const QString& line)
{
    auto it = m_activities.find(instanceId);
    if (it == m_activities.end())
        return;
    Activity& activity = *it;
    const auto event = parseLogLine(line);
    bool changed = false;

    switch (event.type) {
        case LogEvent::ServerJoin: {
            const bool tunnel = isLoopback(event.host);
            QString address = event.host;
            if (event.port != 25565)
                address += ':' + QString::number(event.port);
            activity.server = tunnel ? QString() : address;
            activity.viaTunnel = tunnel;
            activity.singleplayer = false;
            m_currentId = instanceId;
            changed = true;
            if (!tunnel) {
                rememberServer(address, instanceId);
                emit serverJoined(instanceId, address);
            }
            break;
        }
        case LogEvent::Singleplayer:
            activity.singleplayer = true;
            activity.server.clear();
            activity.viaTunnel = false;
            m_currentId = instanceId;
            changed = true;
            break;
        case LogEvent::LanOpened:
            setLanPort(activity, event.port);
            changed = true;
            break;
        case LogEvent::ServerStopped:
            if (activity.singleplayer || activity.lanPort > 0) {
                activity.singleplayer = false;
                setLanPort(activity, 0);
                changed = true;
            }
            break;
        case LogEvent::None:
            break;
    }

    if (changed)
        emit activityChanged();
}

GameActivityMonitor::Activity GameActivityMonitor::current() const
{
    if (m_currentId.isEmpty())
        return {};
    return m_activities.value(m_currentId);
}

bool GameActivityMonitor::anyRunning() const
{
    for (const auto& a : m_activities) {
        if (a.running)
            return true;
    }
    return false;
}

void GameActivityMonitor::rememberServer(const QString& address, const QString& instanceId)
{
    if (address.trimmed().isEmpty())
        return;
    auto settings = APPLICATION->settings();
    auto doc = QJsonDocument::fromJson(settings->get("LobbyRecentServers").toString().toUtf8());
    QJsonArray list = doc.array();
    QJsonArray out;
    out.append(QJsonObject{
        { "address", address.trimmed() }, { "instanceId", instanceId }, { "lastJoined", QDateTime::currentSecsSinceEpoch() } });
    for (const auto& v : list) {
        auto obj = v.toObject();
        if (obj.value("address").toString().compare(address.trimmed(), Qt::CaseInsensitive) == 0)
            continue;
        out.append(obj);
        if (out.size() >= 12)
            break;
    }
    settings->set("LobbyRecentServers", QString::fromUtf8(QJsonDocument(out).toJson(QJsonDocument::Compact)));
}
