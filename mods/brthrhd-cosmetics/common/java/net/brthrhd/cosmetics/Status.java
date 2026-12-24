// SPDX-License-Identifier: GPL-3.0-only
package net.brthrhd.cosmetics;

import com.google.gson.GsonBuilder;
import com.google.gson.JsonObject;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.StandardCopyOption;

/**
 * config/brthrhd-cosmetics-status.json: what the mod saw in the last game, so the launcher's Cosmetics tab can
 * say whether cosmetics actually work in this instance (and what went wrong if not).
 */
public final class Status {
    private static volatile Path file;
    private static volatile boolean dirty = true;
    private static volatile String mcVersion = "";
    private static volatile String modVersion = "";
    private static volatile long started;
    private static volatile long joined;
    private static volatile long selfDrawn;
    private static volatile String wearing = "";
    private static volatile String error = "";
    private static volatile String serverError = "";
    private static volatile long serverOk;

    private Status() {}

    static void init(Path configDir) {
        file = configDir.resolve("brthrhd-cosmetics-status.json");
        started = System.currentTimeMillis();
        dirty = true;
    }

    public static void versions(String mc, String mod) {
        mcVersion = mc == null ? "" : mc;
        modVersion = mod == null ? "" : mod;
        dirty = true;
    }

    /** Joined a world or server. */
    public static void joined() {
        joined = System.currentTimeMillis();
        dirty = true;
    }

    /** The local player was drawn (third person, inventory) with this on. */
    public static void selfDrawn(Selection sel) {
        long now = System.currentTimeMillis();
        String w = sel.cape() + "," + sel.head() + "," + sel.back() + "," + sel.arms() + "," + sel.legs();
        if (now - selfDrawn > 10_000 || !w.equals(wearing)) {
            selfDrawn = now;
            wearing = w;
            dirty = true;
        }
    }

    static void error(Throwable t) {
        StackTraceElement[] st = t.getStackTrace();
        error = t + (st.length > 0 ? " at " + st[0] : "");
        dirty = true;
    }

    static void server(boolean ok, String err) {
        if (ok) {
            if (System.currentTimeMillis() - serverOk > 60_000 || !serverError.isEmpty()) dirty = true;
            serverOk = System.currentTimeMillis();
            serverError = "";
        } else if (!err.equals(serverError)) {
            serverError = err;
            dirty = true;
        }
    }

    /** Whether the party server answered when last asked: null until then. */
    public static Boolean serverReached() {
        return !serverError.isEmpty() ? Boolean.FALSE : serverOk > 0 ? Boolean.TRUE : null;
    }

    /** Store thread. */
    static void writeIfDirty() {
        Path f = file;
        if (!dirty || f == null) return;
        dirty = false;
        JsonObject o = new JsonObject();
        o.addProperty("minecraft", mcVersion);
        o.addProperty("mod", modVersion);
        o.addProperty("started", started);
        o.addProperty("joined", joined);
        o.addProperty("self_drawn", selfDrawn);
        o.addProperty("wearing", wearing);
        o.addProperty("error", error);
        o.addProperty("server_ok", serverOk);
        o.addProperty("server_error", serverError);
        try {
            Path tmp = f.resolveSibling(f.getFileName() + ".tmp");
            Files.writeString(tmp, new GsonBuilder().setPrettyPrinting().create().toJson(o), StandardCharsets.UTF_8);
            Files.move(tmp, f, StandardCopyOption.REPLACE_EXISTING);
        } catch (Exception e) {
            BrthrhdCosmeticsCommon.LOG.debug("BRTHRHD Cosmetics: couldn't write status: {}", e.toString());
        }
    }
}
