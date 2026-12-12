// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  Cosmetics geometry shared by the lobby renderers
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

#include <QImage>
#include <QList>
#include <QString>
#include <QVector3D>

/**
 * The 3D pieces of BRTHRHD Cosmetics (cape, hat, wings...) in the lobby's model space: y up from the feet
 * (the neck is at 24), the front faces +z, the character's right is -x. Same shapes as the in-game mod.
 */
namespace CosmeticMesh {

enum class Anim { None, WingFlap, Flutter, Halo, Cape };

struct Quad {
    QVector3D c[4];  // TL, TR, BR, BL; the textured side faces where (c3 - c0) x (c1 - c0) points
    QImage texture;
};

struct Piece {
    QList<Quad> quads;
    QVector3D center;  // for sorting
    bool onHead = false;  // turns with the head (hats), otherwise with the body
    Anim anim = Anim::None;
    float animSign = 1;  // which side, for wings
    QVector3D animPivot;
};

/** cape: a catalogue or drawn cape id; capeImage, if not null, is used as the cape texture instead. */
QList<Piece> build(const QString& cape, const QImage& capeImage, const QString& head, const QString& back);

/** The idle rotation of an animated piece, in degrees around its pivot, at time t seconds. walk (0..1) lifts a cape. */
float angle(Anim anim, float sign, float t, float walk = 0);

}  // namespace CosmeticMesh
