// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  The lobby's Browse tab: search Modrinth for modpacks, mods, resource packs and shaders
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, version 3.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#include "BrowsePage.h"

#include <QAction>
#include <QComboBox>
#include <QCryptographicHash>
#include <QDesktopServices>
#include <QDir>
#include <QFutureWatcher>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QRegularExpression>
#include <QSaveFile>
#include <QScrollArea>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QUrlQuery>
#include <QVBoxLayout>
#include <QtConcurrent>

#include "Application.h"
#include "BaseInstance.h"
#include "FileSystem.h"
#include "InstanceImportTask.h"
#include "icons/IconList.h"
#include "minecraft/MinecraftInstance.h"
#include "party/PartyTypes.h"
#include "settings/SettingsObject.h"
#include "ui/lobby/LobbyUtils.h"

namespace {
const char* kApi = "https://api.modrinth.com/v2";
constexpr int kPageSize = 24;
constexpr int kCardWidth = 300;
constexpr int kIconSize = 56;

QNetworkReply* httpGet(const QString& url, QObject* owner)
{
    QNetworkRequest req{ QUrl(url) };
    req.setHeader(QNetworkRequest::UserAgentHeader, APPLICATION->getUserAgent());
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setTransferTimeout(30000);
    auto reply = APPLICATION->network()->get(req);
    reply->setParent(owner);
    return reply;
}

QNetworkReply* httpPost(const QString& url, const QByteArray& json, QObject* owner)
{
    QNetworkRequest req{ QUrl(url) };
    req.setHeader(QNetworkRequest::UserAgentHeader, APPLICATION->getUserAgent());
    req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    req.setTransferTimeout(30000);
    auto reply = APPLICATION->network()->post(req, json);
    reply->setParent(owner);
    return reply;
}

QString jsonList(const QStringList& items)
{
    return QString::fromUtf8(QJsonDocument(QJsonArray::fromStringList(items)).toJson(QJsonDocument::Compact));
}

/** Newest release, else newest beta, else newest of anything. */
QJsonObject pickVersion(const QJsonArray& versions)
{
    for (const char* type : { "release", "beta", "alpha" })
        for (const auto& v : versions)
            if (v.toObject().value("version_type").toString() == type)
                return v.toObject();
    return {};
}

QJsonObject primaryFile(const QJsonObject& version)
{
    QJsonObject file;
    for (const auto& f : version.value("files").toArray())
        if (file.isEmpty() || f.toObject().value("primary").toBool())
            file = f.toObject();
    return file;
}

QString shortCount(qint64 n)
{
    if (n >= 1000000)
        return QString::number(n / 1000000.0, 'f', n >= 10000000 ? 0 : 1) + "M";
    if (n >= 1000)
        return QString::number(n / 1000.0, 'f', n >= 10000 ? 0 : 1) + "k";
    return QString::number(n);
}

QPixmap rounded(const QPixmap& source, int size)
{
    QPixmap out(size, size);
    out.fill(Qt::transparent);
    QPainter p(&out);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    QPainterPath clip;
    clip.addRoundedRect(QRectF(0, 0, size, size), size / 5.0, size / 5.0);
    p.setClipPath(clip);
    p.drawPixmap(0, 0, source.scaled(size, size, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation));
    return out;
}

QStringList fileHashes(const QString& dir)
{
    QStringList out;
    for (const auto& info : QDir(dir).entryInfoList({ "*.jar", "*.jar.disabled", "*.zip", "*.zip.disabled" }, QDir::Files)) {
        QFile f(info.absoluteFilePath());
        if (!f.open(QIODevice::ReadOnly))
            continue;
        QCryptographicHash h(QCryptographicHash::Sha1);
        h.addData(&f);
        out << QString::fromLatin1(h.result().toHex());
    }
    return out;
}

/**
 * Puts a Modrinth project (and, for mods, the libraries it needs) into an instance folder.
 * It first asks Modrinth which of the files already there are which projects, so nothing (like a
 * second copy of Fabric API, or another version of a shader the modpack came with) is installed twice.
 */
class ContentInstaller : public QObject {
    Q_OBJECT
   public:
    ContentInstaller(QObject* parent, QString projectId, QString dir, QString mcVersion, QStringList loaders, bool isMod)
        : QObject(parent)
        , m_project(std::move(projectId))
        , m_dir(std::move(dir))
        , m_mcVersion(std::move(mcVersion))
        , m_loaders(std::move(loaders))
        , m_isMod(isMod)
    {}

    void start()
    {
        auto watcher = new QFutureWatcher<QStringList>(this);
        connect(watcher, &QFutureWatcher<QStringList>::finished, this, [this, watcher] {
            const auto hashes = watcher->result();
            watcher->deleteLater();
            if (hashes.isEmpty()) {
                fetchMain();
                return;
            }
            const QJsonObject body{ { "hashes", QJsonArray::fromStringList(hashes) }, { "algorithm", "sha1" } };
            auto reply = httpPost(QString(kApi) + "/version_files", QJsonDocument(body).toJson(QJsonDocument::Compact), this);
            connect(reply, &QNetworkReply::finished, this, [this, reply] {
                reply->deleteLater();
                if (reply->error() != QNetworkReply::NoError) {
                    fail(tr("couldn't reach Modrinth"));
                    return;
                }
                const auto obj = QJsonDocument::fromJson(reply->readAll()).object();
                for (auto it = obj.begin(); it != obj.end(); ++it)
                    m_have.insert(it.value().toObject().value("project_id").toString());
                if (m_have.contains(m_project)) {
                    emit finished(0, {}, true);
                    return;
                }
                fetchMain();
            });
        });
        const QString dir = m_dir;
        watcher->setFuture(QtConcurrent::run([dir] { return fileHashes(dir); }));
    }

   signals:
    /** added: files written; failed: what couldn't be added; already: it was there before. */
    void finished(int added, const QStringList& failed, bool already);

   private:
    QString versionsUrl(const QString& project) const
    {
        QUrlQuery q;
        if (m_isMod && !m_loaders.isEmpty())
            q.addQueryItem("loaders", jsonList(m_loaders));
        if (!m_mcVersion.isEmpty())
            q.addQueryItem("game_versions", jsonList({ m_mcVersion }));
        return QString(kApi) + "/project/" + project + "/version?" + q.toString(QUrl::FullyEncoded);
    }

    void fetchMain()
    {
        m_queued.insert(m_project);
        auto reply = httpGet(versionsUrl(m_project), this);
        connect(reply, &QNetworkReply::finished, this, [this, reply] {
            reply->deleteLater();
            if (reply->error() != QNetworkReply::NoError) {
                fail(tr("couldn't reach Modrinth"));
                return;
            }
            const auto v = pickVersion(QJsonDocument::fromJson(reply->readAll()).array());
            if (v.isEmpty()) {
                fail(tr("no version for Minecraft %1").arg(m_mcVersion));
                return;
            }
            m_queue << v;
            resolveNext();
        });
    }

    void resolveNext()
    {
        if (m_isMod)
            for (const auto& v : m_queue)
                for (const auto& d : v.value("dependencies").toArray()) {
                    const auto dep = d.toObject();
                    const QString pid = dep.value("project_id").toString();
                    if (dep.value("dependency_type").toString() == "required" && !pid.isEmpty() && !m_queued.contains(pid) &&
                        !m_have.contains(pid) && !m_pending.contains(pid))
                        m_pending << pid;
                }
        if (m_pending.isEmpty()) {
            downloadNext();
            return;
        }
        const QString pid = m_pending.takeFirst();
        m_queued.insert(pid);
        auto reply = httpGet(versionsUrl(pid), this);
        connect(reply, &QNetworkReply::finished, this, [this, reply, pid] {
            reply->deleteLater();
            const auto v = pickVersion(QJsonDocument::fromJson(reply->readAll()).array());
            if (v.isEmpty())
                m_failed << tr("a required library (%1)").arg(pid);
            else
                m_queue << v;
            resolveNext();
        });
    }

    void downloadNext()
    {
        if (m_index >= m_queue.size()) {
            emit finished(m_added, m_failed, false);
            return;
        }
        const auto v = m_queue[m_index++];
        const auto file = primaryFile(v);
        const QString name = v.value("name").toString();
        if (file.isEmpty()) {
            m_failed << name;
            downloadNext();
            return;
        }
        auto reply = httpGet(file.value("url").toString(), this);
        connect(reply, &QNetworkReply::finished, this, [this, reply, file, name] {
            reply->deleteLater();
            const QByteArray data = reply->readAll();
            const QString expected = file.value("hashes").toObject().value("sha512").toString();
            const QString fileName = QFileInfo(file.value("filename").toString()).fileName();
            bool ok = reply->error() == QNetworkReply::NoError && !data.isEmpty() && !fileName.isEmpty() && !fileName.startsWith('.');
            if (ok && !expected.isEmpty())
                ok = QCryptographicHash::hash(data, QCryptographicHash::Sha512).toHex() == expected.toLatin1();
            if (ok) {
                QDir().mkpath(m_dir);
                QSaveFile out(FS::PathCombine(m_dir, fileName));
                ok = out.open(QIODevice::WriteOnly) && out.write(data) == data.size() && out.commit();
            }
            if (ok)
                m_added++;
            else
                m_failed << name;
            downloadNext();
        });
    }

    void fail(const QString& why)
    {
        m_failed << why;
        emit finished(0, m_failed, false);
    }

    QString m_project, m_dir, m_mcVersion;
    QStringList m_loaders;
    bool m_isMod;
    QSet<QString> m_have, m_queued;
    QStringList m_pending, m_failed;
    QList<QJsonObject> m_queue;
    int m_index = 0;
    int m_added = 0;
};

}  // namespace

BrowsePage::BrowsePage(QWidget* parent) : QWidget(parent)
{
    auto col = new QVBoxLayout(this);
    col->setContentsMargins(24, 16, 24, 16);
    col->setSpacing(10);

    auto head = new QHBoxLayout();
    auto titles = new QVBoxLayout();
    titles->setSpacing(2);
    titles->addWidget(LobbyUtils::label(tr("Browse"), "title", this));
    m_context = LobbyUtils::label(QString(), "muted", this);
    m_context->setWordWrap(true);
    titles->addWidget(m_context);
    head->addLayout(titles, 1);
    m_moreSources = LobbyUtils::button(tr("More sources…"), this, "lobbyFlat");
    m_moreSources->setToolTip(tr("CurseForge, FTB, ATLauncher and Technic modpacks, in the classic window"));
    m_moreSources->hide();
    head->addWidget(m_moreSources, 0, Qt::AlignTop);
    col->addLayout(head);

    // what to look for
    auto kinds = new QHBoxLayout();
    kinds->setSpacing(6);
    const QList<QPair<Kind, QString>> kindNames{ { Kind::Modpack, tr("Modpacks") },
                                                 { Kind::Mod, tr("Mods") },
                                                 { Kind::ResourcePack, tr("Resource packs") },
                                                 { Kind::Shader, tr("Shaders") } };
    for (const auto& [kind, name] : kindNames) {
        auto b = LobbyUtils::button(name, this);
        b->setCheckable(true);
        b->setChecked(kind == m_kind);
        connect(b, &QPushButton::clicked, this, [this, kind] { setKind(kind); });
        kinds->addWidget(b);
        m_kindButtons << b;
    }
    kinds->addSpacing(12);
    m_search = new QLineEdit(this);
    m_search->setPlaceholderText(tr("Search Modrinth"));
    m_search->setClearButtonEnabled(true);
    kinds->addWidget(m_search, 1);
    m_sort = new QComboBox(this);
    m_sort->addItem(tr("Most relevant"), "relevance");
    m_sort->addItem(tr("Most downloaded"), "downloads");
    m_sort->addItem(tr("Most followed"), "follows");
    m_sort->addItem(tr("Recently updated"), "updated");
    m_sort->addItem(tr("Newest"), "newest");
    kinds->addWidget(m_sort);
    col->addLayout(kinds);

    m_status = LobbyUtils::label(QString(), "muted", this);
    m_status->setWordWrap(true);
    col->addWidget(m_status);

    m_scroll = new QScrollArea(this);
    m_scroll->setWidgetResizable(true);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_scroll->setStyleSheet("QScrollArea, QScrollArea > QWidget > QWidget { background: transparent; }");
    m_gridHost = new QWidget();
    auto hostCol = new QVBoxLayout(m_gridHost);
    hostCol->setContentsMargins(0, 0, 6, 0);
    m_grid = new QGridLayout();
    m_grid->setSpacing(10);
    hostCol->addLayout(m_grid);
    m_loadMore = LobbyUtils::button(tr("Load more"), m_gridHost);
    m_loadMore->hide();
    connect(m_loadMore, &QPushButton::clicked, this, [this] { search(true); });
    hostCol->addWidget(m_loadMore, 0, Qt::AlignHCenter);
    hostCol->addStretch(1);
    m_scroll->setWidget(m_gridHost);
    col->addWidget(m_scroll, 1);

    m_searchTimer.setSingleShot(true);
    m_searchTimer.setInterval(350);
    connect(&m_searchTimer, &QTimer::timeout, this, [this] { search(false); });
    connect(m_search, &QLineEdit::textChanged, this, [this] { m_searchTimer.start(); });
    connect(m_search, &QLineEdit::returnPressed, this, [this] {
        m_searchTimer.stop();
        search(false);
    });
    connect(m_sort, &QComboBox::currentIndexChanged, this, [this] { search(false); });
    updateContext();
}

void BrowsePage::setLobbyStyle(const LobbyStyle& style)
{
    m_style = style;
}

void BrowsePage::setMoreSourcesAction(QAction* action)
{
    if (!action)
        return;
    connect(m_moreSources, &QPushButton::clicked, action, &QAction::trigger);
    m_hasMoreSources = true;
    m_moreSources->setVisible(m_kind == Kind::Modpack);
}

void BrowsePage::setInstance(BaseInstance* instance)
{
    const QString oldVersion = m_mcVersion;
    const QStringList oldLoaders = m_loaders;
    m_instance = instance;
    m_mcVersion.clear();
    m_loaders.clear();
    m_instanceName.clear();
    if (instance) {
        const auto info = PartyInstanceInfo::fromInstance(instance);
        m_instanceName = instance->name();
        m_mcVersion = info.mcVersion;
        const QString loader = info.loader.toLower();
        if (loader.contains("quilt"))
            m_loaders = { "quilt", "fabric" };
        else if (loader.contains("neoforge"))
            m_loaders = { "neoforge" };
        else if (loader.contains("forge"))
            m_loaders = { "forge" };
        else if (loader.contains("fabric"))
            m_loaders = { "fabric" };
    }
    updateContext();
    // results for mods and the like depend on the instance
    if (m_loaded && m_kind != Kind::Modpack && (oldVersion != m_mcVersion || oldLoaders != m_loaders))
        search(false);
    else
        emit buttonsChanged();
}

void BrowsePage::activate()
{
    if (!m_loaded)
        search(false);
    m_search->setFocus();
}

void BrowsePage::setKind(Kind kind)
{
    for (int i = 0; i < m_kindButtons.size(); ++i)
        m_kindButtons[i]->setChecked(i == int(kind));
    if (kind == m_kind && m_loaded)
        return;
    m_kind = kind;
    m_moreSources->setVisible(kind == Kind::Modpack && m_hasMoreSources);
    updateContext();
    search(false);
}

void BrowsePage::updateContext()
{
    QString text;
    switch (m_kind) {
        case Kind::Modpack:
            text = tr("Modpacks from Modrinth. Install one and it becomes a new instance in your Library.");
            break;
        case Kind::Mod:
        case Kind::ResourcePack:
        case Kind::Shader: {
            const QString what = m_kind == Kind::Mod ? tr("mods") : m_kind == Kind::ResourcePack ? tr("resource packs") : tr("shaders");
            if (!m_instance)
                text = tr("Select an instance to add %1 to it.").arg(what);
            else if (m_mcVersion.isEmpty())
                text = tr("Adding %1 to %2.").arg(what, m_instanceName);
            else if (m_kind == Kind::Mod && m_loaders.isEmpty())
                text = tr("%1 is vanilla Minecraft %2: mods need Fabric, Quilt, Forge or NeoForge. Pick a modded instance in the Library.")
                           .arg(m_instanceName, m_mcVersion);
            else
                text = tr("Showing %1 that work with %2 (%3).")
                           .arg(what, m_instanceName, PartyInstanceInfo::fromInstance(m_instance).versionLine());
            if (m_kind == Kind::Shader && m_instance)
                text += " " + tr("Shaders need Iris (Fabric/Quilt) or Oculus (Forge) installed.");
            break;
        }
    }
    m_context->setText(text);
}

QNetworkReply* BrowsePage::get(const QString& url)
{
    return httpGet(url, this);
}

void BrowsePage::search(bool append)
{
    m_loaded = true;
    if (m_reply) {
        m_reply->abort();
        m_reply->deleteLater();
    }
    if (!append)
        m_offset = 0;

    QJsonArray facets;
    auto facet = [&facets](const QStringList& any) { facets.append(QJsonArray::fromStringList(any)); };
    switch (m_kind) {
        case Kind::Modpack:
            facet({ "project_type:modpack" });
            break;
        case Kind::Mod:
            facet({ "project_type:mod" });
            facet({ "client_side:required", "client_side:optional" });
            if (!m_loaders.isEmpty()) {
                QStringList any;
                for (const auto& l : m_loaders)
                    any << "categories:" + l;
                facet(any);
            }
            break;
        case Kind::ResourcePack:
            facet({ "project_type:resourcepack" });
            break;
        case Kind::Shader:
            facet({ "project_type:shader" });
            break;
    }
    if (m_kind != Kind::Modpack && !m_mcVersion.isEmpty())
        facet({ "versions:" + m_mcVersion });

    QUrlQuery q;
    q.addQueryItem("query", m_search->text().trimmed());
    q.addQueryItem("facets", QString::fromUtf8(QJsonDocument(facets).toJson(QJsonDocument::Compact)));
    q.addQueryItem("index", m_sort->currentData().toString());
    q.addQueryItem("limit", QString::number(kPageSize));
    q.addQueryItem("offset", QString::number(m_offset));
    m_status->setText(tr("Searching…"));
    m_status->show();
    m_loadMore->setEnabled(false);
    auto reply = get(QString(kApi) + "/search?" + q.toString(QUrl::FullyEncoded));
    m_reply = reply;
    connect(reply, &QNetworkReply::finished, this, [this, reply, append] {
        reply->deleteLater();
        if (reply->error() == QNetworkReply::OperationCanceledError)
            return;
        if (m_reply == reply)
            m_reply = nullptr;
        m_loadMore->setEnabled(true);
        if (reply->error() != QNetworkReply::NoError) {
            m_status->setText(tr("Couldn't reach Modrinth. Check your connection and try again."));
            return;
        }
        const auto obj = QJsonDocument::fromJson(reply->readAll()).object();
        m_total = obj.value("total_hits").toInt();
        const auto hits = obj.value("hits").toArray();
        m_offset += hits.size();
        showResults(hits, append);
    });
}

void BrowsePage::showResults(const QJsonArray& hits, bool append)
{
    if (!append) {
        for (auto c : m_cards)
            c->deleteLater();
        m_cards.clear();
    }
    for (const auto& h : hits)
        m_cards << makeCard(h.toObject());
    m_columns = 0;  // force a re-layout
    relayout();
    m_loadMore->setVisible(m_offset < m_total);
    if (m_cards.isEmpty())
        m_status->setText(m_search->text().trimmed().isEmpty() ? tr("Nothing here for this version yet.")
                                                               : tr("No results for “%1”.").arg(m_search->text().trimmed()));
    else
        m_status->setText(m_total == 1 ? tr("1 result") : tr("%1 results").arg(QLocale().toString(m_total)));
}

void BrowsePage::relayout()
{
    const int available = m_scroll->viewport()->width() - 6;
    const int columns = qMax(1, (available + m_grid->spacing()) / (kCardWidth + m_grid->spacing()));
    if (columns == m_columns && m_grid->count() == m_cards.size())
        return;
    m_columns = columns;
    while (m_grid->count() > 0)
        m_grid->takeAt(0);
    for (int i = 0; i < m_cards.size(); ++i)
        m_grid->addWidget(m_cards[i], i / columns, i % columns);
    for (int c = 0; c < columns; ++c)
        m_grid->setColumnStretch(c, 1);
}

void BrowsePage::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    relayout();
}

QWidget* BrowsePage::makeCard(const QJsonObject& hit)
{
    auto card = LobbyUtils::card(m_gridHost);
    card->setMinimumWidth(kCardWidth - 40);
    card->setFixedHeight(150);
    auto row = new QHBoxLayout(card);
    row->setContentsMargins(12, 12, 12, 12);
    row->setSpacing(12);

    auto icon = new QLabel(card);
    icon->setFixedSize(kIconSize, kIconSize);
    icon->setAlignment(Qt::AlignCenter);
    icon->setStyleSheet("background: rgba(127,127,127,40); border-radius: 11px;");
    row->addWidget(icon, 0, Qt::AlignTop);
    loadIcon(hit.value("icon_url").toString(), icon);

    auto texts = new QVBoxLayout();
    texts->setSpacing(2);
    const QString title = hit.value("title").toString();
    auto name = LobbyUtils::label(title, "subtitle", card);
    name->setTextFormat(Qt::PlainText);
    name->setToolTip(title);
    texts->addWidget(name);
    auto author = LobbyUtils::label(tr("by %1").arg(hit.value("author").toString()), "muted", card);
    author->setTextFormat(Qt::PlainText);
    texts->addWidget(author);
    // at most two lines, cut with an ellipsis
    QString summary = hit.value("description").toString().simplified();
    if (summary.size() > 110)
        summary = summary.left(107).trimmed() + QStringLiteral("…");
    auto desc = LobbyUtils::label(summary, nullptr, card);
    desc->setTextFormat(Qt::PlainText);
    desc->setWordWrap(true);
    desc->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    desc->setToolTip(hit.value("description").toString());
    desc->setMaximumHeight(desc->fontMetrics().lineSpacing() * 2 + 2);
    texts->addWidget(desc, 1);

    auto foot = new QHBoxLayout();
    foot->setSpacing(6);
    auto stats = LobbyUtils::label(tr("⬇ %1   ♥ %2")
                                       .arg(shortCount(hit.value("downloads").toVariant().toLongLong()),
                                            shortCount(hit.value("follows").toVariant().toLongLong())),
                                   "muted", card);
    foot->addWidget(stats, 1);
    const QString slug = hit.value("slug").toString();
    const QString type = hit.value("project_type").toString();
    auto page = LobbyUtils::button(QStringLiteral("↗"), card, "lobbyFlat");
    page->setToolTip(tr("Open on Modrinth"));
    connect(page, &QPushButton::clicked, this,
            [slug, type] { QDesktopServices::openUrl(QUrl(QString("https://modrinth.com/%1/%2").arg(type, slug))); });
    foot->addWidget(page);

    auto action = LobbyUtils::button(QString(), card, "lobbyAccent");
    action->setMinimumWidth(104);
    const QString pid = hit.value("project_id").toString();
    auto refresh = [this, action, pid] {
        const bool modpack = m_kind == Kind::Modpack;
        if (m_busy.contains(pid)) {
            action->setText(modpack ? tr("Installing…") : tr("Adding…"));
            action->setEnabled(false);
        } else if (m_done.contains(pid) && (modpack || m_done.value(pid) == (m_instance ? m_instance->id() : QString()))) {
            action->setText(tr("Installed ✓"));
            action->setEnabled(modpack);  // a modpack can be installed again as another instance
        } else {
            action->setText(modpack ? tr("Install") : tr("Add"));
            action->setEnabled(modpack || (m_instance && (m_kind != Kind::Mod || !m_loaders.isEmpty())));
        }
        action->setToolTip(modpack           ? tr("Install as a new instance")
                           : m_instance      ? tr("Add to %1").arg(m_instanceName)
                                             : tr("Select an instance first"));
    };
    refresh();
    connect(action, &QPushButton::clicked, this, [this, hit, action] { install(hit, action); });
    // keep the button in step with installs and the selected instance
    connect(this, &BrowsePage::buttonsChanged, action, refresh);
    foot->addWidget(action);
    texts->addLayout(foot);
    row->addLayout(texts, 1);
    return card;
}

void BrowsePage::loadIcon(const QString& url, QLabel* target)
{
    if (url.isEmpty())
        return;
    if (m_icons.contains(url)) {
        target->setPixmap(m_icons.value(url));
        target->setStyleSheet(QString());
        return;
    }
    auto& waiting = m_iconWaiters[url];
    waiting << target;
    if (waiting.size() > 1)
        return;
    auto reply = get(url);
    connect(reply, &QNetworkReply::finished, this, [this, reply, url] {
        reply->deleteLater();
        QPixmap pm;
        if (reply->error() == QNetworkReply::NoError)
            pm.loadFromData(reply->readAll());
        const auto waiters = m_iconWaiters.take(url);
        if (pm.isNull())
            return;
        const qreal dpr = devicePixelRatioF();
        QPixmap icon = rounded(pm, qRound(kIconSize * dpr));
        icon.setDevicePixelRatio(dpr);
        m_icons.insert(url, icon);
        for (const auto& label : waiters)
            if (label) {
                label->setPixmap(icon);
                label->setStyleSheet(QString());
            }
    });
}

void BrowsePage::install(const QJsonObject& hit, QPushButton* button)
{
    const QString pid = hit.value("project_id").toString();
    if (pid.isEmpty() || m_busy.contains(pid))
        return;
    if (m_kind == Kind::Modpack)
        installModpack(hit, button);
    else
        installContent(hit, button);
}

void BrowsePage::installModpack(const QJsonObject& hit, QPushButton* button)
{
    const QString pid = hit.value("project_id").toString();
    const QString title = hit.value("title").toString();
    const QString iconUrl = hit.value("icon_url").toString();
    const QString slug = hit.value("slug").toString();
    m_busy.insert(pid);
    button->setText(tr("Installing…"));
    button->setEnabled(false);
    auto reply = get(QString(kApi) + "/project/" + pid + "/version");
    connect(reply, &QNetworkReply::finished, this, [this, reply, pid, title, iconUrl, slug] {
        reply->deleteLater();
        const auto version = pickVersion(QJsonDocument::fromJson(reply->readAll()).array());
        const auto file = primaryFile(version);
        if (reply->error() != QNetworkReply::NoError || file.isEmpty()) {
            m_busy.remove(pid);
            emit buttonsChanged();
            emit toast(tr("Couldn't get %1 from Modrinth.").arg(title));
            return;
        }
        QMap<QString, QString> extra;
        extra.insert("pack_id", pid);
        extra.insert("pack_version_id", version.value("id").toString());
        auto task = new InstanceImportTask(QUrl(file.value("url").toString()), true, window(), std::move(extra));
        task->setName(title);
        task->setGroup(APPLICATION->settings()->get("LastUsedGroupForNewInstance").toString());

        // the pack's logo becomes the instance icon, like the classic window does
        auto start = [this, task, pid] {
            m_busy.remove(pid);
            m_done.insert(pid, QString());
            emit buttonsChanged();
            emit instanceTaskRequested(task);
        };
        if (iconUrl.isEmpty()) {
            start();
            return;
        }
        auto iconReply = get(iconUrl);
        connect(iconReply, &QNetworkReply::finished, this, [iconReply, task, slug, start] {
            iconReply->deleteLater();
            const QByteArray data = iconReply->readAll();
            QImage image;
            if (iconReply->error() == QNetworkReply::NoError && image.loadFromData(data)) {
                QTemporaryDir tmp;
                const QString key = "modrinth_" + QString(slug).replace(QRegularExpression("[^A-Za-z0-9_-]"), "_");
                const QString path = FS::PathCombine(tmp.path(), key + ".png");
                if (tmp.isValid() && image.save(path, "PNG")) {
                    APPLICATION->icons()->installIcon(path, key + ".png");
                    task->setIcon(key);
                }
            }
            start();
        });
    });
}

void BrowsePage::installContent(const QJsonObject& hit, QPushButton* button)
{
    auto mc = dynamic_cast<MinecraftInstance*>(m_instance.data());
    if (!mc) {
        emit toast(tr("Select an instance first."));
        return;
    }
    if (mc->isRunning()) {
        emit toast(tr("Close the game first, then add things to %1.").arg(mc->name()));
        return;
    }
    QString dir;
    switch (m_kind) {
        case Kind::Mod:
            dir = mc->modsRoot();
            break;
        case Kind::ResourcePack:
            dir = mc->resourcePacksDir();
            break;
        case Kind::Shader:
            dir = mc->shaderPacksDir();
            break;
        case Kind::Modpack:
            return;
    }
    const QString pid = hit.value("project_id").toString();
    const QString title = hit.value("title").toString();
    const QString instanceId = mc->id();
    const QString instanceName = mc->name();
    m_busy.insert(pid);
    button->setText(tr("Adding…"));
    button->setEnabled(false);
    auto job = new ContentInstaller(this, pid, dir, m_mcVersion, m_loaders, m_kind == Kind::Mod);
    connect(job, &ContentInstaller::finished, this,
            [this, job, pid, title, instanceId, instanceName](int added, const QStringList& failed, bool already) {
                job->deleteLater();
                m_busy.remove(pid);
            emit buttonsChanged();
                if (already) {
                    m_done.insert(pid, instanceId);
                    emit buttonsChanged();
                    emit toast(tr("%1 is already in %2.").arg(title, instanceName));
                } else if (added > 0 && failed.isEmpty()) {
                    m_done.insert(pid, instanceId);
                    emit buttonsChanged();
                    emit toast(added > 1 ? (added == 2 ? tr("Added %1 to %2, with 1 library it needs.").arg(title, instanceName)
                                                     : tr("Added %1 to %2, with %3 libraries it needs.").arg(title, instanceName).arg(added - 1))
                                         : tr("Added %1 to %2.").arg(title, instanceName));
                } else if (added > 0) {
                    m_done.insert(pid, instanceId);
                    emit buttonsChanged();
                    emit toast(tr("Added %1 to %2, but not: %3").arg(title, instanceName, failed.join(", ")));
                } else {
                    emit toast(tr("Couldn't add %1: %2").arg(title, failed.isEmpty() ? tr("unknown error") : failed.join(", ")));
                }
            });
    job->start();
}

#include "BrowsePage.moc"
