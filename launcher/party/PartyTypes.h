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

/**
 * Where a player is, OneClient style: the location kind ("launcher", "launching", "menu", "singleplayer",
 * "server", "hosted_world") plus what to show for it.
 */
struct PartyStatus {
    bool online = false;
    QString kind;
    QString display;    // e.g. the server's name
    QString server;     // only present when the player shares it
    QString worldName;  // non-empty while they share a world we may join
    PartyInstanceInfo instance;

    bool isPlaying() const { return online && kind != "launcher" && !kind.isEmpty(); }
    bool canJoinServer() const { return online && !server.isEmpty(); }
    bool canJoinWorld() const { return online && !worldName.isEmpty(); }
    /** "Playing on Hypixel", "In the menus", "Offline"... */
    QString describe() const;
    static PartyStatus fromJson(bool online, const QJsonValue& state);
};

struct PartyPerson {
    QString id;  // "<provider>:<uuid>"
    QString provider;
    QString uuid;
    QString name;
    QString skinUrl;
    bool slim = false;
    bool verified = false;
    PartyStatus status;
    QDateTime joinedAt;  // party members only
    int unread = 0;      // friends only: messages from them we haven't read

    bool isValid() const { return !id.isEmpty(); }
    QString providerLabel() const;
    /** A player object from the server ({id, name, online, state, ...}). */
    static PartyPerson fromJson(const QJsonValue& value);
    /** A party member object ({player, name, joined_at, online, state, ...}). */
    static PartyPerson fromMemberJson(const QJsonValue& value);
};

struct PartyInfo {
    QString id;
    QString leaderId;
    QString invitePolicy = QStringLiteral("members");  // "members" or "leader"
    int maxSize = 8;
    QList<PartyPerson> members;

    bool isValid() const { return !id.isEmpty(); }
    bool isFull() const { return members.size() >= maxSize; }
    int onlineCount() const;
    bool canInvite(const QString& personId) const { return invitePolicy != "leader" || personId == leaderId; }
    const PartyPerson* member(const QString& personId) const;
    const PartyPerson* leader() const { return member(leaderId); }
    static PartyInfo fromJson(const QJsonValue& value);
};

struct PartyInvite {
    QString id;
    QString partyId;
    PartyPerson sender;
    PartyPerson recipient;
    QString status;  // pending, accepted, declined, cancelled, expired
    QDateTime created;
    QDateTime expires;
    int partySize = 0;
    int maxSize = 8;

    static PartyInvite fromJson(const QJsonValue& value);
};

struct PartyChatMessage {
    PartyPerson from;
    QString text;
    QDateTime time;
    bool system = false;
};

/** A private message between two friends. */
struct FriendMessage {
    qint64 id = 0;
    QString from;  // player ids
    QString to;
    QString text;
    QDateTime time;

    static FriendMessage fromJson(const QJsonValue& value);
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
Q_DECLARE_METATYPE(FriendMessage)
Q_DECLARE_METATYPE(PartyLaunchRequest)
