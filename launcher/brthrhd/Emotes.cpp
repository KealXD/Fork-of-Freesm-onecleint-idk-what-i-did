// SPDX-License-Identifier: GPL-3.0-only
#include "Emotes.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>

#include "FileSystem.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/PackProfile.h"
#include "party/PartyTypes.h"

namespace Emotes {
namespace {
const QString kEmotecraft = QStringLiteral("emotecraft");

const QJsonArray& manifest()
{
    static const QJsonArray s_manifest = [] {
        QFile f(":/brthrhd/emotes/emotes.json");
        return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).array() : QJsonArray();
    }();
    return s_manifest;
}
}  // namespace

QJsonObject entryFor(const QString& mcVersion)
{
    if (!mcVersion.isEmpty())
        for (const auto& e : manifest())
            if (VConfig::satisfies(mcVersion, e.toObject().value("minecraft")))
                return e.toObject();
    return {};
}

QString jarName(const QString& modId)
{
    return "brthrhd-" + QString(modId).replace('_', '-') + ".jar";
}

QByteArray starterConfig()
{
    // emotes that every bundled version has, by the ids in their files, from the top left
    static const char* const emotes[] = {
        "33b912f8-0aa0-45e6-a2d4-9b5677e6f35c",  // waving
        "931b2bda-a25e-4e55-957a-88c46f5e9a7b",  // point
        "3045b335-12ca-4ddb-aca5-0aef450a5e4c",  // here
        "96506a5e-a69c-4a18-9add-d43dfd272fa6",  // clap
        "0de63fbe-2f20-44e0-8969-479b76ceeb6b",  // palm
        "a2969c42-520f-4c5c-a024-a7d0a2b7b4d1",  // crying
        "01a53a42-2fd2-418c-8e46-e4ee1ff9ee6a",  // kazotsky kick
        "ebfb1e69-330a-4970-8bca-f5625c90681a",  // backflip
    };
    QJsonObject page;
    for (int i = 0; i < 8; ++i)
        page.insert(QString::number(i), QLatin1String(emotes[i]));
    // version 4 has the ids; later ones have whole emotes there, and read this one too
    return QJsonDocument(QJsonObject{ { "config_version", 4 }, { "fastmenu", QJsonObject{ { "0", page } } } }).toJson();
}

Plan plan(const QJsonObject& entry, const QList<Installed>& installed, const QString& loaderVersion, bool quilt)
{
    Plan plan;
    QHash<QString, QStringList> there;  // the versions there are of each mod, also of those inside others
    bool quiltedApi = false;
    for (const auto& i : installed) {
        plan.own |= i.jar.own.contains(kEmotecraft);
        const QString name = QFileInfo(i.file).fileName();
        quiltedApi |= name.startsWith("qfapi", Qt::CaseInsensitive) || name.contains("quilted-fabric-api", Qt::CaseInsensitive);
        for (const auto& ids : { i.jar.own, i.jar.nested })
            for (auto it = ids.begin(); it != ids.end(); ++it)
                there[it.key()] << it.value();
    }
    if (plan.own)
        return plan;

    const auto fits = [&there](const QString& id, const QJsonValue& range) {
        for (const auto& version : there.value(id))
            if (VConfig::satisfies(version, range))
                return true;
        return false;
    };
    const auto jars = entry.value("jars").toArray();
    // the libraries first: one that's there and new enough does, an older one makes way (two of them wouldn't start)
    const auto main = jars.first().toObject();
    for (const auto& j : jars) {
        const auto jar = j.toObject();
        const QString id = jar.value("id").toString();
        bool theirs = false;
        for (const auto& i : installed) {
            if (id == kEmotecraft || !i.jar.own.contains(id))
                continue;
            if (VConfig::satisfies(i.jar.own.value(id), main.value("depends").toObject().value(id)))
                theirs = true;
            else
                plan.turnOff << i.file;
        }
        if (theirs)
            continue;
        plan.add << id;
        there[id] << jar.value("version").toString();
        const auto nested = jar.value("nested").toObject();
        for (auto it = nested.begin(); it != nested.end(); ++it)
            there[it.key()] << it.value().toString();
    }
    for (const auto& j : jars) {
        const auto jar = j.toObject();
        if (!plan.add.contains(jar.value("id").toString()))
            continue;
        const auto depends = jar.value("depends").toObject();
        for (auto it = depends.begin(); it != depends.end() && plan.leftOut.isEmpty(); ++it) {
            const QString& id = it.key();
            if (id == "minecraft" || id == "java")
                continue;
            if (id == "fabricloader") {  // Quilt's own numbers say nothing about this
                if (!quilt && !loaderVersion.isEmpty() && !VConfig::satisfies(loaderVersion, it.value()))
                    plan.leftOut = QObject::tr("it needs Fabric Loader %1 and this instance has %2").arg(VConfig::rangeText(it.value()), loaderVersion);
                continue;
            }
            if (quilt && quiltedApi && id.startsWith("fabric"))
                continue;
            if (!fits(id, it.value()))
                plan.leftOut = id.startsWith("fabric") ? QObject::tr("it needs a newer Fabric API")
                                                       : QObject::tr("it needs %1 %2").arg(id, VConfig::rangeText(it.value()));
        }
        const auto breaks = jar.value("breaks").toObject();
        for (auto it = breaks.begin(); it != breaks.end() && plan.leftOut.isEmpty(); ++it)
            if (fits(it.key(), it.value()))
                plan.leftOut = QObject::tr("it doesn't work with the installed %1").arg(it.key());
    }
    if (!plan.leftOut.isEmpty()) {
        plan.add.clear();
        plan.turnOff.clear();
    }
    return plan;
}
}  // namespace Emotes

QString InstallEmotes::install()
{
    using namespace Emotes;
    if (!m_instance)
        return {};
    const auto info = PartyInstanceInfo::fromInstance(m_instance);
    const QString loader = info.loader.toLower();
    const bool quilt = loader.contains("quilt");
    const bool fabricLike = quilt || loader.contains("fabric");
    const QDir mods(m_instance->modsRoot());
    const auto entry = fabricLike ? entryFor(info.mcVersion) : QJsonObject();

    // ours that aren't wanted (any more): another Minecraft version, their own is there now…
    const auto removeOurs = [&mods](const QStringList& except) {
        for (const char* id : { "emotecraft", "player_animation_library" })
            if (!except.contains(id))
                QFile::remove(mods.filePath(jarName(id)));
    };
    if (entry.isEmpty()) {
        removeOurs({});
        return fabricLike ? tr("Emotecraft: not available for Minecraft %1 yet (%2).").arg(info.mcVersion, VConfig::supportedVersionsText()) : QString();
    }

    QList<Installed> installed;
    bool turnedOff = false;
    for (const auto& fi : mods.entryInfoList({ "*.jar", "*.jar.disabled" }, QDir::Files)) {
        if (fi.fileName().endsWith(".disabled"))
            turnedOff |= fi.fileName().contains("emotecraft", Qt::CaseInsensitive);
        else if (fi.fileName() != jarName("emotecraft") && fi.fileName() != jarName("player_animation_library"))
            installed << Installed{ fi.absoluteFilePath(), ModJar::read(fi.absoluteFilePath()) };
    }
    const Plan todo = plan(entry, installed, m_instance->getPackProfile()->getComponentVersion("net.fabricmc.fabric-loader"), quilt);
    if (todo.own) {
        // theirs may count on our library; one of their own takes its place
        const QString library = "player_animation_library";
        bool have = false;
        for (const auto& i : installed)
            have |= i.jar.own.contains(library);
        removeOurs(have ? QStringList() : QStringList{ library });
        return tr("Emotecraft: using the one in this instance's mods folder.");
    }
    if (turnedOff) {
        removeOurs({});
        return tr("Emotecraft is disabled in this instance's mod list.");
    }
    if (!todo.leftOut.isEmpty()) {
        removeOurs({});
        return tr("Emotecraft was left out: %1.").arg(todo.leftOut);
    }

    removeOurs(todo.add);
    bool changed = false;
    // the library goes in before the mod that needs it
    const auto jars = entry.value("jars").toArray();
    for (int n = int(jars.size()) - 1; n >= 0; --n) {
        const auto jar = jars[n].toObject();
        const QString id = jar.value("id").toString();
        if (!todo.add.contains(id))
            continue;
        QFile res(":/brthrhd/emotes/" + jar.value("file").toString());
        if (!res.open(QIODevice::ReadOnly)) {
            removeOurs({});
            return tr("Emotecraft: the bundled mod is missing from this build.");
        }
        const QByteArray data = res.readAll();
        const QString target = mods.filePath(jarName(id));
        QFile existing(target);
        if (existing.open(QIODevice::ReadOnly) && existing.readAll() == data)
            continue;
        existing.close();
        QDir().mkpath(mods.path());
        QSaveFile out(target);
        if (!out.open(QIODevice::WriteOnly) || out.write(data) != data.size() || !out.commit()) {
            removeOurs({});
            return tr("Emotecraft: couldn't write %1").arg(target);
        }
        changed = true;
    }
    for (const auto& file : todo.turnOff) {
        if (!VConfig::turnOff(file)) {
            removeOurs({});
            return tr("Emotecraft was left out: couldn't turn off the older %1.").arg(QFileInfo(file).fileName());
        }
        emit logLine(tr("Emotecraft: turned off %1, which is too old for it. A newer one took its place.").arg(QFileInfo(file).fileName()),
                     MessageLevel::Launcher);
    }
    const QDir config(FS::PathCombine(m_instance->gameRoot(), "config"));
    if (!config.exists("emotecraft.json")) {
        config.mkpath(".");
        QSaveFile out(config.filePath("emotecraft.json"));
        if (out.open(QIODevice::WriteOnly)) {
            out.write(starterConfig());
            out.commit();
        }
    }
    const QString version = jars.first().toObject().value("version").toString();
    return changed ? tr("Added Emotecraft %1 to the mods folder.").arg(version) : tr("Emotecraft %1 is up to date.").arg(version);
}

void InstallEmotes::executeTask()
{
    const QString line = install();
    if (!line.isEmpty())
        emit logLine(line, MessageLevel::Launcher);
    emitSucceeded();
}
