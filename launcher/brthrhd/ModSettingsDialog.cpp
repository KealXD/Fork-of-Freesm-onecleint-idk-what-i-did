// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  Mod Settings
 */

#include "ModSettingsDialog.h"

#include <QAbstractButton>
#include <QColorDialog>
#include <QComboBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QFutureWatcher>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QScrollBar>
#include <QSet>
#include <QShortcut>
#include <QSlider>
#include <QSpinBox>
#include <QTabBar>
#include <QTimer>
#include <QVBoxLayout>
#include <QVariantAnimation>
#include <QtConcurrent/QtConcurrentRun>
#include <cmath>
#include <functional>

#include "BaseInstance.h"
#include "DesktopServices.h"
#include "FileSystem.h"
#include "ModConfigDialog.h"
#include "minecraft/MinecraftInstance.h"
#include "ui/lobby/LobbyUtils.h"

namespace {

QString rgba(const QColor& c)
{
    return QString("rgba(%1,%2,%3,%4)").arg(c.red()).arg(c.green()).arg(c.blue()).arg(c.alpha());
}

/** "renderDistance" / "render_distance" / "render-distance" -> "Render Distance" */
QString prettify(QString key)
{
    if (key.startsWith("key_"))
        key = key.mid(4);
    key.replace(QRegularExpression("([a-z0-9])([A-Z])"), "\\1 \\2");
    key.replace(QRegularExpression("[_\\-.]+"), " ");
    QStringList words = key.simplified().split(' ', Qt::SkipEmptyParts);
    for (auto& w : words)
        w[0] = w[0].toUpper();
    return words.join(' ');
}

QString stripFormatting(QString s)
{
    s.remove(QRegularExpression("§."));
    return s.trimmed();
}

QPixmap avatar(const QString& text, const QColor& color, int size)
{
    QPixmap pm(size * 2, size * 2);
    pm.setDevicePixelRatio(2);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    QColor bg = color;
    bg.setAlpha(70);
    p.setPen(Qt::NoPen);
    p.setBrush(bg);
    p.drawRoundedRect(QRectF(0, 0, size, size), size * 0.28, size * 0.28);
    QFont f = p.font();
    f.setBold(true);
    f.setPixelSize(int(size * 0.5));
    p.setFont(f);
    p.setPen(color.lightness() < 90 ? QColor(Qt::white) : color.lighter(140));
    p.drawText(QRectF(0, 0, size, size), Qt::AlignCenter, text.left(text.size() > 1 && text.at(0).isSurrogate() ? 2 : 1).toUpper());
    return pm;
}

QPixmap roundedIcon(const QImage& img, int size)
{
    QPixmap pm(size * 2, size * 2);
    pm.setDevicePixelRatio(2);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform, img.width() > size * 2);
    QPainterPath clip;
    clip.addRoundedRect(QRectF(0, 0, size, size), size * 0.22, size * 0.22);
    p.setClipPath(clip);
    p.drawImage(QRectF(0, 0, size, size), img);
    return pm;
}

/** iOS style on/off switch. */
class ToggleSwitch : public QAbstractButton {
   public:
    ToggleSwitch(const QColor& accent, const QColor& off, QWidget* parent) : QAbstractButton(parent), m_accent(accent), m_off(off)
    {
        setCheckable(true);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::TabFocus);
        m_anim = new QVariantAnimation(this);
        m_anim->setDuration(140);
        m_anim->setEasingCurve(QEasingCurve::OutCubic);
        connect(m_anim, &QVariantAnimation::valueChanged, this, [this](const QVariant& v) {
            m_pos = v.toReal();
            update();
        });
        connect(this, &QAbstractButton::toggled, this, [this](bool on) {
            m_anim->stop();
            m_anim->setStartValue(m_pos);
            m_anim->setEndValue(on ? 1.0 : 0.0);
            m_anim->start();
        });
    }
    void setInitial(bool on)
    {
        QSignalBlocker b(this);
        setChecked(on);
        m_pos = on ? 1 : 0;
    }
    QSize sizeHint() const override { return { 44, 24 }; }

   protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QRectF r(width() - 42.0, (height() - 22) / 2.0, 40, 22);
        auto mix = [](const QColor& a, const QColor& b, qreal t) {
            return QColor::fromRgbF(a.redF() + (b.redF() - a.redF()) * t, a.greenF() + (b.greenF() - a.greenF()) * t,
                                    a.blueF() + (b.blueF() - a.blueF()) * t, a.alphaF() + (b.alphaF() - a.alphaF()) * t);
        };
        QColor track = mix(m_off, m_accent, m_pos);
        if (!isEnabled())
            track.setAlphaF(track.alphaF() * 0.4);
        p.setPen(Qt::NoPen);
        p.setBrush(track);
        p.drawRoundedRect(r, 11, 11);
        const qreal d = 16;
        const QPointF c(r.left() + 3 + d / 2 + m_pos * (r.width() - 6 - d), r.center().y());
        const bool lightAccent = m_accent.lightness() > 200;
        p.setBrush(lightAccent && m_pos > 0.5 ? QColor("#0b0b0d") : QColor(Qt::white));
        p.drawEllipse(c, d / 2, d / 2);
        if (hasFocus()) {
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(m_accent, 1));
            p.drawRoundedRect(r.adjusted(-2, -2, 2, 2), 13, 13);
        }
    }

   private:
    QColor m_accent, m_off;
    qreal m_pos = 0;
    QVariantAnimation* m_anim = nullptr;
};

// ---------------------------------------------------------------- key binds

QString mcKeyFromEvent(QKeyEvent* e)
{
    const int k = e->key();
    const bool keypad = e->modifiers() & Qt::KeypadModifier;
    auto kb = [](const QString& s) { return QString("key.keyboard.") + s; };
    if (k >= Qt::Key_A && k <= Qt::Key_Z)
        return kb(QChar('a' + (k - Qt::Key_A)));
    if (k >= Qt::Key_0 && k <= Qt::Key_9)
        return kb((keypad ? "keypad." : "") + QString::number(k - Qt::Key_0));
    if (k >= Qt::Key_F1 && k <= Qt::Key_F25)
        return kb("f" + QString::number(k - Qt::Key_F1 + 1));
    const quint32 vk = e->nativeVirtualKey();
    const quint32 sc = e->nativeScanCode();
    Q_UNUSED(vk)
    Q_UNUSED(sc)
    auto right = [&](quint32 x11Right, quint32 winRightScan) {
#ifdef Q_OS_WIN
        return winRightScan ? sc == winRightScan : bool(sc & 0x100) || bool(sc & 0xE000);
#else
        Q_UNUSED(winRightScan)
        return vk == x11Right;
#endif
    };
    switch (k) {
        case Qt::Key_Shift: return kb(right(0xffe2, 0x36) ? "right.shift" : "left.shift");
        case Qt::Key_Control: return kb(right(0xffe4, 0) ? "right.control" : "left.control");
        case Qt::Key_Alt: return kb(right(0xffea, 0) ? "right.alt" : "left.alt");
        case Qt::Key_AltGr: return kb("right.alt");
        case Qt::Key_Meta:
        case Qt::Key_Super_L: return kb("left.win");
        case Qt::Key_Super_R: return kb("right.win");
        case Qt::Key_Space: return kb("space");
        case Qt::Key_Tab:
        case Qt::Key_Backtab: return kb("tab");
        case Qt::Key_CapsLock: return kb("caps.lock");
        case Qt::Key_Return: return kb("enter");
        case Qt::Key_Enter: return kb("keypad.enter");
        case Qt::Key_Backspace: return kb("backspace");
        case Qt::Key_Insert: return kb(keypad ? "keypad.0" : "insert");
        case Qt::Key_Delete: return kb(keypad ? "keypad.decimal" : "delete");
        case Qt::Key_Home: return kb("home");
        case Qt::Key_End: return kb("end");
        case Qt::Key_PageUp: return kb("page.up");
        case Qt::Key_PageDown: return kb("page.down");
        case Qt::Key_Up: return kb("up");
        case Qt::Key_Down: return kb("down");
        case Qt::Key_Left: return kb("left");
        case Qt::Key_Right: return kb("right");
        case Qt::Key_QuoteLeft: return kb("grave.accent");
        case Qt::Key_Minus: return kb(keypad ? "keypad.subtract" : "minus");
        case Qt::Key_Equal: return kb(keypad ? "keypad.equal" : "equal");
        case Qt::Key_Plus: return keypad ? kb("keypad.add") : QString();
        case Qt::Key_Asterisk: return keypad ? kb("keypad.multiply") : QString();
        case Qt::Key_BracketLeft: return kb("left.bracket");
        case Qt::Key_BracketRight: return kb("right.bracket");
        case Qt::Key_Backslash: return kb("backslash");
        case Qt::Key_Semicolon: return kb("semicolon");
        case Qt::Key_Apostrophe: return kb("apostrophe");
        case Qt::Key_Comma: return kb("comma");
        case Qt::Key_Period: return kb(keypad ? "keypad.decimal" : "period");
        case Qt::Key_Slash: return kb(keypad ? "keypad.divide" : "slash");
        case Qt::Key_NumLock: return kb("num.lock");
        case Qt::Key_ScrollLock: return kb("scroll.lock");
        case Qt::Key_Print: return kb("print.screen");
        case Qt::Key_Pause: return kb("pause");
        case Qt::Key_Menu: return kb("menu");
        default: return {};
    }
}

QString mcMouse(Qt::MouseButton b)
{
    switch (b) {
        case Qt::LeftButton: return "key.mouse.left";
        case Qt::RightButton: return "key.mouse.right";
        case Qt::MiddleButton: return "key.mouse.middle";
        default: {
            int n = 1;
            for (quint32 v = b; v > 1; v >>= 1)
                ++n;
            return "key.mouse." + QString::number(n);
        }
    }
}

QString keyDisplay(const QString& value)
{
    // Forge appends ":MODIFIER"
    QString key = value.section(':', 0, 0);
    const QString modifier = value.section(':', 1);
    QString text;
    bool ok = false;
    key.toInt(&ok);
    if (ok)
        text = QObject::tr("Code %1").arg(key);
    else if (key == "key.keyboard.unknown" || key.isEmpty())
        return QObject::tr("Not bound");
    else if (key.startsWith("key.mouse.")) {
        const QString b = key.mid(10);
        static const QHash<QString, QString> names{ { "left", "Left Click" }, { "right", "Right Click" }, { "middle", "Middle Click" } };
        text = names.value(b, "Mouse " + b);
    } else {
        const QString k = key.startsWith("key.keyboard.") ? key.mid(13) : key;
        static const QHash<QString, QString> symbols{
            { "grave.accent", "`" }, { "minus", "-" },     { "equal", "=" },      { "left.bracket", "[" }, { "right.bracket", "]" },
            { "backslash", "\\" },   { "semicolon", ";" }, { "apostrophe", "'" }, { "comma", "," },        { "period", "." },
            { "slash", "/" },        { "left.win", "Left Super" }, { "right.win", "Right Super" },
        };
        if (symbols.contains(k))
            text = symbols.value(k);
        else if (k.size() == 1 || QRegularExpression("^f\\d+$").match(k).hasMatch())
            text = k.toUpper();
        else
            text = prettify(k);
    }
    if (!modifier.isEmpty() && modifier != "NONE")
        text = prettify(modifier.toLower()) + " + " + text;
    return text;
}

class KeyButton : public QPushButton {
   public:
    std::function<void(const QString&)> onBound;

    explicit KeyButton(QWidget* parent) : QPushButton(parent)
    {
        setProperty("keyBind", true);
        setFocusPolicy(Qt::StrongFocus);
        connect(this, &QPushButton::clicked, this, [this] {
            if (!m_capturing)
                begin();
        });
    }
    void setValue(const QString& v)
    {
        m_value = v;
        setText(keyDisplay(v));
    }

   protected:
    bool event(QEvent* e) override
    {
        if (m_capturing && e->type() == QEvent::KeyPress) {
            keyPressEvent(static_cast<QKeyEvent*>(e));
            return true;
        }
        return QPushButton::event(e);
    }
    void keyPressEvent(QKeyEvent* e) override
    {
        if (!m_capturing)
            return QPushButton::keyPressEvent(e);
        if (e->key() == Qt::Key_Escape)
            return finish("key.keyboard.unknown");
        const QString k = mcKeyFromEvent(e);
        if (!k.isEmpty())
            finish(k);
    }
    void mousePressEvent(QMouseEvent* e) override
    {
        if (!m_capturing)
            return QPushButton::mousePressEvent(e);
        finish(mcMouse(e->button()));
    }
    void mouseReleaseEvent(QMouseEvent* e) override
    {
        if (!m_capturing)
            QPushButton::mouseReleaseEvent(e);
    }
    void focusOutEvent(QFocusEvent* e) override
    {
        if (m_capturing)
            finish({});
        QPushButton::focusOutEvent(e);
    }

   private:
    void begin()
    {
        m_capturing = true;
        setText(QObject::tr("> press a key <"));
        setFocus();
        grabKeyboard();
        grabMouse();
    }
    void finish(const QString& key)
    {
        releaseKeyboard();
        releaseMouse();
        m_capturing = false;
        if (key.isNull()) {
            setText(keyDisplay(m_value));
            return;
        }
        // keep a Forge modifier suffix
        const QString suffix = m_value.contains(':') ? ":" + m_value.section(':', 1) : QString();
        setValue(key + suffix);
        if (onBound)
            onBound(m_value);
    }

    QString m_value;
    bool m_capturing = false;
};

struct VanillaBind {
    const char* id;
    const char* name;
    const char* category;
    const char* def;
};

const VanillaBind kVanillaBinds[] = {
    { "key.forward", "Walk Forwards", "Movement", "key.keyboard.w" },
    { "key.left", "Strafe Left", "Movement", "key.keyboard.a" },
    { "key.back", "Walk Backwards", "Movement", "key.keyboard.s" },
    { "key.right", "Strafe Right", "Movement", "key.keyboard.d" },
    { "key.jump", "Jump", "Movement", "key.keyboard.space" },
    { "key.sneak", "Sneak", "Movement", "key.keyboard.left.shift" },
    { "key.sprint", "Sprint", "Movement", "key.keyboard.left.control" },
    { "key.attack", "Attack/Destroy", "Gameplay", "key.mouse.left" },
    { "key.use", "Use Item/Place Block", "Gameplay", "key.mouse.right" },
    { "key.pickItem", "Pick Block", "Gameplay", "key.mouse.middle" },
    { "key.drop", "Drop Selected Item", "Inventory", "key.keyboard.q" },
    { "key.inventory", "Open/Close Inventory", "Inventory", "key.keyboard.e" },
    { "key.swapOffhand", "Swap Item With Offhand", "Inventory", "key.keyboard.f" },
    { "key.hotbar.1", "Hotbar Slot 1", "Inventory", "key.keyboard.1" },
    { "key.hotbar.2", "Hotbar Slot 2", "Inventory", "key.keyboard.2" },
    { "key.hotbar.3", "Hotbar Slot 3", "Inventory", "key.keyboard.3" },
    { "key.hotbar.4", "Hotbar Slot 4", "Inventory", "key.keyboard.4" },
    { "key.hotbar.5", "Hotbar Slot 5", "Inventory", "key.keyboard.5" },
    { "key.hotbar.6", "Hotbar Slot 6", "Inventory", "key.keyboard.6" },
    { "key.hotbar.7", "Hotbar Slot 7", "Inventory", "key.keyboard.7" },
    { "key.hotbar.8", "Hotbar Slot 8", "Inventory", "key.keyboard.8" },
    { "key.hotbar.9", "Hotbar Slot 9", "Inventory", "key.keyboard.9" },
    { "key.chat", "Open Chat", "Multiplayer", "key.keyboard.t" },
    { "key.command", "Open Command", "Multiplayer", "key.keyboard.slash" },
    { "key.playerlist", "List Players", "Multiplayer", "key.keyboard.tab" },
    { "key.socialInteractions", "Social Interactions Screen", "Multiplayer", "key.keyboard.p" },
    { "key.screenshot", "Take Screenshot", "Miscellaneous", "key.keyboard.f2" },
    { "key.togglePerspective", "Toggle Perspective", "Miscellaneous", "key.keyboard.f5" },
    { "key.smoothCamera", "Toggle Cinematic Camera", "Miscellaneous", "key.keyboard.unknown" },
    { "key.fullscreen", "Toggle Fullscreen", "Miscellaneous", "key.keyboard.f11" },
    { "key.spectatorOutlines", "Highlight Players (Spectators)", "Miscellaneous", "key.keyboard.unknown" },
    { "key.advancements", "Advancements", "Miscellaneous", "key.keyboard.l" },
    { "key.quickActions", "Quick Actions", "Miscellaneous", "key.keyboard.g" },
    { "key.saveToolbarActivator", "Save Hotbar Activator", "Creative Mode", "key.keyboard.c" },
    { "key.loadToolbarActivator", "Load Hotbar Activator", "Creative Mode", "key.keyboard.x" },
};

// ---------------------------------------------------------------- game options

struct OptionSpec {
    enum Kind { Toggle, Slider, Combo };
    const char* key;
    const char* label;
    const char* tip;
    Kind kind;
    int min = 0, max = 0;
    double mul = 1, add = 0;  // shown = stored * mul + add
    const char* suffix = "";
    int specialAt = INT_MIN;
    const char* specialText = "";
    QStringList values = {};
    QStringList labels = {};
    int step = 1;
};

const QList<OptionSpec>& videoSpecs()
{
    static const QList<OptionSpec> specs{
        { "renderDistance", "Render Distance", "How far away chunks are drawn. The biggest FPS cost there is.", OptionSpec::Slider, 2, 32, 1, 0, " chunks" },
        { "simulationDistance", "Simulation Distance", "How far away entities and crops keep ticking.", OptionSpec::Slider, 5, 32, 1, 0, " chunks" },
        { "maxFps", "Max Framerate", "Capping the framerate keeps your CPU free for the network and the server tick.", OptionSpec::Slider, 10, 260,
          1, 0, " fps", 260, "Unlimited", {}, {}, 10 },
        { "enableVsync", "VSync", "Syncs frames to your monitor. Can add input lag.", OptionSpec::Toggle },
        { "graphicsMode", "Graphics", "Fabulous costs a lot of GPU time.", OptionSpec::Combo, 0, 0, 1, 0, "", INT_MIN, "", { "0", "1", "2" },
          { "Fast", "Fancy", "Fabulous!" } },
        { "fancyGraphics", "Fancy Graphics", "", OptionSpec::Toggle },
        { "ao", "Smooth Lighting", "", OptionSpec::Toggle },
        { "ao", "Smooth Lighting", "", OptionSpec::Combo, 0, 0, 1, 0, "", INT_MIN, "", { "0", "1", "2" }, { "Off", "Minimum", "Maximum" } },
        { "renderClouds", "Clouds", "", OptionSpec::Combo, 0, 0, 1, 0, "", INT_MIN, "", { "true", "fast", "false" }, { "Fancy", "Fast", "Off" } },
        { "particles", "Particles", "", OptionSpec::Combo, 0, 0, 1, 0, "", INT_MIN, "", { "0", "1", "2" }, { "All", "Decreased", "Minimal" } },
        { "prioritizeChunkUpdates", "Chunk Builder", "", OptionSpec::Combo, 0, 0, 1, 0, "", INT_MIN, "", { "0", "1", "2" },
          { "Threaded", "Semi Blocking", "Fully Blocking" } },
        { "entityShadows", "Entity Shadows", "", OptionSpec::Toggle },
        { "biomeBlendRadius", "Biome Blend", "Higher values smooth biome colours but cost chunk build time.", OptionSpec::Slider, 0, 7, 1, 0,
          "", 0, "Off" },
        { "mipmapLevels", "Mipmap Levels", "", OptionSpec::Slider, 0, 4 },
        { "entityDistanceScaling", "Entity Distance", "", OptionSpec::Slider, 50, 500, 100, 0, "%", INT_MIN, "", {}, {}, 25 },
        { "fov", "Field of View", "", OptionSpec::Slider, 30, 110, 40, 70, "", 70, "Normal" },
        { "gamma", "Brightness", "", OptionSpec::Slider, 0, 100, 100, 0, "%" },
        { "guiScale", "GUI Scale", "", OptionSpec::Slider, 0, 6, 1, 0, "", 0, "Auto" },
        { "fullscreen", "Fullscreen", "", OptionSpec::Toggle },
        { "bobView", "View Bobbing", "", OptionSpec::Toggle },
        { "fovEffectScale", "FOV Effects", "", OptionSpec::Slider, 0, 100, 100, 0, "%" },
        { "screenEffectScale", "Distortion Effects", "", OptionSpec::Slider, 0, 100, 100, 0, "%" },
        { "darknessEffectScale", "Darkness Pulsing", "", OptionSpec::Slider, 0, 100, 100, 0, "%" },
        { "menuBackgroundBlurriness", "Menu Background Blur", "", OptionSpec::Slider, 0, 10 },
        { "inactivityFpsLimit", "Reduce FPS When", "Lowers the framerate while you're away, which saves power and CPU.", OptionSpec::Combo, 0, 0, 1,
          0, "", INT_MIN, "", { "afk", "minimized" }, { "AFK", "Minimized" } },
    };
    return specs;
}

const QList<OptionSpec>& mouseSpecs()
{
    static const QList<OptionSpec> specs{
        { "mouseSensitivity", "Sensitivity", "", OptionSpec::Slider, 0, 200, 200, 0, "%", 0, "*yawn*" },
        { "invertYMouse", "Invert Mouse", "", OptionSpec::Toggle },
        { "rawMouseInput", "Raw Input", "", OptionSpec::Toggle },
        { "discrete_mouse_scroll", "Discrete Scrolling", "", OptionSpec::Toggle },
        { "autoJump", "Auto-Jump", "", OptionSpec::Toggle },
        { "toggleCrouch", "Sneak: Toggle", "On: press once to sneak. Off: hold.", OptionSpec::Toggle },
        { "toggleSprint", "Sprint: Toggle", "On: press once to sprint. Off: hold.", OptionSpec::Toggle },
    };
    return specs;
}

const QList<OptionSpec>& soundSpecs()
{
    static const QList<OptionSpec> specs{
        { "soundCategory_master", "Master Volume", "", OptionSpec::Slider, 0, 100, 100, 0, "%", 0, "Off" },
        { "soundCategory_music", "Music", "", OptionSpec::Slider, 0, 100, 100, 0, "%", 0, "Off" },
        { "soundCategory_record", "Jukebox/Note Blocks", "", OptionSpec::Slider, 0, 100, 100, 0, "%", 0, "Off" },
        { "soundCategory_weather", "Weather", "", OptionSpec::Slider, 0, 100, 100, 0, "%", 0, "Off" },
        { "soundCategory_block", "Blocks", "", OptionSpec::Slider, 0, 100, 100, 0, "%", 0, "Off" },
        { "soundCategory_hostile", "Hostile Creatures", "", OptionSpec::Slider, 0, 100, 100, 0, "%", 0, "Off" },
        { "soundCategory_neutral", "Friendly Creatures", "", OptionSpec::Slider, 0, 100, 100, 0, "%", 0, "Off" },
        { "soundCategory_player", "Players", "", OptionSpec::Slider, 0, 100, 100, 0, "%", 0, "Off" },
        { "soundCategory_ambient", "Ambient/Environment", "", OptionSpec::Slider, 0, 100, 100, 0, "%", 0, "Off" },
        { "soundCategory_voice", "Voice/Speech", "", OptionSpec::Slider, 0, 100, 100, 0, "%", 0, "Off" },
        { "showSubtitles", "Show Subtitles", "", OptionSpec::Toggle },
        { "directionalAudio", "Directional Audio", "", OptionSpec::Toggle },
    };
    return specs;
}

QString numberText(double v)
{
    QString s = QString::number(v, 'g', 12);
    if (!s.contains('.') && !s.contains('e') && !s.contains("inf") && !s.contains("nan"))
        s += ".0";
    return s;
}

int decimalsOf(const QString& v)
{
    const int dot = v.indexOf('.');
    if (dot < 0)
        return 2;
    int n = 0;
    for (int i = dot + 1; i < v.size() && v[i].isDigit(); ++i)
        ++n;
    return qBound(2, n, 6);
}

/** First path component of a config file, reduced to letters/digits, with -client / -common style suffixes removed. */
QStringList configStems(const QString& relToConfig)
{
    const QStringList parts = relToConfig.split('/', Qt::SkipEmptyParts);
    auto strip = [](QString s) {
        static const QStringList suffixes{ "client", "common", "server", "config", "options", "settings", "general" };
        for (int pass = 0; pass < 2; ++pass)
            for (const auto& suf : suffixes)
                if (s.size() > suf.size() + 2 && s.endsWith(suf))
                    s.chop(suf.size());
        return s;
    };
    QStringList out;
    const QString file = QFileInfo(parts.last()).completeBaseName().section('.', 0, 0);
    if (parts.size() > 1)
        out << strip(ModScanner::normalize(parts.first() + file)) << strip(ModScanner::normalize(parts.first()));
    else
        out << strip(ModScanner::normalize(file));
    return out;
}

}  // namespace

// ================================================================== dialog

ModSettingsDialog::ModSettingsDialog(BaseInstance* instance, const LobbyStyle& style, QWidget* parent)
    : QDialog(parent), m_instance(instance), m_style(style)
{
    setWindowTitle(tr("Mod Settings — %1").arg(instance ? instance->name() : QString()));
    resize(1120, 740);
    LobbyUtils::applyStyle(this, style);
    const QString bg = style.platinum ? "#060607" : style.tungsten ? "#0a1430" : (style.dark ? "#14121e" : "#f3f2f8");
    const QString accent = style.accent.name();
    const QString onAccent = style.accent.lightness() > 170 ? "#0b0b0d" : "#ffffff";
    setStyleSheet(styleSheet() + QString(R"(
#lobbyRoot { background: %1; }
#lobbyRoot QWidget#modPage { background: transparent; }
#lobbyRoot QSpinBox, #lobbyRoot QDoubleSpinBox { background: %2; border: 1px solid %3; border-radius: 8px; padding: 4px 6px; color: %4; }
#lobbyRoot QSpinBox:focus, #lobbyRoot QDoubleSpinBox:focus { border-color: %5; }
#lobbyRoot QSlider::groove:horizontal { height: 4px; background: %3; border-radius: 2px; }
#lobbyRoot QSlider::sub-page:horizontal { background: %5; border-radius: 2px; }
#lobbyRoot QSlider::handle:horizontal { background: #ffffff; border: 2px solid %5; width: 12px; height: 12px; margin: -6px 0; border-radius: 8px; }
#lobbyRoot QSlider::handle:horizontal:disabled { border-color: %3; }
#lobbyRoot QTabBar::tab { background: transparent; color: %6; padding: 7px 14px; border: none; border-bottom: 2px solid transparent; font-weight: 700; }
#lobbyRoot QTabBar::tab:selected { color: %4; border-bottom: 2px solid %5; }
#lobbyRoot QTabBar::tab:hover { color: %4; }
#lobbyRoot QListWidget#modSidebar::item { padding: 6px 8px; margin: 1px 0; }
#lobbyRoot QListWidget#modSidebar::item:selected { background: %5; color: %7; }
#lobbyRoot QPushButton[keyBind="true"] { min-width: 150px; font-weight: 700; }
#lobbyRoot QPushButton[keyConflict="true"] { color: #ff6b6b; border-color: #ff6b6b; }
#lobbyRoot QLabel[lobbyRole="setting"] { font-weight: 600; }
#lobbyRoot QLabel[lobbyRole="hint"] { color: %6; font-size: %8px; }
#lobbyRoot QFrame[settingRow="true"] { background: transparent; border: none; border-top: 1px solid %3; }
)")
                                         .arg(bg, rgba(style.input()), rgba(style.border()), style.text().name(), accent,
                                              rgba(style.mutedText()), onAccent)
                                         .arg(style.px(11)));

    m_gameRoot = instance ? instance->instanceRoot() : QString();
    if (auto mc = dynamic_cast<MinecraftInstance*>(instance)) {
        m_gameRoot = mc->gameRoot();
        m_modsRoot = mc->modsRoot();
    }

    auto root = new QVBoxLayout(this);
    root->setContentsMargins(20, 16, 20, 14);
    root->setSpacing(10);

    auto top = new QHBoxLayout();
    auto titles = new QVBoxLayout();
    titles->setSpacing(0);
    titles->addWidget(LobbyUtils::label(tr("MOD SETTINGS"), "title", this));
    titles->addWidget(LobbyUtils::label(instance ? instance->name() : tr("No instance"), "muted", this));
    top->addLayout(titles, 1);
    m_search = new QLineEdit(this);
    m_search->setPlaceholderText(tr("Search mods and settings…"));
    m_search->setClearButtonEnabled(true);
    m_search->setMinimumWidth(320);
    top->addWidget(m_search);
    root->addLayout(top);

    auto body = new QHBoxLayout();
    body->setSpacing(12);
    auto sideCard = LobbyUtils::card(this);
    auto sl = new QVBoxLayout(sideCard);
    sl->setContentsMargins(8, 8, 8, 8);
    m_sidebar = new QListWidget(sideCard);
    m_sidebar->setObjectName("modSidebar");
    m_sidebar->setIconSize(QSize(24, 24));
    m_sidebar->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_sidebar->setFocusPolicy(Qt::NoFocus);
    sl->addWidget(m_sidebar);
    sideCard->setFixedWidth(270);
    body->addWidget(sideCard);

    m_scroll = new QScrollArea(this);
    m_scroll->setWidgetResizable(true);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_scroll->viewport()->setAutoFillBackground(false);
    body->addWidget(m_scroll, 1);
    root->addLayout(body, 1);

    auto footer = new QHBoxLayout();
    m_status = LobbyUtils::label(QString(), "muted", this);
    m_revert = LobbyUtils::button(tr("Revert"), this);
    m_save = LobbyUtils::button(tr("Save  (Ctrl+S)"), this, "lobbyAccent");
    auto close = LobbyUtils::button(tr("Close"), this);
    footer->addWidget(m_status, 1);
    footer->addWidget(m_revert);
    footer->addWidget(m_save);
    footer->addWidget(close);
    root->addLayout(footer);

    auto searchTimer = new QTimer(this);
    searchTimer->setSingleShot(true);
    searchTimer->setInterval(220);
    connect(m_search, &QLineEdit::textChanged, this, [this, searchTimer] {
        applyFilter();
        searchTimer->start();
    });
    connect(searchTimer, &QTimer::timeout, this, &ModSettingsDialog::refreshPage);
    connect(m_sidebar, &QListWidget::currentRowChanged, this, [this](int row) {
        auto item = m_sidebar->item(row);
        if (!item)
            return;
        bool ok = false;
        const int page = item->data(Qt::UserRole).toInt(&ok);
        if (ok && page != m_current)
            showPage(page);
    });
    connect(m_save, &QPushButton::clicked, this, &ModSettingsDialog::saveAll);
    connect(m_revert, &QPushButton::clicked, this, &ModSettingsDialog::revertAll);
    connect(close, &QPushButton::clicked, this, &ModSettingsDialog::reject);
    new QShortcut(QKeySequence::Save, this, [this] { saveAll(); });
    new QShortcut(QKeySequence::Find, this, [this] { m_search->setFocus(); });

    loadDocuments();
    buildPages();
    rebuildSidebar();
    showPage(0);
    changed();
    startScan();
}

ModSettingsDialog::~ModSettingsDialog() = default;

void ModSettingsDialog::loadDocuments()
{
    m_docs.clear();
    m_configFiles.clear();
    if (m_gameRoot.isEmpty())
        return;
    const QString cfg = FS::PathCombine(m_gameRoot, "config");
    for (const auto& rel : ModConfigDialog::findConfigFiles(cfg)) {
        if (rel.endsWith(".bak") || !ConfigDocument::isSupported(rel))
            continue;
        m_configFiles << "config/" + rel;
    }
}

ConfigDocument* ModSettingsDialog::document(const QString& relative)
{
    auto it = m_docs.find(relative);
    if (it != m_docs.end())
        return it->second.get();
    const QString path = FS::PathCombine(m_gameRoot, relative);
    if (m_gameRoot.isEmpty() || !QFileInfo::exists(path))
        return nullptr;
    auto doc = std::make_unique<ConfigDocument>();
    if (!doc->load(path))
        return nullptr;
    auto* raw = doc.get();
    m_docs.emplace(relative, std::move(doc));
    return raw;
}

void ModSettingsDialog::startScan()
{
    if (m_modsRoot.isEmpty()) {
        m_scanning = false;
        return;
    }
    auto watcher = new QFutureWatcher<QList<ModInfo>>(this);
    connect(watcher, &QFutureWatcher<QList<ModInfo>>::finished, this, [this, watcher] {
        scanFinished(watcher->result());
        watcher->deleteLater();
    });
    const QString dir = m_modsRoot;
    watcher->setFuture(QtConcurrent::run([dir] { return ModScanner::scan(dir, true); }));
}

void ModSettingsDialog::scanFinished(const QList<ModInfo>& mods)
{
    m_scanning = false;
    m_mods = mods;
    std::sort(m_mods.begin(), m_mods.end(), [](const ModInfo& a, const ModInfo& b) { return a.name.compare(b.name, Qt::CaseInsensitive) < 0; });
    // labels and descriptions from the mods' config screen translations
    m_modLabels.clear();
    static const QStringList descWords{ "tooltip", "desc", "description", "comment", "info" };
    for (const auto& mod : m_mods) {
        QHash<QString, QString> labels;
        for (auto it = mod.lang.begin(); it != mod.lang.end(); ++it) {
            if (it.key().startsWith("key.") || it.key().startsWith("category."))
                continue;
            QStringList parts = it.key().split('.');
            QString last = parts.last();
            const QString lastLow = last.toLower().remove('@').remove(QRegularExpression("\\[\\d+\\]"));
            if (parts.size() > 1 && descWords.contains(lastLow)) {
                const QString k = ModScanner::normalize(parts.at(parts.size() - 2)) + "#desc";
                labels[k] = (labels.value(k).isEmpty() ? QString() : labels.value(k) + " ") + stripFormatting(it.value());
            } else {
                labels.insert(ModScanner::normalize(last), stripFormatting(it.value()));
            }
        }
        m_modLabels << labels;
    }
    const QString current = m_current >= 0 && m_current < m_pages.size() ? m_pages[m_current].title : QString();
    const auto kind = m_current >= 0 && m_current < m_pages.size() ? m_pages[m_current].kind : Page::Kind::Video;
    buildPages();
    rebuildSidebar();
    int target = 0;
    for (int i = 0; i < m_pages.size(); ++i)
        if (m_pages[i].kind == kind && m_pages[i].title == current)
            target = i;
    m_current = -1;
    showPage(target, m_currentTab);
}

void ModSettingsDialog::buildPages()
{
    m_pages.clear();
    QStringList optionKeys;
    if (auto opts = options())
        for (const auto& e : opts->entries())
            optionKeys << e.key;

    auto specText = [](const QList<OptionSpec>& specs) {
        QString s;
        for (const auto& spec : specs)
            s += QString(spec.label) + ' ' + spec.key + ' ';
        return s.toLower();
    };
    m_pages << Page{ Page::Kind::Video, tr("Video & Graphics"), -1, { "options.txt" }, specText(videoSpecs()) + "video graphics fps" };
    QString bindText = specText(mouseSpecs()) + "controls keybinds key binds ";
    for (const auto& b : kVanillaBinds)
        bindText += QString(b.name).toLower() + ' ';
    for (const auto& k : optionKeys)
        if (k.startsWith("key_"))
            bindText += k.toLower() + ' ' + keyName(k.mid(4)).toLower() + ' ';
    m_pages << Page{ Page::Kind::Controls, tr("Controls & Keybinds"), -1, { "options.txt" }, bindText };
    m_pages << Page{ Page::Kind::Sound, tr("Music & Sounds"), -1, { "options.txt" }, specText(soundSpecs()) + "sound audio volume" };

    // match config files to mods
    QHash<int, QStringList> modFiles;
    QStringList other;
    for (const auto& rel : m_configFiles) {
        const QStringList stems = configStems(rel.mid(7));
        int best = -1, bestScore = 0;
        for (int i = 0; i < m_mods.size(); ++i) {
            const QStringList cands{ ModScanner::normalize(m_mods[i].id), ModScanner::normalize(m_mods[i].name) };
            for (int s = 0; s < stems.size(); ++s) {
                const QString& stem = stems[s];
                for (const auto& cand : cands) {
                    if (cand.isEmpty() || stem.isEmpty())
                        continue;
                    int score = 0;
                    if (stem == cand)
                        score = 1000 + cand.size();
                    else if (cand.size() >= 4 && stem.startsWith(cand))
                        score = 500 + cand.size();
                    else if (stem.size() >= 5 && cand.startsWith(stem))
                        score = 400 + stem.size();
                    score -= s * 50;  // prefer the folder+file match over the folder alone
                    if (score > bestScore) {
                        bestScore = score;
                        best = i;
                    }
                }
            }
        }
        if (best >= 0)
            modFiles[best] << rel;
        else
            other << rel;
    }

    for (int i = 0; i < m_mods.size(); ++i) {
        const auto& mod = m_mods[i];
        QString hay = (mod.name + ' ' + mod.id + ' ').toLower();
        for (const auto& f : modFiles.value(i)) {
            hay += f.toLower() + ' ';
            if (auto d = document(f))
                for (const auto& e : d->entries())
                    hay += e.key.toLower() + ' ';
        }
        for (const auto& l : m_modLabels.value(i))
            hay += l.toLower() + ' ';
        m_pages << Page{ Page::Kind::Mod, mod.name, i, modFiles.value(i), hay };
    }

    // files no installed mod claims, grouped by their folder / name
    QMap<QString, QStringList> groups;
    for (const auto& rel : other) {
        const QString inner = rel.mid(7);
        const QString group = inner.contains('/') ? inner.section('/', 0, 0) : QFileInfo(inner).completeBaseName();
        groups[group] << rel;
    }
    for (auto it = groups.begin(); it != groups.end(); ++it) {
        QString hay = it.key().toLower() + ' ';
        for (const auto& f : it.value()) {
            hay += f.toLower() + ' ';
            if (auto d = document(f))
                for (const auto& e : d->entries())
                    hay += e.key.toLower() + ' ';
        }
        m_pages << Page{ Page::Kind::Files, prettify(it.key()), -1, it.value(), hay };
    }
    if (!optionKeys.isEmpty()) {
        QString hay = "options.txt all game options ";
        for (const auto& k : optionKeys)
            hay += k.toLower() + ' ';
        m_pages << Page{ Page::Kind::Files, tr("All game options"), -1, { "options.txt" }, hay };
    }
}

void ModSettingsDialog::rebuildSidebar()
{
    QSignalBlocker block(m_sidebar);
    m_sidebar->clear();
    const QColor accent = m_style.accent.lightness() > 200 ? QColor("#8b95a7") : m_style.accent;
    auto header = [this](const QString& text) {
        auto item = new QListWidgetItem(text, m_sidebar);
        item->setFlags(Qt::NoItemFlags);
        QFont f = m_sidebar->font();
        f.setBold(true);
        f.setPointSizeF(f.pointSizeF() * 0.85);
        f.setLetterSpacing(QFont::AbsoluteSpacing, 1.2);
        item->setFont(f);
        item->setForeground(m_style.mutedText());
        item->setData(Qt::UserRole + 1, "header");
        item->setSizeHint(QSize(0, 30));
    };
    auto entry = [&](int page, const QIcon& icon, bool dim) {
        auto item = new QListWidgetItem(icon, m_pages[page].title, m_sidebar);
        item->setData(Qt::UserRole, page);
        if (dim) {
            QColor c = m_style.mutedText();
            item->setForeground(c);
        }
        if (page == m_current)
            m_sidebar->setCurrentItem(item);
    };

    header(tr("GAME"));
    const char* glyphs[] = { "▣", "⌨", "♪" };
    for (int i = 0; i < m_pages.size(); ++i)
        if (m_pages[i].kind == Page::Kind::Video || m_pages[i].kind == Page::Kind::Controls || m_pages[i].kind == Page::Kind::Sound)
            entry(i, QIcon(avatar(glyphs[int(m_pages[i].kind)], accent, 24)), false);

    header(m_scanning ? tr("MODS  •  scanning…") : tr("MODS  (%1)").arg(m_mods.size()));
    bool anyMod = false;
    // mods with settings first
    for (int pass = 0; pass < 2; ++pass)
        for (int i = 0; i < m_pages.size(); ++i) {
            const auto& p = m_pages[i];
            if (p.kind != Page::Kind::Mod || p.files.isEmpty() != bool(pass))
                continue;
            const auto& mod = m_mods[p.mod];
            const QIcon icon(mod.icon.isNull() ? avatar(mod.name, accent, 24) : roundedIcon(mod.icon, 24));
            entry(i, icon, p.files.isEmpty() || !mod.enabled);
            anyMod = true;
        }
    if (!anyMod && !m_scanning) {
        auto item = new QListWidgetItem(m_modsRoot.isEmpty() ? tr("Not a Minecraft instance") : tr("No mods installed"), m_sidebar);
        item->setFlags(Qt::NoItemFlags);
        item->setForeground(m_style.mutedText());
    }

    bool otherHeader = false;
    for (int i = 0; i < m_pages.size(); ++i) {
        if (m_pages[i].kind != Page::Kind::Files)
            continue;
        if (!otherHeader) {
            header(tr("OTHER CONFIGS"));
            otherHeader = true;
        }
        entry(i, QIcon(avatar(m_pages[i].title, m_style.mutedText(), 24)), false);
    }
    applyFilter();
}

void ModSettingsDialog::applyFilter()
{
    const QString needle = m_search->text().trimmed().toLower();
    int lastHeader = -1;
    bool headerHasVisible = false;
    auto closeHeader = [&] {
        if (lastHeader >= 0)
            m_sidebar->item(lastHeader)->setHidden(!headerHasVisible && !needle.isEmpty());
    };
    for (int r = 0; r < m_sidebar->count(); ++r) {
        auto item = m_sidebar->item(r);
        if (item->data(Qt::UserRole + 1).toString() == "header") {
            closeHeader();
            lastHeader = r;
            headerHasVisible = false;
            continue;
        }
        bool ok = false;
        const int page = item->data(Qt::UserRole).toInt(&ok);
        bool show = true;
        if (ok && !needle.isEmpty())
            show = m_pages[page].title.toLower().contains(needle) || m_pages[page].haystack.contains(needle);
        item->setHidden(!show);
        headerHasVisible |= show;
    }
    closeHeader();
    // jump to the first match when the open page no longer matches
    auto cur = m_sidebar->currentItem();
    if (!needle.isEmpty() && (!cur || cur->isHidden()))
        for (int r = 0; r < m_sidebar->count(); ++r) {
            auto item = m_sidebar->item(r);
            if (!item->isHidden() && (item->flags() & Qt::ItemIsSelectable)) {
                m_sidebar->setCurrentItem(item);
                break;
            }
        }
}

void ModSettingsDialog::refreshPage()
{
    if (m_current < 0)
        return;
    const int scroll = m_scroll->verticalScrollBar()->value();
    const int page = m_current;
    m_current = -1;
    showPage(page, m_currentTab);
    QTimer::singleShot(0, this, [this, scroll] { m_scroll->verticalScrollBar()->setValue(scroll); });
}

void ModSettingsDialog::showPage(int index, int fileTab)
{
    if (index < 0 || index >= m_pages.size())
        return;
    m_current = index;
    m_currentTab = qBound(0, fileTab, qMax(0, m_pages[index].files.size() - 1));
    {
        QSignalBlocker block(m_sidebar);
        for (int r = 0; r < m_sidebar->count(); ++r) {
            bool ok = false;
            if (m_sidebar->item(r)->data(Qt::UserRole).toInt(&ok) == index && ok)
                m_sidebar->setCurrentRow(r);
        }
    }

    if (auto old = m_scroll->takeWidget())
        old->deleteLater();
    auto content = new QWidget();
    content->setObjectName("modPage");
    auto layout = new QVBoxLayout(content);
    layout->setContentsMargins(4, 0, 10, 10);
    layout->setSpacing(12);
    const Page& page = m_pages[index];
    buildHeader(layout, page);
    switch (page.kind) {
        case Page::Kind::Video: buildVideoPage(layout); break;
        case Page::Kind::Sound: buildSoundPage(layout); break;
        case Page::Kind::Controls: buildControlsPage(layout); break;
        case Page::Kind::Mod:
        case Page::Kind::Files:
            if (page.files.isEmpty()) {
                auto card = LobbyUtils::card(content);
                auto cl = new QVBoxLayout(card);
                cl->setContentsMargins(18, 16, 18, 16);
                auto l = LobbyUtils::label(
                    tr("No settings file for this mod yet.\n\nSome mods only write their config the first time the game starts with "
                       "them, and some have no settings at all. Launch the instance once, then come back."),
                    "muted", card);
                l->setWordWrap(true);
                cl->addWidget(l);
                layout->addWidget(card);
            } else {
                if (page.files.size() > 1) {
                    auto tabs = new QTabBar(content);
                    tabs->setDrawBase(false);
                    tabs->setExpanding(false);
                    for (const auto& f : page.files)
                        tabs->addTab(QFileInfo(f).fileName());
                    tabs->setCurrentIndex(m_currentTab);
                    connect(tabs, &QTabBar::currentChanged, this, [this](int t) {
                        const int p = m_current;
                        QTimer::singleShot(0, this, [this, p, t] {
                            m_current = -1;
                            showPage(p, t);
                        });
                    });
                    layout->addWidget(tabs);
                }
                buildFilePage(layout, page.files.value(m_currentTab), page.mod);
            }
            break;
    }
    layout->addStretch(1);
    m_scroll->setWidget(content);
    m_content = content;
}

void ModSettingsDialog::buildHeader(QVBoxLayout* layout, const Page& page)
{
    auto card = LobbyUtils::card(m_scroll);
    auto hl = new QHBoxLayout(card);
    hl->setContentsMargins(16, 14, 16, 14);
    hl->setSpacing(14);
    auto icon = new QLabel(card);
    const ModInfo* mod = page.mod >= 0 ? &m_mods[page.mod] : nullptr;
    if (mod && !mod->icon.isNull())
        icon->setPixmap(roundedIcon(mod->icon, 56));
    else if (page.kind == Page::Kind::Video || page.kind == Page::Kind::Controls || page.kind == Page::Kind::Sound) {
        const char* glyphs[] = { "▣", "⌨", "♪" };
        icon->setPixmap(avatar(glyphs[int(page.kind)], m_style.accent, 56));
    } else
        icon->setPixmap(avatar(page.title, page.kind == Page::Kind::Mod ? m_style.accent : m_style.mutedText(), 56));
    icon->setFixedSize(56, 56);
    hl->addWidget(icon, 0, Qt::AlignTop);

    auto text = new QVBoxLayout();
    text->setSpacing(2);
    text->addWidget(LobbyUtils::label(page.title, "subtitle", card));
    QString sub;
    QString desc;
    switch (page.kind) {
        case Page::Kind::Video:
            desc = tr("Minecraft's own video settings. Lower render distance, a framerate cap and Fast graphics help most on weak PCs.");
            break;
        case Page::Kind::Controls:
            desc = tr("Click a bind, then press a key or mouse button. Esc unbinds. Binds that clash are shown in red.");
            break;
        case Page::Kind::Sound: desc = tr("Volume for each sound category."); break;
        case Page::Kind::Mod:
            sub = QStringList{ mod->version.isEmpty() ? QString() : "v" + mod->version, mod->id,
                               mod->authors.isEmpty() ? QString() : tr("by %1").arg(mod->authors.join(", ")) }
                      .filter(QRegularExpression("\\S"))
                      .join("  •  ");
            desc = mod->description;
            break;
        case Page::Kind::Files: sub = page.files.join(", "); break;
    }
    if (!sub.isEmpty())
        text->addWidget(LobbyUtils::label(sub, "muted", card));
    if (!desc.isEmpty()) {
        auto d = LobbyUtils::label(desc, "hint", card);
        d->setWordWrap(true);
        text->addWidget(d);
    }
    if (m_instance && m_instance->isRunning()) {
        auto warn = LobbyUtils::label(tr("⚠ This instance is running. Changes apply the next time it starts, and the game may overwrite them "
                                         "when it closes."),
                                      "hint", card);
        warn->setStyleSheet("color: #fbbf24;");
        warn->setWordWrap(true);
        text->addWidget(warn);
    }
    hl->addLayout(text, 1);

    auto buttons = new QVBoxLayout();
    buttons->setSpacing(6);
    if (mod) {
        auto row = new QHBoxLayout();
        row->addStretch(1);
        row->addWidget(LobbyUtils::label(tr("Enabled"), "muted", card));
        auto toggle = new ToggleSwitch(m_style.accent, m_style.border().lighter(300), card);
        toggle->setInitial(mod->enabled);
        toggle->setToolTip(tr("Turn this mod on or off for this instance (renames the jar to .disabled)"));
        const int modIndex = page.mod;
        connect(toggle, &QAbstractButton::toggled, this, [this, modIndex, toggle](bool on) {
            auto& m = m_mods[modIndex];
            const QString target = on ? m.file.chopped(QString(".disabled").size()) : m.file + ".disabled";
            if (m.enabled == on || !QFile::rename(m.file, target)) {
                toggle->setInitial(m.enabled);
                return;
            }
            m.file = target;
            m.enabled = on;
            QTimer::singleShot(0, this, [this] { rebuildSidebar(); });
        });
        row->addWidget(toggle);
        buttons->addLayout(row);
    }
    const QString file = page.files.value(m_currentTab);
    if (!file.isEmpty()) {
        auto raw = LobbyUtils::button(file.startsWith("config/") ? tr("Edit raw file") : tr("Open file"), card);
        raw->setToolTip(tr("Edit %1 as text").arg(file));
        connect(raw, &QPushButton::clicked, this, [this, file] {
            if (!file.startsWith("config/")) {
                DesktopServices::openPath(FS::PathCombine(m_gameRoot, file));
                return;
            }
            if (unsavedCount() > 0) {
                const auto answer = QMessageBox::question(this, tr("Unsaved changes"), tr("Save your changes before opening the raw editor?"),
                                                          QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel);
                if (answer == QMessageBox::Cancel || (answer == QMessageBox::Save && !saveAll()))
                    return;
                if (answer == QMessageBox::Discard)
                    revertAll();
            }
            ModConfigDialog dlg(m_instance, m_style, this);
            dlg.selectFile(file.mid(7));
            dlg.exec();
            m_docs.clear();  // reload what the raw editor may have changed
            refreshPage();
            changed();
        });
        buttons->addWidget(raw);
    }
    auto folder = LobbyUtils::button(tr("Open folder"), card);
    connect(folder, &QPushButton::clicked, this, [this, file, mod] {
        if (mod && file.isEmpty())
            DesktopServices::openPath(m_modsRoot, true);
        else
            DesktopServices::openPath(QFileInfo(FS::PathCombine(m_gameRoot, file.isEmpty() ? "config/x" : file)).absolutePath(), true);
    });
    buttons->addWidget(folder);
    buttons->addStretch(1);
    hl->addLayout(buttons);
    layout->addWidget(card);
}

// ------------------------------------------------------------------ rows

namespace {

struct RowBuilder {
    QWidget* parent;
    QVBoxLayout* cardLayout = nullptr;
    QFrame* card = nullptr;
    int rows = 0;
    QString needle;

    QFrame* startCard(QVBoxLayout* pageLayout, const QString& title)
    {
        card = LobbyUtils::card(parent);
        cardLayout = new QVBoxLayout(card);
        cardLayout->setContentsMargins(16, 12, 16, 8);
        cardLayout->setSpacing(0);
        if (!title.isEmpty()) {
            auto t = LobbyUtils::label(title.toUpper(), "section", card);
            t->setContentsMargins(0, 0, 0, 6);
            cardLayout->addWidget(t);
        }
        rows = 0;
        pageLayout->addWidget(card);
        return card;
    }
    /** Returns false if the row is filtered out. */
    bool matches(const QString& text) const { return needle.isEmpty() || text.toLower().contains(needle); }
    void add(const QString& label, const QString& hint, const QString& tooltip, QWidget* control, QWidget* extra = nullptr)
    {
        auto row = new QFrame(card);
        if (rows > 0)
            row->setProperty("settingRow", true);
        auto hl = new QHBoxLayout(row);
        hl->setContentsMargins(0, 9, 0, 9);
        hl->setSpacing(12);
        auto text = new QVBoxLayout();
        text->setSpacing(1);
        auto l = LobbyUtils::label(label, "setting", row);
        l->setWordWrap(true);
        text->addWidget(l);
        if (!hint.isEmpty()) {
            auto h = LobbyUtils::label(hint, "hint", row);
            h->setWordWrap(true);
            text->addWidget(h);
        }
        hl->addLayout(text, 1);
        if (!tooltip.isEmpty()) {
            row->setToolTip(tooltip);
            l->setToolTip(tooltip);
        }
        if (extra)
            hl->addWidget(extra, 0, Qt::AlignVCenter);
        control->setParent(row);
        hl->addWidget(control, 0, Qt::AlignVCenter);
        cardLayout->addWidget(row);
        ++rows;
    }
    void finish(QVBoxLayout* pageLayout)
    {
        if (card && rows == 0) {
            pageLayout->removeWidget(card);
            card->deleteLater();
        }
        card = nullptr;
    }
};

/** Slider with a value label. */
QWidget* makeSlider(int min, int max, int step, int value, const std::function<QString(int)>& fmt, const std::function<void(int)>& onChange)
{
    auto w = new QWidget();
    auto hl = new QHBoxLayout(w);
    hl->setContentsMargins(0, 0, 0, 0);
    hl->setSpacing(10);
    auto slider = new QSlider(Qt::Horizontal, w);
    slider->setRange(min, max);
    slider->setSingleStep(step);
    slider->setPageStep(step * 4);
    slider->setValue(value);
    slider->setFixedWidth(200);
    auto label = new QLabel(fmt(value), w);
    label->setMinimumWidth(86);
    label->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    label->setStyleSheet("font-weight: 700;");
    hl->addWidget(slider);
    hl->addWidget(label);
    QObject::connect(slider, &QSlider::valueChanged, w, [=](int v) {
        if (step > 1) {
            const int snapped = min + ((v - min + step / 2) / step) * step;
            if (snapped != v && snapped <= max) {
                slider->setValue(snapped);
                return;
            }
        }
        label->setText(fmt(v));
        onChange(v);
    });
    return w;
}

}  // namespace

static void addOptionRows(RowBuilder& rb, ConfigDocument* doc, const QList<OptionSpec>& specs, const QHash<QString, int>& index,
                          const LobbyStyle& style, const std::function<void()>& changed)
{
    for (const auto& spec : specs) {
        const int i = index.value(spec.key, -1);
        if (i < 0)
            continue;
        const QString v = doc->value(i);
        if (!rb.matches(QString(spec.label) + ' ' + spec.key + ' ' + spec.tip))
            continue;
        const QString tip = QString(spec.tip);
        switch (spec.kind) {
            case OptionSpec::Toggle: {
                if (v != "true" && v != "false")
                    continue;
                auto t = new ToggleSwitch(style.accent, style.border().lighter(300), nullptr);
                t->setInitial(v == "true");
                QObject::connect(t, &QAbstractButton::toggled, t, [doc, i, changed](bool on) {
                    doc->set(i, on ? "true" : "false");
                    changed();
                });
                rb.add(spec.label, tip, spec.key, t);
                break;
            }
            case OptionSpec::Combo: {
                if (!spec.values.contains(v))
                    continue;
                auto c = new QComboBox();
                c->addItems(spec.labels);
                c->setCurrentIndex(spec.values.indexOf(v));
                c->setMinimumWidth(180);
                const QStringList values = spec.values;
                QObject::connect(c, &QComboBox::currentIndexChanged, c, [doc, i, values, changed](int idx) {
                    doc->set(i, values.value(idx));
                    changed();
                });
                rb.add(spec.label, tip, spec.key, c);
                break;
            }
            case OptionSpec::Slider: {
                bool ok = false;
                const double stored = v.toDouble(&ok);
                if (!ok)
                    continue;
                const double mul = spec.mul, add = spec.add;
                const bool integer = mul == 1 && add == 0;
                const int shown = qBound(spec.min, int(std::lround(stored * mul + add)), spec.max);
                const QString suffix = spec.suffix;
                const int specialAt = spec.specialAt;
                const QString special = spec.specialText;
                auto fmt = [=](int d) { return d == specialAt ? special : QString::number(d) + suffix; };
                auto w = makeSlider(spec.min, spec.max, spec.step, shown, fmt, [=](int d) {
                    doc->set(i, integer ? QString::number(d) : QString::number((d - add) / mul, 'g', 10));
                    changed();
                });
                rb.add(spec.label, tip, spec.key, w);
                break;
            }
        }
    }
}

void ModSettingsDialog::buildVideoPage(QVBoxLayout* layout)
{
    auto doc = options();
    if (!doc) {
        auto card = LobbyUtils::card(m_scroll);
        auto cl = new QVBoxLayout(card);
        cl->setContentsMargins(18, 16, 18, 16);
        cl->addWidget(LobbyUtils::label(tr("Start the game once so Minecraft creates its options file, then come back here."), "muted", card));
        layout->addWidget(card);
        return;
    }
    QHash<QString, int> index;
    for (int i = 0; i < doc->entries().size(); ++i)
        index.insert(doc->entries()[i].key, i);
    RowBuilder rb{ m_scroll };
    rb.needle = m_search->text().trimmed().toLower();
    if (m_pages[m_current].title.toLower().contains(rb.needle))
        rb.needle.clear();
    auto onChange = [this] { changed(); };
    QList<OptionSpec> perf, look, other;
    for (const auto& s : videoSpecs()) {
        const QString k = s.key;
        if (QStringList{ "renderDistance", "simulationDistance", "maxFps", "enableVsync", "graphicsMode", "fancyGraphics", "particles",
                         "prioritizeChunkUpdates", "entityDistanceScaling", "biomeBlendRadius", "inactivityFpsLimit", "renderClouds" }
                .contains(k))
            perf << s;
        else if (QStringList{ "fov", "gamma", "guiScale", "fullscreen", "ao", "entityShadows", "mipmapLevels" }.contains(k))
            look << s;
        else
            other << s;
    }
    rb.startCard(layout, tr("Performance"));
    addOptionRows(rb, doc, perf, index, m_style, onChange);
    rb.finish(layout);
    rb.startCard(layout, tr("Display"));
    addOptionRows(rb, doc, look, index, m_style, onChange);
    rb.finish(layout);
    rb.startCard(layout, tr("Effects & Accessibility"));
    addOptionRows(rb, doc, other, index, m_style, onChange);
    rb.finish(layout);
}

void ModSettingsDialog::buildSoundPage(QVBoxLayout* layout)
{
    auto doc = options();
    if (!doc)
        return buildVideoPage(layout);  // shows the "start the game once" note
    QHash<QString, int> index;
    for (int i = 0; i < doc->entries().size(); ++i)
        index.insert(doc->entries()[i].key, i);
    RowBuilder rb{ m_scroll };
    rb.needle = m_search->text().trimmed().toLower();
    if (m_pages[m_current].title.toLower().contains(rb.needle))
        rb.needle.clear();
    rb.startCard(layout, tr("Volume"));
    addOptionRows(rb, doc, soundSpecs(), index, m_style, [this] { changed(); });
    rb.finish(layout);
}

QString ModSettingsDialog::keyName(const QString& bindKey) const
{
    for (const auto& b : kVanillaBinds)
        if (bindKey == b.id)
            return b.name;
    for (const auto& mod : m_mods)
        if (mod.lang.contains(bindKey))
            return stripFormatting(mod.lang.value(bindKey));
    // key.modid.some_action -> "Some Action"
    const QStringList parts = bindKey.split('.');
    return prettify(parts.size() > 2 ? parts.mid(2).join(' ') : parts.last());
}

void ModSettingsDialog::buildControlsPage(QVBoxLayout* layout)
{
    auto doc = options();
    if (!doc)
        return buildVideoPage(layout);
    QHash<QString, int> index;
    for (int i = 0; i < doc->entries().size(); ++i)
        index.insert(doc->entries()[i].key, i);
    RowBuilder rb{ m_scroll };
    rb.needle = m_search->text().trimmed().toLower();
    if (m_pages[m_current].title.toLower().contains(rb.needle))
        rb.needle.clear();

    rb.startCard(layout, tr("Mouse & Movement"));
    addOptionRows(rb, doc, mouseSpecs(), index, m_style, [this] { changed(); });
    rb.finish(layout);

    // count uses of each key to flag conflicts
    QHash<QString, int> uses;
    for (const auto& e : doc->entries())
        if (e.key.startsWith("key_")) {
            const QString k = doc->value(int(&e - doc->entries().data())).section(':', 0, 0);
            if (k != "key.keyboard.unknown")
                uses[k]++;
        }

    auto addBind = [&](int i, const QString& name, const QString& def) {
        const QString id = doc->entries()[i].key.mid(4);
        const QString value = doc->value(i);
        if (!rb.matches(name + ' ' + id + ' ' + keyDisplay(value)))
            return;
        auto btn = new KeyButton(nullptr);
        btn->setValue(value);
        bool numeric = false;
        value.section(':', 0, 0).toInt(&numeric);
        btn->setEnabled(!numeric);
        if (uses.value(value.section(':', 0, 0)) > 1) {
            btn->setProperty("keyConflict", true);
            btn->setToolTip(tr("This key is also used by another bind"));
        }
        btn->onBound = [this, doc, i](const QString& v) {
            doc->set(i, v);
            changed();
            QTimer::singleShot(0, this, &ModSettingsDialog::refreshPage);  // recolour conflicts
        };
        QPushButton* reset = nullptr;
        if (!def.isEmpty()) {
            reset = LobbyUtils::button("↺", nullptr, "lobbyFlat");
            reset->setToolTip(tr("Reset to %1").arg(keyDisplay(def)));
            const QString suffix = value.contains(':') ? ":" + value.section(':', 1) : QString();
            QSizePolicy sp = reset->sizePolicy();
            sp.setRetainSizeWhenHidden(true);
            reset->setSizePolicy(sp);
            reset->setVisible(value.section(':', 0, 0) != def);
            connect(reset, &QPushButton::clicked, this, [this, doc, i, def, suffix] {
                doc->set(i, def + suffix);
                changed();
                QTimer::singleShot(0, this, &ModSettingsDialog::refreshPage);
            });
        }
        rb.add(name, QString(), id, btn, reset);
    };

    QString category;
    QSet<QString> vanilla;
    for (const auto& b : kVanillaBinds) {
        vanilla.insert(b.id);
        const int i = index.value(QString("key_") + b.id, -1);
        if (i < 0)
            continue;
        if (category != b.category) {
            rb.finish(layout);
            category = b.category;
            rb.startCard(layout, tr(b.category));
        }
        addBind(i, b.name, b.def);
    }
    rb.finish(layout);

    // mod key binds grouped by the mod whose language file names them
    QMap<QString, QList<int>> groups;
    for (int i = 0; i < doc->entries().size(); ++i) {
        const QString key = doc->entries()[i].key;
        if (!key.startsWith("key_") || vanilla.contains(key.mid(4)))
            continue;
        QString group;
        for (const auto& mod : m_mods)
            if (mod.lang.contains(key.mid(4))) {
                group = mod.name;
                break;
            }
        if (group.isEmpty()) {
            const QStringList parts = key.mid(4).split('.');
            group = parts.size() > 2 ? prettify(parts.at(1)) : tr("Other mods");
        }
        groups[group] << i;
    }
    for (auto it = groups.begin(); it != groups.end(); ++it) {
        rb.startCard(layout, it.key());
        for (int i : it.value())
            addBind(i, keyName(doc->entries()[i].key.mid(4)), QString());
        rb.finish(layout);
    }
}

QString ModSettingsDialog::niceLabel(const QString& key, int mod, QString* description) const
{
    QString k = key;
    if (k.size() > 2 && k.at(1) == ':' && QString("BIDSLC").contains(k.at(0)))
        k = k.mid(2);  // old Forge type prefix
    if (mod >= 0 && mod < m_modLabels.size()) {
        const auto& labels = m_modLabels[mod];
        const QString n = ModScanner::normalize(k);
        if (description && labels.contains(n + "#desc"))
            *description = labels.value(n + "#desc");
        if (labels.contains(n) && labels.value(n).size() < 80)
            return labels.value(n);
    }
    return prettify(k);
}

void ModSettingsDialog::buildFilePage(QVBoxLayout* layout, const QString& file, int mod)
{
    auto doc = document(file);
    if (!doc) {
        layout->addWidget(LobbyUtils::label(tr("Couldn't read %1").arg(file), "muted", m_scroll));
        return;
    }
    RowBuilder rb{ m_scroll };
    rb.needle = m_search->text().trimmed().toLower();
    if (m_pages[m_current].title.toLower().contains(rb.needle))
        rb.needle.clear();
    const auto& entries = doc->entries();
    if (entries.isEmpty()) {
        auto card = LobbyUtils::card(m_scroll);
        auto cl = new QVBoxLayout(card);
        cl->setContentsMargins(18, 16, 18, 16);
        cl->addWidget(LobbyUtils::label(tr("This file has no settings that can be shown as switches. Use “Edit raw file”."), "muted", card));
        layout->addWidget(card);
        return;
    }
    QFont mono = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    QString section = "\x01";
    static const QRegularExpression hintLine(R"(^\s*(Range|Allowed Values|Default|Valid values)\s*:)", QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression colorRe("^#([0-9a-fA-F]{6}|[0-9a-fA-F]{8})$");
    for (int i = 0; i < entries.size(); ++i) {
        const ConfigEntry& e = entries[i];
        const QString sec = e.section.join("  ›  ");
        if (sec != section) {
            rb.finish(layout);
            section = sec;
            rb.startCard(layout, sec.isEmpty() ? tr("General") : prettify(e.section.last()) + (e.section.size() > 1 ? "   (" + sec + ")" : ""));
        }
        QString langDesc;
        const QString label = niceLabel(e.key, mod, &langDesc);
        QStringList hintLines;
        for (const auto& line : e.comment.split('\n'))
            if (!line.trimmed().isEmpty() && !hintLine.match(line).hasMatch())
                hintLines << line.trimmed();
        QString hint = langDesc.isEmpty() ? hintLines.join(' ') : langDesc;
        if (hint.size() > 220)
            hint = hint.left(217) + "…";
        if (!rb.matches(label + ' ' + e.key + ' ' + e.comment + ' ' + langDesc))
            continue;
        const QString tip = e.path() + (e.comment.isEmpty() ? QString() : "\n\n" + e.comment);
        const QString v = doc->value(i);
        auto set = [this, doc, i](const QString& nv) {
            doc->set(i, nv);
            changed();
        };
        QWidget* control = nullptr;
        QStringList enumOptions = e.options;
        if (enumOptions.isEmpty() && e.type == ConfigEntry::Type::String) {
            // well known enums written without a list of allowed values
            static const QList<QStringList> families{ { "DEFAULT", "FAST", "FANCY" }, { "FAST", "FANCY", "FABULOUS" },
                                                      { "OFF", "LOW", "MEDIUM", "HIGH" }, { "NONE", "LOW", "MEDIUM", "HIGH" } };
            for (const auto& fam : families)
                if (fam.contains(v)) {
                    enumOptions = fam;
                    break;
                }
        }
        if (!enumOptions.isEmpty() && e.type != ConfigEntry::Type::Bool) {
            auto c = new QComboBox();
            QStringList opts = enumOptions;
            if (!opts.contains(v))
                opts.prepend(v);
            for (const auto& o : opts)
                c->addItem(prettify(o.toLower()) == prettify(o) ? o : prettify(o.toLower()), o);
            c->setCurrentIndex(opts.indexOf(v));
            c->setMinimumWidth(180);
            connect(c, &QComboBox::currentIndexChanged, this, [c, set](int) { set(c->currentData().toString()); });
            control = c;
        } else {
            switch (e.type) {
                case ConfigEntry::Type::Bool: {
                    auto t = new ToggleSwitch(m_style.accent, m_style.border().lighter(300), nullptr);
                    t->setInitial(v.compare("true", Qt::CaseInsensitive) == 0);
                    connect(t, &QAbstractButton::toggled, this, [set](bool on) { set(on ? "true" : "false"); });
                    control = t;
                    break;
                }
                case ConfigEntry::Type::Int: {
                    bool ok = false;
                    const qlonglong n = v.toLongLong(&ok);
                    if (!ok || n < INT_MIN || n > INT_MAX)
                        goto text;
                    if (e.hasRange && e.max - e.min <= 10000 && e.max > e.min) {
                        const int lo = int(e.min), hi = int(e.max);
                        control = makeSlider(lo, hi, 1, qBound(lo, int(n), hi), [](int d) { return QString::number(d); },
                                             [set](int d) { set(QString::number(d)); });
                    } else {
                        auto s = new QSpinBox();
                        s->setRange(e.hasRange ? int(qMax<double>(e.min, INT_MIN)) : INT_MIN, e.hasRange ? int(qMin<double>(e.max, INT_MAX)) : INT_MAX);
                        s->setValue(int(n));
                        s->setMinimumWidth(140);
                        connect(s, &QSpinBox::valueChanged, this, [set](int d) { set(QString::number(d)); });
                        control = s;
                    }
                    break;
                }
                case ConfigEntry::Type::Float: {
                    bool ok = false;
                    const double d = v.toDouble(&ok);
                    if (!ok)
                        goto text;
                    if (e.hasRange && e.max > e.min && e.max - e.min <= 1e6) {
                        const double lo = e.min, hi = e.max;
                        const int dec = decimalsOf(v);
                        auto fmt = [lo, hi, dec](int s) { return QString::number(lo + (hi - lo) * s / 1000.0, 'f', dec); };
                        control = makeSlider(0, 1000, 1, int(std::lround((d - lo) / (hi - lo) * 1000)), fmt,
                                             [set, lo, hi, dec](int s) {
                                                 const double val = lo + (hi - lo) * s / 1000.0;
                                                 set(numberText(QString::number(val, 'f', dec).toDouble()));
                                             });
                    } else {
                        auto s = new QDoubleSpinBox();
                        s->setDecimals(decimalsOf(v));
                        s->setRange(-1e12, 1e12);
                        s->setValue(d);
                        s->setMinimumWidth(140);
                        connect(s, &QDoubleSpinBox::valueChanged, this, [set](double x) { set(numberText(x)); });
                        control = s;
                    }
                    break;
                }
                case ConfigEntry::Type::String:
                text: {
                    auto w = new QWidget();
                    auto hl = new QHBoxLayout(w);
                    hl->setContentsMargins(0, 0, 0, 0);
                    hl->setSpacing(6);
                    auto edit = new QLineEdit(v, w);
                    edit->setMinimumWidth(240);
                    hl->addWidget(edit);
                    if (colorRe.match(v).hasMatch()) {
                        auto swatch = new QPushButton(w);
                        swatch->setFixedSize(30, 30);
                        auto paint = [swatch](const QString& hex) {
                            QString h = hex.mid(1);
                            if (h.size() == 8)
                                h = h.mid(2);  // AARRGGBB -> RRGGBB for the preview
                            swatch->setStyleSheet(QString("background: #%1; border: 1px solid rgba(255,255,255,80); border-radius: 8px;").arg(h));
                        };
                        paint(v);
                        connect(swatch, &QPushButton::clicked, this, [this, edit, paint] {
                            const QString cur = edit->text();
                            QColor start(cur.size() == 9 ? "#" + cur.mid(3) : cur);
                            const QColor c = QColorDialog::getColor(start, this, tr("Pick a colour"));
                            if (!c.isValid())
                                return;
                            const QString out = cur.size() == 9 ? cur.left(3) + c.name().mid(1) : c.name();
                            edit->setText(out.toUpper().replace("0X", "0x"));
                            paint(edit->text());
                        });
                        connect(edit, &QLineEdit::textChanged, swatch, [paint](const QString& t) {
                            if (colorRe.match(t).hasMatch())
                                paint(t);
                        });
                        hl->addWidget(swatch);
                    }
                    connect(edit, &QLineEdit::textChanged, this, [set](const QString& t) { set(t); });
                    control = w;
                    break;
                }
                case ConfigEntry::Type::Raw: {
                    auto edit = new QLineEdit(v);
                    edit->setFont(mono);
                    edit->setMinimumWidth(240);
                    if (v.contains('\n')) {
                        edit->setText(QString(v).replace(QRegularExpression("\\s+"), " "));
                        edit->setReadOnly(true);
                        edit->setToolTip(tr("Multi-line value: use “Edit raw file” to change it.\n\n%1").arg(v));
                    } else {
                        edit->setToolTip(tr("Written to the file exactly as typed"));
                        connect(edit, &QLineEdit::textChanged, this, [set](const QString& t) { set(t); });
                    }
                    control = edit;
                    break;
                }
            }
        }
        static const QStringList versionKeys{ "configversion", "version", "schemaversion", "configver", "fileversion" };
        if (versionKeys.contains(ModScanner::normalize(e.key))) {
            control->setEnabled(false);
            hint = tr("Managed by the mod");
        }
        rb.add(label, hint, tip, control);
    }
    rb.finish(layout);
    if (layout->count() <= 2 && !rb.needle.isEmpty())
        layout->addWidget(LobbyUtils::label(tr("No settings in this file match “%1”.").arg(rb.needle), "muted", m_scroll));
}

// ------------------------------------------------------------------ saving

int ModSettingsDialog::unsavedCount() const
{
    int n = 0;
    for (const auto& [path, doc] : m_docs)
        for (int i = 0; i < doc->entries().size(); ++i)
            n += doc->isModified(i);
    return n;
}

void ModSettingsDialog::changed()
{
    const int n = unsavedCount();
    int files = 0;
    for (const auto& [path, doc] : m_docs)
        files += doc->isModified();
    m_save->setEnabled(n > 0);
    m_revert->setEnabled(n > 0);
    if (n > 0)
        m_status->setText(tr("● %n unsaved change(s)", "", n) + (files > 1 ? tr(" in %1 files").arg(files) : QString()));
    else if (m_status->text().startsWith("●"))
        m_status->setText(QString());
    if (m_status->text().isEmpty())
        m_status->setText(tr("Changes are written to the instance's files when you press Save (a .bak of each original is kept)."));
}

bool ModSettingsDialog::saveAll()
{
    QStringList failed, saved;
    for (const auto& [path, doc] : m_docs) {
        if (!doc->isModified())
            continue;
        QString error;
        if (doc->save(&error))
            saved << path;
        else
            failed << path + ": " + error;
    }
    if (!failed.isEmpty())
        QMessageBox::critical(this, tr("Save failed"), tr("Couldn't save:\n%1").arg(failed.join('\n')));
    m_status->setText(saved.isEmpty() ? QString() : tr("Saved %1").arg(saved.join(", ")));
    changed();
    refreshPage();
    return failed.isEmpty();
}

void ModSettingsDialog::revertAll()
{
    for (const auto& [path, doc] : m_docs)
        doc->revert();
    m_status->setText(QString());
    changed();
    refreshPage();
}

bool ModSettingsDialog::confirmDiscard()
{
    const int n = unsavedCount();
    if (n == 0)
        return true;
    const auto answer = QMessageBox::question(this, tr("Unsaved changes"), tr("You have %n unsaved change(s). Save them?", "", n),
                                              QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel);
    if (answer == QMessageBox::Save)
        return saveAll();
    return answer == QMessageBox::Discard;
}

void ModSettingsDialog::reject()
{
    if (confirmDiscard())
        QDialog::reject();
}
