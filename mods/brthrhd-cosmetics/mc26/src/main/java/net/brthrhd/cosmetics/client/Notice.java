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

    /** 26.4: gui.hud.getChat().addClientSystemMessage(c); 26.1 to 26.3: gui.getChat().addMessage(c). */
    static void chat(String text) {
        chat(Component.literal(text).withStyle(ChatFormatting.LIGHT_PURPLE));
    }

    /** A line in chat; the chat moved between 26.x versions, so it is found by name. */
    static void chat(Component line) {
        try {
            Object holder = Minecraft.getInstance().gui;
            if (holder == null) return;
            try {
                holder = holder.getClass().getField("hud").get(holder);
            } catch (NoSuchFieldException old) {
                // the chat still lives on Gui
            }
            Object chat = holder.getClass().getMethod("getChat").invoke(holder);
            for (String name : new String[] { "addClientSystemMessage", "addMessage" }) {
                try {
                    chat.getClass().getMethod(name, Component.class).invoke(chat, line);
                    return;
                } catch (NoSuchMethodException next) {
                    // try the other name
                }
            }
        } catch (Throwable t) {
            BrthrhdCosmeticsCommon.LOG.info("{}", line.getString());
        }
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
