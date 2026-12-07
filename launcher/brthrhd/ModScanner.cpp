// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  Installed mod scanner
 */

#include "ModScanner.h"

#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>

#include "archive/ArchiveReader.h"
#include "minecraft/mod/Mod.h"
#include "minecraft/mod/tasks/LocalModParseTask.h"

namespace ModScanner {

QString normalize(const QString& s)
{
    QString out;
    for (const QChar c : s.toLower())
        if (c.isLetterOrNumber())
            out += c;
    return out;
}

QList<ModInfo> scan(const QString& modsDir, bool includeDisabled, bool readLang)
{
    QList<ModInfo> result;
    QStringList filters{ "*.jar" };
    if (includeDisabled)
        filters << "*.jar.disabled";
    const auto files = QDir(modsDir).entryInfoList(filters, QDir::Files, QDir::Name | QDir::IgnoreCase);
    for (const QFileInfo& fi : files) {
        ModInfo info;
        info.file = fi.absoluteFilePath();
        info.enabled = !fi.fileName().endsWith(".disabled");
        Mod mod(fi);
        ModUtils::process(mod, ModUtils::ProcessingLevel::Full);
        info.id = mod.mod_id();
        info.name = mod.name();
        info.version = mod.version();
        info.description = mod.description();
        info.authors = mod.authors();
        if (info.name.isEmpty())
            info.name = fi.completeBaseName();

        const QString iconPath = mod.iconPath();
        MMCZip::ArchiveReader zip(info.file);
        zip.parse([&](MMCZip::ArchiveReader::File* f, bool& stop) {
            const QString name = f->filename();
            if (!iconPath.isEmpty() && info.icon.isNull() && name == iconPath) {
                info.icon = QImage::fromData(f->readAll());
            } else if (readLang && name.startsWith("assets/") && name.endsWith("/lang/en_us.json")) {
                const auto doc = QJsonDocument::fromJson(f->readAll());
                const auto obj = doc.object();
                for (auto it = obj.begin(); it != obj.end(); ++it)
                    if (it.key().startsWith("key.") || it.key().startsWith("category.") || it.key().contains("config") ||
                        it.key().contains("option") || it.key().contains("setting"))
                        info.lang.insert(it.key(), it.value().toString());
            } else {
                f->skip();
            }
            stop = false;
            return true;
        });
        result << info;
    }
    return result;
}

}  // namespace ModScanner
