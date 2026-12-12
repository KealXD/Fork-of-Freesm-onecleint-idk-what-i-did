// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  Draw your own cape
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

#include <QDialog>
#include <QImage>
#include <QList>

#include "ui/lobby/LobbySettings.h"

class QCheckBox;
class QLabel;
class QPushButton;
class PlayerModelWidget;
class CapeCanvas;

/**
 * A pixel editor for the two big faces of a cape (outside and inside, 10x16 each). The thin edges and the
 * elytra are filled in from the outside face, so the result looks right in game. Any picture can be imported:
 * a full cape texture (twice as wide as tall) is used as it is, anything else becomes the outside face.
 */
class CapeEditorDialog : public QDialog {
    Q_OBJECT
   public:
    /** existingId: a drawn cape to start from, or "" for a new one. */
    CapeEditorDialog(const QString& existingId, const QImage& skin, bool slim, const LobbyStyle& style, QWidget* parent = nullptr);

    /** The saved cape's id once accepted. */
    QString capeId() const { return m_savedId; }

    /** Builds the 64x32 cape texture from the two faces. */
    static QImage compose(const QImage& outside, const QImage& inside);

   private:
    void setColor(const QColor& color);
    void importImage();
    void changed();
    void save();

    CapeCanvas* m_canvas = nullptr;
    PlayerModelWidget* m_preview = nullptr;
    QPushButton* m_colorButton = nullptr;
    QCheckBox* m_mirror = nullptr;
    QLabel* m_hint = nullptr;
    QImage m_imported;  // a full imported texture, kept as it is until the faces are edited
    QString m_savedId;
};
