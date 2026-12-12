// SPDX-License-Identifier: GPL-3.0-only
package net.brthrhd.cosmetics.client.mixin;

import net.brthrhd.cosmetics.BrthrhdCosmeticsCommon;
import net.brthrhd.cosmetics.client.Notice;
import net.minecraft.client.player.LocalPlayer;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

/** Knows who "you" are as soon as you're in a world, and says once per world or server that cosmetics are on. */
@Mixin(LocalPlayer.class)
public abstract class LocalPlayerMixin {
    @Inject(method = "tick", at = @At("HEAD"), require = 0)
    private void brthrhd$tick(CallbackInfo ci) {
        try {
            if (BrthrhdCosmeticsCommon.store() == null) return;
            BrthrhdCosmeticsCommon.store().setSelf(((LocalPlayer) (Object) this).getUUID());
            Notice.tick();
        } catch (Throwable t) {
            BrthrhdCosmeticsCommon.LOG.debug("BRTHRHD Cosmetics: {}", t.toString());
        }
    }
}
