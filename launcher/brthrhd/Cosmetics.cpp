// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  Cosmetics
 */

#include "Cosmetics.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>

#include "Application.h"
#include "FileSystem.h"
#include "brthrhd/Platinum.h"
#include "InstanceList.h"
#include "launch/LaunchTask.h"
#include "minecraft/MinecraftInstance.h"
#include "party/PartyClient.h"
#include "party/PartyTypes.h"
#include "settings/SettingsObject.h"

namespace Cosmetics {

namespace {

const char* kJarName = "brthrhd-cosmetics.jar";

QString tr(const char* text)
{
    return QCoreApplication::translate("Cosmetics", text);
}

const char* settingFor(Slot slot)
{
    switch (slot) {
        case Slot::Cape:
            return "CosmeticCape";
        case Slot::Head:
            return "CosmeticHead";
        case Slot::Back:
            return "CosmeticBack";
    }
    return "CosmeticCape";
}

/** "26.1.2" -> {26, 1}; "1.21.11" -> {1, 21}, patch in third */
QList<int> versionParts(const QString& version)
{
    QList<int> out;
    for (const auto& part : version.split('.')) {
        bool ok = false;
        const int n = part.toInt(&ok);
        if (!ok)
            break;
        out << n;
    }
    return out;
}

}  // namespace

QJsonObject Selection::toJson() const
{
    return QJsonObject{ { "cape", cape }, { "head", head }, { "back", back } };
}

QString& Selection::operator[](Slot slot)
{
    return slot == Slot::Cape ? cape : slot == Slot::Head ? head : back;
}

QString Selection::operator[](Slot slot) const
{
    return slot == Slot::Cape ? cape : slot == Slot::Head ? head : back;
}

const QJsonObject& spec()
{
    static const QJsonObject s_spec = [] {
        QFile f(":/brthrhd/cosmetics/wearables.json");
        if (!f.open(QIODevice::ReadOnly))
            return QJsonObject();
        return QJsonDocument::fromJson(f.readAll()).object();
    }();
    return s_spec;
}

const QList<Item>& catalogue()
{
    static const QList<Item> s_items = [] {
        QList<Item> out;
        const auto& s = spec();
        // Qt sorts JSON object keys, so the display order comes from the "order" lists
        const auto order = s.value("order").toObject();
        auto ordered = [&order](const QString& group) {
            QStringList keys;
            for (const auto& v : order.value(group).toArray())
                keys << v.toString();
            return keys;
        };
        for (const auto& id : ordered("capes"))
            out << Item{ Slot::Cape, id, s.value("capes").toObject().value(id).toString(id) };
        for (const auto& id : ordered("head"))
            out << Item{ Slot::Head, id, s.value("head").toObject().value(id).toObject().value("name").toString(id) };
        for (const auto& id : ordered("back"))
            out << Item{ Slot::Back, id, s.value("back").toObject().value(id).toObject().value("name").toString(id) };
        return out;
    }();
    return s_items;
}

QList<Item> items(Slot slot)
{
    QList<Item> out;
    for (const auto& i : catalogue())
        if (i.slot == slot)
            out << i;
    return out;
}

QString slotName(Slot slot)
{
    switch (slot) {
        case Slot::Cape:
            return tr("Capes");
        case Slot::Head:
            return tr("Hats");
        case Slot::Back:
            return tr("Back");
    }
    return {};
}

bool isLocked(const Item& item)
{
    if (item.slot != Slot::Cape)
        return false;
    if (item.id == "tungsten")
        return Platinum::tier() < Platinum::Tier::Tungsten;
    if (item.id == "platinum")
        return Platinum::tier() < Platinum::Tier::Platinum;
    return false;
}

QString lockReason(const Item& item)
{
    if (item.id == "tungsten")
        return tr("Comes with the Tungsten edition (Special Access Protocols)");
    if (item.id == "platinum")
        return tr("Comes with the Platinum edition (Special Access Protocols)");
    return {};
}

Selection current()
{
    auto s = APPLICATION->settings();
    Selection sel;
    for (auto slot : { Slot::Cape, Slot::Head, Slot::Back }) {
        const QString id = s->get(settingFor(slot)).toString();
        // only known, unlocked items count (an edition can be switched off again)
        for (const auto& item : catalogue())
            if (item.slot == slot && item.id == id && !isLocked(item))
                sel[slot] = id;
    }
    return sel;
}

void setCurrent(const Selection& selection)
{
    auto s = APPLICATION->settings();
    for (auto slot : { Slot::Cape, Slot::Head, Slot::Back })
        s->set(settingFor(slot), selection[slot]);
    if (auto party = APPLICATION->party())
        party->pushCosmetics();
    // a running game picks the change up within a couple of seconds
    refreshRunningGames();
}

bool inGameEnabled()
{
    return APPLICATION->settings()->get("CosmeticsInGame").toBool();
}

QString modJarFor(const QString& mcVersion)
{
    const auto v = versionParts(mcVersion);
    if (v.size() >= 3 && v[0] == 1 && v[1] == 21 && v[2] == 11)
        return ":/brthrhd/cosmetics/mods/brthrhd-cosmetics-mc1.21.11.jar";
    if (v.size() >= 2 && v[0] == 26 && v[1] >= 1 && v[1] <= 4)
        return ":/brthrhd/cosmetics/mods/brthrhd-cosmetics-mc26.jar";
    return {};
}

QString supportedVersionsText()
{
    return tr("Minecraft 1.21.11 and 26.1–26.4 with Fabric or Quilt");
}

static void writeConfig(MinecraftInstance* instance)
{
    // the mod reads this at start-up and re-reads it whenever it changes
    QJsonObject config{
        { "enabled", true },
        { "show_others", APPLICATION->settings()->get("CosmeticsShowOthers").toBool() },
        { "server", PartyClient::configuredUrl().toString(QUrl::StripTrailingSlash) },
        { "self", current().toJson() },
    };
    const QString configDir = FS::PathCombine(instance->gameRoot(), "config");
    QDir().mkpath(configDir);
    QSaveFile cfg(FS::PathCombine(configDir, "brthrhd-cosmetics.json"));
    if (cfg.open(QIODevice::WriteOnly)) {
        cfg.write(QJsonDocument(config).toJson(QJsonDocument::Indented));
        cfg.commit();
    }
}

void refreshRunningGames()
{
    auto list = APPLICATION->instances();
    for (int i = 0; i < list->count(); i++) {
        auto mc = dynamic_cast<MinecraftInstance*>(list->at(i));
        if (mc && mc->isRunning() && QFileInfo::exists(FS::PathCombine(mc->modsRoot(), kJarName)))
            writeConfig(mc);
    }
}

QString prepareInstance(MinecraftInstance* instance)
{
    if (!instance)
        return {};
    const auto info = PartyInstanceInfo::fromInstance(instance);
    const QString loader = info.loader.toLower();
    const bool fabricLike = loader.contains("fabric") || loader.contains("quilt");
    const QString modsDir = instance->modsRoot();
    const QString jarPath = FS::PathCombine(modsDir, kJarName);
    const QString resource = fabricLike ? modJarFor(info.mcVersion) : QString();

    // someone who disabled the mod in the mod list keeps it that way
    if (QFileInfo::exists(jarPath + ".disabled"))
        return QObject::tr("BRTHRHD Cosmetics is disabled in this instance's mod list.");

    if (!inGameEnabled() || resource.isEmpty()) {
        if (QFileInfo::exists(jarPath))
            QFile::remove(jarPath);
        if (!fabricLike)
            return {};
        return inGameEnabled() ? QObject::tr("BRTHRHD Cosmetics: not available for Minecraft %1 yet (%2).").arg(info.mcVersion, supportedVersionsText())
                               : QString();
    }

    QFile res(resource);
    if (!res.open(QIODevice::ReadOnly))
        return QObject::tr("BRTHRHD Cosmetics: the bundled mod is missing from this build.");
    const QByteArray jar = res.readAll();
    QFile existing(jarPath);
    const bool same = existing.open(QIODevice::ReadOnly) && existing.readAll() == jar;
    existing.close();
    if (!same) {
        QDir().mkpath(modsDir);
        QSaveFile out(jarPath);
        if (!out.open(QIODevice::WriteOnly) || out.write(jar) != jar.size() || !out.commit())
            return QObject::tr("BRTHRHD Cosmetics: couldn't write %1").arg(jarPath);
    }

    writeConfig(instance);
    const auto sel = current();
    QStringList worn;
    for (auto slot : { Slot::Cape, Slot::Head, Slot::Back })
        for (const auto& item : catalogue())
            if (item.slot == slot && item.id == sel[slot])
                worn << item.name;
    return same ? QObject::tr("BRTHRHD Cosmetics is up to date. Wearing: %1").arg(worn.isEmpty() ? QObject::tr("nothing") : worn.join(", "))
                : QObject::tr("Added BRTHRHD Cosmetics to the mods folder. Wearing: %1")
                      .arg(worn.isEmpty() ? QObject::tr("nothing") : worn.join(", "));
}

}  // namespace Cosmetics

void InstallCosmetics::executeTask()
{
    const QString line = Cosmetics::prepareInstance(m_instance);
    if (!line.isEmpty())
        emit logLine(line, MessageLevel::Launcher);
    emitSucceeded();
}
