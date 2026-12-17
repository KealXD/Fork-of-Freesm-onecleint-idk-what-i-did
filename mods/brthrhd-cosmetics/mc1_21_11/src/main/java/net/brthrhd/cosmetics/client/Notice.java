// SPDX-License-Identifier: GPL-3.0-only
package net.brthrhd.cosmetics.client;

import java.util.ArrayList;
import java.util.List;
import net.brthrhd.cosmetics.BrthrhdCosmeticsCommon;
import net.brthrhd.cosmetics.Selection;
import net.brthrhd.cosmetics.Status;
import net.minecraft.ChatFormatting;
import net.minecraft.client.Minecraft;
import net.minecraft.network.chat.Component;

/** One line in chat when you join a world or server, so you know the mod is running and what you wear. */
public final class Notice {
    private static Object lastConnection;
    private static int delay;

    private Notice() {}

    static void chat(String text) {
        Minecraft mc = Minecraft.getInstance();
        if (mc.gui != null) mc.gui.getChat().addMessage(Component.literal(text).withStyle(ChatFormatting.LIGHT_PURPLE));
    }

    /** Render thread, every tick of the local player. */
    public static void tick() {
        Object connection = Minecraft.getInstance().getConnection();
        if (connection == null || connection == lastConnection) return;
        // wait a couple of seconds so the line isn't lost among the join messages
        if (++delay < 40) return;
        delay = 0;
        lastConnection = connection;
        Status.joined();
        Selection sel = BrthrhdCosmeticsCommon.store().self();
        if (sel.isEmpty()) {
            chat("[BRTHRHD] Cosmetics are on. Pick a cape, hat or wings on the launcher's Cosmetics tab.");
            return;
        }
        List<String> worn = new ArrayList<>();
        if (!sel.head().isEmpty()) worn.add(Wearables.name("head", sel.head()));
        if (!sel.cape().isEmpty()) worn.add(Wearables.name("cape", sel.cape()));
        if (!sel.back().isEmpty()) worn.add(Wearables.name("back", sel.back()));
        if (!sel.arms().isEmpty()) worn.add(Wearables.name("arms", sel.arms()));
        if (!sel.legs().isEmpty()) worn.add(Wearables.name("legs", sel.legs()));
        chat("[BRTHRHD] Wearing " + String.join(", ", worn) + ". Press F5 to see yourself.");
    }
}
