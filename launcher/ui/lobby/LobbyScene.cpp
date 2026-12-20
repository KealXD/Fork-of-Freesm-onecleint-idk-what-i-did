// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  Lobby view: you and your party standing together in a small 3D scene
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

#include "LobbyScene.h"
#include "CosmeticMesh.h"

#include <QEvent>
#include <QGuiApplication>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPolygonF>
#include <QRandomGenerator>
#include <QVector2D>
#include <QSet>
#include <QToolTip>
#include <QtMath>

#include <algorithm>
#include <cmath>
#include <deque>
#include <optional>

namespace {
// Model units: a player is 32 tall (2 per pixel of skin height), feet at y = 0, facing +z.
constexpr int kShades = 10;
constexpr float kShadeMin = 0.5f;
constexpr float kFov = 26.0f;
constexpr float kGravity = 460.0f;
constexpr float kWalkSpeed = 32.0f;
constexpr float kMaxThrow = 420.0f;
constexpr float kTagHeight = 35.0f;
constexpr float kFlopLie = 2.6f;
constexpr float kGhostLife = 0.5f;    // seconds an afterimage takes to fade
constexpr float kGhostEvery = 0.05f;  // seconds between afterimages while moving
constexpr size_t kGhostMax = 10;      // afterimages kept per character at most
const QVector3D kLight = QVector3D(-0.35f, 0.85f, 0.45f).normalized();

struct Spring {
    float x = 0;
    float v = 0;
    void step(float target, float k, float damping, float dt, float force = 0)
    {
        const float a = k * (target - x) - damping * v + force;
        v += a * dt;
        x += v * dt;
    }
};

float rnd(float lo, float hi)
{
    return lo + static_cast<float>(QRandomGenerator::global()->generateDouble()) * (hi - lo);
}

float wrapDegrees(float a)
{
    while (a > 180)
        a -= 360;
    while (a < -180)
        a += 360;
    return a;
}

QImage region(const QImage& skin, int x, int y, int w, int h, bool mirror)
{
    if (w <= 0 || h <= 0 || x + w > skin.width() || y + h > skin.height())
        return {};
    QImage img = skin.copy(x, y, w, h);
    return mirror ? img.flipped(Qt::Horizontal) : img;
}

bool hasTransparency(const QImage& img)
{
    for (int y = 0; y < img.height(); y++)
        for (int x = 0; x < img.width(); x++)
            if (qAlpha(img.pixel(x, y)) < 255)
                return true;
    return false;
}

QImage shaded(const QImage& src, float factor)
{
    QImage out = src.convertToFormat(QImage::Format_ARGB32);
    for (int y = 0; y < out.height(); y++) {
        auto line = reinterpret_cast<QRgb*>(out.scanLine(y));
        for (int x = 0; x < out.width(); x++) {
            const QRgb p = line[x];
            line[x] = qRgba(qRound(qRed(p) * factor), qRound(qGreen(p) * factor), qRound(qBlue(p) * factor), qAlpha(p));
        }
    }
    return out;
}

struct Face {
    QVector3D c[4];  // TL, TR, BR, BL
    QVector<QImage> shades;
    bool overlay = false;
};

enum class PartKind { Head, Body, ArmR, ArmL, LegR, LegL };

struct Part {
    PartKind kind;
    QList<Face> faces;
    QVector3D pivot;
    QVector3D center;
    // cosmetics move on top of the body part they're worn on
    int cosmetic = -1;  // index into Actor::cosmetics
    bool behindBody = false;
    bool glow = false;  // always at full brightness
};

void addCosmetics(QList<Part>& parts, const QList<CosmeticMesh::Piece>& pieces)
{
    // limb pieces move with that limb: same kind, same pivot
    auto limb = [&parts](PartKind kind) {
        for (const auto& p : parts)
            if (p.kind == kind && p.cosmetic < 0)
                return p.pivot;
        return QVector3D(0, 24, 0);
    };
    for (int i = 0; i < pieces.size(); i++) {
        const auto& piece = pieces[i];
        if (piece.quads.isEmpty())
            continue;
        PartKind kind = PartKind::Body;
        switch (piece.attach) {
            case CosmeticMesh::Attach::Head:
                kind = PartKind::Head;
                break;
            case CosmeticMesh::Attach::ArmR:
                kind = PartKind::ArmR;
                break;
            case CosmeticMesh::Attach::ArmL:
                kind = PartKind::ArmL;
                break;
            case CosmeticMesh::Attach::LegR:
                kind = PartKind::LegR;
                break;
            case CosmeticMesh::Attach::LegL:
                kind = PartKind::LegL;
                break;
            default:
                break;
        }
        Part p{ kind, {}, kind == PartKind::Head || kind == PartKind::Body ? QVector3D(0, 24, 0) : limb(kind), piece.center };
        p.glow = piece.glow;
        for (const auto& q : piece.quads) {
            Face f;
            for (int k = 0; k < 4; k++)
                f.c[k] = q.c[k];
            f.shades.reserve(kShades);
            for (int k = 0; k < kShades; k++)
                f.shades.append(shaded(q.texture, kShadeMin + (1.0f - kShadeMin) * k / (kShades - 1)));
            p.faces.append(f);
        }
        p.cosmetic = i;
        p.behindBody = piece.behindBody;
        parts.append(p);
    }
}

void addBox(Part& part, const QImage& skin, int u, int v, int w, int h, int d, QVector3D mn, QVector3D mx, bool overlay, bool mirror)
{
    const float x0 = mn.x(), y0 = mn.y(), z0 = mn.z();
    const float x1 = mx.x(), y1 = mx.y(), z1 = mx.z();
    struct Spec {
        int tx, ty, tw, th;
        QVector3D c[4];
    };
    Spec specs[] = {
        { u + d, v + d, w, h, { { x0, y1, z1 }, { x1, y1, z1 }, { x1, y0, z1 }, { x0, y0, z1 } } },          // front
        { u + d + w + d, v + d, w, h, { { x1, y1, z0 }, { x0, y1, z0 }, { x0, y0, z0 }, { x1, y0, z0 } } },  // back
        { u, v + d, d, h, { { x0, y1, z0 }, { x0, y1, z1 }, { x0, y0, z1 }, { x0, y0, z0 } } },              // right side
        { u + d + w, v + d, d, h, { { x1, y1, z1 }, { x1, y1, z0 }, { x1, y0, z0 }, { x1, y0, z1 } } },      // left side
        { u + d, v, w, d, { { x0, y1, z0 }, { x1, y1, z0 }, { x1, y1, z1 }, { x0, y1, z1 } } },              // top
        { u + d + w, v, w, d, { { x0, y0, z1 }, { x1, y0, z1 }, { x1, y0, z0 }, { x0, y0, z0 } } },          // bottom
    };
    if (mirror)
        std::swap(specs[2].tx, specs[3].tx);
    for (const auto& s : specs) {
        const QImage tex = region(skin, s.tx, s.ty, s.tw, s.th, mirror);
        if (tex.isNull())
            continue;
        // fully painted, uniform overlay faces are almost always junk on old skins
        if (overlay && !hasTransparency(tex) && tex.pixel(0, 0) == tex.pixel(tex.width() - 1, tex.height() - 1))
            continue;
        Face f;
        for (int i = 0; i < 4; i++)
            f.c[i] = s.c[i];
        f.overlay = overlay;
        f.shades.reserve(kShades);
        for (int i = 0; i < kShades; i++)
            f.shades.append(shaded(tex, kShadeMin + (1.0f - kShadeMin) * i / (kShades - 1)));
        part.faces.append(f);
    }
}

QList<Part> buildMesh(const QImage& skinIn, bool slim)
{
    QList<Part> parts;
    if (skinIn.isNull())
        return parts;
    const QImage skin = skinIn.convertToFormat(QImage::Format_ARGB32);
    const bool modern = skin.height() >= 64;
    const int armW = slim ? 3 : 4;
    auto grow = [](QVector3D mn, QVector3D mx, float by, QVector3D& omn, QVector3D& omx) {
        omn = mn - QVector3D(by, by, by);
        omx = mx + QVector3D(by, by, by);
    };
    QVector3D omn, omx;
    {
        Part p{ PartKind::Head, {}, QVector3D(0, 24, 0), QVector3D(0, 28, 0) };
        QVector3D mn(-4, 24, -4), mx(4, 32, 4);
        addBox(p, skin, 0, 0, 8, 8, 8, mn, mx, false, false);
        grow(mn, mx, 0.5f, omn, omx);
        addBox(p, skin, 32, 0, 8, 8, 8, omn, omx, true, false);
        parts.append(p);
    }
    {
        Part p{ PartKind::Body, {}, QVector3D(0, 12, 0), QVector3D(0, 18, 0) };
        QVector3D mn(-4, 12, -2), mx(4, 24, 2);
        addBox(p, skin, 16, 16, 8, 12, 4, mn, mx, false, false);
        if (modern) {
            grow(mn, mx, 0.25f, omn, omx);
            addBox(p, skin, 16, 32, 8, 12, 4, omn, omx, true, false);
        }
        parts.append(p);
    }
    {
        Part p{ PartKind::ArmR, {}, QVector3D(-4 - armW / 2.0f, 22, 0), QVector3D(-4 - armW / 2.0f, 18, 0) };
        QVector3D mn(-4 - armW, 12, -2), mx(-4, 24, 2);
        addBox(p, skin, 40, 16, armW, 12, 4, mn, mx, false, false);
        if (modern) {
            grow(mn, mx, 0.25f, omn, omx);
            addBox(p, skin, 40, 32, armW, 12, 4, omn, omx, true, false);
        }
        parts.append(p);
    }
    {
        Part p{ PartKind::ArmL, {}, QVector3D(4 + armW / 2.0f, 22, 0), QVector3D(4 + armW / 2.0f, 18, 0) };
        QVector3D mn(4, 12, -2), mx(4 + armW, 24, 2);
        if (modern) {
            addBox(p, skin, 32, 48, armW, 12, 4, mn, mx, false, false);
            grow(mn, mx, 0.25f, omn, omx);
            addBox(p, skin, 48, 48, armW, 12, 4, omn, omx, true, false);
        } else {
            addBox(p, skin, 40, 16, armW, 12, 4, mn, mx, false, true);
        }
        parts.append(p);
    }
    {
        Part p{ PartKind::LegR, {}, QVector3D(-2, 12, 0), QVector3D(-2, 6, 0) };
        QVector3D mn(-4, 0, -2), mx(0, 12, 2);
        addBox(p, skin, 0, 16, 4, 12, 4, mn, mx, false, false);
        if (modern) {
            grow(mn, mx, 0.25f, omn, omx);
            addBox(p, skin, 0, 32, 4, 12, 4, omn, omx, true, false);
        }
        parts.append(p);
    }
    {
        Part p{ PartKind::LegL, {}, QVector3D(2, 12, 0), QVector3D(2, 6, 0) };
        QVector3D mn(0, 0, -2), mx(4, 12, 2);
        if (modern) {
            addBox(p, skin, 16, 48, 4, 12, 4, mn, mx, false, false);
            grow(mn, mx, 0.25f, omn, omx);
            addBox(p, skin, 0, 48, 4, 12, 4, omn, omx, true, false);
        } else {
            addBox(p, skin, 0, 16, 4, 12, 4, mn, mx, false, true);
        }
        parts.append(p);
    }
    return parts;
}
}  // namespace

struct LobbyScene::Actor {
    enum class Mode { Stand, Walk, Held, Air, Leave };

    Member member;
    qint64 skinKey = 0;
    QImage skinImage;
    bool slim = false;
    QString cosmeticsKey;
    QList<CosmeticMesh::Piece> cosmetics;
    QList<Part> parts;

    QVector3D pos, vel, slot, exit;
    float yaw = 0;
    float yawVel = 0;
    Mode mode = Mode::Stand;
    int slotIndex = -1;  // 0 = front and centre (you); kept while on stage so nobody shuffles around
    bool waveOnArrival = false;
    float hang = 28;  // height of the point it is held by, above the feet

    Spring armRx, armRz, armLx, armLz, legRx, legRz, legLx, legLz;
    Spring headYaw, headPitch, lean, swingX, swingZ, squash;
    float walkPhase = 0;
    float bob = 0;
    float wave = 0;
    // right-click emote: go limp, topple over sideways, lie there, get back up
    float flopTime = -1;  // seconds since it started; < 0 when not flopping
    float topple = 0;     // degrees the body is tipped over, 90 = lying flat
    float toppleVel = 0;
    float toppleDir = 1;  // which side they fall to
    bool flopLanded = false;
    float lookYaw = 0, lookPitch = 0, lookTimer = 0;
    float alpha = 1;
    // cyberware: arm blades out (0..1); the spine accelerator's quick spin and the afterimages it leaves
    float deploy = 0;
    bool afterimage = false;
    float dash = -1;        // seconds into the spin; < 0 when not spinning
    float dashTimer = 6;    // seconds until the next one, while standing idle
    float lastGhost = -1;   // m_time the last afterimage was taken
    struct Ghost {
        float time;
        QImage image;    // the outline, already in its colour, at the screen's pixel density
        QPointF origin;  // where its top left goes, in widget coordinates
    };
    std::deque<Ghost> ghosts;
    float personal = 0;  // offsets this actor's idle rhythm from the others

    // filled in while painting
    QRectF screenRect;
    bool thrown = false;  // picked up and let go, until back in their spot
    QPointF tagPos;
    float tagScale = 1;
    float depth = 0;
    QMatrix4x4 model;
};

namespace {
/** Alone: a three-quarter view. In a group: turned a little towards the middle. */
float restingYaw(const LobbyScene::Actor& a, bool group)
{
    return group ? qBound(-18.0f, -a.slot.x() * 0.35f, 18.0f) : -22.0f;
}
}  // namespace

LobbyScene::LobbyScene(QWidget* parent) : QWidget(parent)
{
    setAttribute(Qt::WA_TranslucentBackground);
    setMouseTracking(true);
    setCursor(Qt::OpenHandCursor);
    m_timer.setInterval(33);
    connect(&m_timer, &QTimer::timeout, this, &LobbyScene::tick);
    m_clock.start();
    // software-rendered: never compete with the game for CPU time. It only animates while the launcher
    // window is focused (the game window has focus while playing).
    connect(qApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState) { updateTimer(); });
}

namespace {
/** A full-window cover such as the launch sequence is up: the stage overlay must not draw over it. */
bool windowCovered(QWidget* win)
{
    for (auto w : win->findChildren<QWidget*>(Qt::FindDirectChildrenOnly))
        if (w->isVisible() && w->property("brthrhdCoversWindow").toBool())
            return true;
    return false;
}

/** Transparent, click-through layer over the whole window that the scene paints carried characters on. */
class StageOverlay : public QWidget {
   public:
    StageOverlay(LobbyScene* scene, QWidget* window) : QWidget(window), m_scene(scene)
    {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setAttribute(Qt::WA_NoSystemBackground);
        setFocusPolicy(Qt::NoFocus);
        setGeometry(window->rect());
        window->installEventFilter(this);
    }

   protected:
    bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (watched == parentWidget()) {
            if (event->type() == QEvent::Resize)
                setGeometry(parentWidget()->rect());
            else if (event->type() == QEvent::ChildAdded && isVisible())
                // stay above new lobby widgets, but never above a cover like the launch sequence
                QMetaObject::invokeMethod(
                    this,
                    [this] {
                        if (windowCovered(parentWidget()))
                            hide();
                        else
                            raise();
                    },
                    Qt::QueuedConnection);
        }
        return false;
    }
    void paintEvent(QPaintEvent*) override
    {
        if (!m_scene)
            return;
        QPainter painter(this);
        m_scene->paintOverlay(painter, m_scene->mapTo(parentWidget(), QPoint(0, 0)));
    }

   private:
    QPointer<LobbyScene> m_scene;
};
}  // namespace

LobbyScene::~LobbyScene()
{
    delete m_overlay;
}

void LobbyScene::syncOverlay()
{
    QWidget* win = window();
    if (!m_overlayActive || win == this || !isVisible() || windowCovered(win)) {
        if (m_overlay && m_overlay->isVisible())
            m_overlay->hide();
        return;
    }
    if (m_overlay && m_overlay->parentWidget() != win) {
        delete m_overlay;
        m_overlay = nullptr;
    }
    if (!m_overlay)
        m_overlay = new StageOverlay(this, win);
    if (!m_overlay->isVisible()) {
        m_overlay->setGeometry(win->rect());
        m_overlay->show();
        m_overlay->raise();
    }
    m_overlay->update();
}

void LobbyScene::paintOverlay(QPainter& painter, const QPoint& offset) const
{
    if (m_overlayActive && !m_overlayImage.isNull())
        painter.drawImage(offset + m_overlayOrigin, m_overlayImage);
}

void LobbyScene::setAnimated(bool animated)
{
    m_animated = animated;
    updateTimer();
    update();
}

void LobbyScene::setShadowColor(const QColor& color)
{
    m_shadow = color;
    update();
}

void LobbyScene::setAccent(const QColor& color)
{
    m_accent = color;
    update();
}

void LobbyScene::setMembers(const QList<Member>& members)
{
    // match the incoming list against who is already on stage
    std::vector<Actor*> seen;
    for (const auto& m : members) {
        Actor* actor = nullptr;
        for (auto& a : m_actors) {
            if (a->mode == Actor::Mode::Leave)
                continue;
            if ((m.me && a->member.me) || (!m.me && !a->member.me && a->member.id == m.id)) {
                actor = a.get();
                break;
            }
        }
        const bool fresh = !actor;
        if (fresh) {
            m_actors.push_back(std::make_unique<Actor>());
            actor = m_actors.back().get();
            actor->personal = rnd(0, 6.28f);
            actor->lookTimer = rnd(0.5f, 3.0f);
        }
        actor->member = m;
        const qint64 key = m.skin.cacheKey();
        const QString cosmetics = QStringList{ m.cape, m.head, m.back, m.arms, m.legs }.join('|');
        if (fresh || m.slim != actor->slim || cosmetics != actor->cosmeticsKey || (key != actor->skinKey && m.skin != actor->skinImage)) {
            actor->skinImage = m.skin;
            actor->skinKey = key;
            actor->slim = m.slim;
            actor->cosmeticsKey = cosmetics;
            actor->parts = buildMesh(m.skin, m.slim);
            actor->cosmetics =
                actor->parts.isEmpty() ? QList<CosmeticMesh::Piece>() : CosmeticMesh::build(m.cape, QImage(), m.head, m.back, m.arms, m.legs);
            addCosmetics(actor->parts, actor->cosmetics);
            actor->afterimage = CosmeticMesh::hasAfterimage(actor->cosmetics);
            if (!actor->afterimage)
                actor->ghosts.clear();
        }
        if (fresh && m_initialised && !m.me) {
            actor->waveOnArrival = true;
            actor->mode = Actor::Mode::Walk;
            actor->pos = QVector3D(0, 0, 0);  // placed at the side once its slot is known
            actor->alpha = 1;
            actor->exit = QVector3D(1, 0, 0);  // marks "enter from the side" for layoutSlots
        }
        seen.push_back(actor);
    }
    // whoever is no longer listed walks off
    for (auto& a : m_actors) {
        if (std::find(seen.begin(), seen.end(), a.get()) != seen.end() || a->mode == Actor::Mode::Leave)
            continue;
        if (m_held == a.get())
            m_held = nullptr;
        if (m_pressed == a.get())
            m_pressed = nullptr;
        a->mode = Actor::Mode::Leave;
        const float side = a->pos.x() >= 0 ? 1.0f : -1.0f;
        a->exit = QVector3D(side * 160, 0, a->pos.z());
    }
    // keep the order of the list: me first, then the party in its order
    std::stable_sort(m_actors.begin(), m_actors.end(), [&](const auto& x, const auto& y) {
        auto ix = std::find(seen.begin(), seen.end(), x.get());
        auto iy = std::find(seen.begin(), seen.end(), y.get());
        return ix < iy;
    });
    const bool first = !m_initialised;
    layoutSlots(first);
    m_initialised = true;
    updateTimer();
    if (first || !m_timer.isActive()) {
        // not animating (window in the background): show the end result instead of a half-way frame
        int onStage = 0;
        for (const auto& a : m_actors)
            onStage += a->mode != Actor::Mode::Leave;
        for (auto& a : m_actors)
            if (a->mode != Actor::Mode::Leave && (first || !m_timer.isActive())) {
                if (!m_timer.isActive()) {
                    a->pos = a->slot;
                    a->mode = Actor::Mode::Stand;
                    a->thrown = false;
                    a->waveOnArrival = false;
                }
                if (a->mode == Actor::Mode::Stand) {
                    a->yaw = restingYaw(*a, onStage > 1);
                    a->yawVel = 0;
                }
            }
        m_actors.erase(std::remove_if(m_actors.begin(), m_actors.end(),
                                      [this](const auto& a) { return !m_timer.isActive() && a->mode == Actor::Mode::Leave; }),
                       m_actors.end());
        snapCamera();
    }
    update();
}

void LobbyScene::layoutSlots(bool snap)
{
    // you in front, the others fanned out behind you in a V, alternating sides. Everyone keeps the spot
    // they got; newcomers take the free spot closest to the front.
    QSet<int> taken;
    for (auto& a : m_actors) {
        if (a->mode == Actor::Mode::Leave)
            continue;
        if (a->member.me)
            a->slotIndex = 0;
        else if (a->slotIndex < 1 || taken.contains(a->slotIndex))
            a->slotIndex = -1;  // gets a free spot below
        if (a->slotIndex >= 0)
            taken.insert(a->slotIndex);
    }
    float half = 0;
    for (auto& a : m_actors) {
        if (a->mode == Actor::Mode::Leave)
            continue;
        if (a->slotIndex < 0) {
            int i = 1;
            while (taken.contains(i))
                i++;
            a->slotIndex = i;
            taken.insert(i);
        }
        if (a->slotIndex == 0) {
            a->slot = QVector3D(0, 0, 0);
        } else {
            const int rank = (a->slotIndex + 1) / 2;
            const float side = a->slotIndex % 2 ? -1.0f : 1.0f;
            a->slot = QVector3D(side * (rank * 14.0f), 0, -rank * 12.0f);
        }
        half = qMax(half, qAbs(a->slot.x()));
    }
    for (auto& a : m_actors) {
        if (a->mode == Actor::Mode::Leave)
            continue;
        if (snap) {
            a->pos = a->slot;
            a->mode = Actor::Mode::Stand;
            a->thrown = false;
            a->exit = QVector3D();
        } else if (a->waveOnArrival && a->exit == QVector3D(1, 0, 0)) {
            // newcomers walk in from the nearer edge of the stage
            const float side = a->slot.x() >= 0 ? 1.0f : -1.0f;
            a->pos = QVector3D(side * (half + 70), 0, a->slot.z());
            a->exit = QVector3D();
        }
    }
}

bool LobbyScene::settled() const
{
    if (m_drag != Drag::None || m_held)
        return false;
    if (qAbs(m_distanceVel) > 0.3f || qAbs(m_orbitVel) > 0.3f || m_centerVel.length() > 0.3f)
        return false;
    for (const auto& a : m_actors) {
        if (a->mode != Actor::Mode::Stand || a->wave > 0 || a->flopTime >= 0 || a->topple != 0)
            return false;
        if ((a->pos - a->slot).length() > 0.5f)
            return false;
        if (qAbs(a->swingX.v) + qAbs(a->swingZ.v) + qAbs(a->squash.v) + qAbs(a->armRz.v) + qAbs(a->legRx.v) > 3)
            return false;
    }
    return true;
}

void LobbyScene::updateTimer()
{
    const auto win = window();
    const bool focused = QGuiApplication::applicationState() == Qt::ApplicationActive && win && win->isActiveWindow() &&
                         !(win->windowState() & Qt::WindowMinimized);
    if (isVisible() && focused && (m_animated || !settled())) {
        if (!m_timer.isActive()) {
            m_lastTick = m_clock.elapsed();
            m_timer.start();
        }
    } else {
        m_timer.stop();
    }
}

void LobbyScene::showEvent(QShowEvent* event)
{
    QWidget::showEvent(event);
    updateTimer();
}

void LobbyScene::hideEvent(QHideEvent* event)
{
    QWidget::hideEvent(event);
    m_timer.stop();
    m_overlayActive = false;
    syncOverlay();
}

void LobbyScene::changeEvent(QEvent* event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::ActivationChange)
        updateTimer();
}

void LobbyScene::tick()
{
    const qint64 now = m_clock.elapsed();
    float dt = qBound(0.0f, (now - m_lastTick) / 1000.0f, 0.06f);
    m_lastTick = now;
    // small fixed steps keep the springs stable on slow frames
    while (dt > 0.0001f) {
        const float h = qMin(dt, 1.0f / 60.0f);
        step(h);
        dt -= h;
    }
    update();
    if (!m_animated && settled())
        m_timer.stop();
}

QMatrix4x4 LobbyScene::viewMatrix() const
{
    QMatrix4x4 v;
    v.translate(0, 0, -m_distance);
    v.rotate(m_pitch, 1, 0, 0);
    v.rotate(m_orbit, 0, 1, 0);
    v.translate(-m_center);
    return v;
}

float LobbyScene::focalLength() const
{
    return static_cast<float>(height()) / 2.0f / qTan(qDegreesToRadians(kFov / 2.0f));
}

QPointF LobbyScene::project(const QVector3D& c) const
{
    const float depth = qMax(1.0f, -c.z());
    const float f = focalLength() / depth;
    return { width() / 2.0 + c.x() * f, height() * 0.5 - c.y() * f };
}

QVector3D LobbyScene::unproject(const QPointF& s, const QVector3D& through) const
{
    bool ok = false;
    const QMatrix4x4 inv = viewMatrix().inverted(&ok);
    if (!ok)
        return through;
    const float f = focalLength();
    const QVector3D dirCam((s.x() - width() / 2.0) / f, -(s.y() - height() * 0.5) / f, -1);
    const QVector3D origin = inv.map(QVector3D(0, 0, 0));
    const QVector3D dir = inv.mapVector(dirCam).normalized();
    QVector3D normal = inv.mapVector(QVector3D(0, 0, -1));
    normal.setY(0);
    if (normal.lengthSquared() < 1e-6f)
        return through;
    normal.normalize();
    const float denom = QVector3D::dotProduct(dir, normal);
    if (qAbs(denom) < 1e-4f)
        return through;
    const float t = QVector3D::dotProduct(through - origin, normal) / denom;
    return origin + dir * t;
}

void LobbyScene::cameraTargets(float& distance, QVector3D& center, float& pitch) const
{
    float minX = 0, maxX = 0, minZ = 0, maxZ = 0;
    int onStage = 0;
    for (const auto& a : m_actors) {
        if (a->mode == Actor::Mode::Leave)
            continue;
        minX = qMin(minX, a->slot.x());
        maxX = qMax(maxX, a->slot.x());
        minZ = qMin(minZ, a->slot.z());
        maxZ = qMax(maxZ, a->slot.z());
        onStage++;
    }
    const bool group = onStage > 1;
    const float tanHalf = qTan(qDegreesToRadians(kFov / 2.0f));
    const float aspect = height() > 0 ? static_cast<float>(width()) / height() : 1.0f;
    const float spanW = (maxX - minX) + 26.0f;
    const float spanH = group ? 46.0f : 38.0f;
    const float distH = (spanH / 2.0f) / tanHalf / 0.9f;
    const float distW = (spanW / 2.0f) / (tanHalf * aspect) / 0.92f;
    distance = qMax(distH, distW) + (maxZ - minZ) * 0.35f;
    center = QVector3D((minX + maxX) / 2.0f, group ? 19.5f : 16.5f, (minZ + maxZ) / 2.0f * 0.7f);
    pitch = group ? 13.0f : 7.0f;
}

void LobbyScene::snapCamera()
{
    cameraTargets(m_distance, m_center, m_pitch);
    m_distanceVel = 0;
    m_centerVel = QVector3D();
}

void LobbyScene::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    // the framing depends on the shape of the widget; if nothing is animating, frame it right away
    if (!m_timer.isActive())
        snapCamera();
}

void LobbyScene::step(float dt)
{
    m_time += dt;
    const float t = m_time;
    const float live = m_animated ? 1.0f : 0.0f;

    // ---- camera: frame everyone on stage
    float targetDistance, targetPitch;
    QVector3D targetCenter;
    cameraTargets(targetDistance, targetCenter, targetPitch);
    const bool group = targetPitch > 9.0f;
    {
        const float a = 30.0f * (targetDistance - m_distance) - 11.0f * m_distanceVel;
        m_distanceVel += a * dt;
        m_distance += m_distanceVel * dt;
        const QVector3D ac = (targetCenter - m_center) * 30.0f - m_centerVel * 11.0f;
        m_centerVel += ac * dt;
        m_center += m_centerVel * dt;
        m_pitch += (targetPitch - m_pitch) * qMin(1.0f, dt * 3.0f);
    }
    if (m_drag != Drag::Orbit) {
        m_idleOrbitTime += dt;
        // drift back to the front after a while, with a slow gentle sway while idle
        const float target = m_idleOrbitTime > 3.5f ? (group ? 5.0f : 16.0f) * qSin(t * 0.3f) * live : m_orbit;
        const float a = 6.0f * (target - m_orbit) - 4.5f * m_orbitVel;
        m_orbitVel += a * dt;
        m_orbit += m_orbitVel * dt;
    }

    // the camera's horizontal forward direction, for "look at the mouse"
    const QMatrix4x4 inv = viewMatrix().inverted();
    QVector3D forward = inv.mapVector(QVector3D(0, 0, -1));
    forward.setY(0);
    if (forward.lengthSquared() > 1e-6f)
        forward.normalize();

    for (auto& ap : m_actors) {
        Actor& a = *ap;
        const QVector3D oldVel = a.vel;
        const bool online = a.member.online;
        const float breathe = qSin(t * (online ? 1.7f : 0.9f) + a.personal) * live;

        // ---- body movement
        float yawTarget = restingYaw(a, group);
        switch (a.mode) {
            case Actor::Mode::Stand: {
                a.vel = QVector3D();
                a.bob = 0;
                if ((a.slot - a.pos).length() > 1.0f && a.flopTime < 0)
                    a.mode = Actor::Mode::Walk;
                break;
            }
            case Actor::Mode::Walk:
            case Actor::Mode::Leave: {
                const QVector3D target = a.mode == Actor::Mode::Leave ? a.exit : a.slot;
                QVector3D d = target - a.pos;
                d.setY(0);
                const float dist = d.length();
                if (dist < 0.6f && a.mode == Actor::Mode::Walk) {
                    a.pos = a.slot;
                    a.vel = QVector3D();
                    a.mode = Actor::Mode::Stand;
                    a.thrown = false;
                    if (a.waveOnArrival) {
                        a.waveOnArrival = false;
                        a.wave = 2.2f;
                    }
                    break;
                }
                const QVector3D dir = d / qMax(dist, 0.001f);
                const float speed = qMin(kWalkSpeed, dist * 4.0f + 6.0f);
                a.vel = dir * speed;
                a.pos += a.vel * dt;
                a.pos.setY(0);
                a.walkPhase += speed * dt * 0.33f;
                a.bob = qAbs(qSin(a.walkPhase)) * 0.9f;
                // face where we're going once there is somewhere to go
                if (dist > 2.0f)
                    yawTarget = qRadiansToDegrees(qAtan2(dir.x(), dir.z()));
                if (a.mode == Actor::Mode::Leave && dist < 4.0f)
                    a.alpha = 0;
                if (a.mode == Actor::Mode::Leave)
                    a.alpha = qMax(0.0f, a.alpha - dt * 0.6f);
                break;
            }
            case Actor::Mode::Held: {
                const QVector3D target = m_holdTarget - QVector3D(0, a.hang, 0);
                const QVector3D newVel = (target - a.pos) * 16.0f;
                a.vel = newVel;
                a.pos += a.vel * dt;
                a.bob = 0;
                yawTarget = 0;
                break;
            }
            case Actor::Mode::Air: {
                a.vel.setY(a.vel.y() - kGravity * dt);
                a.vel.setX(a.vel.x() * (1.0f - 0.4f * dt));
                a.vel.setZ(a.vel.z() * (1.0f - 0.4f * dt));
                a.pos += a.vel * dt;
                a.bob = 0;
                // keep everyone on the stage: bump off the sides
                const float edge = 130;
                if (qAbs(a.pos.x()) > edge) {
                    a.pos.setX(qBound(-edge, a.pos.x(), edge));
                    a.vel.setX(-a.vel.x() * 0.4f);
                }
                if (a.pos.z() > 40 || a.pos.z() < -80) {
                    a.pos.setZ(qBound(-80.0f, a.pos.z(), 40.0f));
                    a.vel.setZ(-a.vel.z() * 0.4f);
                }
                if (a.pos.y() <= 0) {
                    const float impact = -a.vel.y();
                    a.pos.setY(0);
                    if (impact > 170) {
                        // a hard landing: bounce once, squash, limbs flop
                        a.vel.setY(impact * 0.28f);
                        a.vel.setX(a.vel.x() * 0.5f);
                        a.vel.setZ(a.vel.z() * 0.5f);
                    } else {
                        a.vel = QVector3D();
                        a.mode = Actor::Mode::Stand;  // stays "thrown" until back in their spot
                    }
                    a.squash.v += impact * 0.012f;
                    for (auto s : { &a.armRz, &a.armLz, &a.armRx, &a.armLx, &a.legRx, &a.legLx })
                        s->v += rnd(-1, 1) * impact * 1.6f;
                    a.headPitch.v += impact * 0.8f;
                }
                break;
            }
        }
        // ---- the right-click flop: tip over like a falling plank, bounce, lie still, then get up
        if (a.flopTime >= 0 && a.mode != Actor::Mode::Stand)
            a.flopTime = -1;  // picked up (or sent walking): the emote is over
        if (a.flopTime >= 0) {
            a.flopTime += dt;
            if (a.flopTime < kFlopLie) {
                // gravity pulls harder the further over they are
                a.toppleVel += (900.0f * qSin(qDegreesToRadians(a.topple)) + 140.0f) * dt;
                a.topple += a.toppleVel * dt;
                if (a.topple >= 90) {
                    const float impact = a.toppleVel;
                    a.topple = 90;
                    a.toppleVel = -impact * 0.22f;
                    if (impact > 120) {
                        // thud: everything flops
                        a.squash.v += impact * 0.004f;
                        for (auto sp : { &a.armRz, &a.armLz, &a.armRx, &a.armLx, &a.legRx, &a.legLx, &a.legRz, &a.legLz })
                            sp->v += rnd(-1, 1) * impact * 2.2f;
                        a.headPitch.v += rnd(-1, 1) * impact * 1.2f;
                        a.headYaw.v += a.toppleDir * impact * 1.5f;
                        a.flopLanded = true;
                    }
                }
            } else {
                // back on their feet with a little spring
                const float acc = 70.0f * (0 - a.topple) - 11.0f * a.toppleVel;
                a.toppleVel += acc * dt;
                a.topple += a.toppleVel * dt;
                if (a.flopTime > kFlopLie + 1.4f && qAbs(a.topple) < 0.5f && qAbs(a.toppleVel) < 5) {
                    a.flopTime = -1;
                    a.topple = 0;
                    a.toppleVel = 0;
                }
            }
        } else if (a.topple != 0 || a.toppleVel != 0) {
            const float acc = 120.0f * (0 - a.topple) - 16.0f * a.toppleVel;
            a.toppleVel += acc * dt;
            a.topple += a.toppleVel * dt;
            if (qAbs(a.topple) < 0.2f && qAbs(a.toppleVel) < 2) {
                a.topple = 0;
                a.toppleVel = 0;
            }
        }
        const bool lying = a.flopTime >= 0 && a.flopTime < kFlopLie;

        QVector3D accel = dt > 0 ? (a.vel - oldVel) / dt : QVector3D();
        if (accel.length() > 5000)
            accel = accel.normalized() * 5000;

        // turn towards yawTarget the short way round
        {
            const float diff = wrapDegrees(yawTarget - a.yaw);
            const float acc = 55.0f * diff - 11.0f * a.yawVel;
            a.yawVel += acc * dt;
            a.yaw = wrapDegrees(a.yaw + a.yawVel * dt);
        }

        // ---- swinging from the hand while held; settles once released
        const bool held = a.mode == Actor::Mode::Held;
        if (held) {
            a.swingZ.step(0, 30, 2.2f, dt, -0.5f * accel.x());
            a.swingX.step(0, 30, 2.2f, dt, 0.5f * accel.z());
        } else {
            a.swingZ.step(0, 140, 16, dt);
            a.swingX.step(0, 140, 16, dt);
        }
        a.swingZ.x = qBound(-75.0f, a.swingZ.x, 75.0f);
        a.swingX.x = qBound(-60.0f, a.swingX.x, 60.0f);
        a.squash.step(0, 260, 13, dt);
        a.squash.x = qBound(-0.5f, a.squash.x, 0.7f);

        // ---- limb targets for this moment
        float armRx = 2 * breathe, armLx = -2 * breathe;
        float armRz = -5 - 1.5f * breathe, armLz = 5 + 1.5f * breathe;
        float legRx = 0, legLx = 0, legRz = 0, legLz = 0, lean = 0;
        if (a.mode == Actor::Mode::Walk || a.mode == Actor::Mode::Leave) {
            const float s = qSin(a.walkPhase);
            armRx = 28 * s;
            armLx = -28 * s;
            legRx = -34 * s;
            legLx = 34 * s;
            lean = 4;
        } else if (held) {
            // kicking and flailing
            armRz = -30 + 22 * qSin(t * 11 + a.personal);
            armLz = 30 - 22 * qSin(t * 11 + a.personal + 0.7f);
            armRx = -12 * qSin(t * 7);
            armLx = 12 * qSin(t * 7 + 1);
            legRx = 30 * qSin(t * 9);
            legLx = -30 * qSin(t * 9);
            legRz = -6;
            legLz = 6;
        } else if (a.mode == Actor::Mode::Air) {
            armRz = -70;
            armLz = 70;
            legRz = -10;
            legLz = 10;
            legRx = -15;
            legLx = 10;
        } else if (!online) {
            armRz = -2;
            armLz = 2;
        }
        if (lying) {
            // limp: arms and legs loose, nothing holding them up
            armRz = -30 * a.toppleDir - 18;
            armLz = -30 * a.toppleDir + 18;
            armRx = -18;
            armLx = 12;
            legRz = -9;
            legLz = 9;
            legRx = 8;
            legLx = -6;
            lean = 0;
            a.wave = 0;
        }
        if (a.wave > 0) {
            a.wave -= dt;
            armRz = -150 + 22 * qSin(t * 13);
            armRx = -8;
        }
        // limbs are loose springs: movement swings them, and they lag behind it
        // (accel in the actor's own frame: x = its right, z = its front)
        const float yr = qDegreesToRadians(a.yaw);
        const QVector3D xAxis(qCos(yr), 0, -qSin(yr));
        const QVector3D zAxis(qSin(yr), 0, qCos(yr));
        const float ax = QVector3D::dotProduct(accel, xAxis);
        const float az = QVector3D::dotProduct(accel, zAxis);
        const float ay = accel.y();
        const float inertia = 1.1f;
        const float k = 150, damp = 11;
        a.armRx.step(armRx, k, damp, dt, inertia * az);
        a.armLx.step(armLx, k, damp, dt, inertia * az);
        a.armRz.step(armRz, k, damp, dt, -inertia * ax + 0.4f * ay);
        a.armLz.step(armLz, k, damp, dt, -inertia * ax - 0.4f * ay);
        a.legRx.step(legRx, k * 1.4f, damp * 1.2f, dt, inertia * 0.7f * az);
        a.legLx.step(legLx, k * 1.4f, damp * 1.2f, dt, inertia * 0.7f * az);
        a.legRz.step(legRz, k * 1.4f, damp * 1.2f, dt, -inertia * 0.5f * ax);
        a.legLz.step(legLz, k * 1.4f, damp * 1.2f, dt, -inertia * 0.5f * ax);
        a.lean.step(lean, 80, 12, dt, 0.25f * az);
        a.armRz.x = qBound(-175.0f, a.armRz.x, 40.0f);
        a.armLz.x = qBound(-40.0f, a.armLz.x, 175.0f);

        // ---- cyberware: the spine accelerator now and then spins its wearer round in a blur of afterimages
        // (also when picked up or thrown); arm blades come out for it
        const bool idle = a.mode == Actor::Mode::Stand && a.flopTime < 0 && a.topple == 0 && online && m_animated;
        if (a.dash >= 0) {
            a.dash += dt;
            if (a.dash > 0.7f)
                a.dash = -1;
        } else if (a.afterimage && idle) {
            a.dashTimer -= dt;
            if (a.dashTimer <= 0) {
                a.dash = 0;
                a.dashTimer = rnd(9.0f, 15.0f);
            }
        }
        const bool fighting = held || a.mode == Actor::Mode::Air || a.dash >= 0;
        a.deploy += ((fighting ? 1.0f : 0.0f) - a.deploy) * qMin(1.0f, dt * (fighting ? 14.0f : 5.0f));

        // ---- where the head looks: the mouse, otherwise around now and then
        float lookYaw = 0, lookPitch = 0;
        if (lying) {
            lookYaw = a.toppleDir * 25;
            lookPitch = -6;
        } else if (!online) {
            lookPitch = 24;  // dozing
        } else if (held || a.mode == Actor::Mode::Air) {
            lookPitch = 18;
        } else if (m_mouseInside && m_animated && m_drag == Drag::None) {
            const QVector3D head = a.pos + QVector3D(0, 28, 0);
            const QVector3D target = unproject(m_mouse, head - forward * 45.0f);
            const QVector3D d = target - head;
            lookYaw = wrapDegrees(qRadiansToDegrees(qAtan2(d.x(), d.z())) - a.yaw);
            lookPitch = -qRadiansToDegrees(qAtan2(d.y(), qSqrt(d.x() * d.x() + d.z() * d.z())));
        } else if (m_animated) {
            a.lookTimer -= dt;
            if (a.lookTimer <= 0) {
                a.lookTimer = rnd(2.0f, 6.0f);
                a.lookYaw = rnd(-35, 35);
                a.lookPitch = rnd(-8, 10);
            }
            lookYaw = a.lookYaw;
            lookPitch = a.lookPitch;
        }
        a.headYaw.step(qBound(-55.0f, lookYaw, 55.0f), 90, 13, dt);
        a.headPitch.step(qBound(-30.0f, lookPitch, 30.0f), 90, 13, dt);
        a.headPitch.x = qBound(-40.0f, a.headPitch.x, 45.0f);
    }

    // anyone who has walked off is gone
    m_actors.erase(std::remove_if(m_actors.begin(), m_actors.end(),
                                  [](const auto& a) {
                                      return a->mode == Actor::Mode::Leave &&
                                             (a->alpha <= 0.01f || (a->exit - a->pos).length() < 4.0f);
                                  }),
                   m_actors.end());
}

LobbyScene::Actor* LobbyScene::actorAt(const QPointF& pos) const
{
    // nearest first
    Actor* best = nullptr;
    float bestDepth = 1e9f;
    for (const auto& a : m_actors) {
        if (a->mode == Actor::Mode::Leave || !a->screenRect.contains(pos))
            continue;
        if (a->depth < bestDepth) {
            bestDepth = a->depth;
            best = a.get();
        }
    }
    return best;
}

void LobbyScene::paintEvent(QPaintEvent*)
{
    if (m_actors.empty()) {
        syncOverlay();
        return;
    }
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, false);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, false);

    const QMatrix4x4 view = viewMatrix();
    int onStage = 0;
    for (const auto& a : m_actors)
        onStage += a->mode != Actor::Mode::Leave;
    const bool group = onStage > 1;
    // (no floor shadows or stage glow: the characters stand straight on the background)

    painter.setRenderHint(QPainter::Antialiasing, false);

    // ---- the characters, back to front
    struct DrawFace {
        float depth;
        int order;
        const QImage* image;
        QPolygonF poly;
    };
    struct DrawPart {
        float depth;
        QList<DrawFace> faces;
    };
    struct DrawActor {
        Actor* actor;
        float depth;
        QList<DrawPart> parts;
    };
    QList<DrawActor> draws;
    // The spine accelerator's afterimages: the character's outline, every few frames while it moves, left
    // behind in shifting colours and fading out.
    auto recordAfterimage = [this](Actor& a, const DrawActor& da) {
        while (!a.ghosts.empty() && m_time - a.ghosts.front().time > kGhostLife)
            a.ghosts.pop_front();
        if (!a.afterimage || !m_animated)
            return;
        const bool moving = a.mode != Actor::Mode::Stand || a.dash >= 0 || a.topple != 0 || a.wave > 0 || qAbs(a.yawVel) > 40 ||
                            qAbs(a.swingX.v) + qAbs(a.swingZ.v) > 30;
        if (!moving || (a.lastGhost >= 0 && m_time - a.lastGhost < kGhostEvery && m_time >= a.lastGhost))
            return;
        a.lastGhost = m_time;
        // drawn once, here, into a small image in its own colour; every frame after that is just a copy of it
        // (filling hundreds of faces for each afterimage on every frame made the lobby stutter)
        QRectF bounds;
        for (const auto& dp : da.parts)
            for (const auto& df : dp.faces)
                bounds |= df.poly.boundingRect();
        bounds = bounds.toAlignedRect();
        if (bounds.isEmpty() || bounds.width() > 2000 || bounds.height() > 2000)
            return;
        const qreal dpr = devicePixelRatioF();
        QImage image((bounds.size() * dpr).toSize(), QImage::Format_ARGB32_Premultiplied);
        image.setDevicePixelRatio(dpr);
        image.fill(Qt::transparent);
        {
            QPainter ip(&image);
            ip.setRenderHint(QPainter::Antialiasing, true);
            ip.translate(-bounds.topLeft());
            ip.setPen(Qt::NoPen);
            ip.setBrush(QColor::fromHsvF(std::fmod(m_time * 1.7f + a.personal, 1.0f), 0.8f, 1.0f));
            for (const auto& dp : da.parts)
                for (const auto& df : dp.faces)
                    ip.drawPolygon(df.poly);
        }
        a.ghosts.push_back({ m_time, std::move(image), bounds.topLeft() });
        while (a.ghosts.size() > kGhostMax)
            a.ghosts.pop_front();
    };
    auto paintAfterimages = [this](QPainter& p, const Actor& a) {
        if (a.ghosts.empty())
            return;
        p.save();
        for (const auto& g : a.ghosts) {
            const float age = (m_time - g.time) / kGhostLife;
            if (age < 0 || age >= 1)
                continue;
            p.setOpacity(a.alpha * 0.5f * (1 - age) * (1 - age));
            p.drawImage(g.origin, g.image);
        }
        p.restore();
    };
    for (auto& ap : m_actors) {
        Actor& a = *ap;
        QMatrix4x4 model;
        model.translate(a.pos.x(), a.pos.y() + a.bob, a.pos.z());
        if (qAbs(a.swingX.x) + qAbs(a.swingZ.x) > 0.01f) {
            model.translate(0, a.hang, 0);
            model.rotate(a.swingZ.x, 0, 0, 1);
            model.rotate(a.swingX.x, 1, 0, 0);
            model.translate(0, -a.hang, 0);
        }
        model.rotate(a.yaw, 0, 1, 0);
        if (a.dash >= 0) {
            // one fast turn, quick off the mark and easing to a stop
            const float s = qBound(0.0f, a.dash / 0.55f, 1.0f);
            model.rotate(360.0f * (1.0f - (1.0f - s) * (1.0f - s) * (1.0f - s)), 0, 1, 0);
        }
        if (a.topple != 0) {
            // lift by half the body's depth as it goes over, so they lie on the floor rather than in it
            model.translate(0, 2.2f * qAbs(qSin(qDegreesToRadians(a.topple))), 0);
            model.rotate(a.topple * a.toppleDir, 0, 0, 1);
        }
        const float sq = a.squash.x;
        model.scale(1 + sq * 0.18f, 1 - sq * 0.28f, 1 + sq * 0.18f);
        a.model = model;

        QMatrix4x4 upper;
        upper.translate(0, 12, 0);
        upper.rotate(a.lean.x, 1, 0, 0);
        upper.translate(0, -12, 0);

        DrawActor da{ &a, -(view * model).map(QVector3D(0, 16, 0)).z(), {} };
        if (m_held == &a)
            da.depth = -1e6f;  // whoever you're holding is drawn on top
        a.depth = da.depth;
        QRectF bounds;
        const float walk = a.mode == Actor::Mode::Walk || a.mode == Actor::Mode::Leave
                               ? qBound(0.0f, QVector2D(a.vel.x(), a.vel.z()).length() / kWalkSpeed, 1.0f)
                               : 0.0f;
        // a cape hangs straight down whichever way the body leans
        const auto cosmeticPoses =
            CosmeticMesh::poses(a.cosmetics, m_time + a.personal, walk, a.lean.x, a.deploy, -qSin(a.walkPhase) * walk);
        for (const auto& part : a.parts) {
            QMatrix4x4 local;
            switch (part.kind) {
                case PartKind::Head:
                    local = upper;
                    local.translate(part.pivot);
                    local.rotate(a.headYaw.x, 0, 1, 0);
                    local.rotate(a.headPitch.x, 1, 0, 0);
                    local.translate(-part.pivot);
                    break;
                case PartKind::Body:
                    local = upper;
                    break;
                case PartKind::ArmR:
                case PartKind::ArmL: {
                    const bool right = part.kind == PartKind::ArmR;
                    local = upper;
                    local.translate(part.pivot);
                    local.rotate(right ? a.armRz.x : a.armLz.x, 0, 0, 1);
                    local.rotate(right ? a.armRx.x : a.armLx.x, 1, 0, 0);
                    local.translate(-part.pivot);
                    break;
                }
                case PartKind::LegR:
                case PartKind::LegL: {
                    const bool right = part.kind == PartKind::LegR;
                    local.translate(part.pivot);
                    local.rotate(right ? a.legRx.x : a.legLx.x, 1, 0, 0);
                    local.rotate(right ? a.legRz.x : a.legLz.x, 0, 0, 1);
                    local.translate(-part.pivot);
                    break;
                }
            }
            if (part.cosmetic >= 0 && part.cosmetic < cosmeticPoses.size())
                local = local * cosmeticPoses[part.cosmetic];
            const QMatrix4x4 world = model * local;
            const QMatrix4x4 cam = view * world;
            QVector3D center = local.map(part.center);
            if (part.behindBody)
                center.setZ(qMin(center.z(), -2.5f));  // wings and capes stay behind the back when sorting
            DrawPart dp{ -(view * model).map(center).z(), {} };
            for (const auto& face : part.faces) {
                QVector3D c[4];
                bool behind = false;
                for (int i = 0; i < 4; i++) {
                    c[i] = cam.map(face.c[i]);
                    behind |= c[i].z() > -1.0f;
                }
                if (behind)
                    continue;
                const QVector3D normal = QVector3D::crossProduct(c[3] - c[0], c[1] - c[0]);
                const QVector3D middle = (c[0] + c[2]) * 0.5f;
                if (QVector3D::dotProduct(normal, -middle) <= 0)
                    continue;  // facing away
                const QVector3D w0 = world.map(face.c[0]);
                const QVector3D wn = QVector3D::crossProduct(world.map(face.c[3]) - w0, world.map(face.c[1]) - w0).normalized();
                const float light = 0.62f + 0.38f * qMax(0.0f, QVector3D::dotProduct(wn, kLight));
                const int level =
                    part.glow ? kShades - 1 : qBound(0, qRound((light - kShadeMin) / (1.0f - kShadeMin) * (kShades - 1)), kShades - 1);
                DrawFace df{ -middle.z(), face.overlay ? 1 : 0, &face.shades[level], {} };
                df.poly << project(c[0]) << project(c[1]) << project(c[2]) << project(c[3]);
                bounds = bounds.united(df.poly.boundingRect());
                dp.faces.append(df);
            }
            std::sort(dp.faces.begin(), dp.faces.end(), [](const DrawFace& x, const DrawFace& y) {
                if (x.order != y.order)
                    return x.order < y.order;
                return x.depth > y.depth;
            });
            da.parts.append(dp);
        }
        std::sort(da.parts.begin(), da.parts.end(), [](const DrawPart& x, const DrawPart& y) { return x.depth > y.depth; });
        a.screenRect = bounds.adjusted(-4, -4, 4, 4);
        const QVector3D tag = view.map(model.map(QVector3D(0, kTagHeight, 0)));
        a.tagPos = project(tag);
        a.tagScale = focalLength() / qMax(1.0f, -tag.z());
        recordAfterimage(a, da);
        draws.append(da);
    }
    std::sort(draws.begin(), draws.end(), [](const DrawActor& x, const DrawActor& y) { return x.depth > y.depth; });

    // Someone being carried, thrown or knocked over past our edge, or wearing wings that reach past it, would be clipped by it. Then the whole
    // group (characters and name tags) is drawn on the window-wide overlay instead, in the same back-to-front
    // order, so they pass in front of the cards and panels and still overlap each other correctly.
    const QRectF inside = QRectF(rect()).adjusted(2, 2, -2, -2);
    bool lift = false;
    for (const auto& da : draws) {
        const Actor& a = *da.actor;
        if (a.mode == Actor::Mode::Leave || inside.contains(a.screenRect))
            lift |= m_held == &a;
        else  // wings and hats can reach past the edge while the body is still on stage
            lift |= m_held == &a || a.thrown || a.topple != 0 || inside.contains(project(view.map(a.model.map(QVector3D(0, 16, 0)))));
    }
    std::optional<QPainter> overlayPainter;
    if (lift) {
        // draw into an image at the screen's pixel density, only as big as the characters and their name tags
        // reach (a whole-window image every frame would be slow on big HiDPI screens), clipped to the window
        QRectF reach;
        for (const auto& da : draws) {
            reach |= da.actor->screenRect;
            if (group)  // name tags sit above the head; status lines can be wide
                reach |= QRectF(da.actor->tagPos.x() - 300, da.actor->tagPos.y() - 60, 600, 64);
        }
        QWidget* win = window();
        const QRect windowArea = win && win != this ? QRect(mapFrom(win, QPoint(0, 0)), win->size()) : rect();
        QRect area = windowArea & reach.toAlignedRect().adjusted(-2, -2, 2, 2);
        if (area.isEmpty())
            area = QRect(windowArea.topLeft(), QSize(1, 1));
        const qreal dpr = devicePixelRatioF();
        const QSize pixels = (QSizeF(area.size()) * dpr).toSize();
        if (m_overlayImage.size() != pixels || m_overlayImage.devicePixelRatio() != dpr) {
            m_overlayImage = QImage(pixels, QImage::Format_ARGB32_Premultiplied);
            m_overlayImage.setDevicePixelRatio(dpr);
        }
        m_overlayImage.fill(Qt::transparent);
        m_overlayOrigin = area.topLeft();
        overlayPainter.emplace(&m_overlayImage);
        overlayPainter->setRenderHint(QPainter::Antialiasing, false);
        overlayPainter->setRenderHint(QPainter::SmoothPixmapTransform, false);
        overlayPainter->translate(-area.topLeft());
    }
    QPainter& out = lift ? *overlayPainter : painter;
    const QTransform base = out.transform();
    for (const auto& da : draws) {
        const Actor& a = *da.actor;
        paintAfterimages(out, a);
        out.setOpacity(a.alpha * (a.member.online ? 1.0 : 0.55));
        for (const auto& dp : da.parts) {
            for (const auto& df : dp.faces) {
                const QImage& tex = *df.image;
                QPolygonF source;
                source << QPointF(0, 0) << QPointF(tex.width(), 0) << QPointF(tex.width(), tex.height()) << QPointF(0, tex.height());
                QTransform transform;
                if (!QTransform::quadToQuad(source, df.poly, transform))
                    continue;
                out.setTransform(transform * base);
                // pixel art stays crisp when enlarged; HD textures drawn smaller than they are get filtered instead of speckling
                out.setRenderHint(QPainter::SmoothPixmapTransform, CosmeticMesh::shrinks(tex, df.poly));
                out.drawImage(QPointF(0, 0), tex);
            }
        }
        out.setTransform(base);
    }
    out.setOpacity(1);

    // ---- name tags (only with company: alone, the lobby already greets you)
    if (group)
        paintTags(out);
    if (overlayPainter)
        overlayPainter->end();
    m_overlayActive = lift;
    syncOverlay();
}

void LobbyScene::paintTags(QPainter& painter)
{
    painter.setRenderHint(QPainter::Antialiasing, true);
    for (const auto& ap : m_actors) {
        const Actor& a = *ap;
        if (a.alpha < 0.05f)
            continue;
        QFont font = this->font();
        font.setBold(true);
        font.setPixelSize(qBound(9, qRound(a.tagScale * 3.6f), 14));
        const QFontMetricsF fm(font);
        const QString name = a.member.name.isEmpty() ? tr("Player") : a.member.name;
        const bool hovered = a.member.id == m_hoverId && !a.member.id.isEmpty() && m_drag == Drag::None;
        QString second;
        if (!a.member.online)
            second = tr("Offline");
        else if (hovered && !a.member.status.isEmpty())
            second = a.member.status;
        QFont small = font;
        small.setBold(false);
        small.setPixelSize(qMax(8, font.pixelSize() - 2));
        const QFontMetricsF fs(small);
        const float crown = a.member.leader ? fm.height() * 0.9f : 0;
        const float w = qMax(fm.horizontalAdvance(name) + crown, second.isEmpty() ? 0.0 : fs.horizontalAdvance(second)) + 12;
        const float h = fm.height() + (second.isEmpty() ? 0 : fs.height()) + 4;
        const QRectF box(a.tagPos.x() - w / 2, a.tagPos.y() - h, w, h);
        painter.setOpacity(a.alpha);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(0, 0, 0, a.member.me ? 150 : 115));
        painter.drawRoundedRect(box, 4, 4);
        float x = box.left() + 6;
        if (a.member.leader) {
            // a small gold crown before the leader's name
            const float s = fm.height() * 0.62f;
            const QPointF o(x, box.top() + 2 + (fm.height() - s) / 2);
            QPolygonF c;
            c << o + QPointF(0, s) << o + QPointF(0, s * 0.25) << o + QPointF(s * 0.28, s * 0.55) << o + QPointF(s * 0.5, s * 0.05)
              << o + QPointF(s * 0.72, s * 0.55) << o + QPointF(s, s * 0.25) << o + QPointF(s, s);
            painter.setBrush(QColor(247, 201, 72));
            painter.drawPolygon(c);
            x += crown;
        }
        painter.setFont(font);
        painter.setPen(a.member.me ? QColor(255, 255, 255) : QColor(235, 235, 240));
        painter.drawText(QPointF(x + (w - 12 - crown - fm.horizontalAdvance(name)) / 2, box.top() + 2 + fm.ascent()), name);
        if (!second.isEmpty()) {
            painter.setFont(small);
            painter.setPen(QColor(200, 200, 210));
            painter.drawText(QPointF(box.center().x() - fs.horizontalAdvance(second) / 2, box.top() + 2 + fm.height() + fs.ascent()),
                             second);
        }
    }
    painter.setOpacity(1);
}

void LobbyScene::mousePressEvent(QMouseEvent* event)
{
    if (event->button() == Qt::RightButton) {
        // right-click someone: they go limp and fall over
        Actor* a = m_drag == Drag::None ? actorAt(event->position()) : nullptr;
        if (a && a->mode == Actor::Mode::Stand && a->flopTime < 0 && a->topple == 0) {
            a->flopTime = 0;
            a->topple = 2;
            a->toppleVel = 30;
            a->toppleDir = QRandomGenerator::global()->bounded(2) ? 1.0f : -1.0f;
            a->flopLanded = false;
            a->wave = 0;
            QToolTip::hideText();
            updateTimer();
        }
        event->accept();
        return;
    }
    if (event->button() != Qt::LeftButton)
        return;
    m_pressPos = m_lastMouse = event->position();
    m_pressed = actorAt(m_pressPos);
    m_drag = Drag::Pending;
    updateTimer();
}

void LobbyScene::mouseMoveEvent(QMouseEvent* event)
{
    const QPointF pos = event->position();
    m_mouse = pos;
    m_mouseInside = true;
    if (m_drag == Drag::Pending && (pos - m_pressPos).manhattanLength() > 5) {
        if (m_pressed) {
            m_held = m_pressed;
            m_held->mode = Actor::Mode::Held;
            m_held->wave = 0;
            m_held->waveOnArrival = false;
            const QVector3D grab = unproject(m_pressPos, m_held->pos + QVector3D(0, 20, 0));
            m_held->hang = qBound(8.0f, grab.y() - m_held->pos.y(), 33.0f);
            m_drag = Drag::Hold;
            setCursor(Qt::ClosedHandCursor);
            QToolTip::hideText();
        } else {
            m_drag = Drag::Orbit;
            setCursor(Qt::ClosedHandCursor);
        }
        updateTimer();
    }
    if (m_drag == Drag::Hold && m_held) {
        m_holdTarget = unproject(pos, m_held->pos + QVector3D(0, m_held->hang, 0));
        // don't let them be dragged into the floor or out of sight
        m_holdTarget.setY(qBound(m_held->hang - 2, m_holdTarget.y(), 120.0f));
    } else if (m_drag == Drag::Orbit) {
        m_orbit = qBound(-75.0f, m_orbit + static_cast<float>(pos.x() - m_lastMouse.x()) * 0.5f, 75.0f);
        m_orbitVel = 0;
        m_idleOrbitTime = 0;
        update();
    } else if (m_drag == Drag::None) {
        // hover: tell who that is
        const Actor* a = actorAt(pos);
        const QString id = a ? (a->member.id.isEmpty() ? QStringLiteral("me") : a->member.id) : QString();
        if (id != m_hoverId) {
            m_hoverId = id;
            if (a) {
                QString tip = a->member.name;
                if (!a->member.status.isEmpty())
                    tip += " — " + a->member.status;
                tip += "\n" + tr("Click to wave · right-click to fall over · drag to pick up");
                QToolTip::showText(event->globalPosition().toPoint(), tip, this);
            } else {
                QToolTip::showText(event->globalPosition().toPoint(), tr("Drag to turn the camera"), this);
            }
            update();
        }
    }
    m_lastMouse = pos;
}

void LobbyScene::mouseReleaseEvent(QMouseEvent* event)
{
    if (event->button() != Qt::LeftButton)
        return;
    if (m_drag == Drag::Pending && m_pressed) {
        // a click: hop and wave
        Actor* a = m_pressed;
        if (a->mode == Actor::Mode::Stand) {
            a->mode = Actor::Mode::Air;
            a->vel = QVector3D(0, 115, 0);
        }
        a->wave = 1.8f;
    } else if (m_drag == Drag::Hold && m_held) {
        // let go: they fall (or fly, if you threw them)
        QVector3D v = m_held->vel;
        if (v.length() > kMaxThrow)
            v = v.normalized() * kMaxThrow;
        m_held->vel = v;
        m_held->mode = Actor::Mode::Air;
        m_held->thrown = true;
    }
    m_drag = Drag::None;
    m_held = nullptr;
    m_pressed = nullptr;
    setCursor(Qt::OpenHandCursor);
    updateTimer();
}

void LobbyScene::leaveEvent(QEvent* event)
{
    QWidget::leaveEvent(event);
    m_mouseInside = false;
    if (!m_hoverId.isEmpty()) {
        m_hoverId.clear();
        update();
    }
}
