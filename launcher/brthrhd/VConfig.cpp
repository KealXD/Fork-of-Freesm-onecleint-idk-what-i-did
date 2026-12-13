// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  V Config
 */

#include "VConfig.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSaveFile>
#include <QUrlQuery>

#include "Application.h"
#include "FileSystem.h"
#include "Version.h"
#include "archive/ArchiveReader.h"
#include "archive/ArchiveWriter.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/PackProfile.h"
#include "minecraft/mod/Mod.h"
#include "minecraft/mod/tasks/LocalModParseTask.h"
#include "party/PartyTypes.h"

namespace VConfig {

namespace {

const char* kApi = "https://api.modrinth.com/v2";

const QJsonObject& manifest()
{
    static const QJsonObject s_manifest = [] {
        QFile f(":/brthrhd/vconfig/vconfig.json");
        if (!f.open(QIODevice::ReadOnly))
            return QJsonObject();
        return QJsonDocument::fromJson(f.readAll()).object();
    }();
    return s_manifest;
}

/** "1.14.4+kotlin.2.5.0" -> "1.14.4", "v3.1.6" -> "3.1.6" */
QString plainVersion(QString v)
{
    v = v.trimmed();
    if (v.startsWith('v') || v.startsWith('V'))
        v.remove(0, 1);
    const int plus = v.indexOf('+');
    return plus >= 0 ? v.left(plus) : v;
}

/** Modrinth projects of the libraries V Config needs, by mod id */
QString projectFor(const QString& modId)
{
    if (modId == "fabric-api")
        return "P7dR8mSH";
    if (modId == "fabric-language-kotlin")
        return "Ha28R6CL";
    if (modId == "polycompose")
        return "eHe8QhtD";
    return {};
}

QString nameFor(const QString& modId)
{
    if (modId == "fabric-api")
        return "Fabric API";
    if (modId == "fabric-language-kotlin")
        return "Fabric Language Kotlin";
    if (modId == "polycompose")
        return "PolyCompose";
    return modId;
}

struct Installed {
    QString file;
    QString version;
};

/** The enabled jars in the mods folder, by mod id */
QMultiHash<QString, Installed> scanMods(const QString& modsDir)
{
    QMultiHash<QString, Installed> out;
    for (const QFileInfo& fi : QDir(modsDir).entryInfoList({ "*.jar" }, QDir::Files)) {
        Mod mod(fi);
        ModUtils::process(mod, ModUtils::ProcessingLevel::BasicInfoOnly);
        if (!mod.mod_id().isEmpty())
            out.insert(mod.mod_id(), { fi.absoluteFilePath(), mod.version() });
    }
    return out;
}

/**
 * The full mod jar for a manifest entry, built in the launcher's cache from the bundled pieces: the version's own jar
 * (shipped without its nested libraries) plus the libraries it nests, which the versions share. Built once per
 * launcher version; returns the path, or "" with `error` set.
 */
QString assembledJar(const QJsonObject& entry, QString* error)
{
    QFile outer(":/brthrhd/vconfig/" + entry.value("file").toString());
    if (!outer.open(QIODevice::ReadOnly)) {
        *error = QObject::tr("the bundled mod is missing from this build");
        return {};
    }
    const QByteArray outerBytes = outer.readAll();
    const auto nested = entry.value("nested").toObject();
    QCryptographicHash key(QCryptographicHash::Sha1);
    key.addData(outerBytes);
    for (auto it = nested.begin(); it != nested.end(); ++it)
        key.addData((it.key() + '=' + it.value().toString() + '\n').toUtf8());

    const QString cacheDir = FS::PathCombine(APPLICATION->dataRoot(), "cache", "v-config");
    const QString base = QFileInfo(entry.value("file").toString()).completeBaseName();
    const QString target = FS::PathCombine(cacheDir, base + "-" + key.result().toHex().left(12) + ".jar");
    if (QFileInfo(target).size() > outerBytes.size())
        return target;

    QDir().mkpath(cacheDir);
    // older builds of this version's jar aren't needed any more
    for (const auto& old : QDir(cacheDir).entryInfoList({ base + "-*.jar" }, QDir::Files))
        QFile::remove(old.absoluteFilePath());

    const QString outerTmp = target + ".outer";
    const QString tmp = target + ".part";
    {
        QFile o(outerTmp);
        if (!o.open(QIODevice::WriteOnly) || o.write(outerBytes) != outerBytes.size()) {
            *error = QObject::tr("couldn't write to %1").arg(cacheDir);
            return {};
        }
    }
    bool ok = true;
    {
        MMCZip::ArchiveWriter out(tmp);
        ok = out.open();
        MMCZip::ArchiveReader in(outerTmp);
        ok = ok && in.parse([&out](MMCZip::ArchiveReader::File* f, bool& stop) {
            stop = !out.addFile(f);
            return !stop;
        });
        for (auto it = nested.begin(); ok && it != nested.end(); ++it) {
            QFile lib(":/brthrhd/vconfig/" + it.value().toString());
            ok = lib.open(QIODevice::ReadOnly) && out.addFile(it.key(), lib.readAll());
        }
        ok = out.close() && ok;
    }
    QFile::remove(outerTmp);
    if (!ok || !QFile::rename(tmp, target)) {
        QFile::remove(tmp);
        *error = QObject::tr("couldn't put the mod together in %1").arg(cacheDir);
        return {};
    }
    return target;
}

}  // namespace

QJsonObject entryFor(const QString& mcVersion)
{
    if (mcVersion.isEmpty())
        return {};
    for (const auto& j : manifest().value("jars").toArray()) {
        const auto e = j.toObject();
        if (satisfies(mcVersion, e.value("minecraft").toString()))
            return e;
    }
    return {};
}

bool covers(BaseInstance* instance)
{
    auto mc = dynamic_cast<MinecraftInstance*>(instance);
    if (!mc)
        return false;
    const auto info = PartyInstanceInfo::fromInstance(mc);
    const QString loader = info.loader.toLower();
    return (loader.contains("fabric") || loader.contains("quilt")) && !entryFor(info.mcVersion).isEmpty();
}

QString supportedVersionsText()
{
    return QObject::tr("Minecraft 1.21.1, 1.21.11 and 26.1–26.4 with Fabric or Quilt");
}

bool satisfies(const QString& version, const QString& range)
{
    const QString r = range.trimmed();
    if (r.isEmpty() || r == "*")
        return true;
    const Version have(plainVersion(version));
    for (const auto& token : r.split(' ', Qt::SkipEmptyParts)) {
        // "26.2.x": that release line; "~26.4": 26.4 or a later 26.4.z
        if (token.endsWith(".x") || token.startsWith('~')) {
            const QString base = token.startsWith('~') ? plainVersion(token.mid(1)) : token.chopped(2);
            const QString v = plainVersion(version);
            if (v != base && !v.startsWith(base + '.'))
                return false;
            continue;
        }
        QString op;
        for (const char* o : { ">=", "<=", ">", "<", "=" })
            if (token.startsWith(o)) {
                op = o;
                break;
            }
        const Version want(plainVersion(token.mid(op.size())));
        const auto c = have <=> want;
        bool ok = false;
        if (op == ">=")
            ok = c >= 0;
        else if (op == "<=")
            ok = c <= 0;
        else if (op == ">")
            ok = c > 0;
        else if (op == "<")
            ok = c < 0;
        else
            ok = c == 0;
        if (!ok)
            return false;
    }
    return true;
}

}  // namespace VConfig

using namespace VConfig;

QNetworkReply* InstallVConfig::get(const QString& url)
{
    QNetworkRequest req{ QUrl(url) };
    req.setHeader(QNetworkRequest::UserAgentHeader, APPLICATION->getUserAgent());
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setTransferTimeout(30000);
    auto reply = APPLICATION->network()->get(req);
    reply->setParent(this);
    return reply;
}

void InstallVConfig::say(const QString& line, bool warning)
{
    emit logLine(line, warning ? MessageLevel::Warning : MessageLevel::Launcher);
}

void InstallVConfig::executeTask()
{
    if (!m_instance) {
        emitSucceeded();
        return;
    }
    const auto info = PartyInstanceInfo::fromInstance(m_instance);
    const QString loader = info.loader.toLower();
    const bool quilt = loader.contains("quilt");
    const bool fabricLike = quilt || loader.contains("fabric");
    m_mcVersion = info.mcVersion;
    m_modsDir = m_instance->modsRoot();
    const QString jarPath = FS::PathCombine(m_modsDir, kJarName);
    m_entry = fabricLike ? entryFor(m_mcVersion) : QJsonObject();

    // someone who turned it off in the mod list keeps it that way
    if (QFileInfo::exists(jarPath + ".disabled")) {
        say(tr("V Config is disabled in this instance's mod list."));
        emitSucceeded();
        return;
    }
    if (m_entry.isEmpty()) {
        if (QFileInfo::exists(jarPath))
            QFile::remove(jarPath);
        if (fabricLike)
            say(tr("V Config: not available for Minecraft %1 yet (%2).").arg(m_mcVersion, supportedVersionsText()));
        emitSucceeded();
        return;
    }

    // the loader has to be new enough, or the game stops at the mod loading screen
    if (!quilt) {
        const QString have = m_instance->getPackProfile()->getComponentVersion("net.fabricmc.fabric-loader");
        const QString want = m_entry.value("fabricloader").toString();
        if (!have.isEmpty() && !satisfies(have, want)) {
            if (QFileInfo::exists(jarPath))
                QFile::remove(jarPath);
            say(tr("V Config needs Fabric Loader %1 (this instance has %2). Update it with Extras or Optimise, or in Edit → Version.")
                    .arg(QString(want).remove(">="), have),
                true);
            emitSucceeded();
            return;
        }
    }

    m_loaders = quilt ? QStringList{ "quilt", "fabric" } : QStringList{ "fabric" };
    const auto installed = scanMods(m_modsDir);

    // OneConfig itself (from Modrinth or by hand): V Config is the same mod under our name, and two copies won't load
    for (const auto& i : installed.values("oneconfig"))
        if (QFileInfo(i.file).fileName() != kJarName)
            m_otherOneConfigs << i.file;

    const auto depends = m_entry.value("depends").toObject();
    for (auto it = depends.begin(); it != depends.end(); ++it) {
        const QString id = it.key();
        const QString project = projectFor(id);
        if (project.isEmpty())
            continue;  // minecraft, fabricloader, java: not ours to fetch
        const QString range = it.value().toString();
        Need need{ id, project, range, nameFor(id), {} };
        bool ok = false;
        for (const auto& i : installed.values(id)) {
            if (satisfies(i.version, range))
                ok = true;
            else
                need.oldFile = i.file;
        }
        if (id == "fabric-api" && quilt && installed.contains("quilted_fabric_api"))
            ok = true;
        if (!ok)
            m_needs << need;
    }
    nextNeed();
}

void InstallVConfig::nextNeed()
{
    if (m_needs.isEmpty()) {
        finish(m_failed.isEmpty());
        return;
    }
    const Need need = m_needs.first();
    QUrlQuery q;
    q.addQueryItem("loaders", QString::fromUtf8(QJsonDocument(QJsonArray::fromStringList(m_loaders)).toJson(QJsonDocument::Compact)));
    q.addQueryItem("game_versions", QString::fromUtf8(QJsonDocument(QJsonArray{ m_mcVersion }).toJson(QJsonDocument::Compact)));
    auto reply = get(QString(kApi) + "/project/" + need.project + "/version?" + q.toString(QUrl::FullyEncoded));
    connect(reply, &QNetworkReply::finished, this, [this, reply, need] {
        reply->deleteLater();
        QJsonObject pick;
        if (reply->error() == QNetworkReply::NoError) {
            const auto versions = QJsonDocument::fromJson(reply->readAll()).array();
            // newest release that's new enough, else the newest beta/alpha that is
            for (const char* type : { "release", "beta", "alpha" }) {
                for (const auto& v : versions) {
                    const auto o = v.toObject();
                    if (o.value("version_type").toString() == type && satisfies(o.value("version_number").toString(), need.range)) {
                        pick = o;
                        break;
                    }
                }
                if (!pick.isEmpty())
                    break;
            }
        }
        if (pick.isEmpty()) {
            m_failed << need.name;
            m_needs.removeFirst();
            nextNeed();
            return;
        }
        fetched(need, pick);
    });
}

void InstallVConfig::fetched(const Need& need, const QJsonObject& version)
{
    QJsonObject file;
    for (const auto& f : version.value("files").toArray())
        if (file.isEmpty() || f.toObject().value("primary").toBool())
            file = f.toObject();
    const QString fileName = QFileInfo(file.value("filename").toString()).fileName();
    const QString sha512 = file.value("hashes").toObject().value("sha512").toString();
    if (!fileName.endsWith(".jar") || sha512.isEmpty()) {
        m_failed << need.name;
        m_needs.removeFirst();
        nextNeed();
        return;
    }

    // shared between instances, so each library is downloaded once
    const QString cacheDir = FS::PathCombine(APPLICATION->dataRoot(), "cache", "v-config");
    const QString cached = FS::PathCombine(cacheDir, fileName);
    auto install = [this, need, fileName](const QByteArray& data) {
        QDir().mkpath(m_modsDir);
        const QString target = FS::PathCombine(m_modsDir, fileName);
        QSaveFile out(target);
        if (!out.open(QIODevice::WriteOnly) || out.write(data) != data.size() || !out.commit()) {
            m_failed << need.name;
        } else {
            if (!need.oldFile.isEmpty() && QFileInfo(need.oldFile) != QFileInfo(target))
                QFile::rename(need.oldFile, need.oldFile + ".disabled");
            say(tr("V Config: added %1 (%2), which it needs.").arg(need.name, fileName));
        }
        m_needs.removeFirst();
        nextNeed();
    };

    QFile c(cached);
    if (c.open(QIODevice::ReadOnly)) {
        const QByteArray data = c.readAll();
        if (QCryptographicHash::hash(data, QCryptographicHash::Sha512).toHex() == sha512.toLatin1()) {
            install(data);
            return;
        }
    }
    say(tr("V Config: downloading %1…").arg(need.name));
    auto reply = get(file.value("url").toString());
    connect(reply, &QNetworkReply::finished, this, [this, reply, need, sha512, cacheDir, cached, install] {
        reply->deleteLater();
        const QByteArray data = reply->readAll();
        if (reply->error() != QNetworkReply::NoError || QCryptographicHash::hash(data, QCryptographicHash::Sha512).toHex() != sha512.toLatin1()) {
            m_failed << need.name;
            m_needs.removeFirst();
            nextNeed();
            return;
        }
        QDir().mkpath(cacheDir);
        QSaveFile out(cached);
        if (out.open(QIODevice::WriteOnly) && out.write(data) == data.size())
            out.commit();
        install(data);
    });
}

void InstallVConfig::finish(bool depsOk)
{
    const QString jarPath = FS::PathCombine(m_modsDir, kJarName);
    if (!depsOk) {
        // without its libraries the game wouldn't start, so leave V Config out this time
        if (QFileInfo::exists(jarPath))
            QFile::remove(jarPath);
        say(tr("V Config was left out this time: couldn't get %1 from Modrinth. It will try again next launch.").arg(m_failed.join(", ")),
            true);
        emitSucceeded();
        return;
    }

    QString error;
    const QString built = assembledJar(m_entry, &error);
    QFile res(built);
    if (built.isEmpty() || !res.open(QIODevice::ReadOnly)) {
        if (QFileInfo::exists(jarPath))
            QFile::remove(jarPath);
        say(tr("V Config was left out this time: %1.").arg(error.isEmpty() ? tr("couldn't read %1").arg(built) : error), true);
        emitSucceeded();
        return;
    }
    const QByteArray jar = res.readAll();
    QFile existing(jarPath);
    const bool same = existing.open(QIODevice::ReadOnly) && existing.readAll() == jar;
    existing.close();
    if (!same) {
        QDir().mkpath(m_modsDir);
        QSaveFile out(jarPath);
        if (!out.open(QIODevice::WriteOnly) || out.write(jar) != jar.size() || !out.commit()) {
            say(tr("V Config: couldn't write %1").arg(jarPath), true);
            emitSucceeded();
            return;
        }
    }
    for (const auto& f : m_otherOneConfigs)
        if (QFile::rename(f, f + ".disabled"))
            say(tr("V Config: turned off %1 (OneConfig), since V Config takes its place.").arg(QFileInfo(f).fileName()));
    say(same ? tr("V Config %1 is up to date. Open it in game with Right Shift.").arg(manifest().value("version").toString())
             : tr("Added V Config %1 to the mods folder. Open it in game with Right Shift.").arg(manifest().value("version").toString()));
    emitSucceeded();
}
