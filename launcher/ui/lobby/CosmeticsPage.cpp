// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  The lobby's Cosmetics tab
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

#include "CosmeticsPage.h"

#include <QDateTime>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QMessageBox>
#include <QTimer>
#include <QVBoxLayout>
#include <QtMath>
#include <algorithm>

#include "Application.h"
#include "BaseInstance.h"
#include "brthrhd/CapeEditorDialog.h"
#include "minecraft/MinecraftInstance.h"
#include "party/PartyClient.h"
#include "party/PartyTypes.h"
#include "settings/SettingsObject.h"

namespace {

using Slot = Cosmetics::Slot;
using View = CyberwareView;

struct PlaceSlot {
    View::Place place;
    Slot slot;
    const char* key;  // in loadout.json
};
constexpr PlaceSlot kPlaces[] = {
    { View::Head, Slot::Head, "head" }, { View::Neural, Slot::Neural, "neural" }, { View::Arms, Slot::Arms, "arms" },
    { View::Legs, Slot::Legs, "legs" }, { View::Back, Slot::Back, "back" },       { View::Cape, Slot::Cape, "cape" },
};

/** Names, descriptions and traits, shared with the in-game screen. */
const QJsonObject& loadout()
{
    static const QJsonObject data = [] {
        QFile file(":/brthrhd/cosmetics/loadout.json");
        return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
    }();
    return data;
}

/**
 * A cape hanging from its clasp, with soft folds: for capes you drew yourself. The same picture as loadout.py makes
 * of the ones in the catalogue.
 */
QPixmap capePicture(const QImage& texture)
{
    constexpr int size = 192, ss = 2, n = size * ss;
    const int res = texture.width() / 64;
    if (res < 1)
        return {};
    const int h = static_cast<int>(n * 0.86), w = h * 10 / 16;
    const QImage cloth = texture.copy(res, res, 10 * res, 16 * res)
                             .scaled(w, h, Qt::IgnoreAspectRatio, res > 32 ? Qt::SmoothTransformation : Qt::FastTransformation)
                             .convertToFormat(QImage::Format_ARGB32);
    QImage out(n, n, QImage::Format_ARGB32_Premultiplied);
    out.fill(Qt::transparent);
    for (int row = 0; row < h; row++) {
        const double y = (row + 0.5) / h;
        // narrower at the clasp, flaring to the hem, with a scalloped hem line
        const double half = w * (0.42 + 0.10 * y);
        const auto in = reinterpret_cast<const QRgb*>(cloth.constScanLine(row));
        const auto line = reinterpret_cast<QRgb*>(out.scanLine(row + (n - h) / 2));
        for (int x = static_cast<int>(n / 2.0 - half); x < static_cast<int>(n / 2.0 + half); x++) {
            const double t = (x + 0.5 - (n / 2.0 - half)) / (2 * half);
            if (y >= 1 - 0.022 * (1 + std::cos(t * 3 * 2 * M_PI)))
                continue;
            const double fold = 0.5 + 0.5 * std::cos((t * 3 + 0.08) * 2 * M_PI);
            const double lit = 0.74 + 0.36 * (fold * (0.35 + 0.65 * y)) + 0.10 * (1 - y);
            const double rim = qBound(0.0, (t - 0.93) / 0.07, 1.0);
            const QRgb p = in[qBound(0, static_cast<int>(t * w), w - 1)];
            auto channel = [&](int v, double red) { return qBound(0, static_cast<int>(v * lit + 255 * rim * red), 255); };
            line[x] = qRgb(channel(qRed(p), 0.45), channel(qGreen(p), 0.08), channel(qBlue(p), 0.07));
        }
    }
    return QPixmap::fromImage(out.scaled(size, size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
}

bool isFabricLike(const PartyInstanceInfo& info)
{
    const auto loader = info.loader.toLower();
    return loader.contains("fabric") || loader.contains("quilt");
}

}  // namespace

CosmeticsPage::CosmeticsPage(PartyClient* party, QWidget* parent) : QWidget(parent), m_party(party)
{
    auto col = new QVBoxLayout(this);
    col->setContentsMargins(0, 0, 0, 0);
    m_view = new CyberwareView(this);
    col->addWidget(m_view);
    setFocusProxy(m_view);

    connect(m_view, &View::picked, this, [this](View::Place place, const QString& id) {
        for (const auto& p : kPlaces)
            if (p.place == place)
                pick(p.slot, id);
    });
    connect(m_view, &View::optionsEdited, this, &CosmeticsPage::applyOptions);
    connect(m_view, &View::drawCapeRequested, this, [this] { editCape(QString()); });
    connect(m_view, &View::editCapeRequested, this, &CosmeticsPage::editCape);
    connect(m_view, &View::deleteCapeRequested, this, &CosmeticsPage::deleteCape);
    connect(m_view, &View::extrasRequested, this, &CosmeticsPage::extrasRequested);

    if (m_party) {
        connect(m_party, &PartyClient::cosmeticsChangedInGame, this, [this] {
            refresh();
            emit selectionChanged();
        });
        connect(m_party, &PartyClient::stateChanged, this, &CosmeticsPage::updateStatus);
        connect(m_party, &PartyClient::meChanged, this, &CosmeticsPage::updateStatus);
    }
    fillPlaces();
    refresh();

    // the game writes its status file as it goes
    auto poll = new QTimer(this);
    poll->setInterval(4000);
    connect(poll, &QTimer::timeout, this, [this] {
        if (isVisible())
            updateStatus();
    });
    poll->start();
}

void CosmeticsPage::setLobbyStyle(const LobbyStyle& style)
{
    m_style = style;
    m_view->setFontScale(style.fontScale);
    m_view->setAnimated(APPLICATION->settings()->get("LobbyAnimatePlayerModel").toBool());
}

void CosmeticsPage::setInstance(BaseInstance* instance)
{
    m_instance = instance;
    updateStatus();
}

void CosmeticsPage::setSkin(const QImage& skin, bool slim)
{
    if (skin == m_skin && slim == m_slim)
        return;
    m_skin = skin;
    m_slim = slim;
    m_view->setSkin(skin, slim);
}

void CosmeticsPage::refresh()
{
    m_selection = Cosmetics::current();
    fillCapes();
    showSelection();
    showOptions();
    updateStatus();
}

void CosmeticsPage::fillPlaces()
{
    const auto slots_ = loadout().value("slots").toObject();
    const auto all = loadout().value("items").toObject();
    for (const auto& p : kPlaces) {
        const auto about = slots_.value(QLatin1String(p.key)).toObject();
        const auto texts = all.value(QLatin1String(p.key)).toObject();
        View::PlaceInfo info;
        info.name = about.value("name").toString();
        info.caption = about.value("caption").toString();
        for (const auto& item : Cosmetics::items(p.slot)) {
            const auto text = texts.value(item.id).toObject();
            View::Item out;
            out.id = item.id;
            out.name = item.name;
            out.type = text.value("type").toString();
            out.about = text.value("about").toString();
            for (const auto& trait : text.value("traits").toArray())
                out.traits << trait.toString();
            out.icon = QPixmap(QStringLiteral(":/brthrhd/cosmetics/textures/loadout/%1/%2.png").arg(QLatin1String(p.key), item.id));
            info.items << out;
        }
        m_places[p.place] = info;
        m_view->setPlace(p.place, info);
    }
    View::PlaceInfo trail;
    trail.name = tr("Afterimages");
    trail.caption = tr("The trail the Sandevistan leaves when you sprint");
    m_view->setPlace(View::Trail, trail);
}

void CosmeticsPage::fillCapes()
{
    auto info = m_places.value(View::Cape);
    QList<View::Item> own;
    int n = 0;
    for (const auto& id : Cosmetics::customCapes()) {
        QImage texture(Cosmetics::customCapeFile(id));
        if (!m_capePictures.contains(id))
            m_capePictures.insert(id, capePicture(texture));
        View::Item item;
        item.id = id;
        item.name = tr("Your cape %1").arg(++n);
        item.type = tr("Your own");
        item.about = tr("Drawn or imported by you, %1 × %2 pixels. Other players with the mod see it too.").arg(texture.width()).arg(texture.height());
        item.traits = QStringList{ QStringLiteral("Physics") };
        if (texture.width() > 64)
            item.traits << QStringLiteral("HD");
        item.icon = m_capePictures.value(id);
        item.own = true;
        own << item;
    }
    info.items = own + info.items;
    info.worn = m_selection.cape;
    m_view->setPlace(View::Cape, info);
}

void CosmeticsPage::showSelection()
{
    for (const auto& p : kPlaces)
        m_view->setWorn(p.place, m_selection[p.slot]);
}

void CosmeticsPage::showOptions()
{
    auto settings = APPLICATION->settings();
    View::Options o;
    o.inGame = settings->get("CosmeticsInGame").toBool();
    o.showOthers = settings->get("CosmeticsShowOthers").toBool();
    o.trail = settings->get("CosmeticsSprintSmear").toBool();
    o.surge = settings->get("CosmeticsSmearStyle").toString() == "surge";
    o.fastOnly = settings->get("CosmeticsSmearFastOnly").toBool();
    o.hackKey = settings->get("CosmeticsHackKey").toString();
    o.hackSeconds = settings->get("CosmeticsHackSeconds").toInt();
    o.hackReadout = settings->get("CosmeticsHackReadout").toBool();
    o.hackSound = settings->get("CosmeticsHackSound").toBool();
    o.allowHacks = settings->get("CosmeticsAllowHacks").toBool();
    m_view->setOptions(o);
}

void CosmeticsPage::applyOptions(const View::Options& o)
{
    auto settings = APPLICATION->settings();
    const QString style = o.surge ? "surge" : "classic";
    // how your trail looks is something other players see too
    const bool shared = settings->get("CosmeticsSmearStyle").toString() != style || settings->get("CosmeticsSmearFastOnly").toBool() != o.fastOnly;
    settings->set("CosmeticsInGame", o.inGame);
    settings->set("CosmeticsShowOthers", o.showOthers);
    settings->set("CosmeticsSprintSmear", o.trail);
    settings->set("CosmeticsSmearStyle", style);
    settings->set("CosmeticsSmearFastOnly", o.fastOnly);
    settings->set("CosmeticsHackKey", o.hackKey);
    settings->set("CosmeticsHackSeconds", o.hackSeconds);
    settings->set("CosmeticsHackReadout", o.hackReadout);
    settings->set("CosmeticsHackSound", o.hackSound);
    settings->set("CosmeticsAllowHacks", o.allowHacks);
    if (shared && m_party)
        m_party->pushCosmetics();
    Cosmetics::refreshRunningGames();
    updateStatus();
}

void CosmeticsPage::pick(Cosmetics::Slot slot, const QString& id)
{
    m_selection[slot] = id;
    Cosmetics::setCurrent(m_selection);
    m_selection = Cosmetics::current();
    showSelection();
    updateStatus();
    emit selectionChanged();
}

void CosmeticsPage::editCape(const QString& id)
{
    CapeEditorDialog dialog(id, m_skin, m_slim, m_style, window());
    if (dialog.exec() != QDialog::Accepted || dialog.capeId().isEmpty())
        return;
    const QString newId = dialog.capeId();
    if (!id.isEmpty() && id != newId)
        Cosmetics::deleteCustomCape(id);
    m_selection = Cosmetics::current();
    fillCapes();
    pick(Cosmetics::Slot::Cape, newId);
}

void CosmeticsPage::deleteCape(const QString& id)
{
    if (QMessageBox::question(window(), tr("Delete cape"), tr("Delete this cape? It can't be brought back.")) != QMessageBox::Yes)
        return;
    Cosmetics::deleteCustomCape(id);
    m_capePictures.remove(id);
    refresh();
    emit selectionChanged();
}

void CosmeticsPage::updateStatus()
{
    using Status = View::Status;
    QList<Status> list;
    if (!m_party || m_party->state() == PartyClient::State::NotConfigured)
        list << Status{ tr("Only you"), tr("The party server isn't set up: only you will see your cosmetics."), Status::Warn };
    else if (!m_party->isConnected())
        list << Status{ tr("Offline"), tr("Friends will see changes once the party server reconnects."), Status::Warn };
    else if (!m_party->cosmeticsSyncable())
        list << Status{ tr("Only you"), tr("Others see the cosmetics of players signed in with a Microsoft or ely.by account."), Status::Warn };
    else
        list << Status{ tr("Synced"), tr("Other players with the mod see what you wear."), Status::Good };

    const bool on = APPLICATION->settings()->get("CosmeticsInGame").toBool();
    if (m_instance) {
        QString name = m_instance->name();
        if (name.size() > 22)
            name = name.left(21) + QChar(0x2026);
        const auto info = PartyInstanceInfo::fromInstance(m_instance);
        if (!on)
            list << Status{ name, tr("In-game cosmetics are off; the mod is taken out of instances on launch."), Status::Off };
        else if (isFabricLike(info) && !Cosmetics::modJarFor(info.mcVersion).isEmpty())
            list << Status{ name, tr("%1 is supported: cosmetics are added next time it starts.").arg(m_instance->name()), Status::Good };
        else
            list << Status{ name, tr("%1 can't show cosmetics. Supported: %2.").arg(m_instance->name(), Cosmetics::supportedVersionsText()), Status::Bad };
        const auto game = gameStatus();
        if (!game.title.isEmpty())
            list << game;
    } else {
        list << Status{ tr("No instance"), tr("Supported: %1.").arg(Cosmetics::supportedVersionsText()), Status::Off };
    }
    m_view->setStatuses(list);
    m_view->setExtrasEnabled(m_instance != nullptr);
}

CyberwareView::Status CosmeticsPage::gameStatus() const
{
    using Status = View::Status;
    auto mc = dynamic_cast<MinecraftInstance*>(m_instance.data());
    if (!mc || !APPLICATION->settings()->get("CosmeticsInGame").toBool())
        return {};
    const auto info = PartyInstanceInfo::fromInstance(mc);
    if (!isFabricLike(info) || Cosmetics::modJarFor(info.mcVersion).isEmpty())
        return {};
    const QString title = tr("Last game");
    const QJsonObject st = Cosmetics::lastGameStatus(mc);
    if (st.isEmpty())
        return { title, tr("The mod hasn't run in %1 yet.").arg(mc->name()), Status::Off };
    const auto when = [](qint64 ms) { return QDateTime::fromMSecsSinceEpoch(ms).toString(QLocale().dateTimeFormat(QLocale::ShortFormat)); };
    const QString error = st.value("error").toString();
    if (!error.isEmpty())
        return { title, tr("Cosmetics couldn't be drawn. %1").arg(error.left(300)), Status::Bad };
    const qint64 drawn = st.value("self_drawn").toInteger();
    const qint64 started = st.value("started").toInteger();
    Status out{ title, {}, Status::Good };
    if (drawn > 0) {
        out.text = tr("%1: the mod drew your cosmetics.").arg(when(drawn));
    } else if (st.value("joined").toInteger() > 0) {
        out.text = tr("%1: the mod ran, but you weren't wearing anything it could draw. Press F5 in game to see yourself.").arg(when(started));
        out.level = Status::Warn;
    } else {
        out.text = tr("%1: the mod loaded. Join a world to see your cosmetics.").arg(when(started));
    }
    const QString server = st.value("server_error").toString();
    if (!server.isEmpty()) {
        out.text += " " + tr("Couldn't reach the cosmetics server: %1").arg(server.left(160));
        out.level = Status::Warn;
    }
    return out;
}
