// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  Which versions of a set of mods and their libraries go together
 */

#include "ModPlan.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QObject>
#include <QTemporaryFile>

#include "archive/ArchiveReader.h"

using VConfig::ModMeta;
using VConfig::rangeText;
using VConfig::satisfies;

namespace {

/** The game, its loader and Java come with the instance and aren't libraries to pick */
const QSet<QString> kPlatform{ "minecraft", "java", "fabricloader", "fabric-loader", "quilt_loader" };

/** Two libraries whose needs keep changing each other's version: enough is enough */
constexpr int kMaxChanges = 50;

/** Keeps the newest when several jars bring the same mod, which is what Fabric loads */
void addNewest(QHash<QString, QString>& to, const QString& id, const QString& version)
{
    if (!to.contains(id) || satisfies(version, ">=" + to.value(id)))
        to.insert(id, version);
}

ModJar readJar(const QString& jarPath, int depth)
{
    ModJar jar;
    MMCZip::ArchiveReader zip(jarPath);
    auto file = zip.goToFile("fabric.mod.json");
    if (!file)
        return jar;
    const auto json = QJsonDocument::fromJson(file->readAll()).object();
    jar.mod = VConfig::metaFrom(json);
    if (jar.mod.id.isEmpty())
        return jar;
    jar.own.insert(jar.mod.id, jar.mod.version);
    for (const auto& p : json.value("provides").toArray())
        jar.own.insert(p.toString(), jar.mod.version);

    QSet<QString> inside;
    for (const auto& j : json.value("jars").toArray())
        inside.insert(j.toObject().value("file").toString());
    if (inside.isEmpty() || depth >= 3)
        return jar;
    MMCZip::ArchiveReader all(jarPath);
    all.parse([&](MMCZip::ArchiveReader::File* f, bool& stop) {
        stop = false;
        if (!inside.contains(f->filename())) {
            f->skip();
            return true;
        }
        const QByteArray data = f->readAll();
        QTemporaryFile tmp;
        if (!tmp.open() || tmp.write(data) != data.size() || !tmp.flush())
            return true;
        const auto child = readJar(tmp.fileName(), depth + 1);
        for (const auto& ids : { child.own, child.nested })
            for (auto it = ids.begin(); it != ids.end(); ++it)
                addNewest(jar.nested, it.key(), it.value());
        return true;
    });
    return jar;
}

QStringList requiredProjects(const QJsonObject& version)
{
    QStringList out;
    for (const auto& d : version.value("dependencies").toArray()) {
        const auto dep = d.toObject();
        const QString project = dep.value("project_id").toString();
        if (dep.value("dependency_type").toString() == "required" && !project.isEmpty())
            out << project;
    }
    return out;
}

/** "v1.2.0+mc26.2" and "1.2.0" are the same version */
bool sameVersion(const QString& a, const QString& b)
{
    return satisfies(a, "=" + b);
}

}  // namespace

ModJar ModJar::read(const QString& jarPath)
{
    return readJar(jarPath, 0);
}

ModJar ModJar::read(const QByteArray& jar)
{
    QTemporaryFile tmp;
    if (!tmp.open() || tmp.write(jar) != jar.size() || !tmp.flush())
        return {};
    return readJar(tmp.fileName(), 0);
}

void ModPlan::want(const QString& project, const QString& title, const QList<QJsonObject>& versions)
{
    Entry e;
    e.project = project;
    e.title = title;
    e.wanted = true;
    e.versions = versions;
    e.current = versions.isEmpty() ? -1 : 0;
    m_entries.insert(project, e);
    m_wanted << project;
}

void ModPlan::setVersions(const QString& project, const QList<QJsonObject>& versions)
{
    auto& e = m_entries[project];
    e.project = project;
    e.versions = versions;
    e.current = firstLeft(e);
}

void ModPlan::setLookupFailed(const QString& project)
{
    setVersions(project, {});
    m_entries[project].broken = QObject::tr("couldn't be looked up on Modrinth");
}

void ModPlan::setJar(const QString& project, const QJsonObject& version, const ModJar& jar)
{
    m_entries[project].jars.insert(version.value("id").toString(), jar);
}

void ModPlan::setDownloadFailed(const QString& project)
{
    m_entries[project].broken = QObject::tr("couldn't be downloaded");
}

QString ModPlan::nameOf(const Entry& e) const
{
    if (!e.title.isEmpty())
        return e.title;
    for (const auto& jar : e.jars)
        if (!jar.mod.name.isEmpty())
            return jar.mod.name;
    if (e.installed >= 0)
        return m_installed[e.installed].jar.mod.name;
    return e.versions.isEmpty() ? e.project : e.versions.first().value("name").toString();
}

const ModJar* ModPlan::jarOf(const Entry& e) const
{
    if (e.current < 0)
        return nullptr;
    const auto it = e.jars.constFind(e.versions[e.current].value("id").toString());
    return it == e.jars.constEnd() ? nullptr : &it.value();
}

/** Is another version of this installed jar going to take its place? */
bool ModPlan::superseded(int installed) const
{
    const auto it = m_entries.constFind(m_installed[installed].project);
    return it != m_entries.constEnd() && it->installed == installed && it->current >= 0;
}

QList<ModPlan::Supplier> ModPlan::suppliers(const QString& id, bool installedOnly) const
{
    QList<Supplier> own, nested;
    auto look = [&](const QString& project, const ModJar& jar) {
        if (jar.own.contains(id))
            own << Supplier{ project, jar.mod.name, jar.own.value(id) };
        else if (jar.nested.contains(id))
            nested << Supplier{ project, jar.mod.name, jar.nested.value(id) };
    };
    if (!installedOnly)
        for (const auto& project : m_reached)
            if (const auto* jar = jarOf(entry(project)))
                look(project, *jar);
    for (int i = 0; i < m_installed.size(); ++i)
        if (installedOnly || !superseded(i))
            look(m_installed[i].project, m_installed[i].jar);
    // a mod in the mods folder goes before one inside another mod
    return own.isEmpty() ? nested : own;
}

bool ModPlan::fits(const QList<Supplier>& suppliers, const QJsonValue& range)
{
    for (const auto& s : suppliers)
        if (satisfies(s.version, range))
            return true;
    return false;
}

bool ModPlan::comesWithFixed(const QString& id) const
{
    for (const auto& mod : m_fixed)
        if (id == mod.id || mod.depends.contains(id) || (VConfig::isOneConfig(mod.id) && VConfig::isOneConfig(id)))
            return true;
    return false;
}

QString ModPlan::libraryWithoutVersions(const Entry& e) const
{
    for (const auto& required : requiredProjects(e.versions[e.current])) {
        const auto it = m_entries.constFind(required);
        if (it != m_entries.constEnd() && it->installed < 0 && it->broken.isEmpty() && it->versions.isEmpty())
            return required;
    }
    return {};
}

/** What everything else that's going to be there asks of a library */
QList<ModPlan::Need> ModPlan::needsOn(const Entry& library) const
{
    QSet<QString> ids;
    auto addIds = [&ids](const ModJar& jar) {
        for (const auto& map : { jar.own, jar.nested })
            for (auto it = map.begin(); it != map.end(); ++it)
                ids.insert(it.key());
    };
    for (const auto& jar : library.jars)
        addIds(jar);
    if (library.installed >= 0)
        addIds(m_installed[library.installed].jar);

    QList<Need> needs;
    auto collect = [&](const ModMeta& mod, const QString& project, bool onlyIfFitsNow) {
        for (auto it = mod.depends.begin(); it != mod.depends.end(); ++it) {
            if (!ids.contains(it.key()) || kPlatform.contains(it.key()))
                continue;
            // a mod that was already broken can't be broken by this
            if (onlyIfFitsNow && !fits(suppliers(it.key(), true), it.value()))
                continue;
            auto others = suppliers(it.key());
            others.removeIf([&](const Supplier& s) { return s.project == library.project; });
            if (!fits(others, it.value()))
                needs << Need{ mod.name, project, it.key(), it.value() };
        }
    };
    for (const auto& project : m_reached)
        if (project != library.project)
            if (const auto* jar = jarOf(entry(project)))
                collect(jar->mod, project, false);
    for (const auto& mod : m_fixed)
        collect(mod, {}, false);
    for (int i = 0; i < m_installed.size(); ++i)
        if (i != library.installed && !superseded(i))
            collect(m_installed[i].jar.mod, {}, true);
    return needs;
}

bool ModPlan::versionFits(const Entry& e, int index, const Need& need) const
{
    const auto jar = e.jars.constFind(e.versions[index].value("id").toString());
    if (jar != e.jars.constEnd()) {
        const auto& ids = jar->own.contains(need.id) ? jar->own : jar->nested;
        return ids.contains(need.id) && satisfies(ids.value(need.id), need.range);
    }
    // Not downloaded yet. Modrinth's version number is only a name, so it counts when it has been the mod's version so
    // far, and otherwise the jar has to tell.
    bool known = false;
    auto agrees = [&](const ModJar& j, const QString& number) {
        known = true;
        return j.own.contains(need.id) && sameVersion(number, j.mod.version);
    };
    for (const auto& v : e.versions) {
        const auto it = e.jars.constFind(v.value("id").toString());
        if (it != e.jars.constEnd() && !agrees(*it, v.value("version_number").toString()))
            return true;
    }
    if (e.installed >= 0 && !agrees(m_installed[e.installed].jar, m_installed[e.installed].versionNumber))
        return true;
    return !known || satisfies(e.versions[index].value("version_number").toString(), need.range);
}

/** The version to pick for these needs (one that may turn out not to fit once it's downloaded), or -1 */
int ModPlan::newestFor(const Entry& e, const QList<Need>& needs) const
{
    for (int i = 0; i < e.versions.size(); ++i) {
        if (e.rejected.contains(i))
            continue;
        if (e.jars.size() > VConfig::kMaxOlderVersions && !e.jars.contains(e.versions[i].value("id").toString()))
            continue;
        bool all = true;
        for (const auto& need : needs)
            all = all && versionFits(e, i, need);
        if (all)
            return i;
    }
    return -1;
}

int ModPlan::firstLeft(const Entry& e) const
{
    if (e.installed >= 0 || e.rejected.size() > VConfig::kMaxOlderVersions)
        return -1;
    for (int i = 0; i < e.versions.size(); ++i)
        if (!e.rejected.contains(i))
            return i;
    return -1;
}

/** Rules out the picked version of a mod. The libraries start again from their newest, since it may have held them back. */
void ModPlan::reject(Entry& e, const QString& why)
{
    if (e.why.isEmpty()) {
        const auto* jar = jarOf(e);
        e.passedOver = jar && !jar->mod.version.isEmpty() ? jar->mod.version : e.versions[e.current].value("version_number").toString();
        e.why = why;
    }
    e.rejected.insert(e.current);
    e.current = firstLeft(e);
    for (auto& other : m_entries)
        if (!other.wanted) {
            other.current = firstLeft(other);
            other.because.clear();
        }
    m_changes = 0;
}

bool ModPlan::reach(Step& step, bool& changed)
{
    m_reached.clear();
    for (const auto& project : m_wanted)
        if (m_entries[project].current >= 0 && m_entries[project].broken.isEmpty())
            m_reached << project;
    // installed libraries that are being replaced
    for (const auto& e : m_entries)
        if (e.installed >= 0 && e.current >= 0 && e.broken.isEmpty())
            m_reached << e.project;
    for (int i = 0; i < m_reached.size(); ++i) {
        auto& e = m_entries[m_reached[i]];
        for (const auto& project : requiredProjects(e.versions[e.current])) {
            if (m_reached.contains(project) || (m_present.contains(project) && !m_entries.contains(project)))
                continue;
            const auto it = m_entries.constFind(project);
            if (it == m_entries.constEnd()) {
                step = { Step::Kind::LookUp, project, {} };
                return true;
            }
            if (it->installed >= 0 && it->current < 0)
                continue;  // the installed one stays
            if (!it->broken.isEmpty() || (it->current < 0 && !it->versions.isEmpty())) {
                const QString why = it->broken.isEmpty() ? it->why : it->broken;
                reject(e, QObject::tr("it needs %1, which can't be used: %2").arg(nameOf(*it), why));
                changed = true;
                return false;
            }
            if (it->current >= 0)
                m_reached << project;
        }
    }
    for (const auto& project : m_reached) {
        const auto& e = m_entries[project];
        if (!jarOf(e)) {
            step = { Step::Kind::Download, project, e.versions[e.current] };
            return true;
        }
    }
    return false;
}

bool ModPlan::settle(Step& step)
{
    const auto reached = m_reached;
    for (const auto& project : reached) {
        auto& e = m_entries[project];
        const ModMeta mod = jarOf(e)->mod;
        const QString why = m_check ? m_check(mod) : QString();
        if (!why.isEmpty()) {
            reject(e, why);
            return true;
        }
    }
    for (const auto& project : reached) {
        const ModMeta mod = jarOf(m_entries[project])->mod;
        for (auto dep = mod.depends.begin(); dep != mod.depends.end(); ++dep) {
            if (kPlatform.contains(dep.key()))
                continue;
            const auto from = suppliers(dep.key());
            if (from.isEmpty()) {
                // The jar insists on something nobody brings. When a library on Modrinth has nothing for this Minecraft
                // version that's the one, and Fabric wouldn't start the game without it.
                auto& e = m_entries[project];
                if (comesWithFixed(dep.key()) || libraryWithoutVersions(e).isEmpty())
                    continue;
                reject(e, QObject::tr("it needs %1, and there is none for this Minecraft version").arg(dep.key()));
                return true;
            }
            if (fits(from, dep.value()))
                continue;

            // a version of the library that suits everyone
            QList<Need> needs;
            QString library;
            for (const auto& s : from) {
                if (s.project.isEmpty() || s.project == project)
                    continue;
                if (!m_entries.contains(s.project)) {  // an installed one
                    Entry e;
                    e.project = s.project;
                    for (int i = 0; i < m_installed.size(); ++i)
                        if (m_installed[i].project == s.project && (e.installed < 0 || m_installed[i].jar.own.contains(dep.key())))
                            e.installed = i;
                    m_entries.insert(s.project, e);
                    step = { Step::Kind::LookUp, s.project, {} };
                    return true;
                }
                auto& e = m_entries[s.project];
                const auto asked = needsOn(e);
                const int pick = e.broken.isEmpty() && m_changes < kMaxChanges ? newestFor(e, asked) : -1;
                if (pick >= 0 && pick != e.current) {
                    e.current = pick;
                    e.because = QObject::tr("%1 needs %2").arg(mod.name, rangeText(dep.value()));
                    ++m_changes;
                    return true;
                }
                if (library.isEmpty()) {
                    library = s.project;
                    needs = asked;
                }
            }

            // None does. Whoever can't be suited even alone has to give way, else the last one that was added.
            const Supplier& have = from.first();
            const QString range = rangeText(dep.value());
            if (library.isEmpty()) {
                reject(m_entries[project], QObject::tr("it needs %1 %2, and you have %3").arg(have.name, range, have.version));
                return true;
            }
            auto& lib = m_entries[library];
            QStringList askers;
            for (const auto& need : needs)
                if (!need.project.isEmpty() && !askers.contains(need.project))
                    askers << need.project;
            for (const auto& asker : askers) {
                QList<Need> alone;
                for (const auto& need : needs)
                    if (need.project.isEmpty() || need.project == asker)
                        alone << need;
                if (newestFor(lib, alone) >= 0)
                    continue;
                for (const auto& need : alone) {
                    if (need.project != asker)
                        continue;
                    if (newestFor(lib, { need }) >= 0)
                        continue;
                    const QString what = !lib.broken.isEmpty() ? QObject::tr("it %1").arg(lib.broken)
                                                               : QObject::tr("there is none for this Minecraft version");
                    reject(m_entries[asker], QObject::tr("it needs %1 %2, and %3").arg(nameOf(lib), rangeText(need.range), what));
                    return true;
                }
                // fine by itself, but not with what's already there
                const Need *own = nullptr, *other = nullptr;
                for (const auto& need : alone)
                    (need.project == asker ? own : other) = &need;
                reject(m_entries[asker], other ? QObject::tr("it needs %1 %2, but %3 needs %4")
                                                     .arg(nameOf(lib), rangeText(own->range), other->by, rangeText(other->range))
                                               : QObject::tr("no %1 has everything it needs").arg(nameOf(lib)));
                return true;
            }
            const QString last = askers.isEmpty() ? project : askers.last();
            const Need *own = nullptr, *other = nullptr;
            for (const auto& need : needs)
                (need.project == last ? own : other) = &need;
            reject(m_entries[last], own && other ? QObject::tr("it needs %1 %2, but %3 needs %4")
                                                       .arg(nameOf(lib), rangeText(own->range), other->by, rangeText(other->range))
                                                 : QObject::tr("it needs %1 %2").arg(nameOf(lib), range));
            return true;
        }
    }
    return false;
}

ModPlan::Step ModPlan::next()
{
    for (;;) {
        Step step;
        bool changed = false;
        if (reach(step, changed))
            return step;
        if (changed)
            continue;
        if (!settle(step))
            return {};
        if (step.kind != Step::Kind::Done)
            return step;
    }
}

QList<ModPlan::Pick> ModPlan::picks() const
{
    QList<Pick> out;
    for (const auto& project : m_reached) {
        const auto& e = entry(project);
        out << Pick{ project, e.versions[e.current], e.installed >= 0 ? m_installed[e.installed].file : QString(), e.wanted };
    }
    return out;
}

QStringList ModPlan::notes() const
{
    QStringList out;
    for (const auto& project : m_reached) {
        const auto& e = entry(project);
        const QString version = jarOf(e)->mod.version;
        if (e.installed >= 0)
            out << QObject::tr("%1 was updated from %2 to %3, since %4.")
                       .arg(nameOf(e), m_installed[e.installed].jar.mod.version, version, e.because);
        else if (!e.why.isEmpty())
            out << QObject::tr("%1 %2 was used instead of %3 (%4).").arg(nameOf(e), version, e.passedOver, e.why);
        else if (!e.because.isEmpty())
            out << QObject::tr("%1 %2 was picked, since %3.").arg(nameOf(e), version, e.because);
    }
    return out;
}

QStringList ModPlan::leftOut() const
{
    QStringList out;
    for (const auto& project : m_wanted) {
        const auto& e = entry(project);
        if (!e.broken.isEmpty())
            out << QObject::tr("%1 (%2)").arg(nameOf(e), e.broken);
        else if (e.current < 0)
            out << QObject::tr("%1 %2 (%3)").arg(nameOf(e), e.passedOver, e.why);
    }
    // Modrinth can list a library that has nothing for this version and isn't needed there, so that alone stops nothing
    for (const auto& project : m_reached)
        for (const auto& required : requiredProjects(entry(project).versions[entry(project).current])) {
            const auto it = m_entries.constFind(required);
            const QString line = QObject::tr("a required library (%1, nothing for this Minecraft version)").arg(required);
            if (it != m_entries.constEnd() && it->installed < 0 && it->versions.isEmpty() && !out.contains(line))
                out << line;
        }
    return out;
}

int ModPlan::fetched() const
{
    int n = 0;
    for (const auto& project : m_reached)
        n += jarOf(entry(project)) != nullptr;
    return n;
}

int ModPlan::total() const
{
    return int(m_reached.size());
}
