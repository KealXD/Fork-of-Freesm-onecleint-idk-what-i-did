// SPDX-License-Identifier: GPL-3.0-only
package net.brthrhd.cosmetics.client;

import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import net.brthrhd.cosmetics.BrthrhdCosmeticsCommon;
import net.brthrhd.cosmetics.CosmeticsStore;
import net.brthrhd.cosmetics.Quickhacks;
import net.brthrhd.cosmetics.Quickhacks.Event;
import net.minecraft.client.Minecraft;
import net.minecraft.client.gui.Font;
import net.minecraft.client.player.AbstractClientPlayer;
import net.minecraft.sounds.SoundEvents;
import org.joml.Matrix3x2fStack;

/**
 * Quickhacks as you see them: the key that sends one, the readout next to the crosshair that says what became of it, and
 * the black screen when somebody else's hits you. The black covers the world and everything on the HUD, also with the HUD
 * hidden, but never a menu: you can always pause, change your settings or leave. Render thread only.
 */
public final class Quickhacking {
    /** What the HUD is drawn with: Minecraft's own class for that has a different name in each version. */
    public interface Canvas {
        int width();

        int height();

        void fill(int x0, int y0, int x1, int y1, int argb);

        void text(Font font, String s, int x, int y, int argb);

        Matrix3x2fStack pose();

        /** Everything drawn from here on goes over what was drawn before. */
        void above();
    }

    private static final int CYAN = 0x5EF6FF;
    private static final int RED = 0xFF5A4F;
    private static final int PALE = 0xE8F4F5;
    private static final int DIM = 0x8FA3A8;
    private static final long READOUT_MS = 4_500;
    private static final long FADE_IN_MS = 140;
    private static final long FADE_OUT_MS = 380;
    private static final int MAX_LINES = 5;

    // your own hack
    private static long lastKey;
    private static long shownUntil;
    private static long sentAt;
    private static long readyAt;
    private static long readyFrom;
    private static int sentSeconds;
    private static String note = "";
    private static final Map<String, String> results = new LinkedHashMap<>();

    // someone else's
    private static long darkFrom;
    private static long darkUntil;
    private static String darkBy = "";

    private static Object lastLevel;

    private Quickhacking() {}

    private static long now() {
        return System.nanoTime() / 1_000_000L;
    }

    private static Quickhacks hacks() {
        CosmeticsStore store = BrthrhdCosmeticsCommon.store();
        return store == null ? null : store.quickhacks();
    }

    // ---- every client tick

    public static void tick() {
        Quickhacks hacks = hacks();
        if (hacks == null) return;
        Minecraft mc = Minecraft.getInstance();
        if (mc.level == null || mc.player == null) {
            if (lastLevel != null) {
                lastLevel = null;
                darkUntil = shownUntil = 0;
                hacks.leftWorld();
            }
            return;
        }
        lastLevel = mc.level;
        if (mc.level.players().size() > 1) hacks.company();
        for (Event e = hacks.next(); e != null; e = hacks.next()) {
            if (e instanceof Event.Hacked h) hacked(mc, hacks, h);
            else if (e instanceof Event.Sent s) sent(s);
            else if (e instanceof Event.Refused r) refused(r);
            else if (e instanceof Event.Result r) result(mc, r);
        }
        if (sentAt != 0 && now() - sentAt > 5_000) {
            sentAt = 0;
            say("The party server didn't answer");
        }
    }

    /** Someone says they hacked you: only true if they are here, close enough, and you let it happen. */
    private static void hacked(Minecraft mc, Quickhacks hacks, Event.Hacked h) {
        AbstractClientPlayer by = null;
        for (AbstractClientPlayer p : mc.level.players()) {
            if (p == mc.player) continue;
            boolean same = p.getUUID().version() == 3 ? p.getGameProfile().name().equalsIgnoreCase(h.name())
                                                      : p.getUUID().toString().replace("-", "").equalsIgnoreCase(h.uuid());
            if (same) by = p;
        }
        double reach = Quickhacks.RANGE + Quickhacks.LAG_SLACK;
        if (by == null || by.distanceToSqr(mc.player) > reach * reach) {
            hacks.answer("away");
            return;
        }
        if (!hacks.settings().allow()) {
            hacks.answer("blocked");
            return;
        }
        long now = now();
        if (now < darkUntil + Quickhacks.GRACE_MS && darkUntil != 0) {
            hacks.answer("busy");
            return;
        }
        darkFrom = now;
        darkUntil = now + h.seconds() * 1000L;
        darkBy = by.getGameProfile().name();
        mc.player.playSound(SoundEvents.BEACON_DEACTIVATE, 0.7f, 1.35f);
        hacks.answer("hit");
    }

    // ---- your key

    /** A key or mouse button went down with no menu open. */
    public static void key(String name) {
        Quickhacks hacks = hacks();
        if (hacks == null) return;
        // 26.3 gave two keys other names; settings always hold the new ones
        if (name.equals("key.keyboard.keypad.decimal")) name = "key.keyboard.keypad.period";
        else if (name.equals("key.keyboard.menu")) name = "key.keyboard.application";
        if (!name.equals(hacks.settings().key()) || !hacks.armed()) return;
        long now = now();
        boolean held = now - lastKey < 600; // a held key keeps coming
        lastKey = now;
        Minecraft mc = Minecraft.getInstance();
        if (held || mc.level == null || mc.player == null || mc.player.isSpectator()) return;
        if (sentAt != 0) return;
        results.clear();
        if (now < readyAt) {
            say("Recharging");
            return;
        }
        List<Quickhacks.Target> near = new ArrayList<>();
        for (AbstractClientPlayer p : mc.level.players())
            if (p != mc.player && !p.isSpectator() && p.distanceToSqr(mc.player) <= Quickhacks.RANGE * Quickhacks.RANGE)
                near.add(new Quickhacks.Target(p.getUUID(), p.getGameProfile().name()));
        if (near.isEmpty()) {
            say("Nobody within " + (int) Quickhacks.RANGE + " blocks");
            return;
        }
        if (hacks.link() != Quickhacks.Link.READY) {
            say(hacks.link() == Quickhacks.Link.CONNECTING || hacks.problem().isEmpty() ? "Connecting, try again in a moment" : hacks.problem());
            return;
        }
        sentAt = now;
        sentSeconds = hacks.settings().seconds();
        hacks.hack(near, sentSeconds);
        say("Uploading");
        mc.player.playSound(SoundEvents.BEACON_DEACTIVATE, 0.35f, 2f);
    }

    private static void say(String text) {
        note = text;
        shownUntil = now() + READOUT_MS;
    }

    private static void sent(Event.Sent s) {
        sentAt = 0;
        cooldown(s.waitMs());
        if (s.reached() == 0) say("No one here can be hacked");
        else if (results.isEmpty()) say("Uploaded");
    }

    private static void refused(Event.Refused r) {
        sentAt = 0;
        cooldown(r.waitMs());
        say(r.reason().equals("cooldown") ? "Recharging" : "Implant not synced yet, try again in a moment");
    }

    private static void result(Minecraft mc, Event.Result r) {
        results.put(r.name(), switch (r.result()) {
            case "hit" -> "Dark for " + sentSeconds + " s";
            case "blocked" -> "Protected";
            default -> "Still rebooting";
        });
        shownUntil = now() + READOUT_MS;
        if (r.result().equals("hit")) mc.player.playSound(SoundEvents.EXPERIENCE_ORB_PICKUP, 0.25f, 0.7f);
    }

    private static void cooldown(long ms) {
        if (ms <= 0) return;
        readyFrom = now();
        readyAt = readyFrom + ms;
    }

    // ---- on screen

    /** After the HUD, before any menu. */
    public static void draw(Canvas c) {
        long now = now();
        if (now >= darkUntil + FADE_OUT_MS && now >= shownUntil) return;
        Font font = Minecraft.getInstance().font;
        if (now < shownUntil) readout(c, font, now);
        if (now < darkUntil + FADE_OUT_MS) dark(c, font, now);
    }

    private static int argb(int rgb, float alpha) {
        return Math.round(255 * Math.max(0, Math.min(1, alpha))) << 24 | rgb;
    }

    /** Next to the crosshair: who went dark, or why nobody did, and when the next one is ready. */
    private static void readout(Canvas c, Font font, long now) {
        float a = Math.min(1f, (shownUntil - now) / 300f);
        if (a < 0.05f) return;
        List<String[]> lines = new ArrayList<>();
        for (Map.Entry<String, String> r : results.entrySet()) {
            if (lines.size() == MAX_LINES - 1 && results.size() > MAX_LINES) {
                lines.add(new String[] { "and " + (results.size() - lines.size()) + " more", "" });
                break;
            }
            lines.add(new String[] { r.getKey(), r.getValue() });
        }
        if (lines.isEmpty()) lines.add(new String[] { note, "" });
        String title = "REBOOT OPTICS";
        int inner = Math.max(92, font.width(title) + 34);
        for (String[] l : lines) inner = Math.max(inner, font.width(l[0]) + (l[1].isEmpty() ? 0 : 12 + font.width(l[1])));
        boolean charging = now < readyAt;
        int x = c.width() / 2 + 16;
        int w = Math.min(inner + 14, c.width() - x - 4);
        int h = 19 + lines.size() * 11 + (charging ? 5 : 0);
        int y = c.height() / 2 - 12;
        c.above();
        c.fill(x, y, x + w, y + h, argb(0x071014, 0.72f * a));
        c.fill(x, y, x + 2, y + h, argb(RED, a));
        c.fill(x + 2, y, x + w, y + 1, argb(RED, 0.35f * a));
        c.text(font, title, x + 8, y + 5, argb(RED, a));
        if (charging) {
            String left = String.format(Locale.ROOT, "%d s", (readyAt - now + 999) / 1000);
            c.text(font, left, x + w - 6 - font.width(left), y + 5, argb(DIM, a));
        }
        int at = y + 17;
        for (String[] l : lines) {
            c.text(font, l[0], x + 8, at, argb(PALE, a));
            if (!l[1].isEmpty()) c.text(font, l[1], x + w - 6 - font.width(l[1]), at, argb(l[1].startsWith("Dark") ? CYAN : DIM, a));
            at += 11;
        }
        if (charging) {
            float done = (now - readyFrom) / (float) Math.max(1, readyAt - readyFrom);
            c.fill(x + 8, at + 1, x + w - 6, at + 2, argb(RED, 0.25f * a));
            c.fill(x + 8, at + 1, x + 8 + Math.round((w - 14) * done), at + 2, argb(RED, a));
        }
    }

    private static void dark(Canvas c, Font font, long now) {
        float a = Math.min(1f, (now - darkFrom + 16) / (float) FADE_IN_MS);
        if (now > darkUntil) a = 1f - (now - darkUntil) / (float) FADE_OUT_MS;
        if (a <= 0f) return;
        int w = c.width(), h = c.height();
        c.above();
        c.fill(0, 0, w, h, argb(0x000000, a));
        if (a < 0.1f) return;
        int cx = w / 2, cy = h / 2;
        // corner brackets around the words
        int bw = Math.min(118, w / 2 - 10), bh = 38;
        for (int sx = -1; sx <= 1; sx += 2)
            for (int sy = -1; sy <= 1; sy += 2) {
                int px = cx + sx * bw, py = cy + sy * bh;
                c.fill(Math.min(px, px - sx * 12), py, Math.max(px, px - sx * 12), py + 1, argb(RED, 0.8f * a));
                c.fill(px, Math.min(py, py - sy * 8), px + 1, Math.max(py, py - sy * 8) + 1, argb(RED, 0.8f * a));
            }
        String title = "OPTICS OFFLINE";
        c.pose().pushMatrix();
        c.pose().translate(cx, cy - 26);
        c.pose().scale(2f, 2f);
        c.text(font, title, -font.width(title) / 2, 0, argb(RED, a));
        c.pose().popMatrix();
        String by = "Quickhacked by " + darkBy;
        c.text(font, by, cx - font.width(by) / 2, cy - 2, argb(PALE, a));
        long left = Math.max(0, darkUntil - now);
        String when = left > 0 ? String.format(Locale.ROOT, "Rebooting, %.1f s", left / 1000f) : "Back online";
        c.text(font, when, cx - font.width(when) / 2, cy + 11, argb(DIM, a));
        float done = Math.min(1f, (now - darkFrom) / (float) Math.max(1, darkUntil - darkFrom));
        c.fill(cx - 70, cy + 25, cx + 70, cy + 27, argb(RED, 0.25f * a));
        c.fill(cx - 70, cy + 25, cx - 70 + Math.round(140 * done), cy + 27, argb(RED, a));
    }
}
