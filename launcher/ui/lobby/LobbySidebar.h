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

#include <QFrame>
#include <QList>
#include <QStringList>

class QAction;
class QLabel;
class QScrollArea;
class QToolButton;
class QVBoxLayout;

/** The lobby's side menu: every launcher action, grouped into sections. Can collapse to icons only. */
class LobbySidebar : public QFrame {
    Q_OBJECT
   public:
    explicit LobbySidebar(QWidget* parent = nullptr);

    void addSection(const QString& id, const QString& title);
    QToolButton* addAction(const QString& sectionId, QAction* action);
    void setCompact(bool compact);
    bool isCompact() const { return m_compact; }
    void setHiddenSections(const QStringList& ids);

   signals:
    void compactToggled(bool compact);

   private:
    struct Section {
        QString id;
        QLabel* header = nullptr;
        QFrame* separator = nullptr;
        QList<QToolButton*> buttons;
    };
    Section* section(const QString& id);
    void applyMode();

    QVBoxLayout* m_list = nullptr;
    QScrollArea* m_scroll = nullptr;
    QToolButton* m_toggle = nullptr;
    QLabel* m_title = nullptr;
    QList<Section> m_sections;
    QStringList m_hidden;
    bool m_compact = false;
};
