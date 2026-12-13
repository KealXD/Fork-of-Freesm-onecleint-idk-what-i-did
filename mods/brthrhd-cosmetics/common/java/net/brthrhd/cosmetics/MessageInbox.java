// SPDX-License-Identifier: GPL-3.0-only
package net.brthrhd.cosmetics;

import com.google.gson.JsonElement;
import com.google.gson.JsonObject;
import com.google.gson.JsonParser;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.HashSet;
import java.util.List;
import java.util.Set;

/**
 * Friend messages handed over by the BRTHRHD launcher while the game runs (config/brthrhd-messages.json).
 * Only messages that arrive after the game started are shown; the file is checked about once a second.
 */
public final class MessageInbox {
    public record Message(long id, String from, String text) {}

    private static final long MAX_AGE_MS = 2 * 60 * 1000;
    private final Path file;
    private long lastModified = -1;
    private final Set<Long> seen = new HashSet<>();
    private boolean started;  // the first read only notes what's already there: those are old
    private int ticks;

    public MessageInbox(Path configDir) {
        this.file = configDir.resolve("brthrhd-messages.json");
    }

    /** Call every client tick; returns the new messages (usually none). */
    public List<Message> tick() {
        if (++ticks < 20) return List.of();
        ticks = 0;
        List<Message> out = new ArrayList<>();
        try {
            if (!Files.exists(file)) {
                started = true;
                return out;
            }
            long modified = Files.getLastModifiedTime(file).toMillis();
            if (modified == lastModified) return out;
            lastModified = modified;
            JsonObject root = JsonParser.parseString(Files.readString(file, StandardCharsets.UTF_8)).getAsJsonObject();
            long now = System.currentTimeMillis();
            Set<Long> inFile = new HashSet<>();
            for (JsonElement e : root.getAsJsonArray("messages")) {
                JsonObject m = e.getAsJsonObject();
                long id = m.get("id").getAsLong();
                inFile.add(id);
                if (!seen.add(id) || !started) continue;
                if (m.has("at") && now - m.get("at").getAsLong() > MAX_AGE_MS) continue;
                out.add(new Message(id, m.get("from").getAsString(), m.get("text").getAsString()));
            }
            seen.retainAll(inFile);  // the launcher keeps the last 20, so this stays small
            started = true;
        } catch (Exception e) {
            BrthrhdCosmeticsCommon.LOG.debug("BRTHRHD Cosmetics: couldn't read messages: {}", e.toString());
        }
        return out;
    }

    /** A message short enough for a toast's single line. */
    public static String shorten(String text, int max) {
        String t = text.replaceAll("\\s+", " ").trim();
        return t.length() <= max ? t : t.substring(0, max - 1).trim() + "…";
    }
}
