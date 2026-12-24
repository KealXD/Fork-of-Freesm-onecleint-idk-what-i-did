// SPDX-License-Identifier: GPL-3.0-only
package net.brthrhd.cosmetics;

import com.google.gson.JsonArray;
import com.google.gson.JsonElement;
import com.google.gson.JsonObject;
import com.google.gson.JsonParser;
import java.io.InputStream;
import java.io.InputStreamReader;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.List;

/** Everything that can be worn, per slot and in the launcher's order, read from the bundled wearables.json. */
public final class Catalogue {
    /** One choice: its id (what is saved and sent) and its name (what is shown). */
    public record Item(String id, String name) {}

    public static final String[] SLOTS = { "cape", "head", "back", "arms", "legs", "neural" };
    private static JsonObject spec;

    private Catalogue() {}

    /** The items for "cape", "head", "back", "arms", "legs" or "neural". */
    public static List<Item> items(String slot) {
        List<Item> out = new ArrayList<>();
        JsonObject s = spec();
        if (s == null) return out;
        JsonObject order = s.getAsJsonObject("order");
        String group = slot.equals("cape") ? "capes" : slot;
        JsonArray ids = order == null ? null : order.getAsJsonArray(group);
        JsonObject all = s.getAsJsonObject(group);
        if (ids == null || all == null) return out;
        for (JsonElement e : ids) {
            String id = e.getAsString();
            JsonElement w = all.get(id);
            String name = id;
            if (w != null && w.isJsonPrimitive()) name = w.getAsString();
            else if (w != null && w.isJsonObject() && w.getAsJsonObject().has("name")) name = w.getAsJsonObject().get("name").getAsString();
            out.add(new Item(id, name));
        }
        return out;
    }

    private static synchronized JsonObject spec() {
        if (spec == null) {
            try (InputStream in = Catalogue.class.getResourceAsStream("/assets/brthrhd_cosmetics/wearables.json")) {
                if (in != null) spec = JsonParser.parseReader(new InputStreamReader(in, StandardCharsets.UTF_8)).getAsJsonObject();
            } catch (Exception e) {
                BrthrhdCosmeticsCommon.LOG.warn("BRTHRHD Cosmetics: couldn't read the catalogue: {}", e.toString());
            }
        }
        return spec;
    }
}
