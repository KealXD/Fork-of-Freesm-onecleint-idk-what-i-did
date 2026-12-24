// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  The client's look (standard, Tungsten or Platinum)
 */

#include "Platinum.h"

#include <QApplication>
#include <QWidget>

#include "Application.h"
#include "settings/SettingsObject.h"

namespace Platinum {

Tier tier()
{
    if (!APPLICATION || !APPLICATION->settings())
        return Tier::Standard;
    const auto look = APPLICATION->settings()->get("BrthrhdLook").toString();
    if (look == "platinum")
        return Tier::Platinum;
    if (look == "tungsten")
        return Tier::Tungsten;
    return Tier::Standard;
}

QPixmap emblem(int size, Tier t)
{
    const char* file = t == Tier::Platinum ? ":/brthrhd/emblem-platinum.png"
                       : t == Tier::Tungsten ? ":/brthrhd/emblem-tungsten.png"
                                             : ":/brthrhd/emblem-normal.png";
    return QPixmap(file).scaled(size, size, Qt::KeepAspectRatio, Qt::SmoothTransformation);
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
