// SPDX-License-Identifier: GPL-3.0-only
package net.brthrhd.cosmetics.client;

import com.mojang.blaze3d.platform.NativeImage;

/**
 * The elytra half of a cape texture. The game's elytra is two plain 10x20x2 boxes; what makes them look like wings is
 * that most of their texture is see-through. A cape whose elytra part is painted all over shows the bare boxes, so
 * capes drawn before the launcher knew that (their files can't change: a cape's id is its hash) are put right here.
 */
final class CapeElytra {
    /** The elytra's part of a 64x32 texture: 24x22 from (22, 0). The outward face of the wings is 10x20 at (36, 2). */
    private static final int X = 22, W = 24, H = 22;
    /** Which of those pixels vanilla's wings are made of, a row each; bit 0 is x = 22. The launcher's CapeEditorDialog has the same. */
    private static final int[] SHAPE = {
        0x03fe00, 0x000c00, 0x0ff000, 0x1ff000, 0x3fe000, 0x3fe000, 0x3fe000, 0x7fe000,
        0x7fe000, 0x7fe000, 0x7fe000, 0xffc001, 0xffc001, 0xffc001, 0xffc001, 0xffc001,
        0xff8001, 0xff8001, 0xff8001, 0xff0001, 0xff0001, 0xfe0001
    };

    private CapeElytra() {}

    /** Gives the wings of a cape texture (2:1, 64 wide or more) their shape, unless it has wings of its own. */
    static void fix(NativeImage image) {
        int k = image.getWidth() / 64;
        if (empty(image, k) || copiesCape(image, k)) paint(image, k);
        else if (solid(image, k)) cut(image, k);
    }

    /** Nothing there: a texture with only a cape, which would leave the player without an elytra. */
    private static boolean empty(NativeImage image, int k) {
        for (int y = 0; y < H * k; y++)
            for (int x = X * k; x < (X + W) * k; x++)
                if (alpha(image.getPixel(x, y)) > 25) return false;
        return true;
    }

    /** No gaps at all: wings of its own, but saved without transparency. */
    private static boolean solid(NativeImage image, int k) {
        for (int y = 0; y < H * k; y++)
            for (int x = X * k; x < (X + W) * k; x++)
                if (alpha(image.getPixel(x, y)) <= 25) return false;
        return true;
    }

    /** Whether the face against the player's back, see-through in any real elytra, is the cape's picture: how the launcher used to fill it. */
    private static boolean copiesCape(NativeImage image, int k) {
        long off = 0;
        int seen = 0;
        for (int y = 0; y < 16; y++) {
            for (int x = 0; x < 10; x++) {
                int cape = image.getPixel((1 + x) * k + k / 2, (1 + y) * k + k / 2);
                int wing = image.getPixel((24 + x) * k + k / 2, 2 * k + (int) ((y + (k / 2 + 0.5f) / k) * 1.25f * k));
                if (alpha(cape) > 25) seen++;
                for (int s = 0; s < 32; s += 8) off += Math.abs((cape >> s & 0xff) - (wing >> s & 0xff));
            }
        }
        return seen > 0 && off < 160 * 4 * 12;
    }

    private static void cut(NativeImage image, int k) {
        for (int y = 0; y < H * k; y++)
            for (int x = 0; x < W * k; x++)
                if ((SHAPE[y / k] >> x / k & 1) == 0) image.setPixel(X * k + x, y, 0);
    }

    /** The outside of the cape on the outside of the wings, their edges a little darker. */
    private static void paint(NativeImage image, int k) {
        int w = 10 * k, h = 16 * k;
        for (int y = 0; y < H * k; y++) {
            int v = k + Math.clamp((y - 2 * k) * 4 / 5, 0, h - 1);
            for (int x = 0; x < W * k; x++) {
                int c = 0;
                if ((SHAPE[y / k] >> x / k & 1) != 0) {
                    int u = x - 14 * k;  // along the outward face
                    boolean face = u >= 0 && y >= 2 * k;
                    if (!face) u = y < 2 * k ? (x - 2 * k) % w : x < 2 * k ? w - 1 : 0;
                    c = image.getPixel(k + u, v);
                    if (!face) c = dim(c);
                }
                image.setPixel(X * k + x, y, c);
            }
        }
    }

    private static int dim(int c) {
        return c & 0xff000000 | (c >> 16 & 0xff) * 3 / 4 << 16 | (c >> 8 & 0xff) * 3 / 4 << 8 | (c & 0xff) * 3 / 4;
    }

    private static int alpha(int argb) {
        return argb >>> 24;
    }
}
