// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  The lobby's Cosmetics tab: pick a cape, a hat and a back item, seen in game by everyone with the mod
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

#include <QHash>
#include <QImage>
#include <QPointer>
#include <QWidget>

#include "brthrhd/Cosmetics.h"
#include "ui/lobby/LobbySettings.h"

class BaseInstance;
class PartyClient;
class PlayerModelWidget;
class QCheckBox;
class QGridLayout;
class QLabel;
class QPushButton;
class QToolButton;

/**
 * Cosmetics: a live 3D preview of your skin with the picked items, and a tile for every item per slot.
 * Picks are saved right away, sent to the party server (so friends see them) and to running games.
 * The BRTHRHD Cosmetics mod goes into supported Fabric instances on launch.
 */
class CosmeticsPage : public QWidget {
    Q_OBJECT
   public:
    CosmeticsPage(PartyClient* party, QWidget* parent = nullptr);

    void setLobbyStyle(const LobbyStyle& style);
    void setInstance(BaseInstance* instance);
    void setSkin(const QImage& skin, bool slim);
    /** Called when the tab is shown: re-reads unlocks and the selection. */
    void refresh();

   signals:
    void extrasRequested();
    /** You picked something else to wear. */
    void selectionChanged();

   private:
    void pick(Cosmetics::Slot slot, const QString& id);
    void updateTiles();
    void updatePreview();
    void updateStatus();
    void renderIcons();
    void buildGrid(Cosmetics::Slot slot);
    void editCape(const QString& id);
    void deleteCape(const QString& id);
    QString gameStatusText() const;

    PartyClient* m_party;
    LobbyStyle m_style;
    QPointer<BaseInstance> m_instance;
    QImage m_skin;
    bool m_slim = false;
    Cosmetics::Selection m_selection;

    PlayerModelWidget* m_preview = nullptr;
    QLabel* m_previewCaption = nullptr;
    QCheckBox* m_inGame = nullptr;
    QCheckBox* m_showOthers = nullptr;
    QLabel* m_sync = nullptr;
    QLabel* m_instanceNote = nullptr;
    QLabel* m_gameStatus = nullptr;
    QWidget* m_tileHost = nullptr;
    QHash<int, QGridLayout*> m_grids;
    QPushButton* m_extras = nullptr;
    struct Tile {
        Cosmetics::Slot slot;
        QString id;  // empty: "None"
        QToolButton* button;
    };
    QList<Tile> m_tiles;
    QHash<QString, QPixmap> m_icons;  // "slot:id"
    QImage m_iconSkin;
    bool m_iconSlim = false;
};
