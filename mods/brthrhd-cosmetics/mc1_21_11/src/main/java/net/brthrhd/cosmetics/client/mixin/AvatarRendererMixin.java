// SPDX-License-Identifier: GPL-3.0-only
package net.brthrhd.cosmetics.client.mixin;

import net.brthrhd.cosmetics.BrthrhdCosmeticsCommon;
import net.brthrhd.cosmetics.Selection;
import net.brthrhd.cosmetics.Status;
import net.brthrhd.cosmetics.client.Afterimages;
import net.brthrhd.cosmetics.client.Badges;
import net.brthrhd.cosmetics.client.BladeDeploy;
import net.brthrhd.cosmetics.client.CosmeticsHolder;
import net.brthrhd.cosmetics.client.CosmeticsLayer;
import net.brthrhd.cosmetics.client.Wearables;
import net.minecraft.client.model.player.PlayerModel;
import net.minecraft.client.player.AbstractClientPlayer;
import net.minecraft.client.player.LocalPlayer;
import net.minecraft.client.renderer.entity.EntityRendererProvider;
import net.minecraft.client.renderer.entity.LivingEntityRenderer;
import net.minecraft.client.renderer.entity.player.AvatarRenderer;
import net.minecraft.client.renderer.entity.state.AvatarRenderState;
import net.minecraft.core.ClientAsset;
import net.minecraft.world.entity.Avatar;
import net.minecraft.world.entity.player.PlayerSkin;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

@Mixin(AvatarRenderer.class)
public abstract class AvatarRendererMixin extends LivingEntityRenderer<Avatar, AvatarRenderState, PlayerModel> {
    private AvatarRendererMixin(EntityRendererProvider.Context context, PlayerModel model, float shadow) {
        super(context, model, shadow);
    }

    @Inject(method = "<init>", at = @At("TAIL"))
    private void brthrhd$addLayer(EntityRendererProvider.Context context, boolean slim, CallbackInfo ci) {
        this.addLayer(new CosmeticsLayer(this));
    }

    @Inject(method = "extractRenderState(Lnet/minecraft/world/entity/Avatar;Lnet/minecraft/client/renderer/entity/state/AvatarRenderState;F)V",
            at = @At("TAIL"))
    private void brthrhd$extract(Avatar entity, AvatarRenderState state, float partialTicks, CallbackInfo ci) {
        try {
            brthrhd$apply(entity, state);
        } catch (Throwable t) {
            ((CosmeticsHolder) state).brthrhd$setCosmetics(Selection.NONE);
            BrthrhdCosmeticsCommon.failedOnce(t);
        }
        try {
            if (state.nameTag != null && entity instanceof AbstractClientPlayer player)
                state.nameTag = Badges.overHead(player.getUUID(), player.getGameProfile().name(), state.nameTag, Math.sqrt(state.distanceToCameraSq));
        } catch (Throwable t) {
            BrthrhdCosmeticsCommon.failedOnce(t);
        }
    }

    private static void brthrhd$apply(Avatar entity, AvatarRenderState state) {
        Selection sel = Selection.NONE;
        if (entity instanceof AbstractClientPlayer player && BrthrhdCosmeticsCommon.store() != null) {
            if (player instanceof LocalPlayer) BrthrhdCosmeticsCommon.store().setSelf(player.getUUID());
            sel = BrthrhdCosmeticsCommon.store().get(player.getUUID(), player.getName().getString());
        }
        ((CosmeticsHolder) state).brthrhd$setCosmetics(sel);
        ((CosmeticsHolder) state).brthrhd$setDeploy(sel.arms().isEmpty() ? 0f : BladeDeploy.of(entity));
        if (entity instanceof LocalPlayer && !sel.isEmpty()) Status.selfDrawn(sel);
        // last, so the afterimage copies the finished state
        boolean smear = !sel.back().isEmpty() && entity.isSprinting() && Wearables.afterimage(sel.back()) && BrthrhdCosmeticsCommon.store() != null
                        && BrthrhdCosmeticsCommon.store().sprintSmear()
                        && (!sel.fastOnly() || Afterimages.fast(entity));
        if (!sel.cape().isEmpty()) {
            ClientAsset.Texture cape = Wearables.cape(sel.cape());
            if (cape != null) {
                PlayerSkin skin = state.skin;
                state.skin = new PlayerSkin(skin.body(), cape, cape, skin.model(), skin.secure());
            }
        }
        ((CosmeticsHolder) state).brthrhd$setGhosts(Afterimages.update(entity, state, smear, sel.surge()));
    }
}
