// SPDX-License-Identifier: GPL-3.0-only
package net.brthrhd.cosmetics.vconfig;

import com.google.gson.JsonElement;
import com.google.gson.JsonObject;
import com.google.gson.JsonParser;
import java.awt.image.BufferedImage;
import java.io.ByteArrayInputStream;
import java.io.ByteArrayOutputStream;
import java.io.InputStream;
import java.lang.reflect.Proxy;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;
import javax.imageio.ImageIO;
import net.brthrhd.cosmetics.BrthrhdCosmeticsCommon;
import net.brthrhd.cosmetics.Catalogue;
import net.brthrhd.cosmetics.CosmeticsStore;
import net.brthrhd.cosmetics.Quickhacks;
import net.brthrhd.cosmetics.Selection;
import net.brthrhd.cosmetics.client.FigurePreview;
import org.polyfrost.oneconfig.api.config.v1.WardrobePage;

/**
 * What V Config's full screen cosmetics page shows: the same places, items, words and pictures as the launcher's
 * Cosmetics tab (loadout.json and textures/loadout). Its own class, so the plain page still loads with a V Config or
 * OneConfig that doesn't have such pages.
 */
final class CosmeticsWardrobe implements WardrobePage {
    private static final String SPINE = "chrono_spine";
    private static final String ASSETS = "/assets/" + BrthrhdCosmeticsCommon.MOD_ID + "/";

    private final Runnable changed;
    private final JsonObject loadout;
    private volatile int revision;
    /** An id always means the same picture, so each file is only read once. */
    private final java.util.Map<String, String> sizes = new java.util.concurrent.ConcurrentHashMap<>();

    /** changed runs after something is changed here, so the plain options can follow. */
    CosmeticsWardrobe(Runnable changed) throws Exception {
        this.changed = changed;
        loadout = JsonParser.parseString(new String(read("loadout.json"), StandardCharsets.UTF_8)).getAsJsonObject();
    }

    /** The launcher changed something. */
    void refresh() {
        revision++;
    }

    private static CosmeticsStore store() {
        return BrthrhdCosmeticsCommon.store();
    }

    private static String slot(Place place) {
        return place.name().toLowerCase(Locale.ROOT);
    }

    @Override
    public String name(Place place) {
        return place == Place.TRAIL ? "Afterimages" : loadout.getAsJsonObject("slots").getAsJsonObject(slot(place)).get("name").getAsString();
    }

    @Override
    public String caption(Place place) {
        if (place == Place.TRAIL) return "The trail the Sandevistan leaves";
        if (place == Place.CAPE) return "Draw your own in the launcher's Cosmetics tab";
        return loadout.getAsJsonObject("slots").getAsJsonObject(slot(place)).get("caption").getAsString();
    }

    @Override
    public List<Item> items(Place place) {
        List<Item> out = new ArrayList<>();
        if (place == Place.TRAIL) return out;
        if (place == Place.CAPE)
            for (Catalogue.Item c : store().customCapes())
                out.add(new Item(c.id(), c.name(), "Your own", "Drawn or imported by you" + sizes.computeIfAbsent(c.id(), id -> pixels(store().customCapePng(id))) + ". Other players with the mod see it too.",
                                 List.of("Physics"), true));
        JsonObject about = loadout.getAsJsonObject("items").getAsJsonObject(slot(place));
        for (Catalogue.Item c : Catalogue.items(slot(place))) {
            JsonObject o = about.getAsJsonObject(c.id());
            List<String> traits = new ArrayList<>();
            if (o != null) for (JsonElement t : o.getAsJsonArray("traits")) traits.add(t.getAsString());
            out.add(new Item(c.id(), c.name(), o == null ? name(place) : o.get("type").getAsString(), o == null ? "" : o.get("about").getAsString(), traits, false));
        }
        return out;
    }

    @Override
    public String worn(Place place) {
        Selection s = store().selfPicks();
        return switch (place) {
            case HEAD -> s.head();
            case NEURAL -> s.neural();
            case ARMS -> s.arms();
            case LEGS -> s.legs();
            case BACK -> s.back();
            case CAPE -> s.cape();
            case TRAIL -> "";
        };
    }

    @Override
    public void wear(Place place, String id) {
        Selection s = store().selfPicks();
        apply(new Selection(place == Place.CAPE ? id : s.cape(), place == Place.HEAD ? id : s.head(), place == Place.BACK ? id : s.back(),
                            place == Place.ARMS ? id : s.arms(), place == Place.LEGS ? id : s.legs(), place == Place.NEURAL ? id : s.neural()), settings(), hacks());
    }

    @Override
    public Settings settings() {
        CosmeticsStore s = store();
        return new Settings(s.showOthers(), s.sprintSmearSetting(), s.smearSurgeSetting(), s.smearFastOnlySetting());
    }

    @Override
    public void change(Settings settings) {
        apply(store().selfPicks(), settings, hacks());
    }

    private static Quickhacks.Settings hacks() {
        return store().quickhacks().settings();
    }

    @Override
    public Quickhack quickhack() {
        Quickhacks.Settings q = hacks();
        return new Quickhack(q.key(), q.seconds(), q.allow(), q.readout(), q.sound());
    }

    @Override
    public void change(Quickhack q) {
        apply(store().selfPicks(), settings(), new Quickhacks.Settings(q.key, q.seconds, q.allow, q.readout, q.sound));
    }

    @Override
    public int[] quickhackSeconds() {
        return Quickhacks.SECONDS.clone();
    }

    private void apply(Selection picks, Settings s, Quickhacks.Settings hacks) {
        store().applyInGame(picks, s.showOthers, s.trail, s.surge, s.fastOnly, hacks);
        changed.run();
    }

    @Override
    public String trailItem() {
        return SPINE;
    }

    @Override
    public List<WardrobePage.Status> statuses() {
        Boolean server = net.brthrhd.cosmetics.Status.serverReached();
        List<WardrobePage.Status> out = new ArrayList<>();
        out.add(server == null ? new WardrobePage.Status("Party server", "Not asked yet: that happens when you see another player.", 0)
                : server ? new WardrobePage.Status("Party server", "Connected: other players see what you wear, and you see them.", 1)
                         : new WardrobePage.Status("Party server", "Can't be reached right now. What you wear still shows for you.", 3));
        out.add(new WardrobePage.Status("Launcher", "What you pick here is also what the launcher's Cosmetics tab shows.", 1));
        return out;
    }

    @Override
    public int revision() {
        Boolean server = net.brthrhd.cosmetics.Status.serverReached();
        return revision * 4 + (server == null ? 0 : server ? 1 : 2);
    }

    @Override
    public byte[] picture(Place place, String id) {
        byte[] own = place == Place.CAPE ? store().customCapePng(id) : null;
        try {
            return own != null ? capePicture(own) : read("textures/loadout/" + slot(place) + "/" + id + ".png");
        } catch (Exception e) {
            BrthrhdCosmeticsCommon.LOG.debug("BRTHRHD Cosmetics: no picture of {}: {}", id, e.toString());
            return null;
        }
    }

    @Override
    public byte[] font(int weight) {
        try {
            return read("fonts/Rajdhani-" + (weight >= 700 ? "Bold" : weight >= 600 ? "SemiBold" : "Medium") + ".ttf");
        } catch (Exception e) {
            return null;
        }
    }

    @Override
    public Object figure(Figure figure) {
        try {
            Class<?> type = Class.forName("org.polyfrost.oneconfig.api.ui.v1.platform.ConfigPreview");
            FigurePreview preview = new FigurePreview();
            FigurePreview.Look look = new FigurePreview.Look();
            // a proxy, because the method's first parameter is a game class whose name depends on the version
            return Proxy.newProxyInstance(type.getClassLoader(), new Class<?>[] { type }, (self, method, args) -> {
                switch (method.getName()) {
                    case "render" -> {
                        copy(figure, look);
                        preview.render(args[0], (int) args[1], (int) args[2], look);
                        return null;
                    }
                    case "equals" -> {
                        return self == args[0];
                    }
                    case "hashCode" -> {
                        return System.identityHashCode(self);
                    }
                    default -> {
                        return "BRTHRHD Cosmetics figure";
                    }
                }
            });
        } catch (Throwable t) {
            BrthrhdCosmeticsCommon.LOG.warn("BRTHRHD Cosmetics: no figure on the V Config page: {}", t.toString());
            return null;
        }
    }

    private static void copy(Figure f, FigurePreview.Look l) {
        l.x = f.x;
        l.y = f.y;
        l.scale = f.scale;
        l.yaw = f.yaw;
        l.pitch = f.pitch;
        l.targetX = f.targetX;
        l.targetY = f.targetY;
        l.targetZ = f.targetZ;
        l.headYaw = f.headYaw;
        l.headPitch = f.headPitch;
        l.time = f.time;
        l.run = f.run;
        l.stride = f.stride;
        l.deploy = f.deploy;
        l.trail = f.trail;
        l.surge = f.surge;
        l.head = f.head;
        l.arms = f.arms;
        l.legs = f.legs;
        l.back = f.back;
        l.cape = f.cape;
    }

    /** ", 64 × 32 pixels", from the start of a PNG. */
    private static String pixels(byte[] png) {
        if (png == null || png.length < 24) return "";
        java.nio.ByteBuffer b = java.nio.ByteBuffer.wrap(png);
        return ", " + b.getInt(16) + " \u00d7 " + b.getInt(20) + " pixels";
    }

    private static byte[] read(String path) throws Exception {
        try (InputStream in = CosmeticsWardrobe.class.getResourceAsStream(ASSETS + path)) {
            if (in == null) throw new java.io.FileNotFoundException(path);
            return in.readAllBytes();
        }
    }

    /** One of your own capes hanging from its clasp, shaded like cape_picture() in loadout.py does the others. */
    private static byte[] capePicture(byte[] png) throws Exception {
        BufferedImage tex = ImageIO.read(new ByteArrayInputStream(png));
        if (tex == null || tex.getWidth() < 64) return null;
        final int size = 192, ss = 3, n = size * ss;
        double res = tex.getWidth() / 64.0;
        int h = (int) (n * 0.86), w = h * 10 / 16, top = (n - h) / 2;
        float[] sum = new float[size * size * 4];
        for (int row = 0; row < h; row++) {
            double y = (row + 0.5) / h, half = w * (0.42 + 0.10 * y);
            for (int x = (int) (n / 2.0 - half); x < (int) (n / 2.0 + half); x++) {
                double t = (x + 0.5 - (n / 2.0 - half)) / (2 * half);
                if (t < 0 || t >= 1 || y >= 1 - 0.022 * (1 + Math.cos(t * 6 * Math.PI))) continue;
                double fold = 0.5 + 0.5 * Math.cos((t * 3 + 0.08) * 2 * Math.PI);
                double lit = 0.74 + 0.36 * fold * (0.35 + 0.65 * y) + 0.10 * (1 - y), rim = Math.max(0, (t - 0.93) / 0.07);
                int c = tex.getRGB(Math.min(tex.getWidth() - 1, (int) ((1 + t * 10) * res)), Math.min(tex.getHeight() - 1, (int) ((1 + y * 16) * res)));
                int o = ((top + row) / ss * size + x / ss) * 4;
                sum[o] += (float) Math.min(1, (c >> 16 & 255) / 255.0 * lit + rim * 0.45);
                sum[o + 1] += (float) Math.min(1, (c >> 8 & 255) / 255.0 * lit + rim * 0.08);
                sum[o + 2] += (float) Math.min(1, (c & 255) / 255.0 * lit + rim * 0.07);
                sum[o + 3] += 1;
            }
        }
        BufferedImage out = new BufferedImage(size, size, BufferedImage.TYPE_INT_ARGB);
        for (int i = 0; i < size * size; i++) {
            float a = sum[i * 4 + 3];
            if (a == 0) continue;
            int r = Math.round(sum[i * 4] / a * 255), g = Math.round(sum[i * 4 + 1] / a * 255), b = Math.round(sum[i * 4 + 2] / a * 255);
            out.setRGB(i % size, i / size, Math.round(a / (ss * ss) * 255) << 24 | r << 16 | g << 8 | b);
        }
        ByteArrayOutputStream bytes = new ByteArrayOutputStream();
        ImageIO.write(out, "png", bytes);
        return bytes.toByteArray();
    }
}
