// SPDX-License-Identifier: GPL-3.0-only
package net.brthrhd.cosmetics;

import com.google.gson.JsonObject;

/** What one player wears. Empty strings mean nothing in that slot. */
public record Selection(String cape, String head, String back, String arms, String legs) {
    public static final Selection NONE = new Selection("", "", "", "", "");

    public boolean isEmpty() {
        return cape.isEmpty() && head.isEmpty() && back.isEmpty() && arms.isEmpty() && legs.isEmpty();
    }

    static Selection fromJson(JsonObject o) {
        if (o == null) return NONE;
        return new Selection(str(o, "cape"), str(o, "head"), str(o, "back"), str(o, "arms"), str(o, "legs"));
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
