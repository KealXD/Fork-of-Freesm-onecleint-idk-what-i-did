// SPDX-License-Identifier: GPL-3.0-only
package net.brthrhd.cosmetics.client;

import net.brthrhd.cosmetics.BrthrhdCosmeticsCommon;
import net.brthrhd.cosmetics.Status;
import net.minecraft.ChatFormatting;
import net.minecraft.client.Minecraft;
import net.minecraft.network.chat.Component;

/** Notes when you join a world or server (for the launcher's status line; nothing is said in chat). */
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
        if (++delay < 40) return;
        delay = 0;
        lastConnection = connection;
        Status.joined();
    }
}
