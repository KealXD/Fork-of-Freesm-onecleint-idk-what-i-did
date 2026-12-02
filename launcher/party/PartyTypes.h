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

#include <QDateTime>
#include <QJsonObject>
#include <QJsonValue>
#include <QList>
#include <QString>

class BaseInstance;

/** What a player is playing: enough to find a matching instance on another computer. */
struct PartyInstanceInfo {
    QString name;
    QString mcVersion;
    QString loader;

    bool isEmpty() const { return name.isEmpty() && mcVersion.isEmpty(); }
    QString versionLine() const;  // "1.21.1 Fabric"
    QString describe() const;     // "My Pack (1.21.1 Fabric)"
    QJsonObject toJson() const;
    static PartyInstanceInfo fromJson(const QJsonValue& value);
    static PartyInstanceInfo fromInstance(BaseInstance* instance);
};

struct PartyStatus {
    bool online = false;
    QString state;  // online, launching, playing, away
    PartyInstanceInfo instance;
    QString server;     // only present when the player shares it with us
    QString worldName;  // non-empty when we may join their hosted world
    qint64 since = 0;

    bool isPlaying() const { return online && (state == "playing" || state == "launching"); }
    bool canJoinServer() const { return online && !server.isEmpty(); }
    bool canJoinWorld() const { return online && !worldName.isEmpty(); }
    QString describe() const;
    static PartyStatus fromJson(bool online, const QJsonValue& value);
};

struct PartyPerson {
    QString id;  // "<provider>:<uuid>"
    QString provider;
    QString uuid;
    QString name;
    QString skinUrl;
    bool slim = false;
    bool verified = false;
    bool leader = false;
    bool ready = false;
    PartyStatus status;

    bool isValid() const { return !id.isEmpty(); }
    QString providerLabel() const;
    static PartyPerson fromJson(const QJsonValue& value);
};

struct PartyInfo {
    QString id;
    QString code;
    QString leaderId;
    bool open = false;
    int maxSize = 8;
    PartyInstanceInfo targetInstance;
    QString targetServer;
    QList<PartyPerson> members;

    bool isValid() const { return !id.isEmpty(); }
    const PartyPerson* member(const QString& personId) const;
    const PartyPerson* leader() const { return member(leaderId); }
    static PartyInfo fromJson(const QJsonValue& value);
};

struct PartyInvite {
    QString id;
    PartyPerson from;
    QString code;
    int members = 0;
    qint64 timestamp = 0;

    static PartyInvite fromJson(const QJsonValue& value);
};

struct PartyChatMessage {
    PartyPerson from;
    QString text;
    QDateTime time;
    bool system = false;
};

struct PartyLaunchRequest {
    PartyPerson by;
    PartyInstanceInfo instance;
    QString server;
    QString worldHostId;
    QString worldName;
};

Q_DECLARE_METATYPE(PartyPerson)
Q_DECLARE_METATYPE(PartyChatMessage)
Q_DECLARE_METATYPE(PartyLaunchRequest)
