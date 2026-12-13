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
class QComboBox;
class QLabel;
class QPushButton;
class PlayerModelWidget;
class CapeCanvas;

/**
 * A pixel editor for the two big faces of a cape (outside and inside, 10x16 each). The thin edges and the
 * elytra are filled in from the outside face, so the result looks right in game. Any picture can be imported:
 * a full cape texture (twice as wide as tall) is used as it is, anything else becomes the outside face.
 * Imports keep their detail: the cape texture can be anything from 64x32 up to 4096x2048 ("4K").
 */
class CapeEditorDialog : public QDialog {
    Q_OBJECT
   public:
    /** existingId: a drawn cape to start from, or "" for a new one. */
    CapeEditorDialog(const QString& existingId, const QImage& skin, bool slim, const LobbyStyle& style, QWidget* parent = nullptr);

    /** The saved cape's id once accepted. */
    QString capeId() const { return m_savedId; }

    /** Builds the cape texture from the two faces, `scale` times 64x32 (the faces are stretched to fit). */
    static QImage compose(const QImage& outside, const QImage& inside, int scale = 1);

   private:
    void setColor(const QColor& color);
    void importImage();
    void changed();
    void save();
    /** Rebuilds the imported cape at the chosen quality. */
    void applyImport();
    /** Texture width (64..4096) for the quality picked, or the best one for the import when on Auto. */
    int importWidth() const;

    CapeCanvas* m_canvas = nullptr;
    PlayerModelWidget* m_preview = nullptr;
    QPushButton* m_colorButton = nullptr;
    QCheckBox* m_mirror = nullptr;
    QLabel* m_hint = nullptr;
    QComboBox* m_quality = nullptr;
    QLabel* m_qualityInfo = nullptr;
    QImage m_imported;  // the texture built from an import, kept as it is until the faces are edited
    QImage m_source;    // what was imported, so it can be rebuilt at another quality
    bool m_sourceIsTexture = false;
    QString m_savedId;
};
