// SPDX-License-Identifier: GPL-3.0-only
package net.brthrhd.cosmetics;

import com.google.gson.JsonObject;

/**
 * What one player wears. Empty strings mean nothing in that slot. surge and fastOnly are how their Sandevistan
 * afterimages look (the Surge style; only on fast sprints): the wearer picks them, so everyone sees the same.
 * neural is an implant under the skin: never drawn, and only ever known for yourself.
 */
public record Selection(String cape, String head, String back, String arms, String legs, String neural, boolean surge, boolean fastOnly) {
    public static final Selection NONE = new Selection("", "", "", "", "", "");

    public Selection(String cape, String head, String back, String arms, String legs, String neural) {
        this(cape, head, back, arms, legs, neural, false, false);
    }

    Selection withSmear(boolean surge, boolean fastOnly) {
        return new Selection(cape, head, back, arms, legs, neural, surge, fastOnly);
    }

    /** Nothing picked at all. */
    boolean isBare() {
        return isEmpty() && neural.isEmpty();
    }

    /** Nothing that can be seen. */
    public boolean isEmpty() {
        return cape.isEmpty() && head.isEmpty() && back.isEmpty() && arms.isEmpty() && legs.isEmpty();
    }

    static Selection fromJson(JsonObject o) {
        if (o == null) return NONE;
        boolean surge = "surge".equals(str(o, "smear"));
        boolean fast = o.has("smear_fast") && o.get("smear_fast").isJsonPrimitive() && o.get("smear_fast").getAsJsonPrimitive().isBoolean()
                       && o.get("smear_fast").getAsBoolean();
        return new Selection(str(o, "cape"), str(o, "head"), str(o, "back"), str(o, "arms"), str(o, "legs"), str(o, "neural"), surge, fast);
    }

    private static String str(JsonObject o, String key) {
        try {
            return o.has(key) && o.get(key).isJsonPrimitive() ? clean(o.get(key).getAsString()) : "";
        } catch (Exception e) {
            return "";
        }
    }

    /** Only catalogue-style ids ever reach texture paths. */
    static String clean(String s) {
        return s != null && s.matches("[a-z0-9_]{1,32}") ? s : "";
    }
}
