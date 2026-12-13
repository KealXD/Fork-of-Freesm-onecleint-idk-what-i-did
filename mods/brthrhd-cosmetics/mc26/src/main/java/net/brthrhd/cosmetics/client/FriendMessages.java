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

    /** 26.1 has Minecraft.getToastManager(); later versions moved it to Gui.toastManager(). */
    private static Object toastManager(Minecraft mc) {
        try {
            return Minecraft.class.getMethod("getToastManager").invoke(mc);
        } catch (ReflectiveOperationException ignored) {
        }
        try {
            return mc.gui.getClass().getMethod("toastManager").invoke(mc.gui);
        } catch (ReflectiveOperationException e) {
            BrthrhdCosmeticsCommon.LOG.debug("BRTHRHD Cosmetics: no toast manager: {}", e.toString());
            return null;
        }
    }

    /** Render thread, every client tick. */
    public static void tick() {
        MessageInbox inbox = BrthrhdCosmeticsCommon.inbox();
        if (inbox == null) return;
        for (MessageInbox.Message m : inbox.tick()) show(m);
    }

    private static void show(MessageInbox.Message m) {
        Minecraft mc = Minecraft.getInstance();
        Object toasts = toastManager(mc);
        if (toasts != null)
            SystemToast.add((net.minecraft.client.gui.components.toasts.ToastManager) toasts, TOAST, Component.literal("✉ " + m.from()), Component.literal(MessageInbox.shorten(m.text(), 44)));
        if (mc.player != null) {
            Notice.chat(Component.literal("✉ ").withStyle(ChatFormatting.LIGHT_PURPLE)
                .append(Component.literal(m.from()).withStyle(ChatFormatting.AQUA))
                .append(Component.literal(": " + m.text()).withStyle(ChatFormatting.WHITE)));
        }
    }
}
