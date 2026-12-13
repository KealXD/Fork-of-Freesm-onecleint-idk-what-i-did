// SPDX-License-Identifier: GPL-3.0-only
package net.brthrhd.cosmetics.client;

import net.brthrhd.cosmetics.BrthrhdCosmeticsCommon;
import net.brthrhd.cosmetics.MessageInbox;
import net.minecraft.ChatFormatting;
import net.minecraft.client.Minecraft;
import net.minecraft.client.gui.components.toasts.SystemToast;
import net.minecraft.network.chat.Component;

/** Shows friend messages from the launcher: a toast, plus the whole message in chat when you're in a world. */
public final class FriendMessages {
    private static final SystemToast.SystemToastId TOAST = new SystemToast.SystemToastId(6000L);

    private FriendMessages() {}

    /** Render thread, every client tick. */
    public static void tick() {
        MessageInbox inbox = BrthrhdCosmeticsCommon.inbox();
        if (inbox == null) return;
        for (MessageInbox.Message m : inbox.tick()) show(m);
    }

    private static void show(MessageInbox.Message m) {
        Minecraft mc = Minecraft.getInstance();
        SystemToast.add(mc.getToastManager(), TOAST, Component.literal("✉ " + m.from()), Component.literal(MessageInbox.shorten(m.text(), 44)));
        if (mc.player != null && mc.gui != null) {
            mc.gui.getChat().addMessage(Component.literal("✉ ").withStyle(ChatFormatting.LIGHT_PURPLE)
                .append(Component.literal(m.from()).withStyle(ChatFormatting.AQUA))
                .append(Component.literal(": " + m.text()).withStyle(ChatFormatting.WHITE)));
        }
    }
}
