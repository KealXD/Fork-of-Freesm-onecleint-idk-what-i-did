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

#pragma once

#include <QElapsedTimer>
#include <QFutureWatcher>
#include <QHash>
#include <QImage>
#include <QPixmap>
#include <QTimer>
#include <QWidget>
#include <array>
#include <functional>

#include "ui/lobby/CyberwareScene.h"

/**
 * The cyberware screen. At home the character stands on a lit platform with seven places around it, each wired to
 * the part of the body it belongs to. Opening one swings the camera there and lists everything that fits; pointing
 * at an item tries it on. It only draws and reports what was asked for: CosmeticsPage owns the data.
 */
class CyberwareView : public QWidget {
    Q_OBJECT
   public:
    /** The places, in keyboard order: down the left side, then down the right. */
    enum Place { Head, Neural, Arms, Legs, Back, Trail, Cape, PlaceCount };

    struct Item {
        QString id;
        QString name;
        QString type;
        QString about;
        QStringList traits;
        QPixmap icon;
        bool own = false;  // a cape you drew: can be edited and deleted
    };
    struct PlaceInfo {
        QString name;
        QString caption;
        QList<Item> items;
        QString worn;  // an item's id, or empty
    };
    struct Options {
        bool inGame = true;
        bool showOthers = true;
        bool trail = true;
        bool surge = false;
        bool fastOnly = false;
        QString hackKey;  // by Minecraft's name for it
        int hackSeconds = 3;
        bool hackReadout = true;  // yours show on your own HUD what became of them
        bool hackSound = true;    // and you hear it when they hit
        bool allowHacks = true;
        bool operator==(const Options& o) const = default;
    };
    struct Status {
        enum Level { Off, Good, Warn, Bad };
        QString title;
        QString text;
        Level level = Off;
        bool operator==(const Status& o) const = default;
    };

    explicit CyberwareView(QWidget* parent = nullptr);
    ~CyberwareView() override;

    void setPlace(Place place, const PlaceInfo& info);
    void setWorn(Place place, const QString& id);
    void setOptions(const Options& options);
    void setStatuses(const QList<Status>& statuses);
    void setExtrasEnabled(bool enabled);
    void setSkin(const QImage& skin, bool slim);
    void setAnimated(bool animated);
    void setFontScale(int percent);
    /** Back to the whole character. */
    void goHome();
    void openPlace(Place place);
    int openedPlace() const { return m_place; }

    QSize minimumSizeHint() const override { return { 640, 420 }; }

   signals:
    void picked(CyberwareView::Place place, const QString& id);
    void optionsEdited(const CyberwareView::Options& options);
    void drawCapeRequested();
    void editCapeRequested(const QString& id);
    void deleteCapeRequested(const QString& id);
    void extrasRequested();

   protected:
    bool event(QEvent* event) override;
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void focusOutEvent(QFocusEvent* event) override;
    void changeEvent(QEvent* event) override;
    bool focusNextPrevChild(bool next) override;

   private:
    enum class Act {
        None,
        Open,  // index: place
        Home,
        Equip,  // id: item, empty for nothing
        DrawCape,
        EditCape,
        DeleteCape,
        Unequip,
        InGame,
        ShowOthers,
        TrailOn,
        TrailClassic,
        TrailSurge,
        TrailFast,
        HackKey,
        HackTime,  // index in Cosmetics::kHackSeconds
        HackReadout,
        HackSound,
        HackAllow,
        Extras,
        Status,  // index
    };
    struct Hot {
        QRectF rect;
        Act act = Act::None;
        int index = 0;
        QString id;
        QString label;  // for screen readers
        QString tip;    // shown in a box next to it
        bool enabled = true;
        QString key() const { return QString::number(static_cast<int>(act)) + ':' + QString::number(index) + ':' + id; }
    };
    /** A value that follows its target like a critically damped spring. */
    struct Spring {
        float x = 0, v = 0;
        void step(float target, float dt, float speed);
        void jump(float target) { x = target, v = 0; }
    };
    struct Shot {  // a camera setup
        float yaw, pitch, scale, cx, cy, tx, ty, tz;
    };
    struct Geometry {
        qreal u = 1;               // one design unit in pixels
        QRectF home[PlaceCount];   // tiles around the figure
        QRectF block[PlaceCount];  // tile with its text
        QRectF tabs[PlaceCount];
        QRectF back, extras, bar;
        QRectF panel, grid, details;
        QRectF inGame, showOthers;
        QList<QRectF> status;
        bool statusWords = true;
        QRectF trailOn, trailClassic, trailSurge, trailFast;
        QRectF hacks, hackKey, hackKeyButton, hackReadout, hackSound, hackAllow;
        QList<QRectF> hackTimes;
        int columns = 1;
        qreal cellW = 0, cellH = 0, contentH = 0;
    };

    // state and time
    void advance();
    void retime();
    bool busy() const;
    void rehover(const QString& key);
    void wake();
    void rebuildLayout();
    QList<Hot> hots() const;
    const Hot* hotAt(const QPointF& pos);
    void setHover(int index);
    void activate(const Hot& hot);
    void equip(const QString& id);
    void moveFocus(int key);
    /** Starts and stops waiting for the key to quickhack with. */
    void listen(bool on);
    void heard(const QString& key);
    void edited();
    void announce();
    Shot shotFor(int place) const;
    FigureRenderer::Camera camera() const;
    FigureRenderer::Outfit wornOutfit() const;
    const Item* itemOf(int place, const QString& id) const;
    /** The item the details strip is about: the one pointed at, else the one worn. */
    const Item* shownItem() const;
    /** Whether a place is there at all: only the Sandevistan leaves afterimages, so their place comes and goes with it. */
    bool hasPlace(int place) const;
    QRectF cell(int index) const;
    int cellCount() const;
    qreal maxScroll() const;
    void updateOutfit();
    void orderTrailCards();
    CyberwareScene::Frame frame() const;
    void orderFrame();
    void frameReady();
    QPixmap scaled(const QPixmap& icon, qreal size) const;
    QRectF figureArea() const;

    // drawing
    QFont face(qreal units, int weight, qreal spacing = 0) const;
    void write(QPainter& p, const QRectF& rect, int flags, const QString& text, const QFont& font, const QColor& colour, bool elide = true)
        const;
    /** Draws something still: once into a picture of its own, and from then on just that. The key has to tell apart every look it can have.
     */
    void kept(QPainter& p, const QString& key, const QRectF& area, const std::function<void(QPainter&)>& draw) const;
    void paintHome(QPainter& p, qreal amount);
    void paintPlace(QPainter& p, int place, qreal hover) const;
    void paintPanel(QPainter& p, qreal amount);
    void paintItems(QPainter& p, qreal amount);
    void paintDetails(QPainter& p, const Item* item, bool worn, bool pointed) const;
    void paintTrailPanel(QPainter& p);
    void paintHacks(QPainter& p) const;
    void drawHacks(QPainter& p) const;
    void paintFooter(QPainter& p, qreal amount);
    void paintTip(QPainter& p);
    void paintTile(QPainter& p, const QRectF& rect, const QPixmap& icon, qreal hover, bool worn, bool empty, bool focus) const;
    void drawButton(QPainter& p, const QRectF& rect, const QString& text, qreal hover, bool solid, bool enabled, bool focus) const;
    void drawSwitch(QPainter& p, const QRectF& rect, const QString& text, bool on, qreal hover, bool enabled, bool focus) const;
    void paintCell(QPainter& p, const QRectF& rect, const Item* item, bool draw, bool worn, qreal hover, bool focus) const;
    void paintTab(QPainter& p, int place, qreal hover) const;
    void paintButton(QPainter& p, const QRectF& rect, const QString& text, qreal hover, bool solid, bool enabled, bool focus) const;
    void paintSwitch(QPainter& p, const QRectF& rect, const QString& text, bool on, qreal hover, bool enabled, bool focus) const;
    qreal heat(const QString& key) const { return m_heat.value(key, 0.0f); }
    bool focused(Act act, int index = 0, const QString& id = {}) const;

    std::array<PlaceInfo, PlaceCount> m_places;
    Options m_options;
    QList<Status> m_statuses;
    bool m_extrasEnabled = false;
    bool m_animated = true;
    int m_fontScale = 100;

    int m_place = -1;        // open place, -1 at home
    int m_lastPlace = Head;  // what the panel shows while it slides out
    float m_open = 0;        // 0 home .. 1 panel
    float m_swap = 1;        // 0..1 since the panel's contents changed
    float m_boot = 0;        // seconds since the screen came up
    qreal m_scroll = 0, m_scrollTo = 0;

    Geometry m_geo;
    QList<Hot> m_hots;
    int m_hover = -1;
    float m_hoverTime = 0;
    bool m_keys = false;  // the keyboard moved the hover: show where it is
    QPointF m_mouse{ -1, -1 };
    bool m_dragging = false, m_draggingBar = false;
    int m_pressed = -1;
    bool m_listening = false;
    QPointF m_dragFrom;
    QHash<QString, float> m_heat;
    mutable QHash<QString, QPixmap> m_scaled;

    FigureRenderer::Outfit m_outfit;
    QImage m_skin;
    bool m_slim = false;
    Spring m_yaw, m_pitch, m_scale, m_cx, m_cy, m_tx, m_ty, m_tz, m_headYaw, m_headPitch;
    float m_turn = 0, m_tilt = 0, m_zoom = 1;  // what dragging and scrolling add
    float m_deploy = 0;
    float m_run = 0;
    float m_phase = 0;
    float m_scan = 2;  // 0..1 while the light sweeps over the figure
    float m_flash = 0;

    // the scene is drawn on other threads: one frame at a time, the next one while this one is on screen
    CyberwareScene m_scene;
    QFutureWatcher<QImage> m_frames;
    QImage m_picture;
    bool m_late = false;  // it was time for a frame while one was still being drawn
    int m_trailId = 0;
    bool m_trailShown = false;  // whether the layout has the afterimages' place in it
    QElapsedTimer m_ordered;
    float m_cost = 10;  // how long a frame takes, in ms
    QFutureWatcher<CyberwareScene::Cards> m_cards;
    QPixmap m_classicCard, m_surgeCard, m_trailIcon;
    QString m_cardKey;
    mutable QHash<QString, QPixmap> m_kept;
    QElapsedTimer m_clock;
    QTimer m_timer;
    float m_time = 0;
    float m_dt = 0;
};
