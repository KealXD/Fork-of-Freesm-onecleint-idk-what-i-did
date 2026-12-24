// SPDX-License-Identifier: GPL-3.0-only
package net.brthrhd.cosmetics.client;

import com.mojang.blaze3d.vertex.PoseStack;
import org.joml.Matrix4f;
import net.minecraft.client.renderer.texture.OverlayTexture;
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
            submitGhosts(poseStack, collector, state, getParentModel());
            submitWearables(poseStack, collector, light, state);
        } catch (Throwable t) {
            BrthrhdCosmeticsCommon.failedOnce(t);
        }
    }

    /**
     * The Chrono Spine's sprint afterimages: the player's own body, where it was a moment ago, glowing and fading.
     * This layer's pose is the player's model space now; each afterimage is moved from there to where it was.
     */
    private static void submitGhosts(PoseStack poseStack, SubmitNodeCollector collector, AvatarRenderState state, PlayerModel model) {
        java.util.List<Afterimages.Ghost> ghosts = ((CosmeticsHolder) state).brthrhd$ghosts();
        if (ghosts.isEmpty() || state.isInvisible) return;
        long now = System.currentTimeMillis();
        // flat neon silhouettes (a plain white texture, tinted)
        net.minecraft.resources.Identifier white = net.minecraft.resources.Identifier.fromNamespaceAndPath(BrthrhdCosmeticsCommon.MOD_ID,
                                                                                                         "textures/misc/afterimage.png");
        ModTextures.ensure(white);
        // drawn with the "eyes" type, which is never written to the depth buffer, so an afterimage can't hide
        // water, glass, armour or anything else see-through that is drawn after it; walls still hide it
        RenderType type = RenderTypes.eyes(white);
        // the whole transform the renderer gave this frame's body (turn, elytra and swimming tilt, riptide spin,
        // scale), relative to where the player stands; each afterimage keeps the one it was taken with
        Matrix4f base = Afterimages.base(state);
        if (base == null) return;
        Matrix4f body = new Matrix4f(base).invert().mul(poseStack.last().pose());
        for (Afterimages.Ghost g : ghosts) {
            if (g.pose().m33() == 0f) g.pose().set(body);
            float age = (now - g.time()) / (float) g.life();
            double dx = g.x() - state.x, dy = g.y() - state.y, dz = g.z() - state.z;
            // one right where the player is would just tint them
            if (age >= 1f || dx * dx + dy * dy + dz * dz < 0.09) continue;
            // where the player stood then, posed as they were then; a surge afterimage swells out from the body's
            // middle as it fades (in model space y = 0 is the neck and down is positive)
            float grow = 1f + g.swell() * age;
            Matrix4f there = new Matrix4f(base).translate((float) dx, (float) dy, (float) dz).mul(g.pose())
                                 .translate(0f, 0.6f, 0f).scale(grow).translate(0f, -0.6f, 0f);
            poseStack.pushPose();
            poseStack.mulPose(new Matrix4f(poseStack.last().pose()).invert().mul(there));
            // surge afterimages hold their brightness longer before fading
            float fade = g.swell() > 0f ? 1f - age * age : (1f - age) * (1f - age);
            int tint = ((int) (g.alpha() * fade) << 24) | Afterimages.colour(g.time());
            submitTinted(collector, model, g.state(), poseStack, type, tint);
            poseStack.popPose();
        }
    }

    private static void submitWearables(PoseStack poseStack, SubmitNodeCollector collector, int light, AvatarRenderState state) {
        if (state.isInvisible) return;
        Selection sel = ((CosmeticsHolder) state).brthrhd$cosmetics();
        if (sel.isEmpty()) return;
        int overlay = LivingEntityRenderer.getOverlayCoords(state, 0.0F);
        // hats always show, even over a helmet. Wings take the elytra's place (WingsLayerMixin hides it);
        // anything else on the back is hidden by an elytra, but for the plates of a vest.
        if (!sel.head().isEmpty()) draw(Wearables.head(sel.head()), poseStack, collector, light, overlay, state);
        if (!sel.back().isEmpty()) {
            Wearables.Wearable back = Wearables.back(sel.back());
            // the Chrono Spine is hidden under any chestplate (it would only poke through it, and costs frames)
            boolean underArmour = Wearables.afterimage(sel.back()) && !state.chestEquipment.isEmpty();
            if (back != null && !underArmour && (back.model().fitsElytra() || !state.chestEquipment.has(DataComponents.GLIDER)))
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
                    // there is one just like it that takes the texture instead of the render type
                    Class<?>[] p = m.getParameterTypes();
                    if (m.getName().equals("submitModel") && p.length == 8 && p[3] == RenderType.class && p[6] == int.class) longSubmit = m;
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

    // the tinted submitModel: (..., tint, UvMapping, outline) from 26.3, (..., tint, sprite, outline, crumbling) before
    private static Method tintedSubmit;
    private static boolean tintedLooked;

    private static void submitTinted(SubmitNodeCollector collector, PlayerModel model, AvatarRenderState state, PoseStack poseStack, RenderType type, int tint) {
        if (!tintedLooked) {
            tintedLooked = true;
            for (Method m : OrderedSubmitNodeCollector.class.getMethods()) {
                Class<?>[] p = m.getParameterTypes();
                if (m.getName().equals("submitModel") && (p.length == 9 || p.length == 10) && p[3] == RenderType.class && p[6] == int.class
                    && p[8] == int.class)
                    tintedSubmit = m;
            }
        }
        if (tintedSubmit == null) return;
        try {
            if (tintedSubmit.getParameterCount() == 9)
                tintedSubmit.invoke(collector, model, state, poseStack, type, 0xF000F0, OverlayTexture.NO_OVERLAY, tint, null, 0);
            else
                tintedSubmit.invoke(collector, model, state, poseStack, type, 0xF000F0, OverlayTexture.NO_OVERLAY, tint, null, 0, null);
        } catch (ReflectiveOperationException e) {
            tintedSubmit = null;
        }
    }
}
