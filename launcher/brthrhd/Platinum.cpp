// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  Platinum Chip Protocol
 */

#include "Platinum.h"

#include <QApplication>
#include <QCryptographicHash>

#include "Application.h"
#include "settings/SettingsObject.h"

namespace Platinum {

namespace {
// SHA-256 of "BRTHRHD-PCP:" + access code. A lock for fun, not security: the check runs on the player's own PC.
constexpr const char* kCodeHash = "08d50476d9d84b00bc6432f0c34643de9af9d73a17536f04d6187c5d60ae5021";
}  // namespace

bool active()
{
    return APPLICATION && APPLICATION->settings() && APPLICATION->settings()->get("BrthrhdPlatinum").toBool();
}

bool checkCode(const QString& code)
{
    const auto hash = QCryptographicHash::hash(("BRTHRHD-PCP:" + code.trimmed()).toUtf8(), QCryptographicHash::Sha256).toHex();
    return hash == kCodeHash;
}

bool unlock(const QString& code)
{
    if (!checkCode(code))
        return false;
    APPLICATION->settings()->set("BrthrhdPlatinum", true);
    applyWindowIcon();
    return true;
}

void deactivate()
{
    APPLICATION->settings()->set("BrthrhdPlatinum", false);
    applyWindowIcon();
}

QPixmap emblem(int size, bool platinum)
{
    QPixmap pm(platinum ? ":/brthrhd/emblem-platinum.png" : ":/brthrhd/emblem-normal.png");
    return pm.scaled(size, size, Qt::KeepAspectRatio, Qt::SmoothTransformation);
}

QIcon logo()
{
    QIcon icon;
    const bool p = active();
    for (int s : { 16, 24, 32, 48, 64, 128, 256, 512 })
        icon.addPixmap(emblem(s, p));
    return icon;
}

QImage splashArt(bool platinum)
{
    return QImage(platinum ? ":/brthrhd/splash-platinum.png" : ":/brthrhd/splash-normal.png");
}

void applyWindowIcon()
{
    const auto icon = logo();
    QApplication::setWindowIcon(icon);
    for (auto w : QApplication::topLevelWidgets())
        w->setWindowIcon(icon);
}

}  // namespace Platinum
