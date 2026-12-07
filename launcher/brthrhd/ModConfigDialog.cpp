// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  Platinum: Mod Config Studio
 */

#include "ModConfigDialog.h"

#include <QCheckBox>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QSaveFile>
#include <QShortcut>
#include <QSplitter>
#include <QSyntaxHighlighter>
#include <QVBoxLayout>

#include "BaseInstance.h"
#include "DesktopServices.h"
#include "FileSystem.h"
#include "minecraft/MinecraftInstance.h"
#include "ui/lobby/LobbyUtils.h"

namespace {

const QStringList kExtensions = { "json", "json5", "toml", "cfg", "properties", "txt", "yml", "yaml", "ini", "conf", "snbt" };

/** Keys, strings, numbers, booleans, [sections] and comments for the usual config formats. */
class ConfigHighlighter : public QSyntaxHighlighter {
   public:
    ConfigHighlighter(QTextDocument* doc, bool platinum) : QSyntaxHighlighter(doc)
    {
        auto fmt = [](const QColor& c, bool bold = false, bool italic = false) {
            QTextCharFormat f;
            f.setForeground(c);
            if (bold)
                f.setFontWeight(QFont::Bold);
            f.setFontItalic(italic);
            return f;
        };
        const QColor key = platinum ? QColor("#ffffff") : QColor("#c4b5fd");
        const QColor str = platinum ? QColor("#b8c0cc") : QColor("#86efac");
        const QColor num = platinum ? QColor("#d9dde4") : QColor("#fbbf24");
        const QColor sec = platinum ? QColor("#ffffff") : QColor("#f472b6");
        m_rules = {
            { QRegularExpression(R"(^\s*\[[^\]]*\]\s*$)"), fmt(sec, true) },
            { QRegularExpression(R"(^\s*"?[\w.\-:/ ]+"?\s*(?=[=:]))"), fmt(key, true) },
            { QRegularExpression(R"("(?:[^"\\]|\\.)*")"), fmt(str) },
            { QRegularExpression(R"(\b-?\d+(\.\d+)?([eE][+-]?\d+)?[dDfFlLbBsS]?\b)"), fmt(num) },
            { QRegularExpression(R"(\b(true|false|null|on|off|yes|no)\b)", QRegularExpression::CaseInsensitiveOption), fmt(num, true) },
            { QRegularExpression(R"((^\s*[#;!].*$)|(\s//.*$)|(^\s*//.*$))"), fmt(QColor("#6b7280"), false, true) },
        };
    }

   protected:
    void highlightBlock(const QString& text) override
    {
        for (const auto& [re, format] : m_rules) {
            auto it = re.globalMatch(text);
            while (it.hasNext()) {
                const auto m = it.next();
                setFormat(m.capturedStart(), m.capturedLength(), format);
            }
        }
    }

   private:
    QList<QPair<QRegularExpression, QTextCharFormat>> m_rules;
};

}  // namespace

QStringList ModConfigDialog::findConfigFiles(const QString& root)
{
    QStringList out;
    const QDir base(root);
    QDirIterator it(root, QDir::Files | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QFileInfo fi(it.next());
        if (!kExtensions.contains(fi.suffix().toLower()) || fi.size() > 4 * 1024 * 1024)
            continue;
        out << base.relativeFilePath(fi.absoluteFilePath());
    }
    out.sort(Qt::CaseInsensitive);
    return out;
}

ModConfigDialog::ModConfigDialog(BaseInstance* instance, const LobbyStyle& style, QWidget* parent) : QDialog(parent)
{
    setWindowTitle(tr("Raw Config Editor"));
    resize(1100, 700);
    LobbyUtils::applyStyle(this, style);
    setStyleSheet(styleSheet() + QString("\n#lobbyRoot { background: %1; }").arg(style.platinum ? "#060607" : style.tungsten ? "#0a1430" : "#14121e"));

    QString gameRoot = instance ? instance->instanceRoot() : QString();
    if (auto mc = dynamic_cast<MinecraftInstance*>(instance))
        gameRoot = mc->gameRoot();
    m_root = FS::PathCombine(gameRoot, "config");

    auto root = new QVBoxLayout(this);
    root->setContentsMargins(22, 18, 22, 18);
    root->setSpacing(10);
    root->addWidget(LobbyUtils::label(tr("RAW CONFIG EDITOR"), "title", this));
    root->addWidget(LobbyUtils::label(tr("%1  •  %2").arg(instance ? instance->name() : QString(), m_root), "muted", this));

    auto split = new QSplitter(this);
    auto left = new QWidget(split);
    auto ll = new QVBoxLayout(left);
    ll->setContentsMargins(0, 0, 8, 0);
    m_search = new QLineEdit(left);
    m_search->setPlaceholderText(tr("Search configs…"));
    m_search->setClearButtonEnabled(true);
    m_inside = new QCheckBox(tr("Search inside files"), left);
    m_list = new QListWidget(left);
    ll->addWidget(m_search);
    ll->addWidget(m_inside);
    ll->addWidget(m_list, 1);

    auto right = new QWidget(split);
    auto rl = new QVBoxLayout(right);
    rl->setContentsMargins(8, 0, 0, 0);
    m_fileLabel = LobbyUtils::label(tr("Pick a config file on the left."), "subtitle", right);
    m_editor = new QPlainTextEdit(right);
    QFont mono = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    mono.setPointSize(qMax(10, mono.pointSize()));
    m_editor->setFont(mono);
    m_editor->setLineWrapMode(QPlainTextEdit::NoWrap);
    m_editor->setTabStopDistance(QFontMetricsF(mono).horizontalAdvance(' ') * 4);
    m_editor->setEnabled(false);
    new ConfigHighlighter(m_editor->document(), style.platinum);
    rl->addWidget(m_fileLabel);
    rl->addWidget(m_editor, 1);
    split->addWidget(left);
    split->addWidget(right);
    split->setStretchFactor(0, 1);
    split->setStretchFactor(1, 3);
    root->addWidget(split, 1);

    auto buttons = new QHBoxLayout();
    m_status = LobbyUtils::label(QString(), "muted", this);
    auto folder = LobbyUtils::button(tr("Open folder"), this);
    auto refresh = LobbyUtils::button(tr("Refresh"), this);
    m_revert = LobbyUtils::button(tr("Revert"), this);
    m_save = LobbyUtils::button(tr("Save  (Ctrl+S)"), this, "lobbyAccent");
    auto close = LobbyUtils::button(tr("Close"), this);
    buttons->addWidget(m_status, 1);
    for (auto b : { folder, refresh, m_revert, m_save, close })
        buttons->addWidget(b);
    root->addLayout(buttons);

    connect(m_search, &QLineEdit::textChanged, this, &ModConfigDialog::applyFilter);
    connect(m_inside, &QCheckBox::toggled, this, &ModConfigDialog::applyFilter);
    connect(m_list, &QListWidget::currentTextChanged, this, [this](const QString& rel) {
        if (rel.isEmpty() || rel == m_current)
            return;
        if (!confirmDiscard()) {
            QSignalBlocker b(m_list);
            const auto items = m_list->findItems(m_current, Qt::MatchExactly);
            if (!items.isEmpty())
                m_list->setCurrentItem(items.first());
            return;
        }
        openFile(rel);
    });
    connect(m_editor, &QPlainTextEdit::textChanged, this, &ModConfigDialog::updateTitle);
    connect(m_save, &QPushButton::clicked, this, &ModConfigDialog::save);
    connect(m_revert, &QPushButton::clicked, this, [this] {
        if (!m_current.isEmpty())
            m_editor->setPlainText(m_loadedText);
    });
    connect(folder, &QPushButton::clicked, this, [this] { DesktopServices::openPath(m_root, true); });
    connect(refresh, &QPushButton::clicked, this, &ModConfigDialog::reloadList);
    connect(close, &QPushButton::clicked, this, &ModConfigDialog::reject);
    new QShortcut(QKeySequence::Save, this, [this] { save(); });
    new QShortcut(QKeySequence::Find, this, [this] { m_search->setFocus(); });

    reloadList();
    updateTitle();
}

void ModConfigDialog::selectFile(const QString& relative)
{
    const auto items = m_list->findItems(relative, Qt::MatchExactly);
    if (!items.isEmpty())
        m_list->setCurrentItem(items.first());
}

void ModConfigDialog::reloadList()
{
    m_list->clear();
    const auto files = findConfigFiles(m_root);
    for (const auto& f : files)
        m_list->addItem(f);
    if (files.isEmpty())
        m_status->setText(tr("No config files yet. Start the game once with your mods so they create them."));
    else
        m_status->setText(tr("%n config file(s)", "", files.size()));
    applyFilter();
}

void ModConfigDialog::applyFilter()
{
    const auto needle = m_search->text().trimmed();
    for (int i = 0; i < m_list->count(); ++i) {
        auto item = m_list->item(i);
        bool show = needle.isEmpty() || item->text().contains(needle, Qt::CaseInsensitive);
        if (!show && m_inside->isChecked()) {
            QFile f(FS::PathCombine(m_root, item->text()));
            if (f.open(QIODevice::ReadOnly))
                show = QString::fromUtf8(f.readAll()).contains(needle, Qt::CaseInsensitive);
        }
        item->setHidden(!show);
    }
}

void ModConfigDialog::openFile(const QString& relative)
{
    QFile f(FS::PathCombine(m_root, relative));
    if (!f.open(QIODevice::ReadOnly)) {
        m_status->setText(tr("Can't read %1").arg(relative));
        return;
    }
    m_current = relative;
    m_loadedText = QString::fromUtf8(f.readAll());
    m_editor->setEnabled(true);
    m_editor->setPlainText(m_loadedText);
    // jump to the first match of the search
    const auto needle = m_search->text().trimmed();
    if (!needle.isEmpty())
        m_editor->find(needle);
    updateTitle();
}

void ModConfigDialog::updateTitle()
{
    const bool dirty = !m_current.isEmpty() && m_editor->toPlainText() != m_loadedText;
    m_fileLabel->setText(m_current.isEmpty() ? tr("Pick a config file on the left.") : (dirty ? "● " : "") + m_current);
    m_save->setEnabled(dirty);
    m_revert->setEnabled(dirty);
}

bool ModConfigDialog::save()
{
    if (m_current.isEmpty())
        return true;
    const auto text = m_editor->toPlainText();
    const auto path = FS::PathCombine(m_root, m_current);
    if (QFileInfo(path).suffix().compare("json", Qt::CaseInsensitive) == 0) {
        QJsonParseError err;
        QJsonDocument::fromJson(text.toUtf8(), &err);
        if (err.error != QJsonParseError::NoError) {
            int line = 1;
            for (int i = 0; i < err.offset && i < text.size(); ++i)
                line += text[i] == '\n';
            if (QMessageBox::warning(this, tr("Invalid JSON"),
                                     tr("This file isn't valid JSON (line %1: %2). The mod may reset it. Save anyway?")
                                         .arg(line)
                                         .arg(err.errorString()),
                                     QMessageBox::Save | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Save)
                return false;
        }
    }
    // one backup of the original next to the file, the first time it's changed
    const auto backup = path + ".bak";
    if (!QFile::exists(backup))
        QFile::copy(path, backup);
    QSaveFile out(path);
    if (!out.open(QIODevice::WriteOnly) || out.write(text.toUtf8()) < 0 || !out.commit()) {
        QMessageBox::critical(this, tr("Save failed"), tr("Couldn't write %1").arg(path));
        return false;
    }
    m_loadedText = text;
    updateTitle();
    m_status->setText(tr("Saved %1 (original kept as %2.bak)").arg(m_current, QFileInfo(m_current).fileName()));
    return true;
}

bool ModConfigDialog::confirmDiscard()
{
    if (m_current.isEmpty() || m_editor->toPlainText() == m_loadedText)
        return true;
    const auto answer = QMessageBox::question(this, tr("Unsaved changes"), tr("Save the changes to %1?").arg(m_current),
                                              QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel);
    if (answer == QMessageBox::Save)
        return save();
    return answer == QMessageBox::Discard;
}

void ModConfigDialog::reject()
{
    if (confirmDiscard())
        QDialog::reject();
}
