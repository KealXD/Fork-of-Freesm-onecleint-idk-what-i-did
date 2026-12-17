// SPDX-License-Identifier: GPL-3.0-only
package net.brthrhd.cosmetics.client;

import com.mojang.blaze3d.vertex.PoseStack;
import net.brthrhd.cosmetics.BrthrhdCosmeticsCommon;
import net.brthrhd.cosmetics.Selection;
import net.minecraft.client.model.player.PlayerModel;
import net.minecraft.client.renderer.SubmitNodeCollector;
import net.minecraft.client.renderer.rendertype.RenderType;
import net.minecraft.client.renderer.entity.LivingEntityRenderer;
import net.minecraft.client.renderer.entity.RenderLayerParent;
import net.minecraft.client.renderer.entity.layers.RenderLayer;
import net.minecraft.client.renderer.entity.state.AvatarRenderState;
import net.minecraft.client.renderer.rendertype.RenderTypes;
import net.minecraft.core.component.DataComponents;

/** Draws the head, back, arm and leg wearables, posed with the player like vanilla's deadmau5 ears. */
public final class CosmeticsLayer extends RenderLayer<AvatarRenderState, PlayerModel> {
    public CosmeticsLayer(RenderLayerParent<AvatarRenderState, PlayerModel> parent) {
        super(parent);
    }

    @Override
    public void submit(PoseStack poseStack, SubmitNodeCollector collector, int light, AvatarRenderState state, float yRot, float xRot) {
        try {
            submitWearables(poseStack, collector, light, state);
        } catch (Throwable t) {
            BrthrhdCosmeticsCommon.failedOnce(t);
        }
    }

    private static void submitWearables(PoseStack poseStack, SubmitNodeCollector collector, int light, AvatarRenderState state) {
        if (state.isInvisible) return;
        Selection sel = ((CosmeticsHolder) state).brthrhd$cosmetics();
        if (sel.isEmpty()) return;
        int overlay = LivingEntityRenderer.getOverlayCoords(state, 0.0F);
        // hats always show, even over a helmet. Wings take the elytra's place (WingsLayerMixin hides it);
        // anything else on the back is hidden by an elytra.
        if (!sel.head().isEmpty()) draw(Wearables.head(sel.head()), poseStack, collector, light, overlay, state);
        if (!sel.back().isEmpty()) {
            Wearables.Wearable back = Wearables.back(sel.back());
            if (back != null && (back.model().isWings() || !state.chestEquipment.has(DataComponents.GLIDER)))
                draw(back, poseStack, collector, light, overlay, state);
        }
        // cyberware on the arms and legs rides on those limbs
        if (!sel.arms().isEmpty()) draw(Wearables.arms(sel.arms()), poseStack, collector, light, overlay, state);
        if (!sel.legs().isEmpty()) draw(Wearables.legs(sel.legs()), poseStack, collector, light, overlay, state);
    }

    private static void draw(Wearables.Wearable w, PoseStack poseStack, SubmitNodeCollector collector, int light, int overlay, AvatarRenderState state) {
        if (w == null) return;
        // glowing pieces are drawn solid at full brightness: the additive "eyes" type washes out on bright skies and shaders drop it
        RenderType type = RenderTypes.entityCutout(w.texture());
        collector.submitModel(w.model(), state, poseStack, type, w.glow() ? 0xF000F0 : light, overlay, state.outlineColor, null);
        if (w.glowModel() != null) collector.submitModel(w.glowModel(), state, poseStack, type, 0xF000F0, overlay, state.outlineColor, null);
    }
}
