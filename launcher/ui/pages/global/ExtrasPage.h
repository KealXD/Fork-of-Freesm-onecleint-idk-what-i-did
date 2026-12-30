// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Freesm Launcher - Minecraft Launcher
 *  Extras: client badges and premium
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

#include <QIcon>
#include <QWidget>

#include "ui/pages/BasePage.h"

/**
 * Settings → Extras: the badge next to your name in game, and the activation code for the premium one.
 * Which badge you have is kept with your account on the party server and saved there straight away.
 */
class ExtrasPage : public QWidget, public BasePage {
    Q_OBJECT
   public:
    explicit ExtrasPage(QWidget* parent = nullptr);

    QString displayName() const override { return tr("Extras"); }
    QIcon icon() const override;
    QString id() const override { return "extras-settings"; }
    QString helpPage() const override { return "Launcher-settings"; }
    bool apply() override;

   private:
    class QCheckBox* m_show = nullptr;
};
