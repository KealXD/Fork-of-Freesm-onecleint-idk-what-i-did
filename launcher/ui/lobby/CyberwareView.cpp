// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  The cosmetics screen: your character in the middle, everything you wear laid out around it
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

#include "CyberwareView.h"

#include <QAccessible>
#include <QFontDatabase>
#include <QKeyEvent>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QRadialGradient>
#include <QWheelEvent>
#include <QtConcurrentRun>
#include <QtMath>
#include <algorithm>
#include <cmath>

#include "brthrhd/Cosmetics.h"
#include "brthrhd/GameKeys.h"

using namespace CyberwareInk;

namespace {

const QString kSpine = QStringLiteral("chrono_spine");

/** Which piece of the outfit a place shows; the afterimages belong to the back. */
int wornSlot(int place)
{
    switch (place) {
        case CyberwareView::Head:
            return FigureRenderer::WornHead;
        case CyberwareView::Neural:
            return -1;  // under the skin
        case CyberwareView::Arms:
            return FigureRenderer::WornArms;
        case CyberwareView::Legs:
            return FigureRenderer::WornLegs;
        case CyberwareView::Cape:
            return FigureRenderer::WornCape;
        default:
            return FigureRenderer::WornBack;
    }
}

/** A panel with its top left and bottom right corners cut off. */
QPainterPath plate(const QRectF& r, qreal cut, bool topLeft = false)
{
    QPainterPath path;
    if (topLeft) {
        path.moveTo(r.left() + cut, r.top());
        path.lineTo(r.right(), r.top());
    } else {
        path.moveTo(r.topLeft());
        path.lineTo(r.topRight());
    }
    path.lineTo(r.right(), r.bottom() - cut);
    path.lineTo(r.right() - cut, r.bottom());
    path.lineTo(r.bottomLeft());
    if (topLeft)
        path.lineTo(r.left(), r.top() + cut);
    path.closeSubpath();
    return path;
}

const QString& family()
{
    static const QString name = [] {
        QString found;
        for (const char* file : { "Rajdhani-Medium", "Rajdhani-SemiBold", "Rajdhani-Bold" }) {
            const int id = QFontDatabase::addApplicationFont(QStringLiteral(":/brthrhd/cosmetics/fonts/%1.ttf").arg(QLatin1String(file)));
            const auto families = id >= 0 ? QFontDatabase::applicationFontFamilies(id) : QStringList();
            if (found.isEmpty() && !families.isEmpty())
                found = families.first();
        }
        return found;
    }();
    return name;
}

}  // namespace

void CyberwareView::Spring::step(float target, float dt, float speed)
{
    // solved exactly, so it is steady at any frame rate
    const float d = x - target;
    const float e = std::exp(-speed * dt);
    const float c = v + speed * d;
    x = target + (d + c * dt) * e;
    v = (v - speed * c * dt) * e;
}

CyberwareView::CyberwareView(QWidget* parent) : QWidget(parent)
{
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setAttribute(Qt::WA_OpaquePaintEvent);
    setAccessibleName(tr("Cosmetics"));
    m_timer.setTimerType(Qt::PreciseTimer);
    connect(&m_timer, &QTimer::timeout, this, &CyberwareView::advance);
    connect(&m_frames, &QFutureWatcherBase::finished, this, &CyberwareView::frameReady);
    connect(&m_cards, &QFutureWatcherBase::finished, this, [this] {
        const auto cards = m_cards.result();
        m_classicCard = QPixmap::fromImage(cards.classic);
        m_surgeCard = QPixmap::fromImage(cards.surge);
        m_trailIcon = QPixmap::fromImage(cards.icon);
        m_scaled.clear();
        m_kept.clear();
        wake();
    });
    m_clock.start();
}

CyberwareView::~CyberwareView()
{
    // nothing may still be drawing into this
    m_frames.waitForFinished();
    m_cards.waitForFinished();
}

// ---- what is shown ---------------------------------------------------------------------------------------------

void CyberwareView::setPlace(Place place, const PlaceInfo& info)
{
    m_places[place] = info;
    m_scaled.clear();
    m_kept.clear();
    updateOutfit();
    rebuildLayout();
    wake();
}

void CyberwareView::setWorn(Place place, const QString& id)
{
    if (m_places[place].worn == id)
        return;
    m_places[place].worn = id;
    updateOutfit();
    rebuildLayout();
    wake();
}

void CyberwareView::setOptions(const Options& options)
{
    if (options == m_options)
        return;
    m_options = options;
    m_trailId++;
    rebuildLayout();
    wake();
}

void CyberwareView::setStatuses(const QList<Status>& statuses)
{
    if (statuses == m_statuses)
        return;
    m_statuses = statuses;
    rebuildLayout();
    wake();
}

void CyberwareView::setExtrasEnabled(bool enabled)
{
    if (enabled == m_extrasEnabled)
        return;
    m_extrasEnabled = enabled;
    rebuildLayout();
    wake();
}

void CyberwareView::setSkin(const QImage& skin, bool slim)
{
    m_skin = skin;
    m_slim = slim;
    m_cardKey.clear();
    wake();
}

void CyberwareView::setAnimated(bool animated)
{
    m_animated = animated;
    wake();
}

void CyberwareView::setFontScale(int percent)
{
    m_fontScale = percent;
    m_kept.clear();
    rebuildLayout();
    wake();
}

const CyberwareView::Item* CyberwareView::itemOf(int place, const QString& id) const
{
    if (place < 0 || id.isEmpty())
        return nullptr;
    for (const auto& item : m_places[static_cast<size_t>(place)].items)
        if (item.id == id)
            return &item;
    return nullptr;
}

const CyberwareView::Item* CyberwareView::shownItem() const
{
    if (m_hover >= 0 && m_hover < m_hots.size() && m_hots[m_hover].act == Act::Equip)
        return itemOf(m_lastPlace, m_hots[m_hover].id);
    return itemOf(m_lastPlace, m_places[static_cast<size_t>(m_lastPlace)].worn);
}

bool CyberwareView::wearsSpine() const
{
    return m_places[Back].worn == kSpine;
}

FigureRenderer::Outfit CyberwareView::wornOutfit() const
{
    return { m_places[Cape].worn, m_places[Head].worn, m_places[Back].worn, m_places[Arms].worn, m_places[Legs].worn };
}

void CyberwareView::updateOutfit()
{
    auto outfit = wornOutfit();
    if (m_place == Trail) {
        outfit.back = kSpine;  // what the afterimages come from
        outfit.cape.clear();
    } else if (m_place >= 0 && m_hover >= 0 && m_hover < m_hots.size() && m_hots[m_hover].act == Act::Equip) {
        const QString& id = m_hots[m_hover].id;
        switch (m_place) {
            case Head:
                outfit.head = id;
                break;
            case Arms:
                outfit.arms = id;
                break;
            case Legs:
                outfit.legs = id;
                break;
            case Back:
                outfit.back = id;
                break;
            case Cape:
                outfit.cape = id;
                break;
            default:
                break;
        }
    }
    // a cape hides most of what is on the back, and the other way round: show the one being picked
    if (m_place == Back && !outfit.back.isEmpty())
        outfit.cape.clear();
    if (m_place == Cape)
        outfit.back.clear();
    m_outfit = outfit;
}

// ---- moving between screens --------------------------------------------------------------------------------------

void CyberwareView::openPlace(Place place)
{
    if (m_place == place)
        return;
    listen(false);
    m_place = place;
    m_lastPlace = place;
    m_swap = 0;
    m_turn = m_tilt = 0;
    m_zoom = 1;
    m_trailId++;
    m_hover = -1;
    m_scroll = m_scrollTo = 0;
    rebuildLayout();
    // start where the worn item can be seen
    const auto& items = m_places[place].items;
    for (int i = 0; i < items.size(); i++)
        if (items[i].id == m_places[place].worn) {
            const QRectF r = cell(i + 1);
            if (r.bottom() > m_geo.grid.bottom())
                m_scroll = m_scrollTo = qMin(maxScroll(), r.bottom() - m_geo.grid.bottom() + m_geo.cellH * 0.4);
        }
    rebuildLayout();
    if (m_keys)
        rehover(Hot{ {}, Act::Equip, 0, m_places[place].worn, {}, {} }.key());
    updateOutfit();
    wake();
}

void CyberwareView::goHome()
{
    if (m_place < 0)
        return;
    listen(false);
    const int from = m_place;
    m_place = -1;
    m_turn = m_tilt = 0;
    m_zoom = 1;
    m_trailId++;
    m_hover = -1;
    rebuildLayout();
    if (m_keys)
        rehover(Hot{ {}, Act::Open, from, {}, {}, {} }.key());
    updateOutfit();
    wake();
}

void CyberwareView::equip(const QString& id)
{
    const auto place = static_cast<Place>(m_place);
    if (m_places[place].worn == id)
        return;
    m_places[place].worn = id;
    m_scan = 0;
    m_flash = 1;
    updateOutfit();
    rebuildLayout();
    wake();
    emit picked(place, id);
}

void CyberwareView::edited()
{
    m_trailId++;
    rebuildLayout();
    wake();
    emit optionsEdited(m_options);
}

void CyberwareView::listen(bool on)
{
    if (on == m_listening)
        return;
    m_listening = on;
    m_pressed = -1;
    if (on)
        setFocus();
    rebuildLayout();
    wake();
}

void CyberwareView::heard(const QString& key)
{
    if (key.isEmpty())
        return;
    listen(false);
    if (key == m_options.hackKey)
        return;
    m_options.hackKey = key;
    edited();
    announce();
}

void CyberwareView::activate(const Hot& hot)
{
    if (!hot.enabled)
        return;
    const Hot h = hot;  // the list is rebuilt while this runs
    auto edit = [this](auto change) {
        change(m_options);
        edited();
    };
    switch (h.act) {
        case Act::Open:
            openPlace(static_cast<Place>(h.index));
            break;
        case Act::Home:
            goHome();
            break;
        case Act::Equip:
            equip(h.id);
            break;
        case Act::Unequip:
            equip({});
            break;
        case Act::DrawCape:
            emit drawCapeRequested();
            break;
        case Act::EditCape:
            emit editCapeRequested(h.id);
            break;
        case Act::DeleteCape:
            emit deleteCapeRequested(h.id);
            break;
        case Act::InGame:
            edit([](Options& o) { o.inGame = !o.inGame; });
            break;
        case Act::ShowOthers:
            edit([](Options& o) { o.showOthers = !o.showOthers; });
            break;
        case Act::TrailOn:
            edit([](Options& o) { o.trail = !o.trail; });
            break;
        case Act::TrailClassic:
            edit([](Options& o) { o.surge = false; });
            break;
        case Act::TrailSurge:
            edit([](Options& o) { o.surge = true; });
            break;
        case Act::TrailFast:
            edit([](Options& o) { o.fastOnly = !o.fastOnly; });
            break;
        case Act::WearSpine:
            m_places[Back].worn = kSpine;
            m_scan = 0;
            updateOutfit();
            rebuildLayout();
            wake();
            emit picked(Back, kSpine);
            break;
        case Act::HackKey:
            listen(!m_listening);
            break;
        case Act::HackTime:
            edit([&h](Options& o) { o.hackSeconds = Cosmetics::kHackSeconds[h.index]; });
            break;
        case Act::HackReadout:
            edit([](Options& o) { o.hackReadout = !o.hackReadout; });
            break;
        case Act::HackSound:
            edit([](Options& o) { o.hackSound = !o.hackSound; });
            break;
        case Act::HackAllow:
            edit([](Options& o) { o.allowHacks = !o.allowHacks; });
            break;
        case Act::Extras:
            emit extrasRequested();
            break;
        default:
            break;
    }
}

// ---- layout ------------------------------------------------------------------------------------------------------

int CyberwareView::cellCount() const
{
    const auto& info = m_places[static_cast<size_t>(m_lastPlace)];
    return static_cast<int>(info.items.size()) + 1 + (m_lastPlace == Cape ? 1 : 0);
}

QRectF CyberwareView::cell(int index) const
{
    const auto& g = m_geo;
    const qreal gap = 10 * g.u;
    const int column = index % g.columns, row = index / g.columns;
    return { g.grid.left() + column * (g.cellW + gap), g.grid.top() + row * (g.cellH + gap) - m_scroll, g.cellW, g.cellH };
}

qreal CyberwareView::maxScroll() const
{
    return qMax(0.0, m_geo.contentH - m_geo.grid.height());
}

void CyberwareView::rebuildLayout()
{
    const QString hovered = m_hover >= 0 && m_hover < m_hots.size() ? m_hots[m_hover].key() : QString();
    Geometry g;
    const qreal w = width(), h = height();
    const qreal fit = qMin(w / 1120.0, h / 680.0);
    const qreal roomy = qMin(w / 1000.0, h / 610.0);
    g.u = qBound(0.55, qMin(fit * m_fontScale / 100.0, roomy), 1.7);
    const qreal u = g.u;
    const qreal margin = 36 * u;

    g.extras = QRectF(w - margin - 118 * u, 26 * u, 118 * u, 34 * u);
    g.back = QRectF(margin, 26 * u, 104 * u, 34 * u);
    g.bar = QRectF(margin, 118 * u, 12 * u, h - (118 + 112) * u);

    // home: places down each side of the character
    const qreal top = 92 * u, bottom = h - 74 * u;
    const qreal tile = 94 * u, head = 24 * u, blockH = tile + head;
    const qreal near = qBound(196 * u, w * 0.180, 330 * u);
    for (int i = 0; i < PlaceCount; i++) {
        const bool left = i < CyberwareScene::kLeftPlaces;
        const int rows = left ? CyberwareScene::kLeftPlaces : PlaceCount - CyberwareScene::kLeftPlaces;
        const int row = left ? i : i - CyberwareScene::kLeftPlaces;
        const qreal inner = near + (row > 0 && row < rows - 1 ? 38 * u : 0);
        const qreal outer = qMin(inner + 306 * u, w / 2 - margin - 26 * u);
        const qreal mid = qBound(top + blockH / 2, top + (bottom - top) * (rows == 4 ? 0.12 + 0.2533 * row : 0.17 + 0.33 * row), bottom - blockH / 2);
        const qreal y = mid - blockH / 2;
        g.block[i] = left ? QRectF(w / 2 - outer, y, outer - inner, blockH) : QRectF(w / 2 + inner, y, outer - inner, blockH);
        g.home[i] = QRectF(left ? w / 2 - inner - tile : w / 2 + inner, y + head, tile, tile);
    }

    // a place open: tabs, the character, the list
    const qreal tabH = 58 * u, tabGap = 8 * u, tabsH = int(PlaceCount) * tabH + (int(PlaceCount) - 1) * tabGap;
    const qreal tabTop = (h - tabsH) / 2 + 4 * u;
    for (int i = 0; i < PlaceCount; i++)
        g.tabs[i] = QRectF(margin, tabTop + i * (tabH + tabGap), 66 * u, tabH);
    const qreal panelX = qMin(w * 0.47, w - margin - 470 * u);
    g.panel = QRectF(panelX, 78 * u, w - margin - panelX, h - (78 + 70) * u);
    g.details = QRectF(g.panel.left(), g.panel.bottom() - 148 * u, g.panel.width(), 148 * u);
    g.grid = QRectF(g.panel.left(), g.panel.top() + 78 * u, g.panel.width() - 14 * u, g.details.top() - 16 * u - g.panel.top() - 78 * u);
    const qreal gap = 10 * u;
    g.columns = qMax(2, static_cast<int>((g.grid.width() + gap) / (112 * u + gap)));
    g.cellW = (g.grid.width() - gap * (g.columns - 1)) / g.columns;
    // the implants share their page with what they do
    g.cellH = g.cellW + 16 * u;
    const qreal hackRoom = g.grid.height(), spare = qMax(0.0, hackRoom - 330 * u);
    const bool tight = hackRoom < 284 * u;  // large text in a small window: it goes without the heading
    const qreal implantH = (tight ? 88 : 120) * u;
    if (m_lastPlace == Neural) {
        g.cellW = qMin(g.cellW, 136 * u);
        g.cellH = implantH;
    }
    g.hacks = QRectF(g.panel.left(), g.grid.top() + implantH + (tight ? 8 * u : 12 * u + qMin(spare * 0.35, 24 * u)), g.panel.width(), tight ? 0 : 22 * u);
    const qreal step = tight ? 34 * u : qBound(34 * u, (hackRoom - 150 * u) / 4, 42 * u) + qMin(spare * 0.12, 12 * u);
    const qreal line = qMin(36 * u, step - 2 * u);
    g.hackKey = QRectF(g.panel.left(), g.hacks.bottom() + (tight ? 0 : 4 * u), g.panel.width(), line);
    g.hackKeyButton = QRectF(g.panel.right() - 170 * u, g.hackKey.top() + 2 * u, 170 * u, line - 4 * u);
    const int times = static_cast<int>(std::size(Cosmetics::kHackSeconds));
    for (int i = 0; i < times; i++)
        g.hackTimes << QRectF(g.panel.right() - (times - i) * 46 * u + 6 * u, g.hackKey.top() + step + 3 * u, 40 * u, line - 6 * u);
    // what you see and what you hear, side by side
    g.hackReadout = QRectF(g.panel.left(), g.hackKey.top() + 2 * step, g.panel.width() / 2 - 14 * u, line);
    g.hackSound = g.hackReadout.translated(g.panel.width() / 2, 0);
    g.hackAllow = QRectF(g.panel.left(), g.hackKey.top() + 3 * step, g.panel.width(), line);
    if (m_lastPlace == Neural)
        g.grid.setHeight(g.cellH);
    m_geo = g;
    const int rowsNeeded = (cellCount() + g.columns - 1) / g.columns;
    m_geo.contentH = rowsNeeded * g.cellH + (rowsNeeded - 1) * gap;
    m_scrollTo = qBound(0.0, m_scrollTo, maxScroll());
    m_scroll = qBound(0.0, m_scroll, maxScroll());

    // afterimages
    qreal y = g.panel.top() + 82 * u;
    m_geo.trailWear = QRectF(g.panel.left(), y, g.panel.width(), 60 * u);
    if (!wearsSpine())
        y += 74 * u;
    m_geo.trailOn = QRectF(g.panel.left(), y, g.panel.width(), 46 * u);
    y += 46 * u + 28 * u;
    const qreal room = g.panel.bottom() - y - 62 * u;
    const qreal cardH = qBound(120 * u, room, 230 * u), cardW = (g.panel.width() - 14 * u) / 2;
    m_geo.trailClassic = QRectF(g.panel.left(), y, cardW, cardH);
    m_geo.trailSurge = QRectF(g.panel.left() + cardW + 14 * u, y, cardW, cardH);
    m_geo.trailFast = QRectF(g.panel.left(), y + cardH + 16 * u, g.panel.width(), 46 * u);

    // footer
    const qreal footY = h - 48 * u, footH = 32 * u;
    const QFontMetricsF fm(face(16, QFont::DemiBold, 0.4));
    qreal x = margin;
    m_geo.inGame = QRectF(x, footY, fm.horizontalAdvance(tr("Wear in game")) + 54 * u, footH);
    x = m_geo.inGame.right() + 22 * u;
    m_geo.showOthers = QRectF(x, footY, fm.horizontalAdvance(tr("Show other players")) + 54 * u, footH);
    const QFontMetricsF small(face(14, QFont::DemiBold, 0.6));
    for (const bool words : { true, false }) {  // just the lights when there's no room for words
        m_geo.status.clear();
        m_geo.statusWords = words;
        x = w - margin;
        for (qsizetype i = m_statuses.size() - 1; i >= 0; i--) {
            const qreal sw = words ? small.horizontalAdvance(m_statuses[i].title) + 24 * u : 16 * u;
            x -= sw;
            m_geo.status.prepend(QRectF(x, footY, sw, footH));
            x -= 16 * u;
        }
        if (x > m_geo.showOthers.right() + 4 * u)
            break;
    }

    m_hots = hots();
    rehover(hovered);
}

QList<CyberwareView::Hot> CyberwareView::hots() const
{
    QList<Hot> list;
    const auto& g = m_geo;
    auto state = [](bool on) { return on ? tr("on") : tr("off"); };
    if (m_place < 0) {
        for (int i = 0; i < PlaceCount; i++) {
            const auto& info = m_places[static_cast<size_t>(i)];
            QString what;
            if (i == Trail)
                what = !wearsSpine()     ? tr("needs the Sandevistan")
                       : m_options.trail ? (m_options.surge ? tr("Surge") : tr("Classic"))
                                         : tr("off");
            else if (const auto item = itemOf(i, info.worn))
                what = item->name;
            else
                what = tr("empty");
            list << Hot{ g.block[i], Act::Open, i, {}, info.name + ", " + what, {} };
        }
    } else {
        list << Hot{ g.back, Act::Home, 0, {}, tr("Back"), {} };
        for (int i = 0; i < PlaceCount; i++)
            list << Hot{ g.tabs[i], Act::Open, i, {}, m_places[static_cast<size_t>(i)].name, m_places[static_cast<size_t>(i)].name };
        const auto& info = m_places[static_cast<size_t>(m_place)];
        if (m_place == Trail) {
            if (!wearsSpine())
                list << Hot{ g.trailWear, Act::WearSpine, 0, {}, tr("Wear the Sandevistan"), {} };
            list << Hot{ g.trailOn, Act::TrailOn, 0, {}, tr("Afterimages when sprinting") + ", " + state(m_options.trail), {} };
            list << Hot{ g.trailClassic, Act::TrailClassic, 0, {}, tr("Classic"), {}, m_options.trail };
            list << Hot{ g.trailSurge, Act::TrailSurge, 0, {}, tr("Surge"), {}, m_options.trail };
            list << Hot{ g.trailFast,
                         Act::TrailFast,
                         0,
                         {},
                         tr("Only when sprinting fast (Speed II)") + ", " + state(m_options.fastOnly),
                         tr("Your afterimages only appear while you sprint with Speed II or faster, not on every sprint. Other players "
                            "see it the same way."),
                         m_options.trail };
        } else {
            const QRectF view = g.grid.adjusted(-4, -4, 4, 4);
            int n = 0;
            auto add = [&](Act act, const QString& id, const QString& label) {
                Hot hot{ cell(n++).intersected(view), act, 0, id, label, {} };
                list << hot;
            };
            add(Act::Equip, {}, tr("Nothing"));
            if (m_place == Cape)
                add(Act::DrawCape, {}, tr("Draw a cape"));
            for (const auto& item : info.items)
                add(Act::Equip, item.id, item.name + (item.id == info.worn ? ", " + tr("equipped") : QString()));
            if (m_place == Neural) {
                const QString key = GameKeys::label(m_options.hackKey);
                list << Hot{ g.hackKeyButton,
                             Act::HackKey,
                             0,
                             {},
                             m_listening ? tr("Press a key or mouse button") : tr("Quickhack key, %1").arg(key),
                             m_listening ? tr("Press the key or mouse button to use. Escape keeps %1.").arg(key)
                                         : tr("Press it in game to black out the screen of every player within 20 blocks. It recharges for 15 "
                                              "seconds.") };
                for (int i = 0; i < g.hackTimes.size(); i++) {
                    const int s = Cosmetics::kHackSeconds[i];
                    list << Hot{ g.hackTimes[i], Act::HackTime, i, {},
                                 (s == 1 ? tr("1 second") : tr("%1 seconds").arg(s)) + (s == m_options.hackSeconds ? ", " + tr("selected") : QString()), {} };
                }
                list << Hot{ g.hackReadout,
                             Act::HackReadout,
                             0,
                             {},
                             tr("Quickhack HUD") + ", " + state(m_options.hackReadout),
                             tr("Shows who went dark and when you can go again, next to your crosshair. Switched off, your key just does it "
                                "and nothing shows.") };
                list << Hot{ g.hackSound,
                             Act::HackSound,
                             0,
                             {},
                             tr("Quickhack sound") + ", " + state(m_options.hackSound),
                             tr("A quiet ding for you when your quickhack hits somebody. Nobody else hears it.") };
                list << Hot{ g.hackAllow,
                             Act::HackAllow,
                             0,
                             {},
                             tr("Others can quickhack you") + ", " + state(m_options.allowHacks),
                             tr("Switched off, your screen never goes black, whoever tries.") };
            }
            const auto worn = itemOf(m_place, info.worn);
            if (worn) {
                const qreal u = g.u, bh = 34 * u;
                QRectF r(g.details.right() - 134 * u, g.details.bottom() - bh - 16 * u, 118 * u, bh);
                list << Hot{ r, Act::Unequip, 0, {}, tr("Unequip"), {} };
                if (worn->own) {
                    r.moveRight(r.left() - 10 * u);
                    r.setLeft(r.right() - 84 * u);
                    list << Hot{ r, Act::DeleteCape, 0, worn->id, tr("Delete"), {} };
                    r.moveRight(r.left() - 10 * u);
                    list << Hot{ r, Act::EditCape, 0, worn->id, tr("Edit"), {} };
                }
            }
        }
    }
    list << Hot{ g.inGame,
                 Act::InGame,
                 0,
                 {},
                 tr("Wear in game") + ", " + state(m_options.inGame),
                 tr("The launcher adds BRTHRHD Cosmetics to supported Fabric instances when they start. Turned off, it takes the mod out "
                    "again.") };
    list << Hot{ g.showOthers,
                 Act::ShowOthers,
                 0,
                 {},
                 tr("Show other players") + ", " + state(m_options.showOthers),
                 tr("Whether you see what other players wear. Applies to running games straight away.") };
    for (int i = 0; i < m_statuses.size(); i++)
        list << Hot{ g.status[i], Act::Status, i, {}, m_statuses[i].title + ": " + m_statuses[i].text, m_statuses[i].text };
    list << Hot{ g.extras,
                 Act::Extras,
                 0,
                 {},
                 tr("Extras"),
                 m_extrasEnabled
                     ? tr("Add Emotecraft (emotes) and open-source Polyfrost mods (chat, HUD, nametags) to the selected instance.")
                     : tr("Select an instance first."),
                 m_extrasEnabled };
    return list;
}

// ---- time --------------------------------------------------------------------------------------------------------

bool CyberwareView::busy() const
{
    auto moving = [](const Spring& s, float slack) { return std::abs(s.v) > slack; };
    return m_boot < 1.6f || m_swap < 1 || (m_place >= 0 ? m_open < 1 : m_open > 0) || m_scan <= 1.0f || m_flash > 0 || m_dragging ||
           m_run > 0.01f || std::abs(m_scroll - m_scrollTo) > 0.3 || moving(m_yaw, 0.6f) || moving(m_scale, 0.3f) || moving(m_cx, 0.6f) ||
           moving(m_ty, 0.05f) || moving(m_headYaw, 0.8f) || (m_hover >= 0 && m_hoverTime < 0.7f);
}

void CyberwareView::retime()
{
    const bool active = isVisible() && window()->isActiveWindow();
    const bool moving = busy();
    if (!isVisible() || (!moving && (!active || !m_animated))) {
        m_timer.stop();
        return;
    }
    // standing about is just as smooth as moving, unless this computer has a hard time with it
    const int interval = moving || m_cost < 20 ? 15 : 32;
    if (!m_timer.isActive() || m_timer.interval() != interval)
        m_timer.start(interval);
}

void CyberwareView::wake()
{
    if (!isVisible())
        return;
    if (!m_timer.isActive()) {
        m_clock.restart();
        m_timer.start(15);
    }
    // the next tick draws: a fast mouse sends far more moves than there are frames
}

void CyberwareView::advance()
{
    if (m_frames.isRunning()) {  // straight after that one, then
        m_late = true;
        return;
    }
    m_dt = qBound(0.001f, static_cast<float>(m_clock.restart()) / 1000.0f, 0.05f);
    const float dt = m_dt;
    if (m_animated)
        m_time += dt;
    m_boot += dt;
    m_hoverTime += dt;
    auto toward = [dt](float& value, float target, float perSecond) {
        value = target > value ? qMin(target, value + perSecond * dt) : qMax(target, value - perSecond * dt);
    };
    toward(m_open, m_place >= 0 ? 1.0f : 0.0f, 2.8f);
    toward(m_swap, 1, 3.2f);
    toward(m_flash, 0, 2.2f);
    if (m_scan <= 1.0f)
        m_scan += dt * 1.7f;
    m_scroll += (m_scrollTo - m_scroll) * (1 - std::exp(-16.0 * dt));
    if (std::abs(m_scroll - m_scrollTo) > 0.3)
        rebuildLayout();

    // warmth under the pointer
    const QString hot = m_hover >= 0 && m_hover < m_hots.size() && m_hots[m_hover].enabled ? m_hots[m_hover].key() : QString();
    if (!hot.isEmpty() && !m_heat.contains(hot))
        m_heat.insert(hot, 0);
    for (auto it = m_heat.begin(); it != m_heat.end();) {
        toward(it.value(), it.key() == hot ? 1.0f : 0.0f, it.key() == hot ? 9.0f : 5.0f);
        it = it.value() <= 0 && it.key() != hot ? m_heat.erase(it) : std::next(it);
    }

    // camera
    const Shot shot = shotFor(m_place);
    const float speed = m_dragging ? 26.0f : m_place < 0 && m_open <= 0 ? 6.5f : 7.5f;
    float yaw = shot.yaw + m_turn;
    if (!m_dragging)  // the short way round
        while (std::abs(yaw - m_yaw.x) > 180)
            m_yaw.x += yaw > m_yaw.x ? 360.0f : -360.0f;
    m_yaw.step(yaw, dt, speed);
    m_pitch.step(qBound(-35.0f, shot.pitch + m_tilt, 60.0f), dt, speed);
    m_scale.step(shot.scale * m_zoom, dt, speed);
    m_cx.step(shot.cx, dt, speed);
    m_cy.step(shot.cy, dt, speed);
    m_tx.step(shot.tx, dt, speed);
    m_ty.step(shot.ty, dt, speed);
    m_tz.step(shot.tz, dt, speed);

    // eyes on the pointer, as far as a neck goes
    float lookYaw = 0, lookPitch = 0;
    float facing = std::fmod(m_yaw.x, 360.0f);
    facing += facing > 180 ? -360 : facing < -180 ? 360 : 0;
    if (std::abs(facing) < 80 && m_mouse.x() >= 0 && m_place != Trail) {
        const QPointF head = FigureRenderer::project(camera(), { 0, 28, 0 });
        const float much = m_place == Head ? 0.45f : 1;  // small moves look big up close
        lookYaw = qBound(-42.0f, static_cast<float>((m_mouse.x() - head.x()) / qMax(1, width()) * 110) * much - facing, 42.0f);
        lookPitch = qBound(-22.0f, static_cast<float>((m_mouse.y() - head.y()) / qMax(1, height()) * 50) * much, 24.0f);
    }
    m_headYaw.step(lookYaw, dt, 7);
    m_headPitch.step(lookPitch, dt, 7);

    // arm blades come out to be looked at
    const bool arms = m_place == Arms || (m_place < 0 && hot == Hot{ {}, Act::Open, Arms, {}, {}, {} }.key());
    const float cycle = std::fmod(m_time, 3.4f);
    toward(m_deploy, arms && (cycle > 0.5f && cycle < 2.4f) ? 1.0f : 0.0f, arms && cycle < 2.4f ? 7.0f : 3.0f);

    // on the afterimages' screen the character runs, leaving them behind
    const bool run = m_place == Trail && m_animated;
    toward(m_run, run ? 1.0f : 0.0f, 3.0f);
    m_phase += dt * 11.5f * m_run;

    orderFrame();
    retime();
}

/** Has what the scene looks like right now drawn in the background. */
void CyberwareView::orderFrame()
{
    orderTrailCards();
    m_ordered.start();
    m_frames.setFuture(QtConcurrent::run(m_scene.pool(), [this, now = frame()] { return m_scene.render(now); }));
}

void CyberwareView::frameReady()
{
    const auto picture = m_frames.result();
    if (picture.size() == (QSizeF(size()) * devicePixelRatioF()).toSize())  // not from before the window changed
        m_picture = picture;
    m_cost += (qMin(100.0f, static_cast<float>(m_ordered.nsecsElapsed()) / 1e6f) - m_cost) * 0.1f;
    update();
    if (m_late) {
        m_late = false;
        if (m_timer.isActive())
            advance();
    }
}

CyberwareScene::Frame CyberwareView::frame() const
{
    CyberwareScene::Frame f;
    f.size = size();
    f.dpr = devicePixelRatioF();
    f.u = m_geo.u;
    f.time = m_time;
    f.boot = m_boot;
    f.open = m_open;
    f.animated = m_animated;
    f.camera = camera();
    f.outfit = m_outfit;
    f.skin = m_skin;
    f.slim = m_slim;
    f.tabsRight = m_geo.tabs[0].right();
    f.panelLeft = m_geo.panel.left();
    f.running = m_place == Trail;
    f.trail = m_place == Trail && m_options.trail && m_run > 0.4f;
    f.surge = m_options.surge;
    f.trailId = m_trailId;
    if (m_lastPlace == Neural) {
        const bool trying = m_hover >= 0 && m_hover < m_hots.size() && m_hots[m_hover].act == Act::Equip;
        const QString& worn = m_places[Neural].worn;
        const QString& id = trying ? m_hots[m_hover].id : worn;
        f.implant = static_cast<float>(smooth((m_open - 0.25) / 0.75) * smooth(m_swap * 1.6 - 0.6));
        f.implantLive = itemOf(Neural, id) != nullptr;
        f.implantColour = !f.implantLive ? kRedDim : id == worn ? kYellow : kCyan;
    }
    auto& pose = f.pose;
    pose.time = m_time;
    pose.breathe = std::sin(m_time * 1.7f);
    pose.headYaw = m_headYaw.x * (1 - m_run);
    pose.headPitch = m_headPitch.x * (1 - m_run);
    pose.deploy = static_cast<float>(smooth(m_deploy));
    pose.run = m_run;
    pose.phase = m_phase;
    pose.scan = m_scan <= 1.0f && m_animated ? m_scan : -1.0f;
    for (int i = 0; i < PlaceCount; i++) {
        auto& wire = f.wires[static_cast<size_t>(i)];
        wire.tile = m_geo.home[i];
        wire.heat = static_cast<float>(heat(Hot{ {}, Act::Open, i, {}, {}, {} }.key()));
        wire.bracket = m_place < 0 ? wire.heat : 0;
        wire.filled = i == Trail ? wearsSpine() && m_options.trail : !m_places[static_cast<size_t>(i)].worn.isEmpty();
        if (wire.bracket > pose.highlight)
            pose.highlight = wire.bracket, pose.highlightSlot = wornSlot(i);
    }
    return f;
}

CyberwareView::Shot CyberwareView::shotFor(int place) const
{
    const auto& g = m_geo;
    const float w = static_cast<float>(width()), h = static_cast<float>(height()), u = static_cast<float>(g.u);
    const bool wings = m_outfit.back.endsWith("_wings");
    if (place < 0) {
        const float sway = m_animated ? 4.0f * std::sin(m_time * 0.35f) : 0.0f;
        const float full = (h - 190 * u) / 34.0f * (wings ? 0.84f : 1.0f);
        Shot shot{ 16 + sway, 7, full, w / 2, h * 0.5f + 8 * u, 0, 16.4f, 0 };
        // turn towards what is being pointed at
        if (m_hover >= 0 && m_hover < m_hots.size() && m_hots[m_hover].act == Act::Open) {
            const int at = m_hots[m_hover].index;
            shot.yaw = at == Head ? 22 : at == Neural ? 48 : at == Arms ? 26 : at == Legs ? 20 : -112;  // the right side's places are on the back
            shot.scale *= 1.03f;
        }
        return shot;
    }
    const float x0 = static_cast<float>(g.tabs[0].right()), x1 = static_cast<float>(g.panel.left());
    const float room = x1 - x0, cx = (x0 + x1) / 2, cy = h * 0.5f;
    auto fit = [&](float tall, float wide) { return qMin((h - 130 * u) / tall, room / wide); };
    switch (place) {
        case Head:
            return { 28, 6, fit(15, 14), cx, cy + 10 * u, 0, 28.6f, 0 };
        case Neural:
            return { 152, 7, fit(17, 15), cx, cy + 6 * u, 0, 26.8f, -1 };
        case Arms:
            return { 30, 6, fit(23, 20), cx, cy, 0, 17.0f, 0 };
        case Legs:
            return { 32, 8, fit(19, 15), cx, cy, 0, 7.5f, 0 };
        case Back:
            return wings ? Shot{ 168, 8, fit(36, 43), cx, cy, 0, 18, -3 } : Shot{ 146, 8, fit(20, 17), cx, cy, 0, 19, -2 };
        case Cape:
            return { 150, 6, fit(25, 19), cx, cy, 0, 15, -2 };
        default:
            return { 62, 5, fit(44, 42), cx + 0.13f * room, cy + 10 * u, 0, 16.5f, 0 };
    }
}

FigureRenderer::Camera CyberwareView::camera() const
{
    FigureRenderer::Camera c;
    c.yaw = m_yaw.x;
    c.pitch = m_pitch.x;
    c.scale = qMax(1.0f, m_scale.x);
    c.target = { m_tx.x, m_ty.x, m_tz.x };
    c.centre = { m_cx.x, m_cy.x };
    return c;
}

// ---- input -------------------------------------------------------------------------------------------------------

const CyberwareView::Hot* CyberwareView::hotAt(const QPointF& pos)
{
    for (const auto& hot : std::as_const(m_hots))
        if (hot.rect.isValid() && hot.rect.contains(pos))
            return &hot;
    return nullptr;
}

void CyberwareView::setHover(int index)
{
    if (index == m_hover)
        return;
    m_hover = index;
    m_hoverTime = 0;
    updateOutfit();
    const bool hand = index >= 0 && m_hots[index].enabled && m_hots[index].act != Act::Status;
    setCursor(hand ? Qt::PointingHandCursor : Qt::ArrowCursor);
    wake();
}

void CyberwareView::rehover(const QString& key)
{
    int found = -1;
    if (m_keys || m_dragging) {
        for (int i = 0; i < m_hots.size(); i++)
            if (!key.isEmpty() && m_hots[i].key() == key)
                found = i;
    } else if (m_mouse.x() >= 0) {
        if (const auto hot = hotAt(m_mouse))
            found = static_cast<int>(hot - m_hots.constData());
    }
    const bool same = found >= 0 && m_hots[found].key() == key;
    m_hover = found;
    if (!same) {
        m_hoverTime = 0;
        updateOutfit();
        setCursor(found >= 0 && m_hots[found].enabled && m_hots[found].act != Act::Status ? Qt::PointingHandCursor : Qt::ArrowCursor);
    }
}

void CyberwareView::mouseMoveEvent(QMouseEvent* event)
{
    const QPointF pos = event->position();
    m_mouse = pos;
    if (m_draggingBar) {
        const qreal track = m_geo.grid.height(), thumb = track * track / qMax(track, m_geo.contentH);
        m_scrollTo = m_scroll = qBound(0.0, (pos.y() - m_geo.grid.top() - thumb / 2) / qMax(1.0, track - thumb), 1.0) * maxScroll();
        rebuildLayout();
        wake();
        return;
    }
    if (m_dragging) {
        const QPointF d = pos - m_dragFrom;
        m_dragFrom = pos;
        m_turn += static_cast<float>(d.x()) * 0.55f;
        m_tilt = qBound(-40.0f, m_tilt + static_cast<float>(d.y()) * 0.3f, 50.0f);
        wake();
        return;
    }
    m_keys = false;
    const auto hot = hotAt(pos);
    setHover(hot ? static_cast<int>(hot - m_hots.constData()) : -1);
    if (!hot && figureArea().contains(pos))
        setCursor(Qt::OpenHandCursor);
    else if (!hot)
        setCursor(Qt::ArrowCursor);
    wake();
}

void CyberwareView::mousePressEvent(QMouseEvent* event)
{
    m_mouse = event->position();
    m_keys = false;
    if (m_listening) {
        if (event->button() == Qt::LeftButton)
            listen(false);
        else
            heard(GameKeys::nameOf(event->button()));
        return;
    }
    if (event->button() == Qt::RightButton || event->button() == Qt::BackButton) {
        goHome();
        return;
    }
    if (event->button() != Qt::LeftButton)
        return;
    const QRectF bar(m_geo.grid.right() + 2 * m_geo.u, m_geo.grid.top(), 14 * m_geo.u, m_geo.grid.height());
    if (m_place >= 0 && m_place != Trail && maxScroll() > 0 && bar.contains(m_mouse)) {
        m_draggingBar = true;
        mouseMoveEvent(event);
        return;
    }
    const auto hot = hotAt(m_mouse);
    setHover(hot ? static_cast<int>(hot - m_hots.constData()) : -1);
    if (hot) {
        m_pressed = m_hover;
    } else if (figureArea().contains(m_mouse)) {
        m_dragging = true;
        m_dragFrom = m_mouse;
        setCursor(Qt::ClosedHandCursor);
    }
    wake();
}

void CyberwareView::mouseReleaseEvent(QMouseEvent* event)
{
    if (event->button() != Qt::LeftButton)
        return;
    m_mouse = event->position();
    m_draggingBar = false;
    if (m_dragging) {
        m_dragging = false;
        setCursor(Qt::OpenHandCursor);
        wake();
        return;
    }
    const auto hot = hotAt(m_mouse);
    const int index = hot ? static_cast<int>(hot - m_hots.constData()) : -1;
    const bool click = index >= 0 && index == m_pressed;
    m_pressed = -1;
    if (click)
        activate(m_hots[index]);
}

void CyberwareView::mouseDoubleClickEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton && !hotAt(event->position()) && figureArea().contains(event->position())) {
        m_turn = m_tilt = 0;
        m_zoom = 1;
        wake();
        return;
    }
    mousePressEvent(event);  // quick clicks on different things all count
}

void CyberwareView::wheelEvent(QWheelEvent* event)
{
    const QPointF pos = event->position();
    const qreal notches = event->angleDelta().y() / 120.0;
    if (m_place >= 0 && m_place != Trail && pos.x() >= m_geo.panel.left()) {
        const qreal by = event->pixelDelta().y() != 0 ? event->pixelDelta().y() : notches * m_geo.cellH * 0.75;
        m_scrollTo = qBound(0.0, m_scrollTo - by, maxScroll());
    } else if (figureArea().contains(pos)) {
        m_zoom = qBound(0.7f, m_zoom * static_cast<float>(std::pow(1.12, notches)), 2.2f);
    }
    event->accept();
    wake();
}

void CyberwareView::leaveEvent(QEvent*)
{
    m_mouse = { -1, -1 };
    if (!m_keys && !m_dragging)
        setHover(-1);
    wake();
}

void CyberwareView::focusOutEvent(QFocusEvent* event)
{
    listen(false);
    if (m_keys) {
        m_keys = false;
        setHover(-1);
    }
    QWidget::focusOutEvent(event);
}

void CyberwareView::announce()
{
    if (m_hover < 0)
        return;
    setAccessibleName(m_hots[m_hover].label);
    setAccessibleDescription(m_hots[m_hover].tip);
    QAccessibleEvent event(this, QAccessible::NameChanged);
    QAccessible::updateAccessibility(&event);
}

bool CyberwareView::focusNextPrevChild(bool next)
{
    // Tab walks through everything here, then leaves
    int i = m_keys ? m_hover : next ? -1 : static_cast<int>(m_hots.size());
    do {
        i += next ? 1 : -1;
    } while (i >= 0 && i < m_hots.size() && !m_hots[i].enabled);
    if (i < 0 || i >= m_hots.size()) {
        m_keys = false;
        setHover(-1);
        return QWidget::focusNextPrevChild(next);
    }
    m_keys = true;
    setHover(i);
    moveFocus(0);
    return true;
}

void CyberwareView::moveFocus(int key)
{
    if (key) {
        m_keys = true;
        const QRectF from = m_hover >= 0 ? m_hots[m_hover].rect : QRectF(width() / 2.0, height() / 2.0, 1, 1);
        // cells that are scrolled away still count
        auto rectOf = [&](int i) {
            const auto& hot = m_hots[i];
            if (m_place < 0 || m_place == Trail || (hot.act != Act::Equip && hot.act != Act::DrawCape))
                return hot.rect;
            int first = 0;
            while (m_hots[first].act != Act::Equip)
                first++;
            return cell(i - first);
        };
        const QPointF start = m_hover >= 0 ? rectOf(m_hover).center() : from.center();
        int best = -1;
        qreal bestScore = 1e9;
        for (int i = 0; i < m_hots.size(); i++) {
            if (i == m_hover || !m_hots[i].enabled)
                continue;
            const QPointF d = rectOf(i).center() - start;
            const qreal along = key == Qt::Key_Left ? -d.x() : key == Qt::Key_Right ? d.x() : key == Qt::Key_Up ? -d.y() : d.y();
            const qreal across = key == Qt::Key_Left || key == Qt::Key_Right ? std::abs(d.y()) : std::abs(d.x());
            if (along < 4 || across > along * 4)
                continue;
            const qreal score = along + across * 2.2;
            if (score < bestScore)
                bestScore = score, best = i;
        }
        if (best < 0)
            return;
        setHover(best);
    }
    // bring it into view
    if (m_hover >= 0 && m_place >= 0 && m_place != Trail && (m_hots[m_hover].act == Act::Equip || m_hots[m_hover].act == Act::DrawCape)) {
        int first = 0;
        while (m_hots[first].act != Act::Equip)
            first++;
        const QRectF r = cell(m_hover - first).translated(0, m_scroll - m_scrollTo);
        if (r.top() < m_geo.grid.top())
            m_scrollTo -= m_geo.grid.top() - r.top();
        else if (r.bottom() > m_geo.grid.bottom())
            m_scrollTo += r.bottom() - m_geo.grid.bottom();
        m_scrollTo = qBound(0.0, m_scrollTo, maxScroll());
    }
    announce();
    wake();
}

bool CyberwareView::event(QEvent* event)
{
    // while it waits for a key, every key is for it: also Tab, and the launcher's own shortcuts
    if (m_listening && (event->type() == QEvent::ShortcutOverride || event->type() == QEvent::KeyPress)) {
        const auto key = static_cast<QKeyEvent*>(event);
        if (event->type() == QEvent::KeyPress && !key->isAutoRepeat()) {
            if (key->key() == Qt::Key_Escape)
                listen(false);
            else
                heard(GameKeys::nameOf(*key));
        }
        event->accept();
        return true;
    }
    return QWidget::event(event);
}

void CyberwareView::keyPressEvent(QKeyEvent* event)
{
    switch (event->key()) {
        case Qt::Key_Escape:
        case Qt::Key_Backspace:
            if (m_place >= 0) {
                m_keys = true;
                goHome();
                announce();
                return;
            }
            break;
        case Qt::Key_Left:
        case Qt::Key_Right:
        case Qt::Key_Up:
        case Qt::Key_Down:
            moveFocus(event->key());
            return;
        case Qt::Key_Return:
        case Qt::Key_Enter:
        case Qt::Key_Space:
            if (m_hover >= 0 && !event->isAutoRepeat()) {
                activate(m_hots[m_hover]);
                announce();
            }
            return;
        default:
            break;
    }
    QWidget::keyPressEvent(event);
}

void CyberwareView::resizeEvent(QResizeEvent*)
{
    m_cardKey.clear();
    m_kept.clear();
    m_trailId++;
    m_scaled.clear();
    rebuildLayout();
    // the character is simply where it belongs, not flying there
    const Shot shot = shotFor(m_place);
    m_yaw.jump(shot.yaw + m_turn);
    m_pitch.jump(shot.pitch + m_tilt);
    m_scale.jump(shot.scale * m_zoom);
    m_cx.jump(shot.cx);
    m_cy.jump(shot.cy);
    m_tx.jump(shot.tx);
    m_ty.jump(shot.ty);
    m_tz.jump(shot.tz);
    wake();
}

void CyberwareView::showEvent(QShowEvent*)
{
    m_boot = 0;
    m_scan = 0;
    m_yaw.x -= 50;  // turns to face you
    m_heat.clear();
    m_keys = false;
    m_hover = -1;
    wake();
}

void CyberwareView::hideEvent(QHideEvent*)
{
    listen(false);
    m_timer.stop();
    m_trailId++;
    m_dragging = m_draggingBar = false;
    m_pressed = -1;
}

void CyberwareView::changeEvent(QEvent* event)
{
    if (event->type() == QEvent::ActivationChange)
        wake();
    if (event->type() == QEvent::FontChange || event->type() == QEvent::LanguageChange || event->type() == QEvent::LayoutDirectionChange) {
        m_kept.clear();
        wake();
    }
    QWidget::changeEvent(event);
}

// ---- drawing: pieces ---------------------------------------------------------------------------------------------

QFont CyberwareView::face(qreal units, int weight, qreal spacing) const
{
    QFont font(this->font());
    if (!family().isEmpty()) {
        QStringList families{ family() };
        families << this->font().families();  // for scripts it doesn't cover
        font.setFamilies(families);
    }
    font.setPixelSize(qMax(9, qRound(units * m_geo.u)));
    font.setWeight(static_cast<QFont::Weight>(weight));
    if (spacing != 0)
        font.setLetterSpacing(QFont::AbsoluteSpacing, spacing * m_geo.u);
    font.setHintingPreference(QFont::PreferNoHinting);
    return font;
}

void CyberwareView::write(QPainter& p,
                          const QRectF& rect,
                          int flags,
                          const QString& text,
                          const QFont& font,
                          const QColor& colour,
                          bool elide) const
{
    p.setFont(font);
    p.setPen(colour);
    QString shown = text;
    if (elide) {
        // a little smaller before it gets cut short
        QFont fitted = font;
        while (QFontMetricsF(fitted).horizontalAdvance(text) > rect.width() + 1 && fitted.pixelSize() > font.pixelSize() * 0.76)
            fitted.setPixelSize(fitted.pixelSize() - 1);
        p.setFont(fitted);
        shown = QFontMetricsF(fitted).elidedText(text, Qt::ElideRight, rect.width() + 1);
    }
    p.drawText(rect, flags, shown);
}

bool CyberwareView::focused(Act act, int index, const QString& id) const
{
    return m_keys && m_hover >= 0 && m_hover < m_hots.size() && m_hots[m_hover].act == act && m_hots[m_hover].index == index &&
           m_hots[m_hover].id == id;
}

QPixmap CyberwareView::scaled(const QPixmap& icon, qreal size) const
{
    if (icon.isNull())
        return {};
    const qreal dpr = devicePixelRatioF();
    const int px = qMax(1, qRound(size * dpr));
    const QString key = QString::number(icon.cacheKey()) + ':' + QString::number(px);
    auto it = m_scaled.find(key);
    if (it == m_scaled.end()) {
        QPixmap small = QPixmap::fromImage(icon.toImage().scaled(px, px, Qt::KeepAspectRatio, Qt::SmoothTransformation));
        small.setDevicePixelRatio(dpr);
        it = m_scaled.insert(key, small);
    }
    return *it;
}

void CyberwareView::paintTile(QPainter& p, const QRectF& rect, const QPixmap& icon, qreal hover, bool worn, bool empty, bool focus) const
{
    const qreal u = m_geo.u, cut = 13 * u;
    const QPainterPath path = plate(rect, cut);
    if (hover > 0) {  // light spilling out from behind
        for (int i = 4; i >= 1; i--) {
            p.setPen(QPen(withAlpha(kCyan, 0.07 * hover), i * 3.2 * u));
            p.setBrush(Qt::NoBrush);
            p.drawPath(path);
        }
    }
    QLinearGradient fill(rect.topLeft(), rect.bottomLeft());
    const QColor high = mix(worn ? QColor(0x3a, 0x26, 0x0e) : QColor(0x34, 0x10, 0x15), QColor(0x0d, 0x38, 0x40), hover * 0.85);
    const QColor low = mix(QColor(0x13, 0x07, 0x0b), QColor(0x07, 0x18, 0x1e), hover * 0.85);
    fill.setColorAt(0, withAlpha(high, 0.94));
    fill.setColorAt(1, withAlpha(low, 0.94));
    p.setPen(Qt::NoPen);
    p.setBrush(fill);
    p.drawPath(path);

    p.save();
    p.setClipPath(path, Qt::IntersectClip);
    if (empty) {
        p.setPen(QPen(withAlpha(mix(kRed, kCyan, hover), 0.13), 1.2 * u));
        for (qreal x = rect.left() - rect.height(); x < rect.right(); x += 9 * u)
            p.drawLine(QPointF(x, rect.bottom()), QPointF(x + rect.height(), rect.top()));
    } else {
        QRadialGradient glow(rect.center(), rect.width() * 0.6);
        glow.setColorAt(0, withAlpha(mix(worn ? kYellow : kRed, kCyan, hover), 0.15 + 0.08 * hover));
        glow.setColorAt(1, withAlpha(kRed, 0));
        p.setPen(Qt::NoPen);
        p.setBrush(glow);
        p.drawRect(rect);
    }
    if (!icon.isNull()) {
        const qreal side = qMin(rect.width(), rect.height()) - 14 * u;
        const QPixmap picture = scaled(icon, side);
        p.translate(rect.center());
        p.scale(1 + 0.07 * hover, 1 + 0.07 * hover);
        p.drawPixmap(QPointF(-side / 2, -side / 2), picture);
    }
    p.restore();

    const QColor edge = mix(worn ? kYellow : QColor(0x8a, 0x2c, 0x30), kCyan, hover);
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(withAlpha(edge, worn || hover > 0 ? 1.0 : 0.85), (worn ? 1.6 : 1.2) * u + 0.5 * hover * u, Qt::SolidLine, Qt::SquareCap,
                  Qt::MiterJoin));
    p.drawPath(path);
    // the machined corner
    p.setPen(QPen(edge, 2.4 * u, Qt::SolidLine, Qt::FlatCap));
    p.drawLine(rect.topLeft() + QPointF(-0.6 * u, 0), rect.topLeft() + QPointF(16 * u, 0));
    p.drawLine(rect.topLeft() + QPointF(0, -0.6 * u), rect.topLeft() + QPointF(0, 16 * u));
    if (worn) {
        QPainterPath tag;
        tag.moveTo(rect.topRight() - QPointF(20 * u, 0));
        tag.lineTo(rect.topRight());
        tag.lineTo(rect.topRight() + QPointF(0, 20 * u));
        tag.closeSubpath();
        p.fillPath(tag, mix(kYellow, kCyan, hover));
        p.setPen(QPen(kInk, 1.7 * u, Qt::SolidLine, Qt::FlatCap, Qt::MiterJoin));
        const QPointF c = rect.topRight() + QPointF(-6.6 * u, 6.8 * u);
        p.drawPolyline(QPolygonF{ c + QPointF(-3.2 * u, -0.6 * u), c + QPointF(-0.8 * u, 1.9 * u), c + QPointF(3.6 * u, -3.0 * u) });
    }
    if (focus) {
        p.setPen(QPen(kText, 1.4 * u));
        p.setBrush(Qt::NoBrush);
        p.drawPath(plate(rect.adjusted(-4 * u, -4 * u, 4 * u, 4 * u), cut + 2 * u));
    }
}

void CyberwareView::kept(QPainter& p, const QString& key, const QRectF& area, const std::function<void(QPainter&)>& draw) const
{
    // on whole pixels, so nothing gets softer
    const qreal dpr = devicePixelRatioF();
    const QPoint from(qFloor(area.left() * dpr), qFloor(area.top() * dpr));
    const QPointF at = QPointF(from) / dpr;
    if (m_kept.size() > 300)
        m_kept.clear();
    auto it = m_kept.find(key);
    if (it == m_kept.end()) {
        QPixmap picture(QSize(qCeil(area.width() * dpr) + 1, qCeil(area.height() * dpr) + 1));
        picture.setDevicePixelRatio(dpr);
        picture.fill(Qt::transparent);
        QPainter k(&picture);
        k.setRenderHints(p.renderHints());
        k.translate(-at);
        draw(k);
        k.end();
        it = m_kept.insert(key, picture);
    }
    p.drawPixmap(at, *it);
}

void CyberwareView::paintButton(QPainter& p, const QRectF& rect, const QString& text, qreal hover, bool solid, bool enabled, bool focus)
    const
{
    if (hover > 0 || focus) {
        drawButton(p, rect, text, hover, solid, enabled, focus);
        return;
    }
    kept(p, QStringLiteral("button:%1:%2:%3:%4").arg(solid).arg(enabled).arg(qRound(rect.width())).arg(text), rect.adjusted(-3, -3, 3, 3),
         [&](QPainter& k) { drawButton(k, rect, text, 0, solid, enabled, false); });
}

void CyberwareView::paintSwitch(QPainter& p, const QRectF& rect, const QString& text, bool on, qreal hover, bool enabled, bool focus) const
{
    if (hover > 0 || focus) {
        drawSwitch(p, rect, text, on, hover, enabled, focus);
        return;
    }
    kept(p, QStringLiteral("switch:%1:%2:%3").arg(on).arg(enabled).arg(text), rect.adjusted(-3, -3, 12 * m_geo.u, 3),
         [&](QPainter& k) { drawSwitch(k, rect, text, on, 0, enabled, false); });
}

void CyberwareView::drawButton(QPainter& p, const QRectF& rect, const QString& text, qreal hover, bool solid, bool enabled, bool focus)
    const
{
    const qreal u = m_geo.u;
    const QPainterPath path = plate(rect, 9 * u);
    p.save();
    if (!enabled)
        p.setOpacity(p.opacity() * 0.45);
    const QColor main = mix(solid ? kYellow : kRed, kCyan, hover);
    p.setPen(QPen(main, 1.3 * u));
    p.setBrush(solid ? main : withAlpha(mix(QColor(0x2c, 0x0d, 0x12), QColor(0x0b, 0x30, 0x38), hover), 0.92));
    p.drawPath(path);
    write(p, rect, Qt::AlignCenter, text, face(16, QFont::Bold, 0.8), solid ? kInk : mix(kText, kCyan, hover));
    if (focus) {
        p.setPen(QPen(kText, 1.4 * u));
        p.setBrush(Qt::NoBrush);
        p.drawPath(plate(rect.adjusted(-4 * u, -4 * u, 4 * u, 4 * u), 11 * u));
    }
    p.restore();
}

void CyberwareView::drawSwitch(QPainter& p, const QRectF& rect, const QString& text, bool on, qreal hover, bool enabled, bool focus) const
{
    const qreal u = m_geo.u;
    p.save();
    if (!enabled)
        p.setOpacity(p.opacity() * 0.4);
    const QRectF track(rect.left(), rect.center().y() - 9 * u, 38 * u, 18 * u);
    const QColor main = mix(on ? kYellow : kRedDim, kCyan, hover);
    p.setPen(QPen(main, 1.3 * u));
    p.setBrush(withAlpha(on ? mix(QColor(0x4a, 0x45, 0x06), QColor(0x0b, 0x30, 0x38), hover) : QColor(0x1c, 0x09, 0x0d), 0.95));
    p.drawPath(plate(track, 6 * u));
    const QRectF knob(on ? track.right() - 18 * u : track.left() + 3 * u, track.top() + 3 * u, 15 * u, 12 * u);
    p.setPen(Qt::NoPen);
    p.setBrush(main);
    p.drawPath(plate(knob, on ? 4 * u : 0));
    write(p, rect.adjusted(48 * u, 0, 6 * u, 0), Qt::AlignVCenter | Qt::AlignLeft, text, face(16, QFont::DemiBold, 0.4),
          mix(on ? kText : kMuted, kCyan, hover), false);
    if (focus) {
        p.setPen(QPen(kText, 1.4 * u));
        p.setBrush(Qt::NoBrush);
        p.drawRect(rect.adjusted(-6 * u, 0, 4 * u, 0));
    }
    p.restore();
}

QRectF CyberwareView::figureArea() const
{
    const qreal h = height();
    if (m_place < 0) {
        const qreal half = qMax(1.0, m_geo.home[Back].left() - width() / 2.0);
        return { width() / 2.0 - half, 60 * m_geo.u, half * 2, h - 120 * m_geo.u };
    }
    return { m_geo.tabs[0].right(), 60 * m_geo.u, m_geo.panel.left() - m_geo.tabs[0].right(), h - 120 * m_geo.u };
}

// ---- drawing: home -------------------------------------------------------------------------------------------------

void CyberwareView::paintPlace(QPainter& p, int i, qreal hover) const
{
    const qreal u = m_geo.u;
    const bool left = i < CyberwareScene::kLeftPlaces;
    const auto& info = m_places[static_cast<size_t>(i)];
    const QRectF& block = m_geo.block[i];
    const QRectF& tile = m_geo.home[i];

    const auto worn = i == Trail ? nullptr : itemOf(i, info.worn);
    const bool spine = wearsSpine();
    const bool filled = i == Trail ? spine && m_options.trail : worn != nullptr;

    // wide wings reach behind the words: keep those readable
    QLinearGradient shade(left ? tile.left() : tile.right(), 0, left ? block.left() : block.right(), 0);
    shade.setColorAt(0, QColor(0x0c, 0x04, 0x07, 205));
    shade.setColorAt(0.7, QColor(0x0c, 0x04, 0x07, 165));
    shade.setColorAt(1, QColor(0x0c, 0x04, 0x07, 0));
    const qreal top = block.top() - 5 * m_geo.u;
    p.fillRect(QRectF(tile.left(), top, tile.width(), tile.top() - top), QColor(0x0c, 0x04, 0x07, 205));
    p.fillRect(left ? QRectF(block.left(), top, tile.left() - block.left(), tile.bottom() - top)
                    : QRectF(tile.right(), top, block.right() - tile.right(), tile.bottom() - top),
               shade);

    // heading with a rule running out to the edge
    const int side = left ? Qt::AlignRight : Qt::AlignLeft;
    const QFont heading = face(17, QFont::Bold, 2.2);
    const QString title = info.name.toUpper();
    const qreal titleW = QFontMetricsF(heading).horizontalAdvance(title);
    const QRectF titleRect(block.left(), block.top() - 2 * u, block.width(), 20 * u);
    write(p, titleRect, side | Qt::AlignVCenter, title, heading, mix(kRed, kCyan, hover));
    const qreal ruleY = titleRect.center().y() + 1 * u;
    const QColor rule = mix(kLine, kCyan, hover * 0.7);
    const qreal x0 = left ? block.right() - titleW - 12 * u : block.left() + titleW + 12 * u;
    const qreal x1 = left ? block.left() : block.right();
    p.setPen(QPen(rule, 1.2 * u));
    p.drawLine(QPointF(x0, ruleY), QPointF(x1, ruleY));
    p.setPen(QPen(rule, 3 * u, Qt::SolidLine, Qt::FlatCap));
    p.drawLine(QPointF(x1, ruleY), QPointF(x1 + (left ? 14 : -14) * u, ruleY));

    if (i == Trail) {
        p.save();
        if (!spine || !m_options.trail)
            p.setOpacity(p.opacity() * 0.55);
        paintTile(p, tile, m_trailIcon, hover, filled, m_trailIcon.isNull(), focused(Act::Open, i));
        p.restore();
    } else {
        paintTile(p, tile, worn ? worn->icon : QPixmap(), hover, filled, !worn, focused(Act::Open, i));
        if (!worn) {
            p.setPen(QPen(mix(kRed, kCyan, hover), 2 * u, Qt::SolidLine, Qt::FlatCap));
            const QPointF c = tile.center();
            p.drawLine(c - QPointF(9 * u, 0), c + QPointF(9 * u, 0));
            p.drawLine(c - QPointF(0, 9 * u), c + QPointF(0, 9 * u));
        }
    }

    // what is in it
    const qreal textGap = 14 * u;
    const QRectF text = left ? QRectF(block.left(), tile.top(), tile.left() - textGap - block.left(), tile.height())
                             : QRectF(tile.right() + textGap, tile.top(), block.right() - tile.right() - textGap, tile.height());
    QString name, note;
    if (i == Trail) {
        name = !spine || !m_options.trail ? tr("Off") : m_options.surge ? tr("Surge") : tr("Classic");
        note = !spine                                  ? tr("Needs the Sandevistan")
               : m_options.trail && m_options.fastOnly ? tr("Speed II sprints")
                                                       : tr("When you sprint");
    } else if (worn) {
        name = worn->name;
        note = i == Neural ? tr("Key %1, %2 s").arg(GameKeys::label(m_options.hackKey)).arg(m_options.hackSeconds) : worn->type;
    } else {
        name = tr("Empty");
        note = tr("%1 available").arg(info.items.size());
    }
    write(p, QRectF(text.left(), text.top() + 7 * u, text.width(), 28 * u), side | Qt::AlignVCenter, name, face(23, QFont::Bold, 0.2),
          filled ? mix(kText, kCyan, hover) : mix(kMuted, kCyan, hover));
    write(p, QRectF(text.left(), text.top() + 35 * u, text.width(), 20 * u), side | Qt::AlignVCenter, note, face(15, QFont::DemiBold, 0.2),
          filled && note == QLatin1String("Cyberware") ? kYellow : kMuted);
    if (i != Trail) {
        // one pip per item that fits here, the worn one lit
        const int count = static_cast<int>(info.items.size());
        const qreal pip = qMin(7 * u, (text.width() - 2 * u) / qMax(1, count) - 2.4 * u);
        const qreal pitch = pip + 2.4 * u;
        int wornAt = -1;
        for (int n = 0; n < count; n++)
            if (info.items[n].id == info.worn)
                wornAt = n;
        const qreal total = count * pitch - 2.4 * u;
        const qreal px = left ? text.right() - total : text.left();
        if (pip > 1.5 * u)
            for (int n = 0; n < count; n++)
                p.fillRect(QRectF(px + n * pitch, text.top() + 68 * u, pip, 5 * u),
                           n == wornAt ? mix(kYellow, kCyan, hover) : mix(kRedDim, kCyan, hover * 0.5));
    }
}

void CyberwareView::paintHome(QPainter& p, qreal amount)
{
    const qreal u = m_geo.u;
    for (int i = 0; i < PlaceCount; i++) {
        const bool left = i < CyberwareScene::kLeftPlaces;
        const qreal hover = heat(Hot{ {}, Act::Open, i, {}, {}, {} }.key());
        const qreal in = easeOut((m_boot - 0.18 - i * 0.06) / 0.5) * amount;
        if (in <= 0)
            continue;
        p.save();
        p.setOpacity(in);
        p.translate((left ? -1 : 1) * 46 * u * (1 - in), 0);
        if (hover > 0 || focused(Act::Open, i)) {
            paintPlace(p, i, hover);
        } else {  // untouched ones are drawn once and kept
            const auto& info = m_places[static_cast<size_t>(i)];
            const QString key = i == Trail ? QStringLiteral("block:trail:%1:%2:%3:%4")
                                                 .arg(wearsSpine())
                                                 .arg(m_options.trail)
                                                 .arg(m_options.surge)
                                                 .arg(m_options.fastOnly)
                                           : QStringLiteral("block:%1:%2:%3")
                                                 .arg(i)
                                                 .arg(info.worn)
                                                 .arg(i == Neural ? m_options.hackKey + QString::number(m_options.hackSeconds) : QString());
            kept(p, key, m_geo.block[i].adjusted(-16 * u, -10 * u, 16 * u, 10 * u), [&](QPainter& k) { paintPlace(k, i, 0); });
        }
        p.restore();
    }

    // how many places are filled
    int filled = 0;
    constexpr int real[] = { Head, Neural, Arms, Legs, Back, Cape };
    for (int i : real)
        filled += !m_places[static_cast<size_t>(i)].worn.isEmpty();
    const QRectF& bar = m_geo.bar;
    const qreal in = easeOut((m_boot - 0.3) / 0.6) * amount;
    p.save();
    p.setOpacity(in);
    kept(p, QStringLiteral("filled:%1").arg(filled), bar.adjusted(-5 * u, -5 * u, 52 * u, 36 * u), [&](QPainter& k) {
        const int places = static_cast<int>(std::size(real));
        const qreal gap = 5 * u, seg = (bar.height() - (places - 1) * gap) / places;
        for (int i = 0; i < places; i++) {
            const QRectF r(bar.left(), bar.bottom() - (i + 1) * seg - i * gap, bar.width(), seg);
            const bool on = i < filled;
            if (on) {
                k.fillRect(r.adjusted(-3 * u, -2 * u, 3 * u, 2 * u), withAlpha(kYellow, 0.12));
                k.fillRect(r, kYellow);
            } else {
                k.setPen(QPen(kLine, 1.2 * u));
                k.setBrush(QColor(0x1c, 0x09, 0x0d, 200));
                k.drawRect(r);
            }
        }
        write(k, QRectF(bar.left(), bar.bottom() + 6 * u, 60 * u, 26 * u), Qt::AlignLeft | Qt::AlignVCenter,
              QStringLiteral("%1/%2").arg(filled).arg(places), face(20, QFont::Bold), filled ? kYellow : kMuted);
    });
    p.restore();
}

// ---- drawing: a place, open ------------------------------------------------------------------------------------------

void CyberwareView::paintPanel(QPainter& p, qreal amount)
{
    const qreal u = m_geo.u;
    const auto& info = m_places[static_cast<size_t>(m_lastPlace)];
    p.save();
    p.setOpacity(smooth(amount));
    p.translate((1 - easeOut(amount)) * 90 * u, 0);

    // title
    const QRectF& panel = m_geo.panel;
    kept(p, QStringLiteral("title:%1:%2").arg(m_lastPlace).arg(info.items.size()),
         QRectF(panel.left(), panel.top() - 14 * u, panel.width(), 80 * u), [&](QPainter& k) {
             const QFont big = face(42, QFont::Bold, 1.5);
             const QString title = info.name.toUpper();
             write(k, QRectF(panel.left(), panel.top() - 12 * u, panel.width(), 48 * u), Qt::AlignLeft | Qt::AlignVCenter, title, big,
                   kRed);
             write(k, QRectF(panel.left() + 1 * u, panel.top() + 34 * u, panel.width() - 120 * u, 22 * u), Qt::AlignLeft | Qt::AlignVCenter,
                   info.caption, face(17, QFont::DemiBold, 0.2), kMuted);
             if (m_lastPlace != Trail)
                 write(k, QRectF(panel.right() - 134 * u, panel.top() + 34 * u, 120 * u, 22 * u), Qt::AlignRight | Qt::AlignVCenter,
                       info.items.size() == 1 ? tr("1 item") : tr("%1 items").arg(info.items.size()), face(17, QFont::DemiBold, 0.2), kMuted);
             const qreal ruleY = panel.top() + 63 * u;
             k.setPen(QPen(kRedDim, 1.2 * u));
             k.drawLine(QPointF(panel.left(), ruleY), QPointF(panel.right(), ruleY));
             k.setPen(QPen(kRed, 3 * u, Qt::SolidLine, Qt::FlatCap));
             k.drawLine(QPointF(panel.left(), ruleY), QPointF(panel.left() + 54 * u, ruleY));
         });

    if (m_lastPlace == Trail)
        paintTrailPanel(p);
    else {
        paintItems(p, amount);
        if (m_lastPlace == Neural)
            paintHacks(p);
        const Item* item = shownItem();
        const bool pointed = m_hover >= 0 && m_hover < m_hots.size() && m_hots[m_hover].act == Act::Equip;
        if (pointed && m_hots[m_hover].id.isEmpty())
            item = nullptr;
        const bool worn = item && item->id == info.worn;
        bool still = true;  // none of its buttons is lit up
        for (const auto& hot : std::as_const(m_hots))
            if (hot.act == Act::Unequip || hot.act == Act::EditCape || hot.act == Act::DeleteCape)
                still = still && heat(hot.key()) <= 0 && !focused(hot.act, 0, hot.id);
        if (still)
            kept(p,
                 QStringLiteral("details:%1:%2:%3:%4:%5")
                     .arg(m_lastPlace)
                     .arg(worn)
                     .arg(pointed)
                     .arg(m_keys)
                     .arg(item ? item->id : QString()),
                 m_geo.details.adjusted(-2 * u, -2 * u, 2 * u, 2 * u), [&](QPainter& k) { paintDetails(k, item, worn, pointed); });
        else
            paintDetails(p, item, worn, pointed);
    }
    p.restore();

    // the other places
    p.save();
    p.setOpacity(smooth(amount));
    p.translate(-(1 - easeOut(amount)) * 60 * u, 0);
    for (int i = 0; i < PlaceCount; i++) {
        const bool open = i == m_lastPlace;
        const qreal hover = open ? 0 : heat(Hot{ {}, Act::Open, i, {}, {}, {} }.key());
        if (hover > 0 || focused(Act::Open, i))
            paintTab(p, i, hover);
        else
            kept(p,
                 QStringLiteral("tab:%1:%2:%3")
                     .arg(i)
                     .arg(open)
                     .arg(i == Trail ? QString::number(wearsSpine() && m_options.trail) : m_places[static_cast<size_t>(i)].worn),
                 m_geo.tabs[i].adjusted(-8 * u, -3 * u, 3 * u, 3 * u), [&](QPainter& k) { paintTab(k, i, 0); });
    }
    p.restore();
}

void CyberwareView::paintTab(QPainter& p, int i, qreal hover) const
{
    const qreal u = m_geo.u;
    const auto& place = m_places[static_cast<size_t>(i)];
    const QRectF& r = m_geo.tabs[i];
    const bool open = i == m_lastPlace;
    const auto worn = i == Trail ? nullptr : itemOf(i, place.worn);
    QLinearGradient fill(r.topLeft(), r.topRight());
    fill.setColorAt(0, open ? QColor(0x55, 0x16, 0x1b, 240) : mix(QColor(0x24, 0x0b, 0x10, 225), QColor(0x0b, 0x30, 0x38, 235), hover));
    fill.setColorAt(1, QColor(0x14, 0x07, 0x0b, 225));
    p.setBrush(fill);
    p.setPen(QPen(open ? kRed : mix(kLine, kCyan, hover), (open ? 1.6 : 1.2) * u));
    p.drawPath(plate(r, 9 * u));
    if (open)
        p.fillRect(QRectF(r.left() - 5 * u, r.top(), 3 * u, r.height()), kRed);
    const QPixmap& icon = i == Trail ? m_trailIcon : worn ? worn->icon : QPixmap();
    if (!icon.isNull()) {
        const qreal side = r.height() - 10 * u;
        p.save();
        if (i == Trail && !(wearsSpine() && m_options.trail))
            p.setOpacity(p.opacity() * 0.5);
        p.drawPixmap(QPointF(r.center().x() - side / 2, r.center().y() - side / 2), scaled(icon, side));
        p.restore();
    } else {
        write(p, r.adjusted(4 * u, 0, -4 * u, 0), Qt::AlignCenter, place.name.toUpper(), face(14, QFont::Bold, 0.8),
              mix(kMuted, kCyan, hover));
    }
    if (focused(Act::Open, i)) {
        p.setPen(QPen(kText, 1.4 * u));
        p.setBrush(Qt::NoBrush);
        p.drawPath(plate(r.adjusted(-4 * u, -4 * u, 4 * u, 4 * u), 11 * u));
    }
}

void CyberwareView::paintCell(QPainter& p, const QRectF& r, const Item* item, bool draw, bool worn, qreal hover, bool focus) const
{
    const qreal u = m_geo.u;
    paintTile(p, r, QPixmap(), hover, worn, !item, focus);
    const QRectF picture(r.left(), r.top() + 2 * u, r.width(), r.height() - 24 * u);
    if (item) {
        const qreal side = qMin(picture.width(), picture.height() + 8 * u) - 22 * u;
        p.save();
        p.translate(picture.center());
        p.scale(1 + 0.08 * hover, 1 + 0.08 * hover);
        p.drawPixmap(QPointF(-side / 2, -side / 2), scaled(item->icon, side));
        p.restore();
        if (item->own && !worn) {
            p.setPen(Qt::NoPen);
            p.setBrush(mix(kRed, kCyan, hover));
            p.drawRect(QRectF(r.right() - 11 * u, r.top() + 5 * u, 6 * u, 6 * u));
        }
    } else {
        const QPointF c = picture.center();
        const QColor colour = mix(worn ? kYellow : kRed, kCyan, hover);
        if (draw) {
            p.setPen(QPen(colour, 2.6 * u, Qt::SolidLine, Qt::FlatCap));
            p.drawLine(c - QPointF(13 * u, 0), c + QPointF(13 * u, 0));
            p.drawLine(c - QPointF(0, 13 * u), c + QPointF(0, 13 * u));
        } else {
            p.setPen(QPen(colour, 2.2 * u));
            p.setBrush(Qt::NoBrush);
            p.drawEllipse(c, 14 * u, 14 * u);
            p.drawLine(c + QPointF(-10 * u, 10 * u), c + QPointF(10 * u, -10 * u));
        }
    }
    // name plate
    const QRectF label(r.left() + 7 * u, r.bottom() - 25 * u, r.width() - 20 * u, 20 * u);
    write(p, label, Qt::AlignLeft | Qt::AlignVCenter,
          !item && !draw ? tr("Nothing")
          : draw         ? tr("Draw a cape")
                         : item->name,
          face(15, QFont::DemiBold), worn ? mix(kYellow, kCyan, hover) : mix(kText, kCyan, hover));
}

void CyberwareView::paintItems(QPainter& p, qreal amount)
{
    const qreal u = m_geo.u;
    const auto& info = m_places[static_cast<size_t>(m_lastPlace)];
    const QRectF& grid = m_geo.grid;
    p.save();
    p.setClipRect(grid.adjusted(-6 * u, -6 * u, 6 * u, 4 * u));
    const qreal outer = p.opacity();
    const int count = cellCount(), extra = m_lastPlace == Cape ? 1 : 0;
    for (int i = 0; i < count; i++) {
        const QRectF r = cell(i);
        if (r.bottom() < grid.top() - 10 * u || r.top() > grid.bottom() + 10 * u)
            continue;
        const qreal in = easeOut(m_swap * 2.2 - (i % m_geo.columns) * 0.1 - (i / m_geo.columns) * 0.14);
        if (in <= 0)
            continue;
        p.save();
        p.setOpacity(outer * in);
        p.translate(0, 16 * u * (1 - in));
        const bool nothing = i == 0, draw = extra && i == 1;
        const Item* item = nothing || draw ? nullptr : &info.items[i - 1 - extra];
        const QString id = item ? item->id : QString();
        const QString key = Hot{ {}, draw ? Act::DrawCape : Act::Equip, 0, id, {}, {} }.key();
        const qreal hover = m_place < 0 ? 0 : heat(key);
        const bool worn = !draw && info.worn == id;
        const bool focus = focused(draw ? Act::DrawCape : Act::Equip, 0, id);
        if (hover > 0 || focus) {
            paintCell(p, r, item, draw, worn, hover, focus);
        } else {
            const qreal dpr = devicePixelRatioF();
            const QRectF still(QPointF(qRound(r.left() * dpr), qRound(r.top() * dpr)) / dpr, r.size());
            kept(p, QStringLiteral("cell:%1:%2:%3:%4").arg(m_lastPlace).arg(draw).arg(worn).arg(id),
                 still.adjusted(-3 * u, -3 * u, 3 * u, 3 * u), [&](QPainter& k) { paintCell(k, still, item, draw, worn, 0, false); });
        }
        p.restore();
    }
    p.restore();

    if (maxScroll() > 0) {
        const qreal track = grid.height(), thumb = qMax(24 * u, track * track / m_geo.contentH);
        const QRectF rail(grid.right() + 9 * u, grid.top(), 3 * u, track);
        p.fillRect(rail, kLine);
        p.fillRect(QRectF(rail.left() - 1 * u, grid.top() + (track - thumb) * m_scroll / maxScroll(), 5 * u, thumb),
                   m_draggingBar ? kCyan : kRed);
        // there is more below
        if (m_scroll < maxScroll() - 2) {
            QLinearGradient more(0, grid.bottom() - 26 * u, 0, grid.bottom() + 4 * u);
            more.setColorAt(0, QColor(0x0d, 0x04, 0x07, 0));
            more.setColorAt(1, QColor(0x0d, 0x04, 0x07, qRound(215 * smooth(amount))));
            p.fillRect(QRectF(grid.left() - 6 * u, grid.bottom() - 26 * u, grid.width() + 12 * u, 30 * u), more);
        }
    }
}

void CyberwareView::paintDetails(QPainter& p, const Item* item, bool worn, bool pointed) const
{
    const qreal u = m_geo.u;
    const QRectF& box = m_geo.details;

    QLinearGradient fill(box.topLeft(), box.bottomRight());
    fill.setColorAt(0, QColor(0x2a, 0x0c, 0x11, 235));
    fill.setColorAt(1, QColor(0x12, 0x06, 0x0a, 235));
    p.setBrush(fill);
    p.setPen(QPen(worn ? mix(kLine, kYellow, 0.45) : item ? mix(kLine, kCyan, 0.45) : kLine, 1.2 * u));
    p.drawPath(plate(box, 14 * u));
    p.fillRect(QRectF(box.left(), box.top(), 3 * u, box.height()), worn ? kYellow : item ? kCyan : kRedDim);

    const qreal pad = 18 * u;
    const QRectF in = box.adjusted(pad, 12 * u, -pad, -14 * u);
    if (!item) {
        write(p, QRectF(in.left(), in.top(), in.width(), 30 * u), Qt::AlignLeft | Qt::AlignVCenter, tr("Nothing equipped"),
              face(25, QFont::Bold), kMuted);
        p.setFont(face(17, QFont::Medium));
        p.setPen(kMuted);
        p.drawText(QRectF(in.left(), in.top() + 34 * u, in.width(), 60 * u), Qt::AlignLeft | Qt::TextWordWrap,
                   tr("Point at something to try it on."));
        return;
    }
    const QFont big = face(27, QFont::Bold, 0.2);
    const qreal nameW = qMin(QFontMetricsF(big).horizontalAdvance(item->name), in.width() * 0.6);
    write(p, QRectF(in.left(), in.top() - 2 * u, nameW, 32 * u), Qt::AlignLeft | Qt::AlignVCenter, item->name, big, kText);
    const bool cyber = item->type == QLatin1String("Cyberware");
    const QFont small = face(14, QFont::Bold, 0.9);
    auto chip = [&](qreal x, qreal y, const QString& text, const QColor& colour, bool solid) {
        const qreal w = QFontMetricsF(small).horizontalAdvance(text) + 14 * u;
        const QRectF r(x, y, w, 20 * u);
        p.setPen(QPen(colour, 1.1 * u));
        p.setBrush(solid ? QBrush(colour) : QBrush(Qt::NoBrush));
        p.drawPath(plate(r, 5 * u));
        write(p, r, Qt::AlignCenter, text, small, solid ? kInk : colour, false);
        return w + 7 * u;
    };
    chip(in.left() + nameW + 12 * u, in.top() + 5 * u, item->type.toUpper(), cyber ? kYellow : kRed, cyber);

    p.setFont(face(17, QFont::Medium));
    p.setPen(QColor(0xe3, 0xc4, 0xbe));
    p.drawText(QRectF(in.left(), in.top() + 33 * u, in.width(), 46 * u), Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, item->about);

    qreal x = in.left();
    const qreal chipY = in.bottom() - 22 * u;
    const qreal limit = box.right() - (item->own && worn ? 330 : 146) * u;
    for (const auto& trait : item->traits) {
        if (x + QFontMetricsF(small).horizontalAdvance(trait.toUpper()) + 14 * u > limit)
            break;
        x += chip(x, chipY, trait.toUpper(), QColor(0xc8, 0x8d, 0x86), false);
    }
    if (worn && !pointed) {
        for (const auto& hot : std::as_const(m_hots)) {
            if (hot.act == Act::Unequip || hot.act == Act::EditCape || hot.act == Act::DeleteCape)
                paintButton(p, hot.rect,
                            hot.act == Act::Unequip    ? tr("UNEQUIP")
                            : hot.act == Act::EditCape ? tr("EDIT")
                                                       : tr("DELETE"),
                            heat(hot.key()), false, true, focused(hot.act, 0, hot.id));
        }
    } else {
        write(p, QRectF(box.right() - 180 * u, box.bottom() - 48 * u, 162 * u, 32 * u), Qt::AlignRight | Qt::AlignVCenter,
              worn     ? tr("EQUIPPED")
              : m_keys ? tr("ENTER TO EQUIP")
                       : tr("CLICK TO EQUIP"),
              face(16, QFont::Bold, 1), worn ? kYellow : kCyan);
    }
}

void CyberwareView::orderTrailCards()
{
    const QSize card = (m_geo.trailClassic.size() - QSizeF(4, 44) * m_geo.u).toSize();
    const qreal dpr = devicePixelRatioF();
    const auto outfit = wornOutfit();
    const QString key =
        QStringLiteral("%1x%2@%3").arg(card.width()).arg(card.height()).arg(dpr) + outfit.head + '|' + outfit.arms + '|' + outfit.legs;
    if (key == m_cardKey || m_cards.isRunning() || m_skin.isNull() || card.width() < 20 || card.height() < 20)
        return;
    m_cardKey = key;
    m_cards.setFuture(QtConcurrent::run(m_scene.pool(), [pool = m_scene.pool(), skin = m_skin, slim = m_slim, outfit, card, dpr] {
        return CyberwareScene::renderCards(pool, skin, slim, outfit, card, dpr);
    }));
}

void CyberwareView::paintTrailPanel(QPainter& p)
{
    const qreal u = m_geo.u;
    if (!wearsSpine()) {
        const QRectF& r = m_geo.trailWear;
        const qreal hover = heat(Hot{ {}, Act::WearSpine, 0, {}, {}, {} }.key());
        p.setPen(QPen(kYellow, 1.3 * u));
        p.setBrush(QColor(0x33, 0x2c, 0x07, 215));
        p.drawPath(plate(r, 12 * u));
        p.fillRect(QRectF(r.left(), r.top(), 4 * u, r.height()), kYellow);
        const QString action = tr("EQUIP");
        const QRectF button(r.right() - 112 * u, r.top() + 13 * u, 96 * u, r.height() - 26 * u);
        write(p, QRectF(r.left() + 20 * u, r.top(), button.left() - r.left() - 30 * u, r.height()), Qt::AlignLeft | Qt::AlignVCenter,
              tr("Only the Sandevistan leaves afterimages"), face(18, QFont::DemiBold, 0.2), kText);
        paintButton(p, button, action, hover, true, true, focused(Act::WearSpine));
    }
    paintSwitch(p, m_geo.trailOn, tr("Leave afterimages when sprinting"), m_options.trail,
                heat(Hot{ {}, Act::TrailOn, 0, {}, {}, {} }.key()), true, focused(Act::TrailOn));
    p.save();
    if (!m_options.trail)
        p.setOpacity(p.opacity() * 0.4);
    write(p, QRectF(m_geo.trailClassic.left(), m_geo.trailClassic.top() - 25 * u, 200 * u, 20 * u), Qt::AlignLeft | Qt::AlignVCenter,
          tr("STYLE"), face(15, QFont::Bold, 2), kRed);
    auto card = [&](const QRectF& r, Act act, const QPixmap& picture, const QString& name, const QString& note, bool on) {
        const qreal hover = m_options.trail ? heat(Hot{ {}, act, 0, {}, {}, {} }.key()) : 0;
        const auto draw = [&](QPainter& p) {
            paintTile(p, r, QPixmap(), hover, on, false, focused(act));
            p.save();
            p.setClipPath(plate(r.adjusted(1, 1, -1, -1), 13 * u), Qt::IntersectClip);
            p.drawPixmap(r.topLeft() + QPointF(2 * u, 2 * u), picture);
            p.restore();
            write(p, QRectF(r.left() + 12 * u, r.bottom() - 46 * u, r.width() - 24 * u, 24 * u), Qt::AlignLeft | Qt::AlignVCenter, name,
                  face(20, QFont::Bold), on ? mix(kYellow, kCyan, hover) : mix(kText, kCyan, hover));
            write(p, QRectF(r.left() + 12 * u, r.bottom() - 25 * u, r.width() - 34 * u, 18 * u), Qt::AlignLeft | Qt::AlignVCenter, note,
                  face(14, QFont::DemiBold), kMuted);
        };
        if (hover > 0 || focused(act))
            draw(p);
        else
            kept(p, QStringLiteral("card:%1:%2").arg(static_cast<int>(act)).arg(on), r.adjusted(-3 * u, -3 * u, 3 * u, 3 * u), draw);
    };
    card(m_geo.trailClassic, Act::TrailClassic, m_classicCard, tr("Classic"), tr("Short and light"), !m_options.surge);
    card(m_geo.trailSurge, Act::TrailSurge, m_surgeCard, tr("Surge"), tr("Long, dense and bright"), m_options.surge);
    p.restore();
    paintSwitch(p, m_geo.trailFast, tr("Only when sprinting fast (Speed II)"), m_options.fastOnly,
                heat(Hot{ {}, Act::TrailFast, 0, {}, {}, {} }.key()), m_options.trail, focused(Act::TrailFast));
}

void CyberwareView::paintHacks(QPainter& p) const
{
    bool still = !m_listening;  // nothing in it is lit up
    for (const auto& hot : std::as_const(m_hots))
        if (hot.act == Act::HackKey || hot.act == Act::HackTime)
            still = still && heat(hot.key()) <= 0 && !focused(hot.act, hot.index);
    if (still)
        kept(p, QStringLiteral("hacks:%1:%2").arg(m_options.hackKey).arg(m_options.hackSeconds),
             m_geo.hacks.united(m_geo.hackTimes.last()).adjusted(-3, -3, 3, 3), [this](QPainter& k) { drawHacks(k); });
    else
        drawHacks(p);
    paintSwitch(p, m_geo.hackReadout, tr("Quickhack HUD"), m_options.hackReadout, heat(Hot{ {}, Act::HackReadout, 0, {}, {}, {} }.key()), true,
                focused(Act::HackReadout));
    paintSwitch(p, m_geo.hackSound, tr("Quickhack sound"), m_options.hackSound, heat(Hot{ {}, Act::HackSound, 0, {}, {}, {} }.key()), true,
                focused(Act::HackSound));
    paintSwitch(p, m_geo.hackAllow, tr("Others can quickhack you"), m_options.allowHacks, heat(Hot{ {}, Act::HackAllow, 0, {}, {}, {} }.key()),
                true, focused(Act::HackAllow));
}

void CyberwareView::drawHacks(QPainter& p) const
{
    const qreal u = m_geo.u;
    const QFont heading = face(15, QFont::Bold, 2), label = face(17, QFont::DemiBold, 0.3);
    if (m_geo.hacks.height() > 0) {
        write(p, m_geo.hacks, Qt::AlignLeft | Qt::AlignVCenter, tr("QUICKHACKS"), heading, kRed);
        const qreal ruleX = m_geo.hacks.left() + QFontMetricsF(heading).horizontalAdvance(tr("QUICKHACKS")) + 12 * u;
        p.setPen(QPen(kLine, 1.2 * u));
        p.drawLine(QPointF(ruleX, m_geo.hacks.center().y() + u), QPointF(m_geo.hacks.right(), m_geo.hacks.center().y() + u));
    }

    // the key: a cap that lights up while it waits for a new one
    const QRectF& r = m_geo.hackKeyButton;
    write(p, QRectF(m_geo.hackKey.topLeft(), QPointF(r.left() - 10 * u, m_geo.hackKey.bottom())), Qt::AlignLeft | Qt::AlignVCenter,
          tr("Quickhack key"), label, kText);
    const qreal hover = heat(Hot{ {}, Act::HackKey, 0, {}, {}, {} }.key());
    const qreal beat = m_animated ? 0.5 + 0.5 * std::sin(m_time * 5) : 1.0;
    const QPainterPath path = plate(r, 8 * u);
    if (m_listening) {
        p.setBrush(Qt::NoBrush);
        for (int i = 3; i >= 1; i--) {
            p.setPen(QPen(withAlpha(kCyan, 0.10 * beat), i * 3 * u));
            p.drawPath(path);
        }
    }
    const QColor lit(0x0b, 0x30, 0x38);
    p.setPen(QPen(m_listening ? kCyan : mix(kYellow, kCyan, hover), 1.3 * u));
    p.setBrush(withAlpha(m_listening ? lit : mix(QColor(0x2a, 0x20, 0x08), lit, hover), 0.95));
    p.drawPath(path);
    write(p, r.adjusted(8 * u, 0, -8 * u, 0), Qt::AlignCenter, m_listening ? tr("PRESS A KEY") : GameKeys::label(m_options.hackKey).toUpper(),
          face(17, QFont::Bold, 0.8), m_listening ? withAlpha(kCyan, 0.55 + 0.45 * beat) : mix(kYellow, kCyan, hover));
    auto ring = [&](const QRectF& around, qreal cut) {
        p.setPen(QPen(kText, 1.4 * u));
        p.setBrush(Qt::NoBrush);
        p.drawPath(plate(around.adjusted(-4 * u, -4 * u, 4 * u, 4 * u), cut));
    };
    if (focused(Act::HackKey))
        ring(r, 10 * u);

    // how long
    const QRectF& first = m_geo.hackTimes.first();
    write(p, QRectF(m_geo.panel.left(), first.top(), first.left() - 10 * u - m_geo.panel.left(), first.height()),
          Qt::AlignLeft | Qt::AlignVCenter, tr("Blackout, seconds"), label, kText);
    for (int i = 0; i < m_geo.hackTimes.size(); i++) {
        const QRectF& c = m_geo.hackTimes[i];
        const bool on = Cosmetics::kHackSeconds[i] == m_options.hackSeconds;
        const qreal warm = heat(Hot{ {}, Act::HackTime, i, {}, {}, {} }.key());
        p.setPen(QPen(mix(on ? kYellow : kRedDim, kCyan, warm), 1.2 * u));
        p.setBrush(on ? mix(kYellow, kCyan, warm) : withAlpha(mix(QColor(0x24, 0x0c, 0x11), lit, warm), 0.95));
        p.drawPath(plate(c, 7 * u));
        write(p, c, Qt::AlignCenter, QString::number(Cosmetics::kHackSeconds[i]), face(17, QFont::Bold), on ? kInk : mix(kText, kCyan, warm));
        if (focused(Act::HackTime, i))
            ring(c, 9 * u);
    }
}

// ---- drawing: around the edges ---------------------------------------------------------------------------------------

void CyberwareView::paintFooter(QPainter& p, qreal amount)
{
    const qreal u = m_geo.u, w = width(), h = height(), margin = 36 * u;
    p.save();
    p.setOpacity(smooth(amount));
    // header
    const qreal open = smooth(m_open);
    if (open < 1) {
        p.save();
        p.setOpacity(p.opacity() * (1 - open));
        kept(p, QStringLiteral("header"), QRectF(margin, 10 * u, w - 2 * margin - 150 * u, 72 * u), [&](QPainter& k) {
            write(k, QRectF(margin, 14 * u, w * 0.5, 44 * u), Qt::AlignLeft | Qt::AlignVCenter, tr("COSMETICS"), face(38, QFont::Bold, 3),
                  kRed);
            write(k, QRectF(margin + 1 * u, 56 * u, w - 2 * margin - 160 * u, 22 * u), Qt::AlignLeft | Qt::AlignVCenter,
                  tr("What you wear in game. Everyone with BRTHRHD Cosmetics sees it."), face(17, QFont::DemiBold, 0.2), kMuted);
        });
        p.restore();
    }
    if (open > 0) {
        p.save();
        p.setOpacity(p.opacity() * open);
        const qreal hover = heat(Hot{ {}, Act::Home, 0, {}, {}, {} }.key());
        paintButton(p, m_geo.back, QString(), hover, false, true, focused(Act::Home));
        const QPointF c(m_geo.back.left() + 20 * u, m_geo.back.center().y());
        const QColor colour = mix(kText, kCyan, hover);
        p.setPen(QPen(colour, 2.2 * u, Qt::SolidLine, Qt::FlatCap, Qt::MiterJoin));
        p.setBrush(Qt::NoBrush);
        p.drawPolyline(QPolygonF{ c + QPointF(4 * u, -6 * u), c + QPointF(-3 * u, 0), c + QPointF(4 * u, 6 * u) });
        write(p, m_geo.back.adjusted(30 * u, 0, -6 * u, 0), Qt::AlignCenter, tr("BACK"), face(16, QFont::Bold, 0.8), colour);
        p.restore();
    }
    paintButton(p, m_geo.extras, tr("EXTRAS"), heat(Hot{ {}, Act::Extras, 0, {}, {}, {} }.key()), false, m_extrasEnabled,
                focused(Act::Extras));

    // footer
    const qreal lineY = h - 57 * u;
    p.setPen(QPen(kLine, 1.2 * u));
    p.drawLine(QPointF(margin, lineY), QPointF(w - margin, lineY));
    paintSwitch(p, m_geo.inGame, tr("Wear in game"), m_options.inGame, heat(Hot{ {}, Act::InGame, 0, {}, {}, {} }.key()), true,
                focused(Act::InGame));
    paintSwitch(p, m_geo.showOthers, tr("Show other players"), m_options.showOthers, heat(Hot{ {}, Act::ShowOthers, 0, {}, {}, {} }.key()),
                true, focused(Act::ShowOthers));
    for (int i = 0; i < m_statuses.size() && i < m_geo.status.size(); i++) {
        const QRectF& r = m_geo.status[i];
        const qreal hover = heat(Hot{ {}, Act::Status, i, {}, {}, {} }.key());
        const auto draw = [&](QPainter& p) {
            const auto level = m_statuses[i].level;
            const QColor colour = level == Status::Good   ? QColor(0x59, 0xf0, 0xa8)
                                  : level == Status::Warn ? kYellow
                                  : level == Status::Bad  ? kRed
                                                          : kRedDim;
            const QPointF c(r.left() + 7 * u, r.center().y());
            p.setPen(Qt::NoPen);
            p.setBrush(withAlpha(colour, 0.25));
            p.drawEllipse(c, 7 * u, 7 * u);
            p.setBrush(colour);
            p.drawEllipse(c, 3.6 * u, 3.6 * u);
            if (m_geo.statusWords)
                write(p, r.adjusted(20 * u, 0, 6 * u, 0), Qt::AlignLeft | Qt::AlignVCenter, m_statuses[i].title,
                      face(14, QFont::DemiBold, 0.6), mix(kMuted, kCyan, hover), false);
        };
        if (hover > 0)
            draw(p);
        else
            kept(p,
                 QStringLiteral("status:%1:%2:%3")
                     .arg(static_cast<int>(m_statuses[i].level))
                     .arg(m_geo.statusWords)
                     .arg(m_statuses[i].title),
                 r.adjusted(-3 * u, 0, 10 * u, 0), draw);
        if (focused(Act::Status, i)) {
            p.setPen(QPen(kText, 1.4 * u));
            p.setBrush(Qt::NoBrush);
            p.drawRect(r.adjusted(-6 * u, 0, 4 * u, 0));
        }
    }
    p.restore();
}

void CyberwareView::paintTip(QPainter& p)
{
    if (m_hover < 0 || m_hover >= m_hots.size() || m_hots[m_hover].tip.isEmpty())
        return;
    const auto& hot = m_hots[m_hover];
    const bool quick = hot.act == Act::Open;
    const qreal amount = smooth((m_hoverTime - (quick ? 0.05 : 0.3)) / 0.14);
    if (amount <= 0)
        return;
    const qreal u = m_geo.u;
    const QFont font = face(16, QFont::DemiBold, 0.1);
    const QFontMetricsF fm(font);
    const QRectF text = fm.boundingRect(QRectF(0, 0, 320 * u, 1000), Qt::AlignLeft | Qt::TextWordWrap, hot.tip);
    const QSizeF size(text.width() + 26 * u, text.height() + 18 * u);
    QRectF box;
    if (quick)
        box = QRectF(QPointF(hot.rect.right() + 10 * u, hot.rect.center().y() - size.height() / 2), size);
    else if (hot.rect.center().y() > height() / 2.0)
        box = QRectF(QPointF(hot.rect.left(), hot.rect.top() - size.height() - 10 * u), size);
    else
        box = QRectF(QPointF(hot.rect.left(), hot.rect.bottom() + 10 * u), size);
    box.moveLeft(qBound(12 * u, box.left(), qMax(12 * u, width() - 12 * u - box.width())));
    p.save();
    p.setOpacity(amount);
    p.setPen(QPen(kCyan, 1.2 * u));
    p.setBrush(QColor(0x08, 0x16, 0x1b, 246));
    p.drawPath(plate(box, 9 * u));
    p.setFont(font);
    p.setPen(QColor(0xd6, 0xfb, 0xff));
    p.drawText(box.adjusted(13 * u, 9 * u, -11 * u, -7 * u), Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, hot.tip);
    p.restore();
}

void CyberwareView::paintEvent(QPaintEvent*)
{
    const qreal dpr = devicePixelRatioF();
    if (m_picture.size() != (QSizeF(size()) * dpr).toSize() || m_picture.devicePixelRatio() != dpr) {
        // nothing of this size yet: the one time it's worth waiting for
        m_frames.waitForFinished();
        if (!m_picture.isNull() && m_picture.devicePixelRatio() != dpr) {
            m_scaled.clear();
            m_kept.clear();
        }
        m_picture = m_scene.render(frame());
    }
    QPainter p(this);
    p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing | QPainter::SmoothPixmapTransform);
    p.setCompositionMode(QPainter::CompositionMode_Source);
    p.drawImage(QPointF(), m_picture);
    p.setCompositionMode(QPainter::CompositionMode_SourceOver);
    const qreal home = qBound(0.0, 1 - m_open * 1.8, 1.0), panel = qBound(0.0, (m_open - 0.25) / 0.75, 1.0);
    if (home > 0)
        paintHome(p, home);
    if (panel > 0)
        paintPanel(p, panel);
    paintFooter(p, m_boot * 2.4);
    paintTip(p);

    // a bright line rolling down as the screen comes up
    if (m_animated && m_boot < 0.7f) {
        const qreal y = height() * smooth(m_boot / 0.7);
        QLinearGradient sweep(0, y - 90 * m_geo.u, 0, y);
        sweep.setColorAt(0, withAlpha(kRed, 0));
        sweep.setColorAt(1, withAlpha(kRed, 0.20 * (1 - m_boot / 0.7)));
        p.fillRect(QRectF(0, y - 90 * m_geo.u, width(), 90 * m_geo.u), sweep);
    }
    // scan lines over everything, on whole pixels
    p.setRenderHint(QPainter::Antialiasing, false);
    p.scale(1 / dpr, 1 / dpr);
    const int thick = qMax(1, qRound(dpr)), rows = qCeil(height() * dpr), columns = qCeil(width() * dpr);
    for (int y = 0; y < rows; y += 3 * thick)
        p.fillRect(QRect(0, y, columns, thick), QColor(0, 0, 0, 26));
}
