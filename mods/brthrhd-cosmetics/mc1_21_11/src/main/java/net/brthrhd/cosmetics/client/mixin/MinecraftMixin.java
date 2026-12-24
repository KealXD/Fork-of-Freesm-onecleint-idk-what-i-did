// SPDX-License-Identifier: GPL-3.0-only
package net.brthrhd.cosmetics.client.mixin;

import net.brthrhd.cosmetics.BrthrhdCosmeticsCommon;
import net.brthrhd.cosmetics.client.FriendMessages;
import net.brthrhd.cosmetics.client.Quickhacking;
import net.minecraft.client.Minecraft;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

/** Friend messages show on menus too, and quickhacks have to notice you left a world, so this runs on every client tick. */
@Mixin(Minecraft.class)
public abstract class MinecraftMixin {
    @Inject(method = "tick", at = @At("HEAD"), require = 0)
    private void brthrhd$tick(CallbackInfo ci) {
        try {
            FriendMessages.tick();
            Quickhacking.tick();
        } catch (Throwable t) {
            BrthrhdCosmeticsCommon.LOG.debug("BRTHRHD Cosmetics: {}", t.toString());
        }
    }
}
