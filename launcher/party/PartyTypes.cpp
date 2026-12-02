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
    return QJsonObject{ { "name", name }, { "mcVersion", mcVersion }, { "loader", loader } };
}

PartyInstanceInfo PartyInstanceInfo::fromJson(const QJsonValue& value)
{
    PartyInstanceInfo info;
    auto obj = value.toObject();
    info.name = obj.value("name").toString();
    info.mcVersion = obj.value("mcVersion").toString();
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
    if (state == "playing" || state == "launching") {
        auto what = instance.isEmpty() ? tr("Minecraft") : instance.describe();
        text = state == "launching" ? tr("Starting %1").arg(what) : tr("Playing %1").arg(what);
        if (!server.isEmpty())
            text += " · " + server;
    } else if (state == "away") {
        text = tr("Away");
    } else {
        text = tr("In the lobby");
    }
    if (!worldName.isEmpty())
        text += " · " + tr("hosting \"%1\"").arg(worldName);
    return text;
}

PartyStatus PartyStatus::fromJson(bool isOnline, const QJsonValue& value)
{
    PartyStatus status;
    status.online = isOnline;
    if (!value.isObject())
        return status;
    auto obj = value.toObject();
    status.state = obj.value("state").toString();
    status.instance = PartyInstanceInfo::fromJson(obj.value("instance"));
    status.server = obj.value("server").toString();
    status.worldName = obj.value("world").toObject().value("name").toString();
    status.since = static_cast<qint64>(obj.value("since").toDouble());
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
    auto obj = value.toObject();
    p.id = obj.value("id").toString();
    p.provider = obj.value("provider").toString();
    p.uuid = obj.value("uuid").toString();
    p.name = obj.value("name").toString();
    p.skinUrl = obj.value("skinUrl").toString();
    p.slim = obj.value("skinModel").toString() == "slim";
    p.verified = obj.value("verified").toBool();
    p.leader = obj.value("leader").toBool();
    p.ready = obj.value("ready").toBool();
    p.status = PartyStatus::fromJson(obj.value("online").toBool(), obj.value("status"));
    return p;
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
    auto obj = value.toObject();
    info.id = obj.value("id").toString();
    info.code = obj.value("code").toString();
    info.leaderId = obj.value("leaderId").toString();
    info.open = obj.value("open").toBool();
    info.maxSize = obj.value("maxSize").toInt(8);
    auto target = obj.value("target").toObject();
    info.targetInstance = PartyInstanceInfo::fromJson(target.value("instance"));
    info.targetServer = target.value("server").toString();
    for (const auto& m : obj.value("members").toArray())
        info.members.append(PartyPerson::fromJson(m));
    return info;
}

PartyInvite PartyInvite::fromJson(const QJsonValue& value)
{
    PartyInvite inv;
    auto obj = value.toObject();
    inv.id = obj.value("id").toString();
    inv.from = PartyPerson::fromJson(obj.value("from"));
    inv.code = obj.value("code").toString();
    inv.members = obj.value("members").toInt();
    inv.timestamp = static_cast<qint64>(obj.value("ts").toDouble());
    return inv;
}
