// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Freesm Launcher - Minecraft Launcher
 *  Lobby view settings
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
#include <QVariant>
#include <QWidget>
#include <functional>

#include "ui/pages/BasePage.h"

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QSlider;
class QSpinBox;
class QTabWidget;
class QVBoxLayout;

/**
 * Settings → Lobby & Party. Every change previews live in the lobby behind the dialog;
 * pressing Cancel restores what was there before.
 */
class LobbyPage : public QWidget, public BasePage {
    Q_OBJECT
   public:
    explicit LobbyPage(QWidget* parent = nullptr);
    ~LobbyPage() override;

    QString displayName() const override { return tr("Lobby & Party"); }
    QIcon icon() const override { return QIcon::fromTheme("launch"); }
    QString id() const override { return "lobby-settings"; }
    QString helpPage() const override { return "Launcher-settings"; }
    bool apply() override;

   private:
    QWidget* buildAppearance();
    QWidget* buildLayout();
    QWidget* buildLaunching();
    QWidget* buildLaunchSequence();
    QWidget* buildParty();
    QWidget* buildUpdates();
    void loadValues();
    void refreshFeaturedList();
    void testPartyServer();

    // helpers that bind a control to a setting (live)
    QCheckBox* check(const QString& text, const char* key);
    QComboBox* combo(const QList<QPair<QString, QString>>& items, const char* key);
    QSlider* slider(int min, int max, const char* key, QLabel* valueLabel, const QString& suffix);
    void setColorButton(QPushButton* button, const QString& color);

    QHash<QString, QVariant> m_snapshot;
    bool m_applied = false;
    QList<std::function<void()>> m_loaders;  // re-read settings into the controls

    QComboBox* m_preset = nullptr;
    QPushButton* m_accent = nullptr;
    QPushButton* m_solid = nullptr;
    QLineEdit* m_image = nullptr;
    QLineEdit* m_qss = nullptr;
    QComboBox* m_font = nullptr;
    QListWidget* m_featured = nullptr;
    QLineEdit* m_partyUrl = nullptr;
    QLabel* m_partyTest = nullptr;
};
