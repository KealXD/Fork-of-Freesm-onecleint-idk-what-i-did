// SPDX-License-Identifier: GPL-3.0-only
package net.brthrhd.cosmetics;

import java.util.regex.Pattern;

/**
 * The colours of a premium player's name: "rainbow", or one to three RRGGBB colours with dashes between them (more than one
 * is a gradient), with a ~ at the end when they move. The launcher's preview (launcher/brthrhd/NameColours) does the same sums.
 */
public final class NameColours {
    private static final Pattern FORM = Pattern.compile("(rainbow|[0-9a-f]{6}(-[0-9a-f]{6}){0,2})~?");
    /** How long moving colours take to come round, and how often they are worked out anew. */
    private static final long ROUND_MS = 3000, STEP_MS = 50;

    private NameColours() {}

    /** What the party server or the launcher said, or "" when that isn't any colours. */
    static String clean(String s) {
        return s != null && s.length() <= 32 && FORM.matcher(s).matches() ? s : "";
    }

    public static boolean moves(String colours) {
        return colours.endsWith("~");
    }

    /** Where moving colours are now; the same number means the same look. */
    public static int step() {
        return (int) (System.currentTimeMillis() % ROUND_MS / STEP_MS);
    }

    /** The colours of a name that is `letters` long, one for each letter. */
    public static int[] of(String colours, int letters, int step) {
        boolean moves = moves(colours);
        String look = moves ? colours.substring(0, colours.length() - 1) : colours;
        double shift = moves ? step * STEP_MS / (double) ROUND_MS : 0;
        int[] out = new int[letters];
        if (look.equals("rainbow")) {
            for (int i = 0; i < letters; i++) out[i] = hue(0.8 * i / Math.max(1, letters - 1) - shift);
            return out;
        }
        String[] parts = look.split("-");
        int[] stops = new int[parts.length];
        for (int i = 0; i < parts.length; i++) stops[i] = Integer.parseInt(parts[i], 16);
        for (int i = 0; i < letters; i++) {
            double at = i / (double) Math.max(1, letters - 1);
            if (moves) {
                // there and back again, so that it has no seam
                double round = at / 2 - shift;
                round -= Math.floor(round);
                at = round < 0.5 ? round * 2 : 2 - round * 2;
            }
            double place = at * (stops.length - 1);
            int from = Math.min((int) place, Math.max(0, stops.length - 2));
            out[i] = mix(stops[from], stops[Math.min(from + 1, stops.length - 1)], place - from);
        }
        return out;
    }

    /** A bright, slightly soft colour of the rainbow: 0 is red, 1 is red again. */
    private static int hue(double h) {
        h -= Math.floor(h);
        int rgb = 0;
        for (int n : new int[] { 5, 3, 1 }) {
            double k = (n + h * 6) % 6;
            rgb = rgb << 8 | (int) Math.round(255 * (1 - 0.65 * Math.max(0, Math.min(1, Math.min(k, 4 - k)))));
        }
        return rgb;
    }

    private static int mix(int a, int b, double t) {
        int rgb = 0;
        for (int shift = 16; shift >= 0; shift -= 8) {
            int x = a >> shift & 255, y = b >> shift & 255;
            rgb |= (int) Math.round(x + (y - x) * t) << shift;
        }
        return rgb;
    }
}
