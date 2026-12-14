// SPDX-License-Identifier: GPL-3.0-only
package net.brthrhd.cosmetics.client.mixin;

import com.mojang.blaze3d.vertex.PoseStack;
import net.brthrhd.cosmetics.BrthrhdCosmeticsCommon;
import net.brthrhd.cosmetics.Selection;
import net.brthrhd.cosmetics.client.CosmeticsHolder;
import net.brthrhd.cosmetics.client.Wearables;
import net.minecraft.client.renderer.SubmitNodeCollector;
import net.minecraft.client.renderer.entity.layers.WingsLayer;
import net.minecraft.client.renderer.entity.state.AvatarRenderState;
import net.minecraft.client.renderer.entity.state.HumanoidRenderState;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

/** Players wearing BRTHRHD wings fly with those instead of the vanilla elytra (CosmeticsLayer draws them, posed like one). */
@Mixin(WingsLayer.class)
public abstract class WingsLayerMixin {
    @Inject(method = "submit(Lcom/mojang/blaze3d/vertex/PoseStack;Lnet/minecraft/client/renderer/SubmitNodeCollector;ILnet/minecraft/client/renderer/entity/state/HumanoidRenderState;FF)V",
            at = @At("HEAD"), cancellable = true, require = 0)
    private void brthrhd$wingsAreTheElytra(PoseStack poseStack, SubmitNodeCollector collector, int light, HumanoidRenderState state, float yRot, float xRot,
                                           CallbackInfo ci) {
        try {
            if (!(state instanceof AvatarRenderState avatar) || avatar.isInvisible) return;
            Selection sel = ((CosmeticsHolder) avatar).brthrhd$cosmetics();
            if (sel.back().isEmpty()) return;
            Wearables.Wearable back = Wearables.back(sel.back());
            if (back != null && back.model().isWings()) ci.cancel();
        } catch (Throwable t) {
            BrthrhdCosmeticsCommon.failedOnce(t);
        }
    }
}
