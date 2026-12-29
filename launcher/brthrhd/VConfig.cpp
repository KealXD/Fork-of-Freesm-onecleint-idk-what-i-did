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
#include <QTemporaryFile>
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
#include "SystemNotify.h"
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

/** "1.12.1-beta+26.2" -> 1, 12, 1; empty when it isn't a version of that form */
QList<int> numbers(const QString& version)
{
    QList<int> out;
    for (const auto& part : plainVersion(version).section('-', 0, 0).split('.')) {
        bool ok = false;
        out << part.toInt(&ok);
        if (!ok)
            return {};
    }
    return out;
}

/**
 * Below, at or above 0 for a < b, a == b and a > b, the way Fabric orders versions: 1.3 is 1.3.0, a pre-release comes
 * before its release, and "1.3.0-" (in ranges) comes before all pre-releases of 1.3.0.
 */
int compare(const QString& a, const QString& b)
{
    const QString va = plainVersion(a), vb = plainVersion(b);
    const auto na = numbers(va), nb = numbers(vb);
    if (na.isEmpty() || nb.isEmpty()) {
        const auto c = Version(va) <=> Version(vb);
        return c < 0 ? -1 : c > 0 ? 1 : 0;
    }
    for (int i = 0; i < qMax(na.size(), nb.size()); ++i)
        if (na.value(i) != nb.value(i))
            return na.value(i) < nb.value(i) ? -1 : 1;
    const bool preA = va.contains('-'), preB = vb.contains('-');
    if (!preA || !preB)
        return int(preB) - int(preA);
    const auto pa = va.section('-', 1).split('.', Qt::SkipEmptyParts), pb = vb.section('-', 1).split('.', Qt::SkipEmptyParts);
    for (int i = 0; i < qMin(pa.size(), pb.size()); ++i) {
        bool numA = false, numB = false;
        const int ia = pa[i].toInt(&numA), ib = pb[i].toInt(&numB);
        if (numA && numB && ia != ib)
            return ia < ib ? -1 : 1;
        if (numA != numB)
            return numA ? -1 : 1;
        if (!numA && pa[i] != pb[i])
            return pa[i] < pb[i] ? -1 : 1;
    }
    return pa.size() == pb.size() ? 0 : pa.size() < pb.size() ? -1 : 1;
}

/** "~1.11.2": 1.11.2 or a later 1.11.z; "^1.11.2": 1.11.2 or a later 1.y.z. `same` is how many numbers have to match. */
bool sameLine(const QString& version, const QString& base, int same)
{
    const auto have = numbers(version), want = numbers(base);
    for (int i = 0; i < same; ++i)
        if (have.value(i) != want.value(i))
            return false;
    return compare(version, base) >= 0;
}

/** The ids V Config goes by, which mods made for OneConfig depend on */
const QStringList kOneConfigIds{ "oneconfig", "oneconfigv1" };
/** The library Emotecraft needs */
constexpr const char* kAnimationLibrary = "player_animation_library";

QJsonObject primaryFile(const QJsonObject& version)
{
    QJsonObject file;
    for (const auto& f : version.value("files").toArray())
        if (file.isEmpty() || f.toObject().value("primary").toBool())
            file = f.toObject();
    return file;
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
    if (modId == kAnimationLibrary)
        return "ha1mEyJS";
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
    if (modId == kAnimationLibrary)
        return "Player Animation Library";
    return modId;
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
    for (const auto& part : r.split(' ', Qt::SkipEmptyParts)) {
        const QString token = part.section('+', 0, 0);  // before looking for ".x": build metadata like "+mc.26.x" has them too
        if (token == "*")
            continue;
        if (token.startsWith('~') || token.startsWith('^')) {
            if (!sameLine(version, token.mid(1), token.startsWith('~') ? 2 : 1))
                return false;
            continue;
        }
        // "26.2.x": that release line
        if (token.endsWith(".x") || token.endsWith(".X") || token.endsWith(".*")) {
            const QString base = token.chopped(2);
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
        const int c = compare(version, token.mid(op.size()));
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

bool satisfies(const QString& version, const QJsonValue& ranges)
{
    if (!ranges.isArray())
        return satisfies(version, ranges.toString());
    for (const auto& r : ranges.toArray())
        if (satisfies(version, r.toString()))
            return true;
    return false;
}

QString rangeText(const QJsonValue& ranges)
{
    if (!ranges.isArray())
        return ranges.toString();
    QStringList parts;
    for (const auto& r : ranges.toArray())
        parts << r.toString();
    return parts.join(QObject::tr(" or "));
}

bool isOneConfig(const QString& modId)
{
    return kOneConfigIds.contains(modId);
}

QString bundledVersion()
{
    return manifest().value("version").toString();
}

ModMeta readMeta(const QString& jarPath)
{
    MMCZip::ArchiveReader zip(jarPath);
    auto file = zip.goToFile("fabric.mod.json");
    if (!file)
        return {};
    return metaFrom(QJsonDocument::fromJson(file->readAll()).object());
}

ModMeta metaFrom(const QJsonObject& o)
{
    ModMeta meta{ o.value("id").toString(), o.value("name").toString(), o.value("version").toString(), o.value("depends").toObject() };
    if (meta.name.isEmpty())
        meta.name = meta.id;
    return meta;
}

ModMeta readMeta(const QByteArray& jar)
{
    QTemporaryFile tmp;
    if (!tmp.open() || tmp.write(jar) != jar.size() || !tmp.flush())
        return {};
    return readMeta(tmp.fileName());
}

QString whyNot(const ModMeta& mod, const QString& vConfigVersion, const QJsonObject& breaks)
{
    for (const auto& id : kOneConfigIds)
        if (mod.depends.contains(id) && !satisfies(vConfigVersion, mod.depends.value(id)))
            return QObject::tr("it needs OneConfig %1, and V Config is %2").arg(rangeText(mod.depends.value(id)), vConfigVersion);
    if (breaks.contains(mod.id) && satisfies(mod.version, breaks.value(mod.id)))
        return QObject::tr("V Config %1 doesn't work with %2 %3").arg(vConfigVersion, mod.name, rangeText(breaks.value(mod.id)));
    return {};
}

QString whyNot(const ModMeta& mod, const QString& mcVersion)
{
    return whyNot(mod, bundledVersion(), entryFor(mcVersion).value("breaks").toObject());
}

QList<QJsonObject> preferredOrder(const QJsonArray& versions)
{
    QList<QJsonObject> out;
    for (const char* type : { "release", "beta", "alpha" })
        for (const auto& v : versions)
            if (v.toObject().value("version_type").toString() == type)
                out << v.toObject();
    return out;
}

bool turnOff(const QString& file)
{
    const QString off = file + ".disabled";
    if (QFileInfo::exists(off)) {
        // turned off before and added again: the same jar needn't be kept twice, and another one isn't ours to overwrite
        QFile a(file), b(off);
        if (!a.open(QIODevice::ReadOnly) || !b.open(QIODevice::ReadOnly) || a.readAll() != b.readAll())
            return false;
        a.close();
        return a.remove();
    }
    return QFile::rename(file, off);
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

void InstallVConfig::tell(const QString& line)
{
    say(tr("V Config: %1").arg(line), true);
    SystemNotify::show(tr("V Config"), line);
}

void InstallVConfig::executeTask()
{
    if (!m_instance) {
        emitSucceeded();
        return;
    }
    const auto info = PartyInstanceInfo::fromInstance(m_instance);
    const QString loader = info.loader.toLower();
    m_quilt = loader.contains("quilt");
    const bool fabricLike = m_quilt || loader.contains("fabric");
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
    if (!m_quilt) {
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

    m_loaders = m_quilt ? QStringList{ "quilt", "fabric" } : QStringList{ "fabric" };
    scanMods();
    nextMisfit();
}

void InstallVConfig::scanMods()
{
    for (const QFileInfo& fi : QDir(m_modsDir).entryInfoList({ "*.jar" }, QDir::Files)) {
        Mod mod(fi);
        ModUtils::process(mod, ModUtils::ProcessingLevel::BasicInfoOnly);
        const QString file = fi.absoluteFilePath();
        // OneConfig itself (from Modrinth or by hand): V Config is the same mod under our name, and two copies won't load
        if (mod.mod_id() == "oneconfig") {
            if (fi.fileName() != kJarName)
                m_otherOneConfigs << file;
            continue;
        }
        if (!mod.mod_id().isEmpty())
            m_installed.insert(mod.mod_id(), { file, mod.version() });
        const auto dependsOn = mod.dependencies();
        if (!dependsOn.contains(kOneConfigIds[0]) && !dependsOn.contains(kOneConfigIds[1]) && !dependsOn.contains("polycompose") &&
            !dependsOn.contains(kAnimationLibrary))
            continue;
        const ModMeta meta = readMeta(file);
        const QString why = whyNot(meta, m_mcVersion);
        if (why.isEmpty())
            m_users << meta;
        else
            m_misfits << Misfit{ file, meta, why };
    }
}

void InstallVConfig::nextMisfit()
{
    if (m_misfits.isEmpty()) {
        collectNeeds();
        return;
    }
    const Misfit misfit = m_misfits.takeFirst();
    say(tr("V Config: looking for a version of %1 that works with it…").arg(misfit.mod.name));
    QCryptographicHash hash(QCryptographicHash::Sha1);
    QFile f(misfit.file);
    if (!f.open(QIODevice::ReadOnly) || !hash.addData(&f)) {
        turnOffMisfit(misfit);
        return;
    }
    auto reply = get(QString(kApi) + "/version_file/" + hash.result().toHex() + "?algorithm=sha1");
    connect(reply, &QNetworkReply::finished, this, [this, reply, misfit] {
        reply->deleteLater();
        const auto current = QJsonDocument::fromJson(reply->readAll()).object();
        const QString project = current.value("project_id").toString();
        if (reply->error() != QNetworkReply::NoError || project.isEmpty()) {  // offline, or not from Modrinth
            turnOffMisfit(misfit);
            return;
        }
        getVersions(project, [this, misfit, current](const QList<QJsonObject>& versions) {
            QList<QJsonObject> others;
            for (const auto& v : versions)
                if (v.value("id") != current.value("id") && others.size() < kMaxOlderVersions)
                    others << v;
            tryReplacement(misfit, others);
        });
    });
}

void InstallVConfig::tryReplacement(const Misfit& misfit, QList<QJsonObject> versions)
{
    if (versions.isEmpty()) {
        turnOffMisfit(misfit);
        return;
    }
    const auto version = versions.takeFirst();
    download(misfit.mod.name, version, [this, misfit, versions](const QString& fileName, const QByteArray& data) {
        const ModMeta meta = data.isEmpty() ? ModMeta() : readMeta(data);
        if (meta.id != misfit.mod.id || !whyNot(meta, m_mcVersion).isEmpty()) {
            tryReplacement(misfit, versions);
            return;
        }
        // the old one goes first: with both in the folder the game wouldn't start either
        const QString target = FS::PathCombine(m_modsDir, fileName);
        QSaveFile out(target);
        if (!turnOff(misfit.file) || !out.open(QIODevice::WriteOnly) || out.write(data) != data.size() || !out.commit()) {
            turnOffMisfit(misfit);
            return;
        }
        m_users << meta;
        tell(tr("%1 %2 can't be used: %3. It was replaced with %4, the newest version that works.")
                 .arg(misfit.mod.name, misfit.mod.version, misfit.why, meta.version));
        nextMisfit();
    });
}

void InstallVConfig::turnOffMisfit(const Misfit& misfit)
{
    if (!QFileInfo::exists(misfit.file) || turnOff(misfit.file))
        tell(tr("%1 %2 can't be used: %3. It was turned off, since no version of it that works could be found.")
                 .arg(misfit.mod.name, misfit.mod.version, misfit.why));
    else
        say(tr("V Config: couldn't turn off %1. The game may not start: %2.").arg(QFileInfo(misfit.file).fileName(), misfit.why), true);
    nextMisfit();
}

void InstallVConfig::collectNeeds()
{
    auto depends = m_entry.value("depends").toObject();
    // Not for V Config: Extras used to add Emotecraft with a Player Animation Library that was too old for it, and now sees
    // both as installed. Any version will do for V Config itself, so it's only replaced when a mod needs a newer one.
    if (m_installed.contains(kAnimationLibrary))
        depends.insert(kAnimationLibrary, "*");
    for (auto it = depends.begin(); it != depends.end(); ++it) {
        const QString id = it.key();
        const QString project = projectFor(id);
        if (project.isEmpty())
            continue;  // minecraft, fabricloader, java: not ours to fetch
        if (id == "fabric-api" && m_quilt && m_installed.contains("quilted_fabric_api"))
            continue;
        const auto installed = m_installed.values(id);
        Need need{ id, project, nameFor(id), it.value(), { it.value() }, {}, {}, false };
        // Fabric also checks what the mods themselves ask for, which can be newer than what V Config does
        for (const auto& user : m_users) {
            if (!user.depends.contains(id))
                continue;
            const QJsonValue range = user.depends.value(id);
            need.ranges << range;
            bool enough = false;
            for (const auto& i : installed)
                enough |= satisfies(i.version, range);
            if (!enough)
                need.askedBy << user.name;
        }
        bool ok = false;
        for (const auto& i : installed) {
            bool all = true;
            for (const auto& range : need.ranges)
                all &= satisfies(i.version, range);
            ok |= all;
            need.ownOk |= satisfies(i.version, need.ownRange);
            if (!all)
                need.oldFile = i.file;
        }
        if (!ok)
            m_needs << need;
    }
    nextNeed();
}

void InstallVConfig::getVersions(const QString& project, const std::function<void(const QList<QJsonObject>&)>& done)
{
    QUrlQuery q;
    q.addQueryItem("loaders", QString::fromUtf8(QJsonDocument(QJsonArray::fromStringList(m_loaders)).toJson(QJsonDocument::Compact)));
    q.addQueryItem("game_versions", QString::fromUtf8(QJsonDocument(QJsonArray{ m_mcVersion }).toJson(QJsonDocument::Compact)));
    auto reply = get(QString(kApi) + "/project/" + project + "/version?" + q.toString(QUrl::FullyEncoded));
    connect(reply, &QNetworkReply::finished, this, [reply, done] {
        reply->deleteLater();
        done(reply->error() == QNetworkReply::NoError ? preferredOrder(QJsonDocument::fromJson(reply->readAll()).array())
                                                      : QList<QJsonObject>());
    });
}

void InstallVConfig::nextNeed()
{
    if (m_needs.isEmpty()) {
        finish(m_failed.isEmpty());
        return;
    }
    const Need need = m_needs.takeFirst();
    getVersions(need.project, [this, need](const QList<QJsonObject>& versions) {
        // the newest that's good for everyone, else for V Config itself
        QJsonObject pick, ownPick;
        for (const auto& v : versions) {
            const QString number = v.value("version_number").toString();
            if (!satisfies(number, need.ownRange))
                continue;
            if (ownPick.isEmpty())
                ownPick = v;
            bool all = true;
            for (const auto& range : need.ranges)
                all &= satisfies(number, range);
            if (all) {
                pick = v;
                break;
            }
        }
        if (pick.isEmpty() && !need.ownOk)
            pick = ownPick;
        if (pick.isEmpty()) {
            needDone(need, false);
            return;
        }
        download(need.name, pick, [this, need](const QString& fileName, const QByteArray& data) {
            QDir().mkpath(m_modsDir);
            const QString target = FS::PathCombine(m_modsDir, fileName);
            QSaveFile out(target);
            if (data.isEmpty() || !out.open(QIODevice::WriteOnly) || out.write(data) != data.size() || !out.commit()) {
                needDone(need, false);
                return;
            }
            if (!need.oldFile.isEmpty() && QFileInfo(need.oldFile) != QFileInfo(target))
                turnOff(need.oldFile);
            say(need.ownOk ? tr("V Config: updated %1 (%2), which %3 needs.").arg(need.name, fileName, need.askedBy.join(", "))
                           : tr("V Config: added %1 (%2), which it needs.").arg(need.name, fileName));
            needDone(need, true);
        });
    });
}

void InstallVConfig::needDone(const Need& need, bool ok)
{
    if (!ok && need.ownOk)  // V Config can still be used
        say(tr("V Config: couldn't get the newer %1 that %2 needs. The game may not start.").arg(need.name, need.askedBy.join(", ")), true);
    else if (!ok)
        m_failed << need.name;
    nextNeed();
}

void InstallVConfig::download(const QString& name, const QJsonObject& version, const Downloaded& done)
{
    const auto file = primaryFile(version);
    const QString fileName = QFileInfo(file.value("filename").toString()).fileName();
    const QByteArray sha512 = file.value("hashes").toObject().value("sha512").toString().toLatin1();
    if (!fileName.endsWith(".jar") || sha512.isEmpty()) {
        done(fileName, {});
        return;
    }
    // shared between instances, so each jar is downloaded once
    const QString cacheDir = FS::PathCombine(APPLICATION->dataRoot(), "cache", "v-config");
    const QString cached = FS::PathCombine(cacheDir, fileName);
    QFile c(cached);
    if (c.open(QIODevice::ReadOnly)) {
        const QByteArray data = c.readAll();
        if (QCryptographicHash::hash(data, QCryptographicHash::Sha512).toHex() == sha512) {
            done(fileName, data);
            return;
        }
    }
    say(tr("V Config: downloading %1 %2…").arg(name, version.value("version_number").toString()));
    auto reply = get(file.value("url").toString());
    connect(reply, &QNetworkReply::finished, this, [reply, sha512, cacheDir, cached, fileName, done] {
        reply->deleteLater();
        const QByteArray data = reply->readAll();
        if (reply->error() != QNetworkReply::NoError || QCryptographicHash::hash(data, QCryptographicHash::Sha512).toHex() != sha512) {
            done(fileName, {});
            return;
        }
        QDir().mkpath(cacheDir);
        QSaveFile out(cached);
        if (out.open(QIODevice::WriteOnly) && out.write(data) == data.size())
            out.commit();
        done(fileName, data);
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
        if (turnOff(f))
            say(tr("V Config: turned off %1 (OneConfig), since V Config takes its place.").arg(QFileInfo(f).fileName()));
    say(same ? tr("V Config %1 is up to date. Open it in game with Right Shift.").arg(bundledVersion())
             : tr("Added V Config %1 to the mods folder. Open it in game with Right Shift.").arg(bundledVersion()));
    emitSucceeded();
}
