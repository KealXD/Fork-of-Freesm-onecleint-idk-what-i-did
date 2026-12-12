// SPDX-License-Identifier: GPL-3.0-only
package net.brthrhd.cosmetics;

/**
 * The rhythm wings flap to. One beat is a quick, strong downstroke followed by a slower recovery,
 * eased at both ends so the wing hangs for a moment at the top and bottom. The launcher's preview
 * uses the same curve (launcher/ui/lobby/CosmeticMesh.cpp).
 */
public final class WingBeat {
    /** Fraction of a beat spent on the downstroke. */
    public static final float DOWNSTROKE = 0.38f;

    private WingBeat() {}

    /** +1 = wings raised, -1 = wings lowered. phase counts beats (1.0 = one full beat). */
    public static float wave(float phase) {
        float p = phase - (float) Math.floor(phase);
        if (p < DOWNSTROKE) return 1f - 2f * ease(p / DOWNSTROKE);
        return -1f + 2f * ease((p - DOWNSTROKE) / (1f - DOWNSTROKE));
    }

    private static float ease(float s) {
        return s * s * (3f - 2f * s);
    }
}
