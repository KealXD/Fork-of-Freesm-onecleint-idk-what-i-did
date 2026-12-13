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

#include "PartyTypes.h"

#include <QCoreApplication>
#include <QFile>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>

#include "BaseInstance.h"
#include "FileSystem.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/PackProfile.h"
#include "modplatform/ModIndex.h"

namespace {
QString tr(const char* text)
{
    return QCoreApplication::translate("Party", text);
}
}  // namespace

QString PartyInstanceInfo::versionLine() const
{
    QStringList parts;
    if (!mcVersion.isEmpty())
        parts << mcVersion;
    if (!loader.isEmpty())
        parts << loader;
    return parts.join(' ');
}

QString PartyInstanceInfo::describe() const
{
    auto version = versionLine();
    if (name.isEmpty())
        return version;
    if (version.isEmpty())
        return name;
    return QString("%1 (%2)").arg(name, version);
}

QJsonObject PartyInstanceInfo::toJson() const
{
    return QJsonObject{ { "name", name }, { "mc_version", mcVersion }, { "loader", loader } };
}

PartyInstanceInfo PartyInstanceInfo::fromJson(const QJsonValue& value)
{
    PartyInstanceInfo info;
    auto obj = value.toObject();
    info.name = obj.value("name").toString();
    info.mcVersion = obj.value("mc_version").toString();
    info.loader = obj.value("loader").toString();
    return info;
}

namespace {
QString loaderDisplayName(const QString& id)
{
    static const QHash<QString, QString> names = {
        { "fabric", "Fabric" },
        { "quilt", "Quilt" },
        { "forge", "Forge" },
        { "neoforge", "NeoForge" },
        { "liteloader", "LiteLoader" },
        // component uids, as found in mmc-pack.json
        { "net.fabricmc.fabric-loader", "Fabric" },
        { "org.quiltmc.quilt-loader", "Quilt" },
        { "net.minecraftforge", "Forge" },
        { "net.neoforged", "NeoForge" },
        { "com.mumfrey.liteloader", "LiteLoader" },
    };
    return names.value(id.toLower());
}

/** Reads versions straight from mmc-pack.json: cheap, and never triggers metadata downloads. */
void readPackFile(BaseInstance* instance, PartyInstanceInfo& info)
{
    QFile file(FS::PathCombine(instance->instanceRoot(), "mmc-pack.json"));
    if (!file.open(QIODevice::ReadOnly))
        return;
    const auto components = QJsonDocument::fromJson(file.readAll()).object().value("components").toArray();
    for (const auto& value : components) {
        const auto component = value.toObject();
        const auto uid = component.value("uid").toString();
        auto version = component.value("cachedVersion").toString();
        if (version.isEmpty())
            version = component.value("version").toString();
        if (uid == "net.minecraft") {
            if (info.mcVersion.isEmpty())
                info.mcVersion = version;
        } else if (info.loader.isEmpty()) {
            info.loader = loaderDisplayName(uid);
        }
    }
}
}  // namespace

PartyInstanceInfo PartyInstanceInfo::fromInstance(BaseInstance* instance)
{
    PartyInstanceInfo info;
    if (!instance)
        return info;
    info.name = instance->name();
    if (auto mc = dynamic_cast<MinecraftInstance*>(instance)) {
        // use the loaded component list when there is one (it reflects unsaved edits too)...
        if (auto profile = mc->getPackProfile()) {
            info.mcVersion = profile->getComponentVersion("net.minecraft");
            if (!info.mcVersion.isEmpty()) {
                const auto loaders = profile->getModLoadersList();
                if (!loaders.isEmpty())
                    info.loader = loaderDisplayName(ModPlatform::getModLoaderAsString(loaders.first()));
            }
        }
        // ...otherwise read the pack file: reloading profiles here could start metadata downloads for every instance
        if (info.mcVersion.isEmpty())
            readPackFile(instance, info);
    }
    return info;
}

QString PartyStatus::describe() const
{
    if (!online)
        return tr("Offline");
    QString text;
    if (kind == "server") {
        const auto where = !display.isEmpty() ? display : server;
        text = where.isEmpty() ? tr("Playing on a server") : tr("Playing on %1").arg(where);
    } else if (kind == "hosted_world") {
        text = worldName.isEmpty() ? tr("Hosting a world") : tr("Hosting \"%1\"").arg(worldName);
    } else if (kind == "singleplayer") {
        text = tr("Playing singleplayer");
    } else if (kind == "launching") {
        text = tr("Starting the game");
    } else if (kind == "menu") {
        text = tr("In the menus");
    } else {
        return tr("Online");
    }
    if (!instance.isEmpty())
        text += " · " + instance.describe();
    return text;
}

PartyStatus PartyStatus::fromJson(bool isOnline, const QJsonValue& value)
{
    PartyStatus status;
    status.online = isOnline;
    if (!isOnline || !value.isObject())
        return status;
    const auto obj = value.toObject();
    const auto location = obj.value("location").toObject();
    status.kind = location.value("kind").toString();
    status.display = location.value("display").toString();
    status.server = location.value("server").toString();
    status.instance = PartyInstanceInfo::fromJson(obj.value("instance"));
    status.worldName = obj.value("world").toObject().value("name").toString();
    return status;
}

QString PartyPerson::providerLabel() const
{
    if (provider == "elyby")
        return QStringLiteral("Ely.by");
    if (provider == "msa")
        return QStringLiteral("Microsoft");
    if (provider == "offline")
        return tr("Offline");
    return provider;
}

PartyPerson PartyPerson::fromJson(const QJsonValue& value)
{
    PartyPerson p;
    const auto obj = value.toObject();
    p.id = obj.value("id").toString();
    p.provider = obj.value("provider").toString();
    p.uuid = obj.value("uuid").toString();
    p.name = obj.value("name").toString();
    p.skinUrl = obj.value("skin_url").toString();
    p.slim = obj.value("slim").toBool();
    p.verified = obj.value("verified").toBool();
    p.status = PartyStatus::fromJson(obj.value("online").toBool(), obj.value("state"));
    p.unread = obj.value("unread").toInt();
    return p;
}

FriendMessage FriendMessage::fromJson(const QJsonValue& value)
{
    const auto obj = value.toObject();
    FriendMessage m;
    m.id = obj.value("id").toInteger();
    m.from = obj.value("from").toString();
    m.to = obj.value("to").toString();
    m.text = obj.value("text").toString();
    m.time = QDateTime::fromString(obj.value("at").toString(), Qt::ISODateWithMs).toLocalTime();
    if (!m.time.isValid())
        m.time = QDateTime::currentDateTime();
    return m;
}

PartyPerson PartyPerson::fromMemberJson(const QJsonValue& value)
{
    const auto obj = value.toObject();
    auto person = obj;
    person.insert("id", obj.value("player"));
    auto p = fromJson(person);
    p.joinedAt = QDateTime::fromString(obj.value("joined_at").toString(), Qt::ISODateWithMs);
    return p;
}

int PartyInfo::onlineCount() const
{
    int n = 0;
    for (const auto& m : members)
        n += m.status.online ? 1 : 0;
    return n;
}

const PartyPerson* PartyInfo::member(const QString& personId) const
{
    for (const auto& m : members) {
        if (m.id == personId)
            return &m;
    }
    return nullptr;
}

PartyInfo PartyInfo::fromJson(const QJsonValue& value)
{
    PartyInfo info;
    if (!value.isObject())
        return info;
    const auto obj = value.toObject();
    info.id = obj.value("id").toString();
    info.leaderId = obj.value("leader").toString();
    info.invitePolicy = obj.value("settings").toObject().value("invite_policy").toString("members");
    info.maxSize = obj.value("max_size").toInt(8);
    for (const auto& m : obj.value("members").toArray())
        info.members.append(PartyPerson::fromMemberJson(m));
    return info;
}

PartyInvite PartyInvite::fromJson(const QJsonValue& value)
{
    PartyInvite inv;
    const auto obj = value.toObject();
    inv.id = obj.value("id").toString();
    inv.partyId = obj.value("party_id").toString();
    inv.sender = PartyPerson::fromJson(obj.value("sender_player"));
    if (inv.sender.id.isEmpty())
        inv.sender.id = obj.value("sender").toString();
    inv.recipient = PartyPerson::fromJson(obj.value("recipient_player"));
    if (inv.recipient.id.isEmpty())
        inv.recipient.id = obj.value("recipient").toString();
    inv.status = obj.value("status").toString();
    inv.created = QDateTime::fromString(obj.value("created_at").toString(), Qt::ISODateWithMs);
    inv.expires = QDateTime::fromString(obj.value("expires_at").toString(), Qt::ISODateWithMs);
    inv.partySize = obj.value("party_size").toInt();
    inv.maxSize = obj.value("max_size").toInt(8);
    return inv;
}
