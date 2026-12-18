// SPDX-License-Identifier: GPL-3.0-only
package net.brthrhd.cosmetics.client.mixin;

import net.brthrhd.cosmetics.BrthrhdCosmeticsCommon;
import net.brthrhd.cosmetics.CosmeticsStore;
import net.brthrhd.cosmetics.Selection;
import net.brthrhd.cosmetics.client.Wearables;
import net.minecraft.client.player.AbstractClientPlayer;
import net.minecraft.client.player.LocalPlayer;
import net.minecraft.core.ClientAsset;
import net.minecraft.world.entity.player.PlayerSkin;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfoReturnable;

/**
 * Puts the BRTHRHD cape on the player's skin itself, not only on the render state: cape mods such as WaveyCapes
 * draw the cape themselves and read its texture from the player, so without this they find no cape (or another one).
 */
@Mixin(AbstractClientPlayer.class)
public abstract class AbstractClientPlayerMixin {
    @Inject(method = "getSkin", at = @At("RETURN"), cancellable = true, require = 0)
    private void brthrhd$cape(CallbackInfoReturnable<PlayerSkin> cir) {
        try {
            CosmeticsStore store = BrthrhdCosmeticsCommon.store();
            PlayerSkin skin = cir.getReturnValue();
            if (store == null || skin == null) return;
            AbstractClientPlayer self = (AbstractClientPlayer) (Object) this;
            if (self instanceof LocalPlayer) store.setSelf(self.getUUID());
            Selection sel = store.get(self.getUUID(), self.getName().getString());
            if (sel.cape().isEmpty()) return;
            ClientAsset.Texture cape = Wearables.cape(sel.cape());
            if (cape != null && cape != skin.cape())
                cir.setReturnValue(new PlayerSkin(skin.body(), cape, cape, skin.model(), skin.secure()));
        } catch (Throwable t) {
            BrthrhdCosmeticsCommon.failedOnce(t);
        }
    }
}
