// SPDX-License-Identifier: GPL-3.0-only
package net.brthrhd.cosmetics;

import com.google.gson.JsonObject;
import com.google.gson.JsonParser;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;

/**
 * config/brthrhd-cosmetics.json, written by the BRTHRHD Client launcher each time it starts the game:
 * { "enabled": true, "show_others": true, "sprint_smear": true, "smear_style": "classic" | "surge", "smear_fast_only": false, "server": "https://...", "self": { "cape": "ember", "head": "", "back": "" } }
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
    volatile String server = DEFAULT_SERVER;
    volatile Selection self = Selection.NONE;
    /** Your own drawn cape, read from the file the launcher names ("self_cape_file"). */
    volatile byte[] selfCapePng;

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
            self = o.has("self") && o.get("self").isJsonObject() ? Selection.fromJson(o.getAsJsonObject("self")) : Selection.NONE;
            if (!self.isEmpty()) self = self.withSmear(smearSurge, smearFastOnly);
            selfCapePng = null;
            if (CustomCapes.isCustom(self.cape()) && o.has("self_cape_file")) {
                Path png = Path.of(o.get("self_cape_file").getAsString());
                if (Files.isRegularFile(png) && Files.size(png) <= CustomCapes.MAX_BYTES) selfCapePng = Files.readAllBytes(png);
            }
            return true;
        } catch (Exception e) {
            BrthrhdCosmeticsCommon.LOG.warn("BRTHRHD Cosmetics: couldn't read {}: {}", file, e.toString());
            return false;
        }
    }
}
