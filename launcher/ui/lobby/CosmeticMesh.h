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
#include <QMatrix4x4>
#include <QPolygonF>
#include <QVector3D>
#include <QVector>

/**
 * The 3D pieces of BRTHRHD Cosmetics (cape, hat, wings...) in the lobby's model space: y up from the feet
 * (the neck is at 24), the front faces +z, the character's right is -x. Same shapes as the in-game mod.
 */
namespace CosmeticMesh {

/** How a piece moves; mirrors WearableModel.setupAnim in the mod. */
enum class Motion { None, Flap, Sway, Spin, Halo, Twitch, LegacyFlapRight, LegacyFlapLeft, FlutterRight, FlutterLeft, Cape, Blade, Pump };

/** The body part a piece is worn on (and moves with). */
enum class Attach { Body, Head, ArmR, ArmL, LegR, LegL };

struct Quad {
    QVector3D c[4];  // TL, TR, BR, BL; the textured side faces where (c3 - c0) x (c1 - c0) points
    QImage texture;
};

struct Piece {
    /** In the piece's own frame: Minecraft model units around its pivot for hats and wings; lobby model space for the cape. */
    QList<Quad> quads;
    QVector3D center;  // same frame, for sorting
    bool onHead = false;      // turns with the head (hats), otherwise with the body
    Attach attach = Attach::Body;  // limb pieces (arm blades, leg struts) swing with that limb
    bool glow = false;        // drawn at full brightness (neon strips, lenses)
    bool afterimage = false;  // leaves a smear of afterimages behind a moving character
    bool behindBody = false;  // sorted behind the body it's worn on (wings, backpacks, the cape)
    int parent = -1;          // jointed pieces hang off an earlier piece
    QVector3D pivot, rot;     // Minecraft pose: offset and rotation in degrees (Z, then Y, then X)
    Motion motion = Motion::None;
    QVector3D amount;  // flap/sway degrees per axis, spin speed in y
    float lag = 0;
    float beat = 1.6f;  // seconds per wing beat
    int index = 0;      // position in its wearable (twitching ears alternate)
};

/** cape: a catalogue or drawn cape id; capeImage, if not null, is used as the cape texture instead. */
QList<Piece> build(const QString& cape,
                   const QImage& capeImage,
                   const QString& head,
                   const QString& back,
                   const QString& arms = {},
                   const QString& legs = {});

/** Whether any piece wants the afterimage smear. */
bool hasAfterimage(const QList<Piece>& pieces);

/**
 * Where each piece is at time t (seconds): matrices from the piece's frame to the lobby model space.
 * walk (0..1) deepens wing strokes and lifts a cape; capeTilt is subtracted from the cape's swing
 * (the body leaning forward), keeping it clear of the back. deploy (0..1) swings arm blades out;
 * stride (-1..1, the right leg's swing) pumps leg struts.
 */
/** Whether tex drawn onto the screen polygon poly ends up smaller than the texture itself. */
bool shrinks(const QImage& tex, const QPolygonF& poly);

QVector<QMatrix4x4> poses(const QList<Piece>& pieces, float t, float walk = 0, float capeTilt = 0, float deploy = 0, float stride = 0);

}  // namespace CosmeticMesh
