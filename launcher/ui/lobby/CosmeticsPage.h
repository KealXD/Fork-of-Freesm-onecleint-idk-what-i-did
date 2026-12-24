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
#include <QPixmap>
#include <QPointer>
#include <QWidget>

#include "brthrhd/Cosmetics.h"
#include "ui/lobby/CyberwareView.h"
#include "ui/lobby/LobbySettings.h"

class BaseInstance;
class PartyClient;

/**
 * Cosmetics: the cyberware screen (CyberwareView) filled with the catalogue and your own capes.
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
    void applyOptions(const CyberwareView::Options& options);
    void fillPlaces();
    void fillCapes();
    void showSelection();
    void showOptions();
    void updateStatus();
    void editCape(const QString& id);
    void deleteCape(const QString& id);
    /** What the mod said about the last game in this instance; empty when that can't be known. */
    CyberwareView::Status gameStatus() const;

    PartyClient* m_party;
    LobbyStyle m_style;
    QPointer<BaseInstance> m_instance;
    QImage m_skin;
    bool m_slim = false;
    Cosmetics::Selection m_selection;
    CyberwareView* m_view = nullptr;
    QHash<int, CyberwareView::PlaceInfo> m_places;  // the catalogue, without your own capes
    QHash<QString, QPixmap> m_capePictures;  // your own capes, by id
};
