// SPDX-License-Identifier: GPL-3.0-only
package net.brthrhd.cosmetics;

import com.google.gson.JsonElement;
import com.google.gson.JsonObject;
import com.google.gson.JsonParser;
import java.net.URI;
import java.net.http.HttpClient;
import java.net.http.HttpRequest;
import java.net.http.HttpResponse;
import java.nio.file.Path;
import java.time.Duration;
import java.util.ArrayList;
import java.util.List;
import java.util.Map;
import java.util.Set;
import java.util.UUID;
import java.util.concurrent.ConcurrentHashMap;

/**
 * Who wears what. The render thread only ever reads the map; one background thread asks the party server
 * about players it sees (in batches, at most once a minute per player) and re-reads the config. Offline-mode and
 * LAN worlds give players name-based UUIDs that the party server never saw, so for those the name is asked about too.
 */
public final class CosmeticsStore {
    private static final long FRESH_MS = 60_000;
    private static final long RETRY_MS = 60_000;
    private static final int BATCH = 64;

    private record Entry(Selection selection, long fetched) {}

    private final Map<UUID, Entry> cache = new ConcurrentHashMap<>();
    private final Set<UUID> wanted = ConcurrentHashMap.newKeySet();
    private final Map<UUID, String> offlineNames = new ConcurrentHashMap<>();
    private final CosmeticsConfig config;
    private final HttpClient http = HttpClient.newBuilder().proxy(java.net.ProxySelector.getDefault()).connectTimeout(Duration.ofSeconds(8)).build();
    private volatile UUID selfId;
    private volatile long backoffUntil;
    private final CustomCapes capes = new CustomCapes();

    public CustomCapes capes() {
        return capes;
    }

    /** Whether you'd see this player's cosmetics at all (for the in-game notice). */
    public Selection self() {
        return config.enabled ? config.self : Selection.NONE;
    }

    CosmeticsStore(Path configFile) {
        config = new CosmeticsConfig(configFile);
        config.reload();
        if (config.selfCapePng != null) capes.putLocal(config.self.cape(), config.selfCapePng);
        Thread t = new Thread(this::run, "BRTHRHD Cosmetics");
        t.setDaemon(true);
        t.setPriority(Thread.MIN_PRIORITY);
        t.start();
    }

    /** Whether sprinting with the Chrono Spine leaves afterimages (a launcher option). */
    public boolean sprintSmear() {
        return config.enabled && config.sprintSmear;
    }

    /** Whether afterimages use the long, bright "surge" trail (a launcher option). */
    public boolean smearSurge() {
        return config.smearSurge;
    }

    /** Whether afterimages only appear when sprinting fast, around Speed II (a launcher option). */
    public boolean smearFastOnly() {
        return config.smearFastOnly;
    }

    /** The local player, whose pick comes straight from the launcher's config (works offline too). */
    public void setSelf(UUID id) {
        selfId = id;
    }

    /** Called from the render thread for every player being drawn: must be cheap. */
    public Selection get(UUID id, String name) {
        if (!config.enabled || id == null) return Selection.NONE;
        if (id.equals(selfId)) return config.self;
        if (!config.showOthers) return Selection.NONE;
        Entry e = cache.get(id);
        long now = System.currentTimeMillis();
        if (e == null || now - e.fetched > FRESH_MS) {
            // version 3 = UUID made from "OfflinePlayer:<name>" (offline-mode servers, LAN, party worlds)
            if (id.version() == 3 && name != null && !name.isEmpty()) offlineNames.put(id, name);
            wanted.add(id);
        }
        return e == null ? Selection.NONE : e.selection;
    }

    private void run() {
        long lastConfig = 0;
        while (true) {
            try {
                Thread.sleep(750);
                long now = System.currentTimeMillis();
                if (now - lastConfig > 2000) {
                    lastConfig = now;
                    if (config.reload()) {
                        cache.clear();
                        if (config.selfCapePng != null) capes.putLocal(config.self.cape(), config.selfCapePng);
                    }
                    Status.writeIfDirty();
                }
                if (config.enabled) capes.fetchWanted(http, config.server);
                if (wanted.isEmpty() || now < backoffUntil || !config.enabled || !config.showOthers) continue;
                List<UUID> batch = new ArrayList<>();
                for (UUID id : wanted) {
                    wanted.remove(id);
                    Entry e = cache.get(id);
                    if (e != null && now - e.fetched < RETRY_MS) continue;
                    batch.add(id);
                    if (batch.size() >= BATCH) break;
                }
                if (!batch.isEmpty()) fetch(batch);
            } catch (InterruptedException e) {
                return;
            } catch (Throwable t) {
                BrthrhdCosmeticsCommon.LOG.debug("BRTHRHD Cosmetics: {}", t.toString());
            }
        }
    }

    private void fetch(List<UUID> batch) {
        StringBuilder ids = new StringBuilder();
        StringBuilder names = new StringBuilder();
        for (UUID id : batch) {
            if (ids.length() > 0) ids.append(',');
            ids.append(id.toString().replace("-", ""));
            String n = offlineNames.get(id);
            if (n != null && n.matches("[A-Za-z0-9_]{1,16}")) {
                if (names.length() > 0) names.append(',');
                names.append(n.toLowerCase(java.util.Locale.ROOT));
            }
        }
        long now = System.currentTimeMillis();
        try {
            HttpRequest req = HttpRequest.newBuilder(URI.create(config.server + "/v1/cosmetics?uuids=" + ids + (names.length() > 0 ? "&names=" + names : "")))
                                  .timeout(Duration.ofSeconds(10))
                                  .header("User-Agent", "BRTHRHD-Cosmetics/1")
                                  .GET()
                                  .build();
            HttpResponse<String> res = http.send(req, HttpResponse.BodyHandlers.ofString());
            if (res.statusCode() != 200) throw new IllegalStateException("HTTP " + res.statusCode());
            Status.server(true, "");
            JsonObject body = JsonParser.parseString(res.body()).getAsJsonObject();
            JsonObject all = body.getAsJsonObject("cosmetics");
            JsonObject byName = body.has("by_name") && body.get("by_name").isJsonObject() ? body.getAsJsonObject("by_name") : null;
            for (UUID id : batch) {
                JsonElement el = all == null ? null : all.get(id.toString().replace("-", ""));
                String n = offlineNames.get(id);
                if ((el == null || !el.isJsonObject()) && byName != null && n != null) el = byName.get(n.toLowerCase(java.util.Locale.ROOT));
                Selection s = el != null && el.isJsonObject() ? Selection.fromJson(el.getAsJsonObject()) : Selection.NONE;
                cache.put(id, new Entry(s, now));
            }
        } catch (Exception e) {
            // keep whatever we had, try again in a minute
            for (UUID id : batch) cache.compute(id, (k, old) -> new Entry(old == null ? Selection.NONE : old.selection, now - FRESH_MS + RETRY_MS));
            backoffUntil = now + 30_000;
            Status.server(false, e.toString());
            BrthrhdCosmeticsCommon.LOG.debug("BRTHRHD Cosmetics: lookup failed: {}", e.toString());
        }
    }
}
