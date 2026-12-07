// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  Reads the installed mods of an instance: id, name, icon, and the key binding names from their language files.
 *  Safe to run on a worker thread.
 */

#pragma once

#include <QHash>
#include <QImage>
#include <QList>
#include <QString>
#include <QStringList>

struct ModInfo {
    QString file;  // absolute path of the jar
    QString id;
    QString name;
    QString version;
    QString description;
    QStringList authors;
    QImage icon;
    QHash<QString, QString> lang;  // en_us strings for key bindings and config screens
    bool enabled = true;
};

namespace ModScanner {
/** Scans *.jar (and *.jar.disabled when includeDisabled) in modsDir. Blocking. */
QList<ModInfo> scan(const QString& modsDir, bool includeDisabled = false, bool readLang = true);
/** Lowercase letters and digits only, for fuzzy matching of names and file names. */
QString normalize(const QString& s);
}  // namespace ModScanner
