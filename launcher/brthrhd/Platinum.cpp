// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  Special Access Protocols
 */

#include "Platinum.h"

#include <QApplication>
#include <QCryptographicHash>

#include "Application.h"
#include "settings/SettingsObject.h"

namespace Platinum {

namespace {
// SHA-256 of "<prefix>" + access code. A lock for fun, not security: the check runs on the player's own PC.
constexpr const char* kCodeHash = "08d50476d9d84b00bc6432f0c34643de9af9d73a17536f04d6187c5d60ae5021";
constexpr const char* kTungstenHash = "99f268099ca469752e2f89163f355161a036cf96955e32a00512c5d1c3db8a3e";

bool flag(const char* key)
{
    return APPLICATION && APPLICATION->settings() && APPLICATION->settings()->contains(key) &&
           APPLICATION->settings()->get(key).toBool();
}

bool matches(const char* prefix, const QString& code, const char* hash)
{
    return QCryptographicHash::hash((QString(prefix) + code.trimmed()).toUtf8(), QCryptographicHash::Sha256).toHex() == hash;
}
}  // namespace

Tier tier()
{
    if (flag("BrthrhdPlatinum"))
        return Tier::Platinum;
    if (flag("BrthrhdTungsten"))
        return Tier::Tungsten;
    return Tier::Standard;
}

bool active()
{
    return tier() == Tier::Platinum;
}

bool tungstenActive()
{
    return tier() == Tier::Tungsten;
}

bool skinStudioUnlocked()
{
    return tier() != Tier::Standard;
}

bool modSettingsUnlocked()
{
    return tier() != Tier::Standard;
}

bool optimiseUnlocked()
{
    return tier() == Tier::Platinum;
}

bool checkCode(const QString& code)
{
    return matches("BRTHRHD-PCP:", code, kCodeHash);
}

bool checkTungstenCode(const QString& code)
{
    return matches("BRTHRHD-TCP:", code, kTungstenHash);
}

bool unlock(const QString& code)
{
    if (!checkCode(code))
        return false;
    APPLICATION->settings()->set("BrthrhdPlatinum", true);
    applyWindowIcon();
    return true;
}

bool unlockTungsten(const QString& code)
{
    if (!checkTungstenCode(code))
        return false;
    APPLICATION->settings()->set("BrthrhdTungsten", true);
    applyWindowIcon();
    return true;
}

void deactivate()
{
    APPLICATION->settings()->set("BrthrhdPlatinum", false);
    applyWindowIcon();
}

void deactivateTungsten()
{
    APPLICATION->settings()->set("BrthrhdTungsten", false);
    applyWindowIcon();
}

QPixmap emblem(int size, Tier t)
{
    const char* file = t == Tier::Platinum ? ":/brthrhd/emblem-platinum.png"
                       : t == Tier::Tungsten ? ":/brthrhd/emblem-tungsten.png"
                                             : ":/brthrhd/emblem-normal.png";
    return QPixmap(file).scaled(size, size, Qt::KeepAspectRatio, Qt::SmoothTransformation);
}

QPixmap emblem(int size, bool platinum)
{
    return emblem(size, platinum ? Tier::Platinum : Tier::Standard);
}

QIcon logo()
{
    QIcon icon;
    const Tier t = tier();
    for (int s : { 16, 24, 32, 48, 64, 128, 256, 512 })
        icon.addPixmap(emblem(s, t));
    return icon;
}

QImage splashArt(Tier t)
{
    return QImage(t == Tier::Platinum   ? ":/brthrhd/splash-platinum.png"
                  : t == Tier::Tungsten ? ":/brthrhd/splash-tungsten.png"
                                        : ":/brthrhd/splash-normal.png");
}

void applyWindowIcon()
{
    const auto icon = logo();
    QApplication::setWindowIcon(icon);
    for (auto w : QApplication::topLevelWidgets())
        w->setWindowIcon(icon);
}

}  // namespace Platinum
