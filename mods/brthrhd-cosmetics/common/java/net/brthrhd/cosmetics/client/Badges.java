// SPDX-License-Identifier: GPL-3.0-only
package net.brthrhd.cosmetics.client;

import java.util.HashMap;
import java.util.Map;
import java.util.UUID;
import net.brthrhd.cosmetics.BrthrhdCosmeticsCommon;
import net.brthrhd.cosmetics.CosmeticsStore;
import net.minecraft.client.Minecraft;
import net.minecraft.client.gui.GlyphSource;
import net.minecraft.client.gui.font.SingleSpriteSource;
import net.minecraft.network.chat.Component;
import net.minecraft.network.chat.FontDescription;
import net.minecraft.network.chat.MutableComponent;
import net.minecraft.network.chat.Style;
import net.minecraft.resources.Identifier;

/**
 * The badge in front of the names of players who are on the BRTHRHD Client, over their heads and in the player list.
 *
 * It is a letter: a font of our own whose only character is the badge. So the name's background grows with it, and it
 * fades, sneaks and shines through walls together with the name, whatever draws that name. The game's fonts come from
 * resource packs; FontManagerMixin hands out this one instead (see source).
 */
public final class Badges {
    /** The pictures there are of each badge, in pixels. badges.py draws every size for itself. */
    private static final int[] SIZES = { 8, 12, 16, 20, 24, 32, 40, 48, 56, 64, 96, 128 };
    /** Over heads the badge is as tall as a name's background leaves room for; in the player list as tall as the faces. */
    private static final int TAG = 9, LIST = 8;
    private static final int SPACE = 2;
    private static final String FONT = "badge/";

    private static final Map<Identifier, GlyphSource> SOURCES = new HashMap<>();
    private static final Map<String, Component> BADGES = new HashMap<>();

    private Badges() {}

    /** A name over a head, `distance` blocks from the camera. */
    public static Component overHead(UUID id, String account, Component name, double distance) {
        String badge = of(id, account);
        name = colours("tag", id, account, name);
        if (badge.isEmpty()) return name;
        Minecraft mc = Minecraft.getInstance();
        // names are drawn at 1/40 of a block to the pixel
        double view = 2 * Math.tan(Math.toRadians(mc.options.fov().get()) / 2) * Math.max(0.5, distance);
        int height = badge.equals("v_stars") ? TAG + 1 : TAG; // the ring takes room from the V
        return with(badge, height, size(height * 0.025 * mc.getWindow().getHeight() / view), name);
    }

    /** A name in the player list. */
    public static Component inList(UUID id, String account, Component name) {
        String badge = of(id, account);
        name = colours("list", id, account, name);
        return badge.isEmpty() ? name : with(badge, LIST, size(LIST * (double) Minecraft.getInstance().getWindow().getGuiScale()), name);
    }

    /** The name in the colours its player picked, if they have premium and did. */
    private static Component colours(String place, UUID id, String account, Component name) {
        CosmeticsStore store = BrthrhdCosmeticsCommon.store();
        String colours = store == null ? "" : store.nametag(id, account);
        return colours.isEmpty() ? name : NameTags.coloured(place, id, account, name, colours);
    }

    private static String of(UUID id, String account) {
        CosmeticsStore store = BrthrhdCosmeticsCommon.store();
        if (store == null) return "";
        Minecraft mc = Minecraft.getInstance();
        if (mc.player != null && mc.player.getUUID().equals(id)) store.setSelf(id);
        return store.badge(id, account);
    }

    /** The smallest picture that has at least (nearly) that many pixels. */
    private static int size(double pixels) {
        for (int s : SIZES)
            if (s >= pixels * 0.95) return s;
        return SIZES[SIZES.length - 1];
    }

    private static Component with(String badge, int height, int size, Component name) {
        Component letter = BADGES.computeIfAbsent(badge + "_" + size + "_" + height, key -> Component.literal("\uE000").withStyle(
            Style.EMPTY.withFont(new FontDescription.Resource(Identifier.fromNamespaceAndPath(BrthrhdCosmeticsCommon.MOD_ID, FONT + key)))
                // white whatever colour the name is, and it has its own dark edge in place of a shadow
                .withColor(0xFFFFFF).withoutShadow().withBold(false).withItalic(false)));
        MutableComponent all = Component.empty();
        return all.append(letter).append(name);
    }

    /** Our font's letters, or null for any other font. */
    public static GlyphSource source(FontDescription font) {
        if (!(font instanceof FontDescription.Resource r) || !r.id().getNamespace().equals(BrthrhdCosmeticsCommon.MOD_ID) || !r.id().getPath().startsWith(FONT))
            return null;
        synchronized (SOURCES) {
            GlyphSource source = SOURCES.get(r.id());
            if (source == null) {
                String key = r.id().getPath().substring(FONT.length()); // kind_size_height
                int cut = key.lastIndexOf('_');
                int height = Integer.parseInt(key.substring(cut + 1));
                Identifier texture = Identifier.fromNamespaceAndPath(BrthrhdCosmeticsCommon.MOD_ID, "textures/badge/" + key.substring(0, cut) + ".png");
                // letters are 7 tall from the line's top; both are centred on that as near as whole pixels allow
                int top = height > 8 ? -1 : 0;
                source = new SingleSpriteSource(BadgeGlyph.of(texture, height + SPACE, 0, height, top, top + height));
                SOURCES.put(r.id(), source);
            }
            return source;
        }
    }
}
