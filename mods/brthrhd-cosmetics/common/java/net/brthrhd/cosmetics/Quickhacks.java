// SPDX-License-Identifier: GPL-3.0-only
package net.brthrhd.cosmetics;

import com.google.gson.JsonArray;
import com.google.gson.JsonObject;
import com.google.gson.JsonParser;
import java.net.URI;
import java.net.http.HttpClient;
import java.net.http.WebSocket;
import java.net.http.WebSocketHandshakeException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.time.Duration;
import java.util.ArrayList;
import java.util.List;
import java.util.Queue;
import java.util.UUID;
import java.util.concurrent.CompletableFuture;
import java.util.concurrent.CompletionException;
import java.util.concurrent.CompletionStage;
import java.util.concurrent.ConcurrentLinkedQueue;

/**
 * Quickhacks between running games: whoever wears the netrunner implant presses a key and the screens of players around
 * them go black for a few seconds. The party server only carries the message (nothing goes through the Minecraft server),
 * and the game that is hacked decides: it looks for the hacker in its own world, within range, and only if you allow it.
 *
 * The game's side of it is client/Quickhacking. Everything here that touches the connection runs on the store thread or
 * the connection's own; what arrives waits in a queue for the game's next tick.
 */
public final class Quickhacks {
    public static final String IMPLANT = "netrunner_implant";
    public static final double RANGE = 20;
    /** Added when checking someone else's hack: they saw you where you were a moment ago. */
    public static final double LAG_SLACK = 4;
    public static final int MAX_SECONDS = 10;
    public static final int[] SECONDS = { 1, 2, 3, 5, 8, 10 };
    public static final String DEFAULT_KEY = "key.keyboard.h";
    /** After a blackout nobody can start another one on you for this long. */
    public static final long GRACE_MS = 10_000;

    /** What the wearer and their possible victims set up. Without the readout your key does its work and shows
     * nothing; without the sound it makes no noise when it hits. */
    public record Settings(String key, int seconds, boolean allow, boolean readout, boolean sound) {
        public static final Settings DEFAULT = new Settings(DEFAULT_KEY, 3, true, true, true);

        public Settings {
            if (key == null || !key.matches("key\\.(keyboard|mouse)\\.[a-z0-9.]{1,40}")) key = DEFAULT_KEY;
            seconds = Math.max(1, Math.min(MAX_SECONDS, seconds));
        }

        static Settings fromJson(JsonObject o) {
            if (o == null) return DEFAULT;
            try {
                return new Settings(o.has("key") ? o.get("key").getAsString() : DEFAULT_KEY, o.has("seconds") ? o.get("seconds").getAsInt() : 3,
                                    !o.has("allow") || o.get("allow").getAsBoolean(), !o.has("readout") || o.get("readout").getAsBoolean(),
                                    !o.has("sound") || o.get("sound").getAsBoolean());
            } catch (RuntimeException e) {
                return DEFAULT;
            }
        }

        JsonObject toJson() {
            JsonObject o = new JsonObject();
            o.addProperty("key", key);
            o.addProperty("seconds", seconds);
            o.addProperty("allow", allow);
            o.addProperty("readout", readout);
            o.addProperty("sound", sound);
            return o;
        }
    }

    /** A player near the hacker. Offline-mode and LAN worlds make UUIDs from names, so there the name counts. */
    public record Target(UUID id, String name) {
        boolean offline() {
            return id.version() == 3;
        }
    }

    /** What the server says, for the game's tick to act on. */
    public sealed interface Event {
        /** Someone hacks you: who, and for how long. */
        record Hacked(String uuid, String name, int seconds) implements Event {}
        /** Your hack went out to this many players. */
        record Sent(int reached, long waitMs) implements Event {}
        record Refused(String reason, long waitMs) implements Event {}
        /** What became of it: "hit", "blocked" or "busy". */
        record Result(String name, String result) implements Event {}
    }

    public enum Link { OFF, CONNECTING, READY }

    private static final long IDLE_MS = 60_000;
    private static final long PING_MS = 45_000;

    private final CosmeticsConfig config;
    private final HttpClient http;
    private final Queue<Event> events = new ConcurrentLinkedQueue<>();
    private volatile long lastCompany;
    private volatile WebSocket socket;
    private volatile boolean connecting;
    private volatile String problem = "";
    private volatile String refusedTicket = "";
    private volatile long lastHeard;
    private long lastPing;
    private long nextTry;
    private long wait = 5_000;
    private String connectedTo = "";
    private CompletableFuture<?> sending = CompletableFuture.completedFuture(null);

    Quickhacks(CosmeticsConfig config, HttpClient http) {
        this.config = config;
        this.http = http;
    }

    // ---- the game's thread

    public boolean armed() {
        return config.enabled && config.self.neural().equals(IMPLANT);
    }

    public Settings settings() {
        return config.quickhack;
    }

    /** Other players are in this world: worth being connected. */
    public void company() {
        lastCompany = System.currentTimeMillis();
    }

    public void leftWorld() {
        lastCompany = 0;
        events.clear();
    }

    /** The next thing the server said, or null. */
    public Event next() {
        return events.poll();
    }

    public Link link() {
        return socket != null ? Link.READY : connecting ? Link.CONNECTING : Link.OFF;
    }

    /** Why there is no connection, in a few words for the player; empty when nothing went wrong. */
    public String problem() {
        return problem;
    }

    public void hack(List<Target> near, int seconds) {
        JsonArray targets = new JsonArray();
        for (Target t : near) {
            JsonObject o = new JsonObject();
            o.addProperty("uuid", t.id().toString().replace("-", ""));
            o.addProperty("name", t.name());
            o.addProperty("offline", t.offline());
            targets.add(o);
        }
        JsonObject o = new JsonObject();
        o.addProperty("type", "Hack");
        o.add("targets", targets);
        o.addProperty("seconds", seconds);
        send(o.toString());
    }

    /** Tells the hacker what happened: "hit", "blocked", "busy", or "away" for not being near them at all. */
    public void answer(String result) {
        JsonObject o = new JsonObject();
        o.addProperty("type", "HackResult");
        o.addProperty("result", result);
        send(o.toString());
    }

    private synchronized void send(String text) {
        WebSocket ws = socket;
        if (ws == null) return;
        // one at a time: the socket refuses a message while the last one is still going out
        sending = sending.handle((r, e) -> null).thenCompose(x -> ws.sendText(text, true)).whenComplete((r, e) -> {
            if (e != null) drop(ws);
        });
    }

    // ---- the store thread

    /** Connects while there's a reason to and lets go when there isn't. */
    void network() {
        long now = System.currentTimeMillis();
        // being connected is also what tells the others that you are on the client: they see your badge (CosmeticsStore)
        boolean want = config.enabled && now - lastCompany < IDLE_MS;
        WebSocket ws = socket;
        if (ws != null) {
            if (!want || !connectedTo.equals(config.server) || now - lastHeard > PING_MS * 2 + 10_000) {
                drop(ws);
                try {
                    ws.sendClose(WebSocket.NORMAL_CLOSURE, "").orTimeout(3, java.util.concurrent.TimeUnit.SECONDS).whenComplete((r, e) -> ws.abort());
                } catch (RuntimeException e) {
                    ws.abort();
                }
            } else if (now - lastPing > PING_MS) {
                lastPing = now;
                send("ping");
            }
            return;
        }
        if (!want || connecting || now < nextTry) return;
        String ticket = ticket();
        if (ticket.isEmpty() || ticket.equals(refusedTicket)) {
            problem = "Sign in to the lobby in the launcher first";
            nextTry = now + 3_000;
            return;
        }
        connecting = true;
        connectedTo = config.server;
        nextTry = now + wait;
        wait = Math.min(wait * 2, 60_000);
        http.newWebSocketBuilder()
            .header("Authorization", "Bearer " + ticket)
            .header("User-Agent", "BRTHRHD-Cosmetics/1")
            .connectTimeout(Duration.ofSeconds(10))
            .buildAsync(URI.create(config.server.replaceFirst("^http", "ws") + "/v1/game/ws"), new Listener())
            .whenComplete((opened, e) -> {
                connecting = false;
                if (e == null) return;
                Throwable why = e instanceof CompletionException && e.getCause() != null ? e.getCause() : e;
                if (why instanceof WebSocketHandshakeException h && h.getResponse().statusCode() == 401) {
                    refusedTicket = ticket; // the launcher writes a new one now and then
                    problem = "Sign in to the lobby in the launcher first";
                } else problem = "The party server can't be reached";
                BrthrhdCosmeticsCommon.LOG.debug("BRTHRHD Cosmetics: quickhacks: {}", why.toString());
            });
    }

    /** The launcher keeps the ticket in a file of its own, so it never ends up in an exported instance. */
    private String ticket() {
        Path file = config.ticketFile;
        try {
            if (file == null || !Files.isRegularFile(file) || Files.size(file) > 200) return "";
            String s = Files.readString(file, StandardCharsets.UTF_8).trim();
            return s.matches("[0-9a-f]{64}") ? s : "";
        } catch (Exception e) {
            return "";
        }
    }

    private void drop(WebSocket ws) {
        if (socket == ws) socket = null;
    }

    private final class Listener implements WebSocket.Listener {
        private final StringBuilder text = new StringBuilder();

        @Override
        public void onOpen(WebSocket ws) {
            lastHeard = lastPing = System.currentTimeMillis();
            wait = 5_000;
            problem = "";
            socket = ws;
            ws.request(1);
        }

        @Override
        public CompletionStage<?> onText(WebSocket ws, CharSequence data, boolean last) {
            lastHeard = System.currentTimeMillis();
            if (text.length() + data.length() < 16_384) text.append(data);
            if (last) {
                try {
                    if (!text.toString().equals("pong")) receive(JsonParser.parseString(text.toString()).getAsJsonObject());
                } catch (RuntimeException e) {
                    BrthrhdCosmeticsCommon.LOG.debug("BRTHRHD Cosmetics: quickhacks: {}", e.toString());
                }
                text.setLength(0);
            }
            ws.request(1);
            return null;
        }

        @Override
        public CompletionStage<?> onClose(WebSocket ws, int code, String reason) {
            drop(ws);
            return null;
        }

        @Override
        public void onError(WebSocket ws, Throwable e) {
            drop(ws);
            problem = "The party server can't be reached";
        }
    }

    private void receive(JsonObject o) {
        Event e = switch (o.get("type").getAsString()) {
            case "Hacked" -> {
                JsonObject by = o.getAsJsonObject("by");
                yield new Event.Hacked(by.get("uuid").getAsString(), by.get("name").getAsString(),
                                       Math.max(1, Math.min(MAX_SECONDS, o.get("seconds").getAsInt())));
            }
            case "HackSent" -> new Event.Sent(o.get("reached").getAsInt(), o.get("wait_ms").getAsLong());
            case "HackRefused" -> new Event.Refused(o.get("reason").getAsString(), o.has("wait_ms") ? o.get("wait_ms").getAsLong() : 0);
            case "HackResult" -> new Event.Result(o.get("name").getAsString(), o.get("result").getAsString());
            default -> null;
        };
        if (e != null && events.size() < 64) events.add(e);
    }
}
