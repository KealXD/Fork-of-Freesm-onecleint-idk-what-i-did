// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  Format-preserving reader/writer for mod config files
 */

#include "ConfigDocument.h"

#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSaveFile>

#include <algorithm>
#include <functional>

namespace {

const QRegularExpression kInt(QStringLiteral(R"(^[-+]?(\d+|0[xX][0-9a-fA-F]+)$)"));
const QRegularExpression kFloat(QStringLiteral(R"(^[-+]?(\d+\.\d*|\.\d+|\d+)([eE][-+]?\d+)?$)"));

ConfigEntry::Type inferType(const QString& raw, bool caseInsensitiveBool = false)
{
    const QString v = raw.trimmed();
    if (v == "true" || v == "false" || (caseInsensitiveBool && (v.compare("true", Qt::CaseInsensitive) == 0 || v.compare("false", Qt::CaseInsensitive) == 0)))
        return ConfigEntry::Type::Bool;
    if (kInt.match(v).hasMatch())
        return ConfigEntry::Type::Int;
    if (kFloat.match(v).hasMatch())
        return ConfigEntry::Type::Float;
    return ConfigEntry::Type::String;
}

QString unescapeJson(const QString& body)
{
    QString out;
    out.reserve(body.size());
    for (int i = 0; i < body.size(); ++i) {
        const QChar c = body[i];
        if (c != '\\' || i + 1 >= body.size()) {
            out += c;
            continue;
        }
        const QChar n = body[++i];
        switch (n.unicode()) {
            case 'n': out += '\n'; break;
            case 't': out += '\t'; break;
            case 'r': out += '\r'; break;
            case 'b': out += '\b'; break;
            case 'f': out += '\f'; break;
            case 'u':
                if (i + 4 < body.size() + 0) {
                    bool ok = false;
                    const ushort code = body.mid(i + 1, 4).toUShort(&ok, 16);
                    if (ok) {
                        out += QChar(code);
                        i += 4;
                        break;
                    }
                }
                out += n;
                break;
            default: out += n; break;
        }
    }
    return out;
}

QString escapeQuoted(const QString& value, QChar quote)
{
    QString out;
    for (const QChar c : value) {
        if (c == '\\' || c == quote)
            out += '\\', out += c;
        else if (c == '\n')
            out += "\\n";
        else if (c == '\t')
            out += "\\t";
        else if (c == '\r')
            out += "\\r";
        else
            out += c;
    }
    return out;
}

/** Index just past the bracket matching the one at pos (strings and comments are skipped). */
int matchBracket(const QString& s, int pos)
{
    const QChar open = s[pos];
    const QChar close = open == '[' ? ']' : '}';
    int depth = 0;
    for (int i = pos; i < s.size(); ++i) {
        const QChar c = s[i];
        if (c == '"' || c == '\'') {
            for (++i; i < s.size() && s[i] != c; ++i)
                if (s[i] == '\\')
                    ++i;
            continue;
        }
        if (c == '#' && open == '[') {  // TOML comment inside a multi-line array
            while (i < s.size() && s[i] != '\n')
                ++i;
            continue;
        }
        if (c == '/' && i + 1 < s.size() && s[i + 1] == '/') {
            while (i < s.size() && s[i] != '\n')
                ++i;
            continue;
        }
        if (c == open || c == (open == '[' ? '{' : '['))
            ++depth;
        else if (c == close || c == (open == '[' ? '}' : ']')) {
            if (--depth == 0)
                return i + 1;
        }
    }
    return s.size();
}

QString cleanComment(QString c)
{
    QStringList lines;
    for (QString l : c.split('\n')) {
        l = l.trimmed();
        while (l.startsWith('#') || l.startsWith(';') || l.startsWith('!') || l.startsWith("//") || l.startsWith('*') || l.startsWith("/*"))
            l = l.mid(l.startsWith("//") || l.startsWith("/*") ? 2 : 1).trimmed();
        if (l.endsWith("*/"))
            l.chop(2);
        l = l.trimmed();
        if (!l.isEmpty())
            lines << l;
    }
    return lines.join('\n');
}

}  // namespace

// ------------------------------------------------------------------------------------------------ public

ConfigDocument::Format ConfigDocument::formatFor(const QString& fileName)
{
    const QFileInfo fi(fileName);
    const QString name = fi.fileName().toLower();
    const QString ext = fi.suffix().toLower();
    if (name == "options.txt" || name == "optionsof.txt" || name == "optionsshaders.txt")
        return Format::Options;
    if (ext == "json" || ext == "json5" || ext == "jsonc" || ext == "hjson")
        return Format::Json;
    if (ext == "toml")
        return Format::Toml;
    if (ext == "properties" || ext == "cfg" || ext == "ini" || ext == "conf")
        return Format::Properties;
    if (ext == "yml" || ext == "yaml")
        return Format::Yaml;
    return Format::Unknown;
}

bool ConfigDocument::load(const QString& path, QString* error)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (error)
            *error = f.errorString();
        return false;
    }
    m_path = path;
    parse(QString::fromUtf8(f.readAll()), formatFor(path));
    return true;
}

void ConfigDocument::parse(const QString& text, Format format)
{
    m_text = text;
    m_format = format;
    m_entries.clear();
    m_edits.clear();
    switch (format) {
        case Format::Json: parseJson(); break;
        case Format::Toml: parseToml(); break;
        case Format::Properties: parseProperties(); break;
        case Format::Yaml: parseYaml(); break;
        case Format::Options: parseOptions(); break;
        case Format::Unknown: break;
    }
}

void ConfigDocument::set(int index, const QString& value)
{
    if (index < 0 || index >= m_entries.size())
        return;
    if (value == m_entries[index].value)
        m_edits.remove(index);
    else
        m_edits[index] = value;
}

QString ConfigDocument::value(int index) const
{
    return m_edits.contains(index) ? m_edits.value(index) : m_entries.value(index).value;
}

QString ConfigDocument::encode(const ConfigEntry& e, const QString& value) const
{
    if (e.type == ConfigEntry::Type::String && !e.quote.isNull())
        return e.quote + escapeQuoted(value, e.quote) + e.quote;
    if (e.type == ConfigEntry::Type::Bool && m_format == Format::Properties) {
        // keep the file's own spelling (TRUE / True / true)
        const QString old = m_text.mid(e.start, e.length);
        if (old == old.toUpper())
            return value.toUpper();
        if (old.at(0).isUpper())
            return value.left(1).toUpper() + value.mid(1);
    }
    return value;
}

QString ConfigDocument::text() const
{
    if (m_edits.isEmpty())
        return m_text;
    QString out = m_text;
    // apply from the end so earlier offsets stay valid
    QList<int> keys = m_edits.keys();
    std::sort(keys.begin(), keys.end(), [this](int a, int b) { return m_entries[a].start > m_entries[b].start; });
    for (int idx : keys) {
        const auto& e = m_entries[idx];
        out.replace(e.start, e.length, encode(e, m_edits.value(idx)));
    }
    return out;
}

bool ConfigDocument::save(QString* error)
{
    if (m_path.isEmpty())
        return false;
    if (!isModified())
        return true;
    const QString bak = m_path + ".bak";
    QFile::remove(bak);
    QFile::copy(m_path, bak);
    QSaveFile f(m_path);
    if (!f.open(QIODevice::WriteOnly)) {
        if (error)
            *error = f.errorString();
        return false;
    }
    f.write(text().toUtf8());
    if (!f.commit()) {
        if (error)
            *error = f.errorString();
        return false;
    }
    parse(text(), m_format);
    return true;
}

void ConfigDocument::addEntry(ConfigEntry e)
{
    e.comment = cleanComment(e.comment);
    static const QRegularExpression range(QStringLiteral(R"(range:\s*([-+]?[\d.eE]+)\s*~\s*([-+]?[\d.eE]+))"),
                                          QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression allowed(QStringLiteral(R"(allowed values:\s*(.+))"), QRegularExpression::CaseInsensitiveOption);
    if (auto m = range.match(e.comment); m.hasMatch()) {
        bool a = false, b = false;
        const double lo = m.captured(1).toDouble(&a), hi = m.captured(2).toDouble(&b);
        if (a && b && hi > lo && hi - lo < 1e9) {
            e.hasRange = true;
            e.min = lo;
            e.max = hi;
        }
    }
    if (auto m = allowed.match(e.comment); m.hasMatch()) {
        for (auto o : m.captured(1).split(',', Qt::SkipEmptyParts))
            if (!(o = o.trimmed().remove('"')).isEmpty())
                e.options << o;
    }
    m_entries.push_back(e);
}

// ------------------------------------------------------------------------------------------------ JSON

void ConfigDocument::parseJson()
{
    const QString& s = m_text;
    int i = 0;
    QString pending;  // comments seen since the last value

    auto skip = [&]() {
        while (i < s.size()) {
            const QChar c = s[i];
            if (c.isSpace() || c == ',') {
                ++i;
            } else if (c == '/' && i + 1 < s.size() && s[i + 1] == '/') {
                const int end = s.indexOf('\n', i);
                pending += s.mid(i, (end < 0 ? s.size() : end) - i) + '\n';
                i = end < 0 ? s.size() : end;
            } else if (c == '/' && i + 1 < s.size() && s[i + 1] == '*') {
                const int end = s.indexOf("*/", i + 2);
                pending += s.mid(i, (end < 0 ? s.size() : end + 2) - i) + '\n';
                i = end < 0 ? s.size() : end + 2;
            } else if (c == '#') {
                const int end = s.indexOf('\n', i);
                pending += s.mid(i, (end < 0 ? s.size() : end) - i) + '\n';
                i = end < 0 ? s.size() : end;
            } else {
                break;
            }
        }
    };
    auto readString = [&](int& pos) {
        const QChar q = s[pos];
        const int begin = ++pos;
        while (pos < s.size() && s[pos] != q) {
            if (s[pos] == '\\')
                ++pos;
            ++pos;
        }
        const QString body = s.mid(begin, pos - begin);
        ++pos;  // closing quote
        return unescapeJson(body);
    };

    std::function<void(const QStringList&)> parseObject = [&](const QStringList& section) {
        ++i;  // '{'
        while (true) {
            skip();
            if (i >= s.size())
                return;
            if (s[i] == '}') {
                ++i;
                return;
            }
            const QString comment = pending;
            pending.clear();
            QString key;
            if (s[i] == '"' || s[i] == '\'') {
                key = readString(i);
            } else {
                const int b = i;
                while (i < s.size() && s[i] != ':' && !s[i].isSpace())
                    ++i;
                key = s.mid(b, i - b);
            }
            skip();
            if (i < s.size() && s[i] == ':')
                ++i;
            skip();
            if (i >= s.size())
                return;
            pending.clear();
            ConfigEntry e;
            e.section = section;
            e.key = key;
            e.comment = comment;
            const QChar c = s[i];
            if (c == '{') {
                parseObject(section + QStringList{ key });
                continue;
            }
            e.start = i;
            if (c == '[') {
                i = matchBracket(s, i);
                e.type = ConfigEntry::Type::Raw;
                e.length = i - e.start;
                e.value = s.mid(e.start, e.length);
            } else if (c == '"' || c == '\'') {
                e.quote = c;
                e.value = readString(i);
                e.type = ConfigEntry::Type::String;
                e.length = i - e.start;
            } else {
                while (i < s.size() && !QStringLiteral(",}]").contains(s[i]) && !s[i].isSpace() &&
                       !(s[i] == '/' && i + 1 < s.size() && (s[i + 1] == '/' || s[i + 1] == '*')))
                    ++i;
                e.length = i - e.start;
                e.value = s.mid(e.start, e.length);
                e.type = e.value == "null" ? ConfigEntry::Type::Raw : inferType(e.value);
                if (e.type == ConfigEntry::Type::String)
                    e.type = ConfigEntry::Type::Raw;  // NaN, Infinity, ...
            }
            addEntry(e);
        }
    };

    skip();
    if (i < s.size() && s[i] == '{')
        parseObject({});
}

// ------------------------------------------------------------------------------------------------ TOML

void ConfigDocument::parseToml()
{
    const QString& s = m_text;
    QStringList section;
    QString pending;
    int i = 0;
    auto splitKey = [](const QString& raw) {
        QStringList parts;
        QString cur;
        QChar q;
        for (const QChar c : raw) {
            if (!q.isNull()) {
                if (c == q)
                    q = QChar();
                else
                    cur += c;
            } else if (c == '"' || c == '\'') {
                q = c;
            } else if (c == '.') {
                parts << cur.trimmed();
                cur.clear();
            } else {
                cur += c;
            }
        }
        parts << cur.trimmed();
        return parts;
    };

    while (i < s.size()) {
        int lineEnd = s.indexOf('\n', i);
        if (lineEnd < 0)
            lineEnd = s.size();
        const QString line = s.mid(i, lineEnd - i);
        const QString t = line.trimmed();
        const int indent = line.indexOf(QRegularExpression("\\S"));
        if (t.isEmpty()) {
            pending.clear();
            i = lineEnd + 1;
            continue;
        }
        if (t.startsWith('#')) {
            pending += t + '\n';
            i = lineEnd + 1;
            continue;
        }
        if (t.startsWith('[')) {
            QString name = t.startsWith("[[") ? t.mid(2, t.indexOf("]]") - 2) : t.mid(1, t.indexOf(']') - 1);
            section = splitKey(name);
            pending.clear();
            i = lineEnd + 1;
            continue;
        }
        // key = value (find '=' outside quotes)
        int eq = -1;
        QChar q;
        for (int k = 0; k < line.size(); ++k) {
            const QChar c = line[k];
            if (!q.isNull()) {
                if (c == q)
                    q = QChar();
            } else if (c == '"' || c == '\'') {
                q = c;
            } else if (c == '=') {
                eq = k;
                break;
            }
        }
        if (eq < 0) {
            i = lineEnd + 1;
            continue;
        }
        QStringList keyParts = splitKey(line.left(eq).trimmed());
        ConfigEntry e;
        e.key = keyParts.takeLast();
        e.section = section + keyParts;
        e.comment = pending;
        pending.clear();
        int v = i + eq + 1;
        while (v < s.size() && (s[v] == ' ' || s[v] == '\t'))
            ++v;
        e.start = v;
        int next = lineEnd + 1;
        if (s.mid(v, 3) == "\"\"\"" || s.mid(v, 3) == "'''") {
            const int close = s.indexOf(s.mid(v, 3), v + 3);
            const int end = close < 0 ? s.size() : close + 3;
            e.type = ConfigEntry::Type::Raw;
            e.length = end - v;
            e.value = s.mid(v, e.length);
            const int le = s.indexOf('\n', end);
            next = le < 0 ? s.size() : le + 1;
        } else if (v < s.size() && (s[v] == '"' || s[v] == '\'')) {
            const QChar qq = s[v];
            int p = v + 1;
            while (p < s.size() && s[p] != qq && s[p] != '\n') {
                if (qq == '"' && s[p] == '\\')
                    ++p;
                ++p;
            }
            e.quote = qq;
            e.type = ConfigEntry::Type::String;
            const QString body = s.mid(v + 1, p - v - 1);
            e.value = qq == '"' ? unescapeJson(body) : body;
            e.length = p + 1 - v;
        } else if (v < s.size() && (s[v] == '[' || s[v] == '{')) {
            const int end = matchBracket(s, v);
            e.type = ConfigEntry::Type::Raw;
            e.length = end - v;
            e.value = s.mid(v, e.length);
            const int le = s.indexOf('\n', end);
            next = le < 0 ? s.size() : le + 1;
        } else {
            int p = v;
            while (p < lineEnd && s[p] != '#')
                ++p;
            QString raw = s.mid(v, p - v);
            const int trimmedLen = raw.size() - (raw.size() - raw.trimmed().size());  // drop trailing spaces
            raw = raw.trimmed();
            e.length = raw.size();
            Q_UNUSED(trimmedLen);
            e.value = raw;
            e.type = inferType(raw);
            if (e.type == ConfigEntry::Type::String)
                e.type = ConfigEntry::Type::Raw;  // dates, inf, nan
        }
        Q_UNUSED(indent);
        addEntry(e);
        i = next;
    }
}

// ------------------------------------------------------------------------------------------------ properties / cfg / ini

void ConfigDocument::parseProperties()
{
    const QString& s = m_text;
    QStringList section;
    QString pending;
    static const QRegularExpression forgeTyped(QStringLiteral(R"(^([BIDSL]):(.+)$)"));
    int i = 0;
    bool inList = false;
    while (i < s.size()) {
        int lineEnd = s.indexOf('\n', i);
        if (lineEnd < 0)
            lineEnd = s.size();
        QString line = s.mid(i, lineEnd - i);
        if (line.endsWith('\r'))
            line.chop(1);
        const QString t = line.trimmed();
        const int lineStart = i;
        i = lineEnd + 1;
        if (inList) {
            if (t.startsWith('>'))
                inList = false;
            continue;
        }
        if (t.isEmpty()) {
            pending.clear();
            continue;
        }
        if (t.startsWith('#') || t.startsWith('!') || t.startsWith(';')) {
            pending += t + '\n';
            continue;
        }
        if (t.startsWith('[') && t.endsWith(']')) {
            section = QStringList{ t.mid(1, t.size() - 2).trimmed() };
            pending.clear();
            continue;
        }
        if (t.endsWith('{')) {  // old Forge cfg category
            QString name = t.chopped(1).trimmed();
            name.remove('"');
            section << name;
            pending.clear();
            continue;
        }
        if (t == "}") {
            if (!section.isEmpty())
                section.removeLast();
            continue;
        }
        if (t.endsWith('<')) {  // Forge list, not editable here
            inList = true;
            pending.clear();
            continue;
        }
        const int eq = line.indexOf('=');
        const int colon = line.indexOf(':');
        int sep = eq;
        if (!forgeTyped.match(t).hasMatch() && colon >= 0 && (eq < 0 || colon < eq))
            sep = colon;
        if (sep < 0)
            continue;
        QString key = line.left(sep).trimmed();
        ConfigEntry e;
        e.section = section;
        e.comment = pending;
        pending.clear();
        QChar forgeType;
        if (auto m = forgeTyped.match(key); m.hasMatch()) {
            forgeType = m.captured(1)[0];
            key = m.captured(2).trimmed();
        }
        key.remove('"');
        e.key = key;
        int v = lineStart + sep + 1;
        while (v < lineStart + line.size() && (s[v] == ' ' || s[v] == '\t'))
            ++v;
        QString raw = s.mid(v, lineStart + line.size() - v);
        while (raw.endsWith(' ') || raw.endsWith('\t'))
            raw.chop(1);
        e.start = v;
        e.length = raw.size();
        e.value = raw;
        if (forgeType == 'B')
            e.type = ConfigEntry::Type::Bool;
        else if (forgeType == 'I' || forgeType == 'L')
            e.type = ConfigEntry::Type::Int;
        else if (forgeType == 'D')
            e.type = ConfigEntry::Type::Float;
        else if (forgeType == 'S')
            e.type = ConfigEntry::Type::String;
        else
            e.type = inferType(raw, true);
        if (e.type == ConfigEntry::Type::Bool)
            e.value = raw.toLower();
        addEntry(e);
    }
}

// ------------------------------------------------------------------------------------------------ YAML (maps of scalars)

void ConfigDocument::parseYaml()
{
    const QString& s = m_text;
    struct Level {
        int indent;
        QString name;
    };
    QVector<Level> stack;
    QString pending;
    int i = 0;
    int blockIndent = -1;  // skipping a block scalar / list deeper than this
    while (i < s.size()) {
        int lineEnd = s.indexOf('\n', i);
        if (lineEnd < 0)
            lineEnd = s.size();
        QString line = s.mid(i, lineEnd - i);
        if (line.endsWith('\r'))
            line.chop(1);
        const int lineStart = i;
        i = lineEnd + 1;
        const QString t = line.trimmed();
        if (t.isEmpty()) {
            pending.clear();
            continue;
        }
        int indent = 0;
        while (indent < line.size() && line[indent] == ' ')
            ++indent;
        if (blockIndent >= 0) {
            if (indent > blockIndent)
                continue;
            blockIndent = -1;
        }
        if (t.startsWith('#')) {
            pending += t + '\n';
            continue;
        }
        if (t.startsWith("- ") || t == "-" || t.startsWith("---")) {
            continue;
        }
        while (!stack.isEmpty() && stack.last().indent >= indent)
            stack.removeLast();
        int colon = -1;
        QChar q;
        for (int k = 0; k < line.size(); ++k) {
            const QChar c = line[k];
            if (!q.isNull()) {
                if (c == q)
                    q = QChar();
            } else if (c == '"' || c == '\'') {
                q = c;
            } else if (c == ':' && (k + 1 == line.size() || line[k + 1] == ' ')) {
                colon = k;
                break;
            }
        }
        if (colon < 0)
            continue;
        QString key = line.left(colon).trimmed();
        key.remove('"').remove('\'');
        int v = lineStart + colon + 1;
        while (v < lineStart + line.size() && s[v] == ' ')
            ++v;
        QString rest = s.mid(v, lineStart + line.size() - v);
        QStringList section;
        for (const auto& l : stack)
            section << l.name;
        if (rest.isEmpty() || rest.startsWith('#')) {
            stack.push_back({ indent, key });
            pending.clear();
            continue;
        }
        ConfigEntry e;
        e.section = section;
        e.key = key;
        e.comment = pending;
        pending.clear();
        e.start = v;
        if (rest.startsWith('|') || rest.startsWith('>')) {
            blockIndent = indent;
            continue;
        }
        if (rest.startsWith('"') || rest.startsWith('\'')) {
            const QChar qq = rest[0];
            int p = 1;
            while (p < rest.size() && rest[p] != qq) {
                if (qq == '"' && rest[p] == '\\')
                    ++p;
                ++p;
            }
            e.quote = qq;
            e.type = ConfigEntry::Type::String;
            e.value = qq == '"' ? unescapeJson(rest.mid(1, p - 1)) : rest.mid(1, p - 1);
            e.length = p + 1;
        } else if (rest.startsWith('[') || rest.startsWith('{')) {
            e.type = ConfigEntry::Type::Raw;
            e.value = rest;
            e.length = rest.size();
        } else {
            const int hash = rest.indexOf(" #");
            QString raw = (hash >= 0 ? rest.left(hash) : rest).trimmed();
            e.value = raw;
            e.length = raw.size();
            e.type = inferType(raw, true);
            if (e.type == ConfigEntry::Type::Bool)
                e.value = raw.toLower();
        }
        addEntry(e);
    }
}

// ------------------------------------------------------------------------------------------------ options.txt

void ConfigDocument::parseOptions()
{
    const QString& s = m_text;
    int i = 0;
    while (i < s.size()) {
        int lineEnd = s.indexOf('\n', i);
        if (lineEnd < 0)
            lineEnd = s.size();
        QString line = s.mid(i, lineEnd - i);
        if (line.endsWith('\r'))
            line.chop(1);
        const int lineStart = i;
        i = lineEnd + 1;
        const int colon = line.indexOf(':');
        if (colon <= 0)
            continue;
        ConfigEntry e;
        e.key = line.left(colon);
        e.start = lineStart + colon + 1;
        const QString raw = line.mid(colon + 1);
        e.length = raw.size();
        if (raw.startsWith('"') && raw.endsWith('"') && raw.size() >= 2) {
            e.quote = '"';
            e.type = ConfigEntry::Type::String;
            e.value = unescapeJson(raw.mid(1, raw.size() - 2));
        } else if (raw.startsWith('[') || raw.startsWith('{')) {
            e.type = ConfigEntry::Type::Raw;
            e.value = raw;
        } else {
            e.type = inferType(raw);
            e.value = raw;
        }
        addEntry(e);
    }
}
