// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  Keys by Minecraft's names
 */

#include "GameKeys.h"

#include <QCoreApplication>
#include <QHash>
#include <QKeyEvent>
#include <QRegularExpression>

namespace GameKeys {

namespace {

/** The right one of a pair of modifiers: Qt gives both the same key. */
bool isRightSide(const QKeyEvent& e)
{
#if defined(Q_OS_WIN)
    const auto scan = e.nativeScanCode();
    return scan == 0x36 || (scan & 0x100) != 0;
#elif defined(Q_OS_MACOS)
    const auto key = e.nativeVirtualKey();
    return key == 0x3c || key == 0x3d || key == 0x3e || key == 0x36;
#else
    const auto sym = e.nativeVirtualKey();  // Shift_R, Control_R, Meta_R, Alt_R, Super_R, ISO_Level3_Shift
    return sym == 0xffe2 || sym == 0xffe4 || sym == 0xffe8 || sym == 0xffea || sym == 0xffec || sym == 0xfe03;
#endif
}

}  // namespace

QString nameOf(const QKeyEvent& e)
{
    const int key = e.key();
    const QString prefix = QStringLiteral("key.keyboard.");
    if (e.modifiers() & Qt::KeypadModifier) {
        static const QHash<int, const char*> pad{
            { Qt::Key_Period, "period" }, { Qt::Key_Comma, "period" },    { Qt::Key_Slash, "divide" }, { Qt::Key_Asterisk, "multiply" },
            { Qt::Key_Minus, "subtract" }, { Qt::Key_Plus, "add" },       { Qt::Key_Enter, "enter" },  { Qt::Key_Equal, "equal" },
            { Qt::Key_Insert, "0" },       { Qt::Key_End, "1" },          { Qt::Key_Down, "2" },       { Qt::Key_PageDown, "3" },
            { Qt::Key_Left, "4" },         { Qt::Key_Clear, "5" },        { Qt::Key_Right, "6" },      { Qt::Key_Home, "7" },
            { Qt::Key_Up, "8" },           { Qt::Key_PageUp, "9" },       { Qt::Key_Delete, "period" },
        };
        if (key >= Qt::Key_0 && key <= Qt::Key_9)
            return prefix + QStringLiteral("keypad.") + QChar(key);
#if !defined(Q_OS_MACOS)  // where the arrow keys count as part of the keypad
        if (pad.contains(key))
            return prefix + QStringLiteral("keypad.") + QLatin1String(pad.value(key));
#else
        if (pad.contains(key) && key < 0x01000000)
            return prefix + QStringLiteral("keypad.") + QLatin1String(pad.value(key));
#endif
    }
    if (key >= Qt::Key_A && key <= Qt::Key_Z)
        return prefix + QChar(key).toLower();
    if (key >= Qt::Key_0 && key <= Qt::Key_9)
        return prefix + QChar(key);
    if (key >= Qt::Key_F1 && key <= Qt::Key_F24)
        return prefix + QStringLiteral("f%1").arg(key - Qt::Key_F1 + 1);
    const QString side = isRightSide(e) ? QStringLiteral("right.") : QStringLiteral("left.");
    switch (key) {
        case Qt::Key_Shift:
            return prefix + side + "shift";
        case Qt::Key_Control:
#if defined(Q_OS_MACOS)
            return prefix + side + "win";  // Qt calls Command Control there
#else
            return prefix + side + "control";
#endif
        case Qt::Key_Meta:
#if defined(Q_OS_MACOS)
            return prefix + side + "control";
#else
            return prefix + side + "win";
#endif
        case Qt::Key_Super_L:
            return prefix + "left.win";
        case Qt::Key_Super_R:
            return prefix + "right.win";
        case Qt::Key_Alt:
            return prefix + side + "alt";
        case Qt::Key_AltGr:
            return prefix + "right.alt";
        default:
            break;
    }
    static const QHash<int, const char*> named{
        { Qt::Key_Space, "space" },         { Qt::Key_Apostrophe, "apostrophe" },   { Qt::Key_Comma, "comma" },
        { Qt::Key_Minus, "minus" },         { Qt::Key_Period, "period" },           { Qt::Key_Slash, "slash" },
        { Qt::Key_Semicolon, "semicolon" }, { Qt::Key_Equal, "equal" },             { Qt::Key_BracketLeft, "left.bracket" },
        { Qt::Key_Backslash, "backslash" }, { Qt::Key_BracketRight, "right.bracket" }, { Qt::Key_QuoteLeft, "grave.accent" },
        { Qt::Key_Return, "enter" },        { Qt::Key_Enter, "keypad.enter" },      { Qt::Key_Tab, "tab" },
        { Qt::Key_Backtab, "tab" },         { Qt::Key_Backspace, "backspace" },     { Qt::Key_Insert, "insert" },
        { Qt::Key_Delete, "delete" },       { Qt::Key_Right, "right" },             { Qt::Key_Left, "left" },
        { Qt::Key_Down, "down" },           { Qt::Key_Up, "up" },                   { Qt::Key_PageUp, "page.up" },
        { Qt::Key_PageDown, "page.down" },  { Qt::Key_Home, "home" },               { Qt::Key_End, "end" },
        { Qt::Key_CapsLock, "caps.lock" },  { Qt::Key_ScrollLock, "scroll.lock" },  { Qt::Key_NumLock, "num.lock" },
        { Qt::Key_Print, "print.screen" },  { Qt::Key_Pause, "pause" },             { Qt::Key_Menu, "application" },
    };
    const auto found = named.constFind(key);
    return found == named.constEnd() ? QString() : prefix + QLatin1String(*found);
}

QString nameOf(Qt::MouseButton button)
{
    switch (button) {
        case Qt::RightButton:
            return QStringLiteral("key.mouse.right");
        case Qt::MiddleButton:
            return QStringLiteral("key.mouse.middle");
        case Qt::BackButton:
            return QStringLiteral("key.mouse.4");
        case Qt::ForwardButton:
            return QStringLiteral("key.mouse.5");
        case Qt::ExtraButton3:
            return QStringLiteral("key.mouse.6");
        case Qt::ExtraButton4:
            return QStringLiteral("key.mouse.7");
        case Qt::ExtraButton5:
            return QStringLiteral("key.mouse.8");
        default:
            return {};
    }
}

bool isValid(const QString& name)
{
    static const QRegularExpression re("^key\\.(keyboard|mouse)\\.[a-z0-9.]{1,40}$");
    return re.match(name).hasMatch();
}

QString label(const QString& name)
{
    auto tr = [](const char* text) { return QCoreApplication::translate("GameKeys", text); };
    if (name.startsWith(QLatin1String("key.mouse."))) {
        const QString button = name.mid(10);
        if (button == QLatin1String("right"))
            return tr("Right button");
        if (button == QLatin1String("middle"))
            return tr("Middle button");
        if (button == QLatin1String("left"))
            return tr("Left button");
        return tr("Mouse %1").arg(button);
    }
    const QString key = name.mid(13);
    static const QHash<QString, QString> signs{
        { "apostrophe", "'" }, { "comma", "," },        { "minus", "-" },         { "period", "." },
        { "slash", "/" },      { "semicolon", ";" },    { "equal", "=" },         { "left.bracket", "[" },
        { "backslash", "\\" }, { "right.bracket", "]" }, { "grave.accent", "`" }, { "application", "Menu" },
        { "left.win", "Left Win" }, { "right.win", "Right Win" },
    };
    if (signs.contains(key))
        return signs.value(key);
    // "left.alt" -> "Left Alt"
    QStringList words = key.split('.', Qt::SkipEmptyParts);
    for (auto& word : words)
        word[0] = word[0].toUpper();
    return words.join(' ');
}

}  // namespace GameKeys
