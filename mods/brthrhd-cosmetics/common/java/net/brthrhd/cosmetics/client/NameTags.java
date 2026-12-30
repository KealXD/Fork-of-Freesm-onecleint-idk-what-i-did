// SPDX-License-Identifier: GPL-3.0-only
package net.brthrhd.cosmetics.client;

import java.util.HashMap;
import java.util.Map;
import java.util.UUID;
import net.brthrhd.cosmetics.NameColours;
import net.minecraft.network.chat.Component;
import net.minecraft.network.chat.MutableComponent;
import net.minecraft.network.chat.Style;
import net.minecraft.network.chat.contents.PlainTextContents;

/**
 * Colours a player's own name within what the game shows for it, letter by letter. Whatever a server puts around it (ranks,
 * scores) stays as it is, and so does a name the server gives a colour: in team games that tells friend from foe.
 */
final class NameTags {
    private record Done(Component name, String colours, int step, Component result) {}

    private static final Map<String, Done> DONE = new HashMap<>();

    private NameTags() {}

    /** `place` keeps the names over heads and those in the player list apart, which can differ. */
    static Component coloured(String place, UUID id, String account, Component name, String colours) {
        int step = NameColours.moves(colours) ? NameColours.step() : 0;
        String key = place + id;
        Done done = DONE.get(key);
        if (done != null && done.step == step && done.colours.equals(colours) && done.name.equals(name)) return done.result;
        if (DONE.size() > 500) DONE.clear();
        Component result = colour(name, account, NameColours.of(colours, account.length(), step));
        DONE.put(key, new Done(name.copy(), colours, step, result));
        return result;
    }

    private static Component colour(Component name, String account, int[] colours) {
        MutableComponent out = Component.empty();
        return add(out, name, Style.EMPTY, account, colours, false) ? out : name;
    }

    /** Adds a piece of a name and all that hangs on it. Returns whether the player's own name has come by. */
    private static boolean add(MutableComponent out, Component piece, Style around, String account, int[] colours, boolean found) {
        Style style = piece.getStyle().applyTo(around);
        String text = piece.getContents() instanceof PlainTextContents plain ? plain.text() : null;
        int at = found || text == null || !plain(style) ? -1 : whole(text, account);
        if (at < 0) {
            out.append(MutableComponent.create(piece.getContents()).withStyle(style)); // icons and the like stay what they are
        } else {
            found = true;
            if (at > 0) out.append(Component.literal(text.substring(0, at)).withStyle(style));
            // letters of the same colour stay together
            for (int i = 0, from = 0; i < account.length(); i++) {
                if (i + 1 < account.length() && colours[i + 1] == colours[from]) continue;
                out.append(Component.literal(text.substring(at + from, at + i + 1)).withStyle(style.withColor(colours[from])));
                from = i + 1;
            }
            if (at + account.length() < text.length()) out.append(Component.literal(text.substring(at + account.length())).withStyle(style));
        }
        for (Component more : piece.getSiblings()) found = add(out, more, style, account, colours, found);
        return found;
    }

    private static boolean plain(Style style) {
        return style.getColor() == null || style.getColor().getValue() == 0xFFFFFF;
    }

    /** Where the name stands in the text, not as a part of a longer one; -1 when it doesn't. Text with old § colours is left alone. */
    private static int whole(String text, String account) {
        if (account.isEmpty() || text.indexOf('\u00A7') >= 0) return -1;
        for (int at = text.indexOf(account); at >= 0; at = text.indexOf(account, at + 1))
            if ((at == 0 || !letter(text.charAt(at - 1))) && (at + account.length() == text.length() || !letter(text.charAt(at + account.length())))) return at;
        return -1;
    }

    private static boolean letter(char c) {
        return Character.isLetterOrDigit(c) || c == '_';
    }
}
