// SPDX-License-Identifier: GPL-3.0-only
package net.brthrhd.cosmetics.client;

import com.mojang.blaze3d.vertex.PoseStack;
import net.brthrhd.cosmetics.BrthrhdCosmeticsCommon;
import net.brthrhd.cosmetics.Selection;
import net.minecraft.client.model.player.PlayerModel;
import java.lang.reflect.Method;
import net.minecraft.client.model.Model;
import net.minecraft.client.renderer.OrderedSubmitNodeCollector;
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

    // 26.3+ has submitModel(model, state, pose, type, light, overlay, outline); 26.1 and 26.2 take a crumbling overlay too
    private static Boolean shortSubmit;
    private static Method longSubmit;

    private static void draw(Wearables.Wearable w, PoseStack poseStack, SubmitNodeCollector collector, int light, int overlay, AvatarRenderState state) {
        if (w == null) return;
        // glowing pieces are drawn solid at full brightness: the additive "eyes" type washes out on bright skies and shaders drop it
        RenderType type = RenderTypes.entityCutout(w.texture());
        submit(w.model(), type, w.glow() ? 0xF000F0 : light, poseStack, collector, overlay, state);
        if (w.glowModel() != null) submit(w.glowModel(), type, 0xF000F0, poseStack, collector, overlay, state);
    }

    private static void submit(Wearables.WearableModel model, RenderType type, int l, PoseStack poseStack, SubmitNodeCollector collector, int overlay, AvatarRenderState state) {
        if (shortSubmit == null) {
            try {
                OrderedSubmitNodeCollector.class.getMethod("submitModel", Model.class, Object.class, PoseStack.class, RenderType.class, int.class, int.class, int.class);
                shortSubmit = true;
            } catch (NoSuchMethodException e) {
                shortSubmit = false;
                for (Method m : OrderedSubmitNodeCollector.class.getMethods()) {
                    if (m.getName().equals("submitModel") && m.getParameterCount() == 8 && m.getParameterTypes()[6] == int.class) longSubmit = m;
                }
            }
        }
        if (shortSubmit) {
            collector.submitModel(model, state, poseStack, type, l, overlay, state.outlineColor);
        } else if (longSubmit != null) {
            try {
                longSubmit.invoke(collector, model, state, poseStack, type, l, overlay, state.outlineColor, null);
            } catch (ReflectiveOperationException e) {
                longSubmit = null;
            }
        }
    }
}
