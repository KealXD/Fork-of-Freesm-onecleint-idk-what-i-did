// SPDX-License-Identifier: GPL-3.0-only
package net.brthrhd.cosmetics;

import com.google.gson.JsonObject;
import com.google.gson.JsonParser;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;

/**
 * config/brthrhd-cosmetics.json, written by the BRTHRHD Client launcher each time it starts the game:
 * { "enabled": true, "show_others": true, "sprint_smear": true, "smear_style": "classic" | "surge", "smear_fast_only": false, "server": "https://...", "self": { "cape": "ember", "head": "", "back": "" },
 *   "quickhack": { "key": "key.keyboard.h", "seconds": 3, "allow": true, "readout": true, "sound": true }, "ticket_file": "...",
 *   "show_badges": true, "badge": "star" | "v" | "v_stars" | "",
 *   "nametag": "" | "rainbow" | "ff8800-00ffcc~" (see NameColours) }
 * Re-read when it changes, so picking a cosmetic in the launcher shows up in a running game within a few seconds.
 */
final class CosmeticsConfig {
    static final String DEFAULT_SERVER = "https://brthrhd-party.brthrhd-party-server.workers.dev";

    volatile boolean enabled = true;
    volatile boolean showOthers = true;
    /** Afterimages behind players who sprint wearing the Chrono Spine. */
    volatile boolean sprintSmear = true;
    /** Your own afterimage style (others' comes with their picks): the long, bright "surge" trail. */
    volatile boolean smearSurge = false;
    /** Afterimages only when sprinting fast (Speed II or so), not on every sprint. */
    volatile boolean smearFastOnly = false;
    /** Your quickhack key, how long yours last, whether others' work on you, and whether yours show a readout and make a sound. */
    volatile Quickhacks.Settings quickhack = Quickhacks.Settings.DEFAULT;
    /** Where the launcher keeps what lets this game send and receive quickhacks. */
    volatile Path ticketFile;
    volatile String server = DEFAULT_SERVER;
    /** The badges next to the names of players on the client, and which one is yours. */
    volatile boolean showBadges = true;
    volatile String selfBadge = "";
    /** The colours of your name. */
    volatile String selfNametag = "";
    volatile Selection self = Selection.NONE;
    /** Your own drawn cape, read from the file the launcher names ("self_cape_file"). */
    volatile byte[] selfCapePng;
    /** Your drawn and imported capes ("custom_capes"), in the launcher's order: id, name and PNG file. */
    volatile java.util.List<Catalogue.Item> customCapes = java.util.List.of();
    volatile java.util.Map<String, Path> customCapeFiles = java.util.Map.of();

    private final Path file;
    private long lastModified = -1;

    CosmeticsConfig(Path file) {
        this.file = file;
    }

    Path file() {
        return file;
    }

    /** Returns true when the file changed since the last call. */
    synchronized boolean reload() {
        try {
            if (!Files.isRegularFile(file)) return false;
            long m = Files.getLastModifiedTime(file).toMillis();
            if (m == lastModified) return false;
            lastModified = m;
            JsonObject o = JsonParser.parseString(Files.readString(file, StandardCharsets.UTF_8)).getAsJsonObject();
            enabled = !o.has("enabled") || o.get("enabled").getAsBoolean();
            showOthers = !o.has("show_others") || o.get("show_others").getAsBoolean();
            sprintSmear = !o.has("sprint_smear") || o.get("sprint_smear").getAsBoolean();
            smearSurge = o.has("smear_style") && "surge".equals(o.get("smear_style").getAsString());
            smearFastOnly = o.has("smear_fast_only") && o.get("smear_fast_only").getAsBoolean();
            String s = o.has("server") ? o.get("server").getAsString().trim() : "";
            server = s.startsWith("https://") || s.startsWith("http://127.0.0.1") || s.startsWith("http://localhost") ? s.replaceAll("/+$", "")
                                                                                                                       : DEFAULT_SERVER;
            showBadges = !o.has("show_badges") || o.get("show_badges").getAsBoolean();
            selfBadge = o.has("badge") ? badge(o.get("badge").getAsString()) : "";
            selfNametag = o.has("nametag") ? NameColours.clean(o.get("nametag").getAsString()) : "";
            self = o.has("self") && o.get("self").isJsonObject() ? Selection.fromJson(o.getAsJsonObject("self")) : Selection.NONE;
            quickhack = Quickhacks.Settings.fromJson(o.has("quickhack") && o.get("quickhack").isJsonObject() ? o.getAsJsonObject("quickhack") : null);
            ticketFile = o.has("ticket_file") ? Path.of(o.get("ticket_file").getAsString()) : null;
            if (!self.isBare()) self = self.withSmear(smearSurge, smearFastOnly);
            java.util.List<Catalogue.Item> own = new java.util.ArrayList<>();
            java.util.Map<String, Path> files = new java.util.HashMap<>();
            if (o.has("custom_capes") && o.get("custom_capes").isJsonArray()) {
                for (var e : o.getAsJsonArray("custom_capes")) {
                    if (!e.isJsonObject()) continue;
                    JsonObject c = e.getAsJsonObject();
                    String id = c.has("id") ? c.get("id").getAsString() : "";
                    if (!CustomCapes.isCustom(id) || !c.has("file")) continue;
                    own.add(new Catalogue.Item(id, c.has("name") ? c.get("name").getAsString() : "Your cape " + (own.size() + 1)));
                    files.put(id, Path.of(c.get("file").getAsString()));
                }
            }
            customCapes = java.util.List.copyOf(own);
            customCapeFiles = java.util.Map.copyOf(files);
            selfCapePng = null;
            if (CustomCapes.isCustom(self.cape())) {
                Path png = o.has("self_cape_file") ? Path.of(o.get("self_cape_file").getAsString()) : files.get(self.cape());
                selfCapePng = readCape(png);
            }
            return true;
        } catch (Exception e) {
            BrthrhdCosmeticsCommon.LOG.warn("BRTHRHD Cosmetics: couldn't read {}: {}", file, e.toString());
            return false;
        }
    }

    /** Only the ones there are pictures of. */
    static String badge(String s) {
        return s.equals("star") || s.equals("v") || s.equals("v_stars") ? s : "";
    }

    /** A cape PNG from disk, or null when it's missing or too big. */
    static byte[] readCape(Path png) {
        try {
            if (png != null && Files.isRegularFile(png) && Files.size(png) <= CustomCapes.MAX_BYTES) return Files.readAllBytes(png);
        } catch (Exception e) {
            BrthrhdCosmeticsCommon.LOG.warn("BRTHRHD Cosmetics: couldn't read the cape {}: {}", png, e.toString());
        }
        return null;
    }
}
