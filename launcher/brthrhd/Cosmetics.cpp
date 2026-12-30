// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  Cosmetics
 */

#include "Cosmetics.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QJsonObject>
#include <QFile>
#include <QBuffer>
#include <QCryptographicHash>
#include <QDirIterator>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>

#include "Application.h"
#include "FileSystem.h"
#include "GameKeys.h"
#include "InstanceList.h"
#include "launch/LaunchTask.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/auth/AccountList.h"
#include "minecraft/auth/MinecraftAccount.h"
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
        case Slot::Arms:
            return "CosmeticArms";
        case Slot::Legs:
            return "CosmeticLegs";
        case Slot::Neural:
            return "CosmeticNeural";
    }
    return "CosmeticCape";
}

/** What a slot is called in everything that's written down: the mod's config, the server, loadout.json. */
QString keyFor(Slot slot)
{
    switch (slot) {
        case Slot::Cape:
            return "cape";
        case Slot::Head:
            return "head";
        case Slot::Back:
            return "back";
        case Slot::Arms:
            return "arms";
        case Slot::Legs:
            return "legs";
        case Slot::Neural:
            return "neural";
    }
    return {};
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
    QJsonObject out;
    for (auto slot : kSlots)
        out.insert(keyFor(slot), (*this)[slot]);
    return out;
}

QString& Selection::operator[](Slot slot)
{
    switch (slot) {
        case Slot::Head:
            return head;
        case Slot::Back:
            return back;
        case Slot::Arms:
            return arms;
        case Slot::Legs:
            return legs;
        case Slot::Neural:
            return neural;
        default:
            return cape;
    }
}

QString Selection::operator[](Slot slot) const
{
    return const_cast<Selection&>(*this)[slot];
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
        for (const auto& [slot, group] : { std::pair{ Slot::Head, "head" }, std::pair{ Slot::Back, "back" }, std::pair{ Slot::Arms, "arms" },
                                           std::pair{ Slot::Legs, "legs" }, std::pair{ Slot::Neural, "neural" } })
            for (const auto& id : ordered(group))
                out << Item{ slot, id, s.value(group).toObject().value(id).toObject().value("name").toString(id) };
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
        case Slot::Arms:
            return tr("Arms");
        case Slot::Legs:
            return tr("Legs");
        case Slot::Neural:
            return tr("Neural");
    }
    return {};
}

Selection current()
{
    auto s = APPLICATION->settings();
    Selection sel;
    for (auto slot : kSlots) {
        const QString id = s->get(settingFor(slot)).toString();
        if (slot == Slot::Cape && isCustomCape(id)) {
            if (QFileInfo::exists(customCapeFile(id)))
                sel.cape = id;
            continue;
        }
        // only known items count (a removed cosmetic drops out)
        for (const auto& item : catalogue())
            if (item.slot == slot && item.id == id)
                sel[slot] = id;
    }
    return sel;
}

void setCurrent(const Selection& selection)
{
    auto s = APPLICATION->settings();
    for (auto slot : kSlots)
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

bool isCustomCape(const QString& id)
{
    static const QRegularExpression re("^c_[0-9a-f]{24}$");
    return re.match(id).hasMatch();
}

static QString customCapesDir()
{
    return FS::PathCombine(APPLICATION->dataRoot(), "cosmetics", "capes");
}

QString customCapeFile(const QString& id)
{
    return isCustomCape(id) ? FS::PathCombine(customCapesDir(), id + ".png") : QString();
}

QStringList customCapes()
{
    QDir dir(customCapesDir());
    QStringList out;
    for (const auto& fi : dir.entryInfoList({ "c_*.png" }, QDir::Files, QDir::Time)) {
        const QString id = fi.completeBaseName();
        if (isCustomCape(id))
            out << id;
    }
    return out;
}

QString saveCustomCape(const QImage& source)
{
    if (source.isNull() || source.width() != source.height() * 2 || source.width() < 64 || source.width() > kMaxCapeWidth)
        return {};
    // capes are drawn opaque: transparent pixels show as black in game anyway
    QImage image = source.convertToFormat(QImage::Format_ARGB32);
    QByteArray png;
    QBuffer buffer(&png);
    buffer.open(QIODevice::WriteOnly);
    if (!image.save(&buffer, "PNG") || png.size() > kMaxCapeBytes)
        return {};
    const QString id = "c_" + QString::fromLatin1(QCryptographicHash::hash(png, QCryptographicHash::Sha256).toHex().left(24));
    QDir().mkpath(customCapesDir());
    QSaveFile out(customCapeFile(id));
    if (!out.open(QIODevice::WriteOnly) || out.write(png) != png.size() || !out.commit())
        return {};
    return id;
}

void deleteCustomCape(const QString& id)
{
    if (!isCustomCape(id))
        return;
    QFile::remove(customCapeFile(id));
    auto sel = current();
    if (sel.cape == id) {
        sel.cape.clear();
        setCurrent(sel);
    }
}

static QString remoteCapeFile(const QString& id)
{
    return FS::PathCombine(APPLICATION->dataRoot(), "cosmetics", "others", id + ".png");
}

QString capeTexturePath(const QString& id)
{
    if (!isCustomCape(id))
        return ":/brthrhd/cosmetics/textures/cape/" + id + ".png";
    const QString own = customCapeFile(id);
    return QFileInfo::exists(own) ? own : remoteCapeFile(id);
}

bool saveRemoteCape(const QString& id, const QByteArray& png)
{
    if (!isCustomCape(id) || png.size() > kMaxCapeBytes || !png.startsWith("\x89PNG"))
        return false;
    QImage img;
    if (!img.loadFromData(png, "PNG") || img.width() != img.height() * 2 || img.width() < 64 || img.width() > kMaxCapeWidth)
        return false;
    QDir().mkpath(QFileInfo(remoteCapeFile(id)).absolutePath());
    QSaveFile out(remoteCapeFile(id));
    return out.open(QIODevice::WriteOnly) && out.write(png) == png.size() && out.commit();
}

QJsonObject lastGameStatus(MinecraftInstance* instance)
{
    if (!instance)
        return {};
    QFile f(FS::PathCombine(instance->gameRoot(), "config", "brthrhd-cosmetics-status.json"));
    if (!f.open(QIODevice::ReadOnly))
        return {};
    return QJsonDocument::fromJson(f.readAll()).object();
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

static QString gameTicketFile()
{
    return FS::PathCombine(APPLICATION->dataRoot(), "cosmetics", "game-ticket");
}

void setGameTicket(const QString& ticket)
{
    if (ticket.isEmpty()) {
        QFile::remove(gameTicketFile());
        return;
    }
    QDir().mkpath(QFileInfo(gameTicketFile()).absolutePath());
    QSaveFile out(gameTicketFile());
    if (!out.open(QIODevice::WriteOnly))
        return;
    out.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    out.write(ticket.toLatin1());
    out.commit();
}

static QString accountKey(const QString& uuid)
{
    return QString(uuid).remove('-').toLower();
}

/** Both as they are kept: the badge, then the colours if there are any. */
static QStringList ownNameparts()
{
    const auto account = APPLICATION->accounts()->defaultAccount();
    if (!account)
        return {};
    const auto all = QJsonDocument::fromJson(APPLICATION->settings()->get("BadgeOfAccounts").toString().toUtf8()).object();
    return all.value(accountKey(account->profileId())).toString().split(' ');
}

QString ownBadge()
{
    return ownNameparts().value(0);
}

QString ownNametag()
{
    return ownNameparts().value(1);
}

void setOwnBadge(const QString& accountUuid, const QString& badge, const QString& nametag)
{
    const QString kept = badge.isEmpty() || nametag.isEmpty() ? badge : badge + ' ' + nametag;
    auto settings = APPLICATION->settings();
    auto all = QJsonDocument::fromJson(settings->get("BadgeOfAccounts").toString().toUtf8()).object();
    const QString key = accountKey(accountUuid);
    if (key.isEmpty() || all.value(key).toString() == kept)
        return;
    if (kept.isEmpty())
        all.remove(key);
    else
        all.insert(key, kept);
    settings->set("BadgeOfAccounts", QString::fromUtf8(QJsonDocument(all).toJson(QJsonDocument::Compact)));
    refreshRunningGames();
}

static void writeConfig(MinecraftInstance* instance)
{
    // the mod reads this at start-up and re-reads it whenever it changes
    QJsonObject config{
        { "enabled", true },
        { "show_others", APPLICATION->settings()->get("CosmeticsShowOthers").toBool() },
        { "show_badges", APPLICATION->settings()->get("BadgesShow").toBool() },
        { "badge", ownBadge() },
        { "nametag", ownNametag() },
        { "sprint_smear", APPLICATION->settings()->get("CosmeticsSprintSmear").toBool() },
        { "smear_style", APPLICATION->settings()->get("CosmeticsSmearStyle").toString() },
        { "smear_fast_only", APPLICATION->settings()->get("CosmeticsSmearFastOnly").toBool() },
        { "server", PartyClient::configuredUrl().toString(QUrl::StripTrailingSlash) },
        { "self", current().toJson() },
        { "quickhack", QJsonObject{ { "key", APPLICATION->settings()->get("CosmeticsHackKey").toString() },
                                    { "seconds", APPLICATION->settings()->get("CosmeticsHackSeconds").toInt() },
                                    { "allow", APPLICATION->settings()->get("CosmeticsAllowHacks").toBool() },
                                    { "readout", APPLICATION->settings()->get("CosmeticsHackReadout").toBool() },
                                    { "sound", APPLICATION->settings()->get("CosmeticsHackSound").toBool() } } },
        { "ticket_file", QDir::toNativeSeparators(QFileInfo(gameTicketFile()).absoluteFilePath()) },
    };
    if (isCustomCape(current().cape))
        config.insert("self_cape_file", QDir::toNativeSeparators(customCapeFile(current().cape)));
    // your drawn and imported capes, named as in the launcher's Cosmetics tab, so they can be picked in game too
    QJsonArray own;
    int n = 0;
    for (const auto& id : customCapes())
        own.append(QJsonObject{ { "id", id }, { "name", QObject::tr("Your cape %1").arg(++n) }, { "file", QDir::toNativeSeparators(customCapeFile(id)) } });
    config.insert("custom_capes", own);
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

bool collectInGameChanges()
{
    bool changed = false;
    auto list = APPLICATION->instances();
    for (int i = 0; i < list->count(); i++) {
        auto mc = dynamic_cast<MinecraftInstance*>(list->at(i));
        if (!mc || !mc->isRunning())
            continue;
        const QString path = FS::PathCombine(mc->gameRoot(), "config", "brthrhd-cosmetics-ingame.json");
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly))
            continue;
        const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
        f.close();
        QFile::remove(path);
        if (o.isEmpty())
            continue;
        auto settings = APPLICATION->settings();
        const QJsonObject self = o.value("self").toObject();
        Selection sel = current();
        for (auto slot : kSlots) {
            const QString key = keyFor(slot);
            if (!self.contains(key))
                continue;
            const QString id = self.value(key).toString();
            bool known = id.isEmpty() || (slot == Slot::Cape && isCustomCape(id) && customCapes().contains(id));
            for (const auto& item : catalogue())
                known = known || (item.slot == slot && item.id == id);
            if (known)
                sel[slot] = id;
        }
        if (!(sel == current())) {
            setCurrent(sel);
            changed = true;
        }
        auto setBool = [&](const char* key, const char* setting) {
            if (o.contains(key) && settings->get(setting).toBool() != o.value(key).toBool()) {
                settings->set(setting, o.value(key).toBool());
                changed = true;
            }
        };
        setBool("show_others", "CosmeticsShowOthers");
        setBool("sprint_smear", "CosmeticsSprintSmear");
        setBool("smear_fast_only", "CosmeticsSmearFastOnly");
        const QString style = o.value("smear_style").toString();
        if ((style == "classic" || style == "surge") && settings->get("CosmeticsSmearStyle").toString() != style) {
            settings->set("CosmeticsSmearStyle", style);
            changed = true;
        }
        const QJsonObject hack = o.value("quickhack").toObject();
        const QString key = hack.value("key").toString();
        if (GameKeys::isValid(key) && settings->get("CosmeticsHackKey").toString() != key) {
            settings->set("CosmeticsHackKey", key);
            changed = true;
        }
        const int seconds = hack.value("seconds").toInt();
        if (seconds >= 1 && seconds <= 10 && settings->get("CosmeticsHackSeconds").toInt() != seconds) {
            settings->set("CosmeticsHackSeconds", seconds);
            changed = true;
        }
        if (hack.contains("sound") && settings->get("CosmeticsHackSound").toBool() != hack.value("sound").toBool()) {
            settings->set("CosmeticsHackSound", hack.value("sound").toBool());
            changed = true;
        }
        if (hack.contains("readout") && settings->get("CosmeticsHackReadout").toBool() != hack.value("readout").toBool()) {
            settings->set("CosmeticsHackReadout", hack.value("readout").toBool());
            changed = true;
        }
        if (hack.contains("allow") && settings->get("CosmeticsAllowHacks").toBool() != hack.value("allow").toBool()) {
            settings->set("CosmeticsAllowHacks", hack.value("allow").toBool());
            changed = true;
        }
    }
    if (changed)
        refreshRunningGames();
    return changed;
}

int deliverToGames(qint64 id, const QString& from, const QString& text)
{
    int delivered = 0;
    auto list = APPLICATION->instances();
    for (int i = 0; i < list->count(); i++) {
        auto mc = dynamic_cast<MinecraftInstance*>(list->at(i));
        if (!mc || !mc->isRunning() || !QFileInfo::exists(FS::PathCombine(mc->modsRoot(), kJarName)))
            continue;
        const QString path = FS::PathCombine(mc->gameRoot(), "config", "brthrhd-messages.json");
        QJsonArray messages;
        QFile in(path);
        if (in.open(QIODevice::ReadOnly))
            messages = QJsonDocument::fromJson(in.readAll()).object().value("messages").toArray();
        in.close();
        messages.append(QJsonObject{ { "id", id }, { "from", from }, { "text", text.left(500) }, { "at", QDateTime::currentMSecsSinceEpoch() } });
        while (messages.size() > 20)
            messages.removeFirst();
        QDir().mkpath(FS::PathCombine(mc->gameRoot(), "config"));
        QSaveFile out(path);
        if (out.open(QIODevice::WriteOnly)) {
            out.write(QJsonDocument(QJsonObject{ { "messages", messages } }).toJson(QJsonDocument::Compact));
            if (out.commit())
                delivered++;
        }
    }
    return delivered;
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
    if (isCustomCape(sel.cape))
        worn << QObject::tr("your own cape");
    for (auto slot : kSlots)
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
