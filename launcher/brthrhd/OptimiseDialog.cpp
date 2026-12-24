// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  Optimise
 */

#include "OptimiseDialog.h"

#include <QCheckBox>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFutureWatcher>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProgressBar>
#include <QPushButton>
#include <QSaveFile>
#include <QScrollArea>
#include <QUrl>
#include <QUrlQuery>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrentRun>

#include "Application.h"
#include "BaseInstance.h"
#include "FileSystem.h"
#include "HardwareInfo.h"
#include "Version.h"
#include "minecraft/PackProfile.h"
#include "ModScanner.h"
#include "VConfig.h"
#include "minecraft/MinecraftInstance.h"
#include "party/PartyTypes.h"
#include "settings/SettingsObject.h"
#include "ui/lobby/LobbyUtils.h"

namespace {

const char* kApi = "https://api.modrinth.com/v2";

struct ScanResult {
    QStringList sha1s;
    QHash<QString, ModPlan::Installed> enabled;  // by sha1
    QSet<QString> ids;
    int count = 0;
};

ScanResult scanMods(const QString& dir)
{
    ScanResult r;
    const auto files = QDir(dir).entryInfoList({ "*.jar", "*.jar.disabled" }, QDir::Files);
    r.count = files.size();
    for (const auto& fi : files) {
        QFile f(fi.absoluteFilePath());
        if (f.open(QIODevice::ReadOnly)) {
            QCryptographicHash h(QCryptographicHash::Sha1);
            h.addData(&f);
            const QString sha1 = h.result().toHex();
            r.sha1s << sha1;
            if (fi.suffix() == "jar")
                r.enabled.insert(sha1, { fi.absoluteFilePath(), {}, {}, ModJar::read(fi.absoluteFilePath()) });
        }
    }
    for (const auto& mod : ModScanner::scan(dir, true, false))
        r.ids.insert(ModScanner::normalize(mod.id));
    return r;
}

QJsonObject primaryFile(const QJsonObject& version)
{
    QJsonObject file;
    for (const auto& f : version.value("files").toArray())
        if (file.isEmpty() || f.toObject().value("primary").toBool())
            file = f.toObject();
    return file;
}

bool isGcArg(const QString& arg)
{
    return (arg.startsWith("-XX:+Use") && arg.endsWith("GC")) || arg.contains("G1") || arg.contains("MaxGCPauseMillis") ||
           arg.contains("Shenandoah") || arg.contains("ZGenerational") || arg.contains("ParallelGCThreads") || arg.contains("ConcGCThreads");
}

}  // namespace

OptimiseDialog::OptimiseDialog(BaseInstance* instance, const LobbyStyle& style, QWidget* parent, Mode mode)
    : QDialog(parent), m_instance(instance), m_style(style), m_mode(mode)
{
    setWindowTitle((mode == Mode::Extras ? tr("Extras — %1") : tr("Optimise — %1")).arg(instance ? instance->name() : QString()));
    resize(860, 720);
    LobbyUtils::applyStyle(this, style);
    const QString bg = style.platinum ? "#060607" : style.tungsten ? "#0a1430" : (style.dark ? "#14121e" : "#f3f2f8");
    setStyleSheet(styleSheet() + QString(R"(
#lobbyRoot { background: %1; }
#lobbyRoot QWidget#optList { background: transparent; }
#lobbyRoot QProgressBar { background: %2; border: none; border-radius: 4px; height: 8px; }
#lobbyRoot QProgressBar::chunk { background: %3; border-radius: 4px; }
#lobbyRoot QCheckBox { font-weight: 700; spacing: 10px; }
#lobbyRoot QLabel[lobbyRole="hint"] { color: %4; font-size: %5px; }
)")
                                         .arg(bg, style.border().name(QColor::HexArgb), style.accent.name(), style.mutedText().name(QColor::HexArgb))
                                         .arg(style.px(11)));

    if (auto mc = dynamic_cast<MinecraftInstance*>(instance)) {
        m_modsRoot = mc->modsRoot();
        // reads the pack file when the component list isn't loaded yet
        const auto info = PartyInstanceInfo::fromInstance(instance);
        m_mcVersion = info.mcVersion;
        const QString loader = info.loader.toLower();
        m_loaderName = info.loader;
        if (loader.contains("quilt"))
            m_loaders = { "quilt", "fabric" };
        else if (loader.contains("neoforge"))
            m_loaders = { "neoforge" };
        else if (loader.contains("forge"))
            m_loaders = { "forge" };
        else if (loader.contains("fabric"))
            m_loaders = { "fabric" };
        else
            m_loaderName.clear();
        if (m_loaders.contains("quilt"))
            m_loaderUid = "org.quiltmc.quilt-loader";
        else if (m_loaders.contains("fabric"))
            m_loaderUid = "net.fabricmc.fabric-loader";
        QFile pack(FS::PathCombine(instance->instanceRoot(), "mmc-pack.json"));
        if (!m_loaderUid.isEmpty() && pack.open(QIODevice::ReadOnly))
            for (const auto& c : QJsonDocument::fromJson(pack.readAll()).object().value("components").toArray())
                if (c.toObject().value("uid").toString() == m_loaderUid)
                    m_loaderCurrent = c.toObject().value("version").toString();
        if (m_loaderCurrent.isEmpty())
            m_loaderUid.clear();
    }

    // OneClient's performance set, plus a few well known safe additions
    auto add = [this](const QString& slug, const QString& title, const QString& cat, const QString& desc, const QStringList& ids,
                      const QStringList& conflicts, const QStringList& loaders, bool on = true) {
        Candidate c;
        c.slug = slug;
        c.title = title;
        c.category = cat;
        c.description = desc;
        c.modIds = ids;
        c.conflicts = conflicts;
        c.loaders = loaders;
        c.defaultOn = on;
        m_candidates << c;
    };
    if (mode == Mode::Optimise) {
        const QStringList all{ "fabric", "quilt", "forge", "neoforge" };
        const QStringList fabricLike{ "fabric", "quilt" };
        add("sodium", "Sodium", tr("Rendering"), tr("Replaces the chunk renderer. The single biggest FPS gain, often 2–3×."), { "sodium" },
            { "embeddium", "rubidium", "optifine", "optifabric", "magnesium" }, { "fabric", "quilt", "neoforge" });
        add("embeddium", "Embeddium", tr("Rendering"), tr("Sodium's renderer for Forge."), { "embeddium" }, { "rubidium", "optifine", "sodium" },
            { "forge" });
        add("entityculling", "Entity Culling", tr("Rendering"), tr("Skips drawing mobs and block entities you can't see."), { "entityculling" }, {},
            all);
        add("moreculling", "More Culling", tr("Rendering"), tr("Culls more hidden block faces, leaves and item frames."), { "moreculling" }, {},
            { "fabric", "quilt", "neoforge" });
        add("immediatelyfast", "ImmediatelyFast", tr("Rendering"), tr("Speeds up text, HUD, map and entity drawing."), { "immediatelyfast" },
            {}, all);
        add("asyncparticles", "Async Particles", tr("Rendering"), tr("Ticks particles off the main thread, so explosions and rain don't stall the game."),
            { "asyncparticles" }, { "particle_core", "particlecore" }, { "fabric", "forge", "neoforge" });
        add("ebe", "Enhanced Block Entities", tr("Rendering"),
            tr("Draws chests, signs, beds and shulker boxes like normal blocks. Big FPS gain in bases, villages and storage rooms."),
            { "enhancedblockentities" }, {}, fabricLike);
        add("exordium", "Exordium", tr("Rendering"), tr("Redraws the HUD and menus at a lower rate than the world, freeing frame time for the world."),
            { "exordium" }, {}, { "fabric", "forge", "neoforge" });
        add("lithium", "Lithium", tr("Game logic"), tr("Optimises physics, mob AI and chunk ticking without changing behaviour."), { "lithium" },
            { "canary", "radium", "roadrunner" }, { "fabric", "quilt", "neoforge" });
        add("c2me-fabric", "C2ME", tr("Game logic"), tr("Loads and generates chunks on all CPU cores. Faster exploring and party-world hosting."),
            { "c2me" }, {}, fabricLike);
        add("scalablelux", "ScalableLux", tr("Game logic"), tr("Faster, multi-threaded lighting engine: less stutter while chunks load and blocks change."),
            { "scalablelux" }, { "starlight", "moonrise", "phosphor" }, { "fabric", "neoforge" });
        add("noisium", "Noisium", tr("Game logic"), tr("Speeds up world generation, so new chunks in singleplayer and party worlds appear sooner."),
            { "noisium" }, {}, all);
        add("badoptimizations", "BadOptimizations", tr("Game logic"), tr("Caches lightmap, sky and other per-frame work."), { "badoptimizations" },
            {}, { "fabric", "quilt", "forge", "neoforge" });
        add("clumps", "Clumps", tr("Game logic"), tr("Merges XP orbs so farms don't lag the world."), { "clumps" }, {}, { "fabric", "forge", "neoforge" });
        add("ferrite-core", "FerriteCore", tr("Memory"), tr("Cuts RAM use a lot, which means fewer and shorter garbage-collection freezes."),
            { "ferritecore" }, {}, all);
        add("modernfix", "ModernFix", tr("Memory"), tr("Faster start-up and lower memory, especially in modpacks."), { "modernfix" }, {},
            { "fabric", "quilt", "forge", "neoforge" });
        add("krypton", "Krypton", tr("Network"), tr("Rewrites parts of the network stack: less CPU per packet and fewer latency spikes."),
            { "krypton" }, {}, fabricLike);
        add("dynamic-fps", "Dynamic FPS", tr("Background"), tr("Drops to 1 FPS when the game is in the background or you're AFK."),
            { "dynamic_fps", "dynamicfps" }, {}, all);
        add("fastquit", "FastQuit", tr("Background"), tr("Leaves singleplayer worlds instantly; the world keeps saving in the background."),
            { "fastquit" }, {}, fabricLike, false);
    } else {
        const QStringList all{ "fabric", "quilt", "forge", "neoforge" };
        const QStringList fabricLike{ "fabric", "quilt" };
        // open-source mods (Emotecraft: GPL-3.0; Polyfrost's: GPL-3.0 / AGPL-3.0, their settings live in OneConfig, which
        // Modrinth lists as a dependency; where V Config covers the version it stands in for it). Whatever has no build for this version is simply shown as unavailable.
        add("emotecraft", "Emotecraft", tr("Emotes"),
            tr("An emote wheel with dances and gestures (and your own emotes). Others see them if they have it too, including in "
               "party worlds when the host has it."),
            { "emotecraft" }, {}, all);
        add("chatting", "Chatting", tr("Chat & HUD"), tr("Chat tabs, shortcuts, chat screenshots, message copying and smooth chat animations."),
            { "chatting" }, {}, fabricLike);
        add("vanillahud", "VanillaHUD", tr("Chat & HUD"), tr("Restyle the boss bar, action bar, scoreboard, hotbar and titles."), { "vanillahud" },
            {}, fabricLike);
        add("evergreenhud", "EvergreenHUD", tr("Chat & HUD"), tr("FPS, CPS, keystrokes, coordinates and other HUD elements."), { "evergreenhud" },
            {}, fabricLike);
        add("polynametag", "PolyNametag", tr("Chat & HUD"), tr("Customise how name tags look."), { "polynametag" }, {}, fabricLike);
        add("polysprint", "PolySprint", tr("Gameplay"), tr("Toggle sprint and toggle sneak."), { "polysprint" }, {}, fabricLike);
        add("polyweather", "PolyWeather", tr("World & visuals"), tr("Pick the weather you see, on your screen only."), { "polyweather" }, {},
            fabricLike, false);
        add("polytime", "PolyTime", tr("World & visuals"), tr("Pick the time of day you see, on your screen only."), { "polytime" }, {}, fabricLike,
            false);
        add("polyblur", "PolyBlur", tr("World & visuals"), tr("Motion blur, as subtle or as strong as you like."), { "polyblur" }, {}, fabricLike,
            false);
        add("overflowparticles", "OverflowParticles", tr("World & visuals"), tr("Control particle amounts, sizes and colours."),
            { "overflowparticles" }, {}, fabricLike, false);
        add("redaction", "Redaction", tr("World & visuals"), tr("Hides vanilla clutter for a cleaner screen."), { "redaction" }, {}, fabricLike,
            false);
        add("crashpatch", "CrashPatch", tr("Gameplay"), tr("Shows a crash screen you can recover from instead of closing the game."),
            { "crashpatch" }, {}, fabricLike);
    }

    // only the ones made for this loader
    for (int i = m_candidates.size() - 1; i >= 0; --i) {
        bool ok = false;
        for (const auto& l : m_loaders)
            ok |= m_candidates[i].loaders.contains(l);
        if (!ok)
            m_candidates.removeAt(i);
    }

    buildUi();
    startChecks();
}

void OptimiseDialog::buildUi()
{
    auto root = new QVBoxLayout(this);
    root->setContentsMargins(22, 18, 22, 16);
    root->setSpacing(10);
    const bool extras = m_mode == Mode::Extras;
    root->addWidget(LobbyUtils::label(extras ? tr("EXTRAS") : tr("OPTIMISE"), "title", this));
    const QString what = m_mcVersion.isEmpty() ? tr("not a Minecraft instance")
                                               : m_mcVersion + (m_loaderName.isEmpty() ? tr(" (vanilla)") : " " + m_loaderName);
    root->addWidget(LobbyUtils::label(QString("%1  •  %2").arg(m_instance ? m_instance->name() : QString(), what), "muted", this));
    auto intro = LobbyUtils::label(
        extras ? tr("Emotes and Polyfrost's open-source mods, matched to this instance from Modrinth. Mods you already have are left alone. "
                    "Their settings open from V Config in game (Right Shift).")
               : tr("Installs a performance mod set matched to this instance from Modrinth, and tunes Java memory. "
                    "Mods you already have are left alone. Smoother frames and fewer freezes also keep your ping "
                    "steadier, because the game answers the server on time."),
        "hint", this);
    intro->setWordWrap(true);
    root->addWidget(intro);

    auto scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    auto content = new QWidget();
    content->setObjectName("optList");
    m_list = new QVBoxLayout(content);
    m_list->setContentsMargins(0, 0, 8, 0);
    m_list->setSpacing(10);

    if (m_loaders.isEmpty()) {
        auto card = LobbyUtils::card(content);
        auto cl = new QVBoxLayout(card);
        cl->setContentsMargins(16, 14, 16, 14);
        auto l = LobbyUtils::label(
            m_mcVersion.isEmpty()
                ? tr("This isn't a Minecraft instance.")
                : extras ? tr("This instance has no mod loader. Create a Fabric instance or add Fabric under Edit → Version, then come back.")
                         : tr("This instance has no mod loader, so no performance mods can be added. Create a Fabric instance (Fabric has the "
                              "best performance mods) or add Fabric under Edit → Version, then come back. Java tuning below still applies."),
            "muted", card);
        l->setWordWrap(true);
        cl->addWidget(l);
        m_list->addWidget(card);
    }

    if (!m_loaderUid.isEmpty()) {
        auto card = LobbyUtils::card(content);
        auto cl = new QVBoxLayout(card);
        cl->setContentsMargins(16, 12, 16, 12);
        cl->setSpacing(8);
        cl->addWidget(LobbyUtils::label(tr("MOD LOADER"), "section", card));
        auto row = new QHBoxLayout();
        auto text = new QVBoxLayout();
        text->setSpacing(1);
        m_loaderBox = new QCheckBox(tr("Update %1 Loader").arg(m_loaderName), content);
        m_loaderBox->setChecked(true);
        m_loaderBox->setEnabled(false);
        auto desc = LobbyUtils::label(tr("Current mods need a recent loader. The loader works with every Minecraft version, "
                                         "so updating it is safe."),
                                      "hint", content);
        desc->setWordWrap(true);
        desc->setContentsMargins(28, 0, 0, 0);
        text->addWidget(m_loaderBox);
        text->addWidget(desc);
        row->addLayout(text, 1);
        m_loaderStatus = LobbyUtils::label(tr("checking…"), "muted", content);
        m_loaderStatus->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        m_loaderStatus->setMinimumWidth(170);
        row->addWidget(m_loaderStatus);
        cl->addLayout(row);
        m_list->addWidget(card);
    }

    QString category;
    QVBoxLayout* cardLayout = nullptr;
    for (auto& c : m_candidates) {
        if (c.category != category) {
            category = c.category;
            auto card = LobbyUtils::card(content);
            cardLayout = new QVBoxLayout(card);
            cardLayout->setContentsMargins(16, 12, 16, 12);
            cardLayout->setSpacing(8);
            cardLayout->addWidget(LobbyUtils::label(category.toUpper(), "section", card));
            m_list->addWidget(card);
        }
        auto row = new QHBoxLayout();
        auto text = new QVBoxLayout();
        text->setSpacing(1);
        c.box = new QCheckBox(c.title, content);
        c.box->setChecked(c.defaultOn);
        c.box->setEnabled(false);
        auto desc = LobbyUtils::label(c.description, "hint", content);
        desc->setWordWrap(true);
        desc->setContentsMargins(28, 0, 0, 0);
        text->addWidget(c.box);
        text->addWidget(desc);
        row->addLayout(text, 1);
        c.status = LobbyUtils::label(tr("checking…"), "muted", content);
        c.status->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        c.status->setMinimumWidth(170);
        row->addWidget(c.status);
        cardLayout->addLayout(row);
    }

    // Java
    if (!extras) {
        auto card = LobbyUtils::card(content);
        auto cl = new QVBoxLayout(card);
        cl->setContentsMargins(16, 12, 16, 12);
        cl->setSpacing(8);
        cl->addWidget(LobbyUtils::label(tr("JAVA"), "section", card));
        const int total = int(HardwareInfo::totalRamMiB());
        const int current = m_instance ? m_instance->settings()->get("MaxMemAlloc").toInt() : 0;
        m_memoryBox = new QCheckBox(card);
        m_memoryBox->setEnabled(false);
        cl->addWidget(m_memoryBox);
        auto memHint = LobbyUtils::label(tr("Too little memory causes constant garbage collection (stutter, ping spikes); far too much makes each "
                                            "collection longer. You have %1 GB, currently %2 MB is set.")
                                             .arg(QString::number(total / 1024.0, 'f', 1))
                                             .arg(current),
                                         "hint", card);
        memHint->setWordWrap(true);
        memHint->setContentsMargins(28, 0, 0, 0);
        cl->addWidget(memHint);
        m_gcBox = new QCheckBox(tr("Tuned garbage collector (short pauses instead of long freezes)"), card);
        m_gcBox->setChecked(true);
        cl->addWidget(m_gcBox);
        auto gcHint = LobbyUtils::label(tr("Turns on the client's tuned G1 settings for this instance and removes conflicting GC flags you may "
                                           "have typed in by hand."),
                                        "hint", card);
        gcHint->setWordWrap(true);
        gcHint->setContentsMargins(28, 0, 0, 0);
        cl->addWidget(gcHint);
        m_list->addWidget(card);
    }
    m_list->addStretch(1);
    scroll->setWidget(content);
    root->addWidget(scroll, 1);

    m_progress = new QProgressBar(this);
    m_progress->setTextVisible(false);
    m_progress->setFixedHeight(8);
    m_progress->setRange(0, 0);
    root->addWidget(m_progress);
    auto footer = new QHBoxLayout();
    m_status = LobbyUtils::label(tr("Checking what's available for this version…"), "muted", this);
    m_status->setWordWrap(true);
    m_go = LobbyUtils::button(extras ? tr("Add") : tr("Optimise"), this, "lobbyAccent");
    m_go->setEnabled(false);
    auto close = LobbyUtils::button(tr("Close"), this);
    footer->addWidget(m_status, 1);
    footer->addWidget(m_go);
    footer->addWidget(close);
    root->addLayout(footer);
    connect(close, &QPushButton::clicked, this, &OptimiseDialog::reject);
    connect(m_go, &QPushButton::clicked, this, [this] {
        if (m_done)
            accept();
        else
            startInstall();
    });
}

QNetworkReply* OptimiseDialog::get(const QString& url)
{
    QNetworkRequest req{ QUrl(url) };
    req.setHeader(QNetworkRequest::UserAgentHeader, APPLICATION->getUserAgent());
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setTransferTimeout(30000);
    auto reply = APPLICATION->network()->get(req);
    reply->setParent(this);
    return reply;
}

QNetworkReply* OptimiseDialog::post(const QString& url, const QByteArray& json)
{
    QNetworkRequest req{ QUrl(url) };
    req.setHeader(QNetworkRequest::UserAgentHeader, APPLICATION->getUserAgent());
    req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    req.setTransferTimeout(30000);
    auto reply = APPLICATION->network()->post(req, json);
    reply->setParent(this);
    return reply;
}

QString OptimiseDialog::loadersQuery() const
{
    return QString::fromUtf8(QJsonDocument(QJsonArray::fromStringList(m_loaders)).toJson(QJsonDocument::Compact));
}

QString OptimiseDialog::versionsQuery() const
{
    return QString::fromUtf8(QJsonDocument(QJsonArray::fromStringList({ m_mcVersion })).toJson(QJsonDocument::Compact));
}

QJsonObject OptimiseDialog::pickVersion(const QJsonArray& versions)
{
    // newest release, else newest beta, else whatever is newest
    const auto order = VConfig::preferredOrder(versions);
    if (order.isEmpty())
        return {};
    m_versions[order.first().value("project_id").toString()] = order;
    return order.first();
}

void OptimiseDialog::startChecks()
{
    // memory recommendation, by installed mod count once the scan is done
    auto watcher = new QFutureWatcher<ScanResult>(this);
    connect(watcher, &QFutureWatcher<ScanResult>::finished, this, [this, watcher] {
        const auto r = watcher->result();
        m_enabled = r.enabled;
        scanDone(r.sha1s, r.ids, r.count);
        watcher->deleteLater();
    });
    const QString dir = m_modsRoot;
    watcher->setFuture(QtConcurrent::run([dir] { return dir.isEmpty() ? ScanResult{} : scanMods(dir); }));
}

void OptimiseDialog::scanDone(const QStringList& sha1s, const QSet<QString>& modIds, int modCount)
{
    m_installedIds = modIds;
    m_modCount = modCount;

    const int total = int(HardwareInfo::totalRamMiB());
    int rec = modCount < 40 ? 4096 : modCount < 120 ? 6144 : 8192;
    if (total > 0)
        rec = qMin(rec, qMax(2048, (total / 2) / 512 * 512));
    m_recommendedMemory = rec;
    const int current = m_instance ? m_instance->settings()->get("MaxMemAlloc").toInt() : 0;
    if (m_memoryBox) {
        m_memoryBox->setText(modCount == 1 ? tr("Set memory to %1 MB (recommended for 1 mod on this PC)").arg(rec)
                                           : tr("Set memory to %1 MB (recommended for %2 mods on this PC)").arg(rec).arg(modCount));
        m_memoryBox->setChecked(current < rec || current > rec * 2);
        m_memoryBox->setEnabled(m_instance != nullptr);
    }

    if (m_loaders.isEmpty() || m_mcVersion.isEmpty()) {
        maybeReady();
        return;
    }
    checkLoader();
    // which installed jars are Modrinth projects
    auto afterHashes = [this] {
        for (auto& c : m_candidates)
            checkCandidate(c);
        maybeReady();
    };
    if (sha1s.isEmpty()) {
        afterHashes();
        return;
    }
    QJsonObject body{ { "hashes", QJsonArray::fromStringList(sha1s) }, { "algorithm", "sha1" } };
    ++m_pending;
    auto reply = post(QString(kApi) + "/version_files", QJsonDocument(body).toJson(QJsonDocument::Compact));
    connect(reply, &QNetworkReply::finished, this, [this, reply, afterHashes] {
        reply->deleteLater();
        --m_pending;
        m_lookupFailed = reply->error() != QNetworkReply::NoError;
        const auto obj = QJsonDocument::fromJson(reply->readAll()).object();
        for (auto it = obj.begin(); it != obj.end(); ++it) {
            const auto version = it.value().toObject();
            m_installedProjects.insert(version.value("project_id").toString());
            const auto jar = m_enabled.find(it.key());
            if (jar != m_enabled.end()) {
                jar->project = version.value("project_id").toString();
                jar->versionNumber = version.value("version_number").toString();
            }
        }
        afterHashes();
    });
}

void OptimiseDialog::checkLoader()
{
    if (m_loaderUid.isEmpty())
        return;
    // the launcher's own metadata, so the version is one it can install
    ++m_pending;
    auto reply = get(QString("https://meta.prismlauncher.org/v1/%1/index.json").arg(m_loaderUid));
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        --m_pending;
        for (const auto& v : QJsonDocument::fromJson(reply->readAll()).object().value("versions").toArray())
            if (v.toObject().value("recommended").toBool()) {
                m_loaderTarget = v.toObject().value("version").toString();
                break;
            }
        if (m_loaderTarget.isEmpty()) {
            m_loaderStatus->setText(tr("couldn't check"));
        } else if (Version(m_loaderCurrent) < Version(m_loaderTarget)) {
            m_loaderStatus->setText(tr("%1 → %2").arg(m_loaderCurrent, m_loaderTarget));
            m_loaderBox->setEnabled(true);
        } else {
            m_loaderStatus->setText(tr("✓ %1 is up to date").arg(m_loaderCurrent));
            m_loaderStatus->setStyleSheet("color: #4ade80;");
            m_loaderTarget.clear();
        }
        maybeReady();
    });
}

bool OptimiseDialog::applyLoader()
{
    if (m_loaderTarget.isEmpty() || !m_loaderBox || !m_loaderBox->isChecked())
        return false;
    auto mc = dynamic_cast<MinecraftInstance*>(m_instance);
    if (!mc)
        return false;
    auto profile = mc->getPackProfile();
    if (profile->getComponentVersion("net.minecraft").isEmpty())
        profile->reload(Net::Mode::Offline);
    if (!profile->setComponentVersion(m_loaderUid, m_loaderTarget)) {
        m_failed << tr("%1 Loader update").arg(m_loaderName);
        return false;
    }
    profile->saveNow();
    m_loaderStatus->setText(tr("✓ updated to %1").arg(m_loaderTarget));
    m_loaderStatus->setStyleSheet("color: #4ade80;");
    m_loaderBox->setEnabled(false);
    return true;
}

void OptimiseDialog::checkCandidate(Candidate& c)
{
    for (const auto& id : c.modIds)
        if (m_installedIds.contains(ModScanner::normalize(id))) {
            c.state = Candidate::State::Installed;
            updateRow(c);
            return;
        }
    for (const auto& id : c.conflicts)
        if (m_installedIds.contains(ModScanner::normalize(id))) {
            c.state = Candidate::State::Conflict;
            c.note = tr("not needed: you have %1").arg(id);
            updateRow(c);
            return;
        }
    ++m_pending;
    QUrlQuery q;
    q.addQueryItem("loaders", loadersQuery());
    q.addQueryItem("game_versions", versionsQuery());
    const QString slug = c.slug;
    auto reply = get(QString(kApi) + "/project/" + slug + "/version?" + q.toString(QUrl::FullyEncoded));
    connect(reply, &QNetworkReply::finished, this, [this, reply, slug] {
        reply->deleteLater();
        --m_pending;
        for (auto& c : m_candidates) {
            if (c.slug != slug)
                continue;
            if (reply->error() != QNetworkReply::NoError) {
                c.state = Candidate::State::Failed;
                c.note = reply->errorString();
            } else {
                c.version = pickVersion(QJsonDocument::fromJson(reply->readAll()).array());
                if (c.version.isEmpty()) {
                    c.state = Candidate::State::Unavailable;
                } else if (m_installedProjects.contains(c.version.value("project_id").toString())) {
                    c.state = Candidate::State::Installed;
                } else {
                    c.state = Candidate::State::Available;
                    // only an alpha build for this version: offer it, but not ticked
                    if (c.version.value("version_type").toString() == "alpha")
                        c.box->setChecked(false);
                }
            }
            updateRow(c);
        }
        maybeReady();
    });
}

void OptimiseDialog::updateRow(const Candidate& c)
{
    using S = Candidate::State;
    QString text;
    QString color;
    switch (c.state) {
        case S::Checking: text = tr("checking…"); break;
        case S::Available:
            text = c.version.value("version_type").toString() == "release"
                       ? tr("will install %1").arg(c.version.value("version_number").toString())
                       : tr("%1 build: %2").arg(c.version.value("version_type").toString(), c.version.value("version_number").toString());
            if (text.size() > 34)
                text = text.left(33) + "…";
            break;
        case S::Installed:
            text = tr("✓ installed");
            color = "#4ade80";
            break;
        case S::Unavailable: text = tr("not made for %1").arg(m_mcVersion); break;
        case S::Conflict: text = c.note; break;
        case S::Failed:
            text = tr("couldn't check");
            color = "#f87171";
            break;
    }
    c.status->setText(text);
    c.status->setToolTip(c.state == S::Failed ? c.note : c.version.value("name").toString());
    c.status->setStyleSheet(color.isEmpty() ? QString() : "color: " + color + ";");
    c.box->setEnabled(c.state == S::Available);
    if (c.state == S::Installed) {
        c.box->setChecked(true);
    } else if (c.state != S::Available) {
        c.box->setChecked(false);
    }
}

void OptimiseDialog::maybeReady()
{
    if (m_pending > 0 || m_busy)
        return;
    m_progress->setRange(0, 1);
    m_progress->setValue(0);
    int available = 0, installed = 0;
    for (const auto& c : m_candidates) {
        available += c.state == Candidate::State::Available;
        installed += c.state == Candidate::State::Installed;
    }
    if (m_loaderBox)
        m_loaderBox->setEnabled(!m_loaderTarget.isEmpty());
    const bool extras = m_mode == Mode::Extras;
    if (m_loaders.isEmpty())
        m_status->setText(extras ? tr("Nothing can be added to an instance without a mod loader.")
                                 : tr("Only the Java settings can be applied to this instance."));
    else if (m_lookupFailed)
        m_status->setText(extras ? tr("Couldn't reach Modrinth. Check your connection and try again.")
                                 : tr("Couldn't reach Modrinth, so only the Java settings can be applied right now."));
    else
        m_status->setText(tr("%1 of the set already installed, %2 can be added.").arg(installed).arg(available));
    m_go->setEnabled(m_instance != nullptr && (!extras || available > 0 || !m_loaderTarget.isEmpty()));
}

void OptimiseDialog::startInstall()
{
    if (!m_instance)
        return;
    if (m_instance->isRunning()) {
        QMessageBox::warning(this, tr("Instance running"), tr("Close the game first, then optimise."));
        return;
    }
    m_busy = true;
    m_go->setEnabled(false);
    m_installed.clear();
    m_failed.clear();
    m_notes.clear();
    m_jars.clear();
    m_plan = {};
    if (m_loaderBox)
        m_loaderBox->setEnabled(false);
    QList<Candidate*> chosen;
    QSet<QString> present = m_installedProjects;
    // V Config comes with the launcher and is OneConfig under our name, so OneConfig itself isn't fetched as a dependency
    const bool vConfig = VConfig::covers(m_instance);
    if (vConfig)
        present.insert(VConfig::kOneConfigProject);
    QSet<QString> projects = present;
    for (auto& c : m_candidates) {
        c.box->setEnabled(false);
        if (!m_lookupFailed && c.state == Candidate::State::Available && c.box->isChecked()) {
            chosen << &c;
            projects.insert(c.version.value("project_id").toString());
        }
    }
    // a chosen mod that declares itself incompatible with something installed or chosen is dropped
    for (int i = chosen.size() - 1; i >= 0; --i)
        for (const auto& d : chosen[i]->version.value("dependencies").toArray()) {
            const auto dep = d.toObject();
            if (dep.value("dependency_type").toString() == "incompatible" && projects.contains(dep.value("project_id").toString())) {
                m_failed << tr("%1 (incompatible with another mod)").arg(chosen[i]->version.value("name").toString());
                projects.remove(chosen[i]->version.value("project_id").toString());
                chosen.removeAt(i);
                break;
            }
        }

    m_plan.setPresent(present);
    // only Fabric and Quilt go by what's in fabric.mod.json, which a jar for several loaders can have too
    m_readJars = m_loaders.contains("fabric");
    if (m_readJars) {
        QList<ModPlan::Installed> installed;
        for (const auto& jar : m_enabled)
            if (!vConfig || !jar.jar.own.contains("oneconfig"))  // the launch step puts the current V Config in its place
                installed << jar;
        m_plan.setInstalled(installed);
    }
    if (vConfig) {
        const QString mcVersion = m_mcVersion;
        m_plan.setCheck([mcVersion](const VConfig::ModMeta& mod) { return VConfig::whyNot(mod, mcVersion); });
        m_plan.addFixed(
            { "oneconfig", "V Config", VConfig::bundledVersion(), VConfig::entryFor(m_mcVersion).value("depends").toObject() });
    }
    for (const auto* c : chosen) {
        const QString project = c->version.value("project_id").toString();
        m_plan.want(project, c->title, m_versions.value(project));
    }
    m_status->setText(tr("Resolving dependencies…"));
    m_progress->setRange(0, 0);
    nextStep();
}

/** Fetches what the plan asks for until it knows which versions go together. Nothing is installed before that. */
void OptimiseDialog::nextStep()
{
    const auto step = m_plan.next();
    switch (step.kind) {
        case ModPlan::Step::Kind::LookUp:
            lookUp(step.project);
            break;
        case ModPlan::Step::Kind::Download:
            download(step.project, step.version);
            break;
        case ModPlan::Step::Kind::Done:
            installPicks();
            finishInstall();
            break;
    }
}

void OptimiseDialog::lookUp(const QString& project)
{
    QUrlQuery q;
    q.addQueryItem("loaders", loadersQuery());
    q.addQueryItem("game_versions", versionsQuery());
    auto reply = get(QString(kApi) + "/project/" + project + "/version?" + q.toString(QUrl::FullyEncoded));
    connect(reply, &QNetworkReply::finished, this, [this, reply, project] {
        reply->deleteLater();
        if (reply->error() == QNetworkReply::NoError)
            m_plan.setVersions(project, VConfig::preferredOrder(QJsonDocument::fromJson(reply->readAll()).array()));
        else
            m_plan.setLookupFailed(project);
        nextStep();
    });
}

void OptimiseDialog::download(const QString& project, const QJsonObject& version)
{
    const auto file = primaryFile(version);
    m_status->setText(tr("Downloading %1 (%2 of %3)…").arg(version.value("name").toString()).arg(m_plan.fetched() + 1).arg(m_plan.total()));
    m_progress->setRange(0, qMax(1, m_plan.total()));
    m_progress->setValue(m_plan.fetched());
    if (file.isEmpty()) {
        m_plan.setDownloadFailed(project);
        nextStep();
        return;
    }
    auto reply = get(file.value("url").toString());
    connect(reply, &QNetworkReply::finished, this, [this, reply, file, project, version] {
        reply->deleteLater();
        const QByteArray data = reply->readAll();
        const QString expected = file.value("hashes").toObject().value("sha512").toString();
        bool ok = reply->error() == QNetworkReply::NoError && !data.isEmpty() && file.value("filename").toString().endsWith(".jar");
        if (ok && !expected.isEmpty())
            ok = QCryptographicHash::hash(data, QCryptographicHash::Sha512).toHex() == expected.toLatin1();
        if (ok) {
            m_jars.insert(version.value("id").toString(), data);
            m_plan.setJar(project, version, m_readJars ? ModJar::read(data) : ModJar());
        } else {
            m_plan.setDownloadFailed(project);
        }
        nextStep();
    });
}

void OptimiseDialog::installPicks()
{
    m_failed << m_plan.leftOut();
    m_notes << m_plan.notes();
    QDir().mkpath(m_modsRoot);
    for (const auto& pick : m_plan.picks()) {
        const QString name = pick.version.value("name").toString();
        const QByteArray data = m_jars.value(pick.version.value("id").toString());
        const QString target = FS::PathCombine(m_modsRoot, QFileInfo(primaryFile(pick.version).value("filename").toString()).fileName());
        QSaveFile out(target);
        bool ok = out.open(QIODevice::WriteOnly) && out.write(data) == data.size() && out.commit();
        if (ok && !pick.replaces.isEmpty() && QFileInfo(pick.replaces) != QFileInfo(target) && !VConfig::turnOff(pick.replaces)) {
            QFile::remove(target);  // two versions of a library side by side are no good
            ok = false;
        }
        (ok ? m_installed : m_failed) << name;
        if (ok)
            for (auto& c : m_candidates)
                if (c.version.value("project_id").toString() == pick.project) {
                    c.version = pick.version;  // can be an older one than was shown
                    c.state = Candidate::State::Installed;
                    updateRow(c);
                }
    }
    m_jars.clear();
}

void OptimiseDialog::applyJava()
{
    if (!m_memoryBox || !m_gcBox)
        return;  // Extras: no Java changes
    auto s = m_instance->settings();
    if (m_memoryBox->isChecked() && m_recommendedMemory > 0) {
        if (!s->get("OverrideMemory").toBool()) {
            s->set("OverrideMemory", true);
        }
        s->set("MaxMemAlloc", m_recommendedMemory);
        if (s->get("MinMemAlloc").toInt() > m_recommendedMemory)
            s->set("MinMemAlloc", 512);
    }
    if (m_gcBox->isChecked()) {
        // our tuned flags are skipped if the arguments already pick a GC, so drop hand-written GC flags
        const QString args = s->get("JvmArgs").toString();
        QStringList kept;
        for (const auto& a : args.split(' ', Qt::SkipEmptyParts))
            if (!isGcArg(a))
                kept << a;
        const bool needsOverride = !s->get("OptimizedJvmFlags").toBool() || kept.join(' ') != args.simplified();
        if (needsOverride) {
            s->set("OverrideJavaArgs", true);
            s->set("JvmArgs", kept.join(' '));
            s->set("OptimizedJvmFlags", true);
        }
    }
}

void OptimiseDialog::finishInstall()
{
    const bool loaderUpdated = applyLoader();
    applyJava();
    m_busy = false;
    m_done = true;
    m_progress->setRange(0, 1);
    m_progress->setValue(1);
    QString msg;
    if (m_installed.size() == 1)
        msg = tr("Installed 1 mod. ");
    else if (!m_installed.isEmpty())
        msg = tr("Installed %1 mods. ").arg(m_installed.size());
    else
        msg = tr("No new mods needed. ");
    if (loaderUpdated)
        msg += tr("%1 Loader updated to %2. ").arg(m_loaderName, m_loaderTarget);
    if (m_mode == Mode::Optimise)
        msg += tr("Java settings applied.");
    if (!m_failed.isEmpty())
        msg += "  " + tr("Not installed: %1").arg(m_failed.join(", "));
    if (!m_notes.isEmpty())
        msg += "  " + m_notes.join(" ");
    m_status->setText(msg);
    m_go->setText(tr("Done"));
    m_go->setEnabled(true);
}

void OptimiseDialog::reject()
{
    if (m_busy && QMessageBox::question(this, tr("Optimise"), tr("Stop installing?")) != QMessageBox::Yes)
        return;
    QDialog::reject();
}
