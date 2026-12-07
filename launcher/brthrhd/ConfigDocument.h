// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  Reads mod config files into typed settings and writes single values back in place,
 *  so comments, ordering and formatting of the file are kept.
 *
 *  Formats: JSON / JSON5 / JSONC, TOML, .properties / .cfg / .ini (incl. old Forge cfg), simple YAML,
 *  and Minecraft's options.txt.
 */

#pragma once

#include <QMap>
#include <QString>
#include <QStringList>
#include <QVector>

struct ConfigEntry {
    enum class Type { Bool, Int, Float, String, Raw };

    QStringList section;  // enclosing objects / [sections]
    QString key;
    Type type = Type::Raw;
    QString value;    // decoded value (strings without quotes)
    QString comment;  // description found next to the setting
    // hints found in comments ("Range: 0 ~ 10", "Allowed Values: A, B")
    bool hasRange = false;
    double min = 0, max = 0;
    QStringList options;

    // where the value token sits in the original text
    int start = -1;
    int length = 0;
    QChar quote;  // quote character used for a string value, or null

    QString path() const { return (section + QStringList{ key }).join('.'); }
};

class ConfigDocument {
   public:
    enum class Format { Json, Toml, Properties, Yaml, Options, Unknown };

    static Format formatFor(const QString& fileName);
    static bool isSupported(const QString& fileName) { return formatFor(fileName) != Format::Unknown; }

    bool load(const QString& path, QString* error = nullptr);
    /** Parses text directly (used by load and by tests). */
    void parse(const QString& text, Format format);

    const QString& path() const { return m_path; }
    Format format() const { return m_format; }
    const QVector<ConfigEntry>& entries() const { return m_entries; }
    /** Text of the file with all pending changes applied. */
    QString text() const;
    QString originalText() const { return m_text; }

    /** Changes one value (given decoded, e.g. without quotes). */
    void set(int index, const QString& value);
    /** Current (possibly changed) decoded value. */
    QString value(int index) const;
    bool isModified() const { return !m_edits.isEmpty(); }
    bool isModified(int index) const { return m_edits.contains(index); }
    void revert() { m_edits.clear(); }

    /** Writes the file (keeping a .bak of the previous version). */
    bool save(QString* error = nullptr);

   private:
    QString encode(const ConfigEntry& e, const QString& value) const;
    void parseJson();
    void parseToml();
    void parseProperties();
    void parseYaml();
    void parseOptions();
    void addEntry(ConfigEntry e);

    QString m_path;
    Format m_format = Format::Unknown;
    QString m_text;
    QVector<ConfigEntry> m_entries;
    QMap<int, QString> m_edits;  // index -> new decoded value
};
