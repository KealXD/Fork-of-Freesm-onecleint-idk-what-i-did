// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Freesm Launcher - Minecraft Launcher
 *  Lobby view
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

#include <QColor>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>
#include <QVariant>

class SettingsObject;

namespace LobbySettings {

struct Key {
    const char* name;
    QVariant defaultValue;
    bool appearance;  // part of a shareable theme preset
};

/** Every lobby / party setting with its default. Registered by Application. */
const QList<Key>& keys();
void registerAll(SettingsObject* settings);

/** Sidebar section ids, in display order. */
QStringList sidebarSections();
QString sidebarSectionTitle(const QString& id);

struct Preset {
    QString id;
    QString name;
    QJsonObject values;
};
QList<Preset> builtinPresets();

QJsonObject exportAppearance(SettingsObject* settings);
/** Applies the appearance keys found in obj. Unknown keys are ignored. Returns the number of keys applied. */
int importAppearance(SettingsObject* settings, const QJsonObject& obj);
void resetAppearance(SettingsObject* settings);

}  // namespace LobbySettings

/** Resolved lobby look, read from the settings. */
struct LobbyStyle {
    QColor accent;
    bool dark = true;
    QString backgroundMode;  // procedural, image, instance, cat, solid
    QString backgroundImage;
    QString backgroundFit;  // cover, contain, stretch, tile, center
    int backgroundDim = 25;
    int backgroundBlur = 0;
    QColor solidColor;
    int panelOpacity = 72;
    bool solidPanels = true;  // opaque side menu / party panel (no see-through ghosting while scrolling)
    int radius = 14;
    int fontScale = 100;
    QString fontFamily;
    QString launchStyle;  // gradient, filled, outline
    QString customQssPath;
    bool platinum = false;  // Platinum Chip Protocol: monochrome platinum look
    bool tungsten = false;  // Tungsten Cube Protocol: steel-blue look

    static LobbyStyle load(SettingsObject* settings);

    QColor text() const;
    QColor mutedText() const;
    QColor panel() const;
    QColor border() const;
    QColor hover() const;
    QColor input() const;
    int px(int base) const { return qMax(1, base * fontScale / 100); }

    QString styleSheet() const;
    /** Key that changes whenever the background must be re-rendered. */
    QString backgroundKey() const;
};
