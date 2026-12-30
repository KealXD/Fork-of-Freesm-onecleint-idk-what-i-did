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
    /** Someone seen for the first time may only just have joined, and their game not have said hello yet. */
    private static final long NEWCOMER_MS = 15_000;
    private static final int KEEP = 4000;

    private record Entry(Selection selection, String badge, String nametag, long fetched, long due) {
        static Entry after(Entry old, Selection selection, String badge, String nametag, long now) {
            return new Entry(selection, badge, nametag, now, now + (old == null && badge.isEmpty() ? NEWCOMER_MS : FRESH_MS));
        }
    }

    private final Map<UUID, Entry> cache = new ConcurrentHashMap<>();
    private final Set<UUID> wanted = ConcurrentHashMap.newKeySet();
    private final Map<UUID, String> offlineNames = new ConcurrentHashMap<>();
    private final CosmeticsConfig config;
    private final HttpClient http = HttpClient.newBuilder().proxy(java.net.ProxySelector.getDefault()).connectTimeout(Duration.ofSeconds(8)).build();
    private volatile UUID selfId;
    private volatile long backoffUntil;
    private final CustomCapes capes = new CustomCapes();
    private final Quickhacks quickhacks;

    public CustomCapes capes() {
        return capes;
    }

    /** Whether you'd see this player's cosmetics at all (for the in-game notice). */
    public Selection self() {
        return config.enabled ? config.self : Selection.NONE;
    }

    public Quickhacks quickhacks() {
        return quickhacks;
    }

    CosmeticsStore(Path configFile) {
        config = new CosmeticsConfig(configFile);
        quickhacks = new Quickhacks(config, http);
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

    // ---- for the in-game settings page (V Config)

    public boolean showOthers() {
        return config.showOthers;
    }

    public boolean sprintSmearSetting() {
        return config.sprintSmear;
    }

    public boolean smearSurgeSetting() {
        return config.smearSurge;
    }

    public boolean smearFastOnlySetting() {
        return config.smearFastOnly;
    }

    /** Your drawn and imported capes, named as in the launcher. */
    public List<Catalogue.Item> customCapes() {
        return config.customCapes;
    }

    /** The picture of one of your own capes, or null. */
    public byte[] customCapePng(String id) {
        return CustomCapes.isCustom(id) ? CosmeticsConfig.readCape(config.customCapeFiles.get(id)) : null;
    }

    /** Makes one of your own capes drawable without wearing it. */
    public void useOwnCape(String id) {
        if (CustomCapes.isCustom(id) && !capes.has(id)) capes.putLocal(id, customCapePng(id));
    }

    /** Your picks as the launcher last gave them (or as changed in game since). */
    public Selection selfPicks() {
        return config.self;
    }

    /** Run after the launcher's config is re-read (so an open settings page can show the new values). */
    public volatile Runnable onReload = () -> {};

    /**
     * A change made in game: takes effect straight away, and is handed to the launcher (which saves it, sends your
     * picks to the party server so others see them, and writes the config back) through brthrhd-cosmetics-ingame.json.
     */
    public synchronized void applyInGame(Selection picks, boolean showOthers, boolean smear, boolean surge, boolean fastOnly, Quickhacks.Settings quickhack) {
        config.quickhack = quickhack;
        config.showOthers = showOthers;
        config.sprintSmear = smear;
        config.smearSurge = surge;
        config.smearFastOnly = fastOnly;
        config.self = picks.isBare() ? Selection.NONE : picks.withSmear(surge, fastOnly);
        if (CustomCapes.isCustom(picks.cape())) {
            // one of your own capes: show it straight away from the file the launcher keeps
            byte[] png = CosmeticsConfig.readCape(config.customCapeFiles.get(picks.cape()));
            if (png != null) {
                config.selfCapePng = png;
                capes.putLocal(picks.cape(), png);
            }
        }
        JsonObject self = new JsonObject();
        self.addProperty("cape", picks.cape());
        self.addProperty("head", picks.head());
        self.addProperty("back", picks.back());
        self.addProperty("arms", picks.arms());
        self.addProperty("legs", picks.legs());
        self.addProperty("neural", picks.neural());
        JsonObject o = new JsonObject();
        o.addProperty("at", System.currentTimeMillis());
        o.add("self", self);
        o.addProperty("show_others", showOthers);
        o.addProperty("sprint_smear", smear);
        o.addProperty("smear_style", surge ? "surge" : "classic");
        o.addProperty("smear_fast_only", fastOnly);
        o.add("quickhack", quickhack.toJson());
        try {
            Path out = config.file().resolveSibling("brthrhd-cosmetics-ingame.json");
            Path tmp = out.resolveSibling(out.getFileName() + ".tmp");
            java.nio.file.Files.writeString(tmp, o.toString(), java.nio.charset.StandardCharsets.UTF_8);
            java.nio.file.Files.move(tmp, out, java.nio.file.StandardCopyOption.REPLACE_EXISTING, java.nio.file.StandardCopyOption.ATOMIC_MOVE);
        } catch (Exception e) {
            BrthrhdCosmeticsCommon.LOG.warn("BRTHRHD Cosmetics: couldn't save the change for the launcher: {}", e.toString());
        }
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
        Entry e = look(id, name);
        return e == null ? Selection.NONE : e.selection;
    }

    /**
     * The badge this player has next to their name: "star", "v", "v_stars", or "" for who isn't on the client right now.
     * Render thread, for every name.
     */
    public String badge(UUID id, String name) {
        if (!config.enabled || !config.showBadges || id == null) return "";
        if (id.equals(selfId)) return config.selfBadge;
        Entry e = look(id, name);
        return e == null ? "" : e.badge;
    }

    /** The colours of this player's name (see NameColours), or "" for none. Shown and hidden together with the badges. */
    public String nametag(UUID id, String name) {
        if (!config.enabled || !config.showBadges || id == null) return "";
        if (id.equals(selfId)) return config.selfNametag;
        Entry e = look(id, name);
        return e == null ? "" : e.nametag;
    }

    /** What is known about them; asks again when that is old. */
    private Entry look(UUID id, String name) {
        Entry e = cache.get(id);
        if (e == null || System.currentTimeMillis() > e.due) {
            // version 3 = UUID made from "OfflinePlayer:<name>" (offline-mode servers, LAN, party worlds)
            if (id.version() == 3 && name != null && !name.isEmpty()) offlineNames.put(id, name);
            wanted.add(id);
        }
        return e;
    }

    private void run() {
        long lastConfig = 0;
        while (true) {
            try {
                Thread.sleep(750);
                long now = System.currentTimeMillis();
                if (now - lastConfig > 2000) {
                    lastConfig = now;
                    String server = config.server;
                    if (config.reload()) {
                        if (!config.server.equals(server)) cache.clear();
                        if (config.selfCapePng != null) capes.putLocal(config.self.cape(), config.selfCapePng);
                        try {
                            onReload.run();
                        } catch (Throwable t) {
                            BrthrhdCosmeticsCommon.LOG.debug("BRTHRHD Cosmetics: {}", t.toString());
                        }
                    }
                    Status.writeIfDirty();
                }
                quickhacks.network();
                if (config.enabled) capes.fetchWanted(http, config.server);
                if (wanted.isEmpty() || now < backoffUntil || !config.enabled || !config.showOthers && !config.showBadges) continue;
                if (cache.size() > KEEP) cache.values().removeIf(e -> now - e.due > FRESH_MS);
                List<UUID> batch = new ArrayList<>();
                for (UUID id : wanted) {
                    wanted.remove(id);
                    Entry e = cache.get(id);
                    if (e != null && now < e.due) continue;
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
                String badge = CosmeticsConfig.badge(textIn(body, "badges", id, n));
                String nametag = NameColours.clean(textIn(body, "nametags", id, n));
                cache.put(id, Entry.after(cache.get(id), s, badge, nametag, now));
            }
        } catch (Exception e) {
            // keep whatever we had, try again in a minute
            for (UUID id : batch) cache.compute(id, (k, old) -> new Entry(old == null ? Selection.NONE : old.selection, old == null ? "" : old.badge, old == null ? "" : old.nametag, now, now + RETRY_MS));
            backoffUntil = now + 30_000;
            Status.server(false, e.toString());
            BrthrhdCosmeticsCommon.LOG.debug("BRTHRHD Cosmetics: lookup failed: {}", e.toString());
        }
    }

    /** What the answer has for this player in that part of it: by account, or else by name (null when that isn't asked about). */
    private static String textIn(JsonObject body, String part, UUID id, String name) {
        String s = textIn(body, part, id.toString().replace("-", ""));
        return s.isEmpty() && name != null ? textIn(body, part + "_by_name", name.toLowerCase(java.util.Locale.ROOT)) : s;
    }

    private static String textIn(JsonObject body, String part, String key) {
        JsonElement all = body.get(part); // not there on an older party server
        JsonElement b = all != null && all.isJsonObject() ? all.getAsJsonObject().get(key) : null;
        return b != null && b.isJsonPrimitive() ? b.getAsString() : "";
    }
}
