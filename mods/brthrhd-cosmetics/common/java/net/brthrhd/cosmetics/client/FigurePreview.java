// SPDX-License-Identifier: GPL-3.0-only
package net.brthrhd.cosmetics.client;

import java.lang.reflect.Method;
import java.util.ArrayDeque;
import java.util.Deque;
import java.util.List;
import java.util.function.Supplier;
import net.brthrhd.cosmetics.BrthrhdCosmeticsCommon;
import net.brthrhd.cosmetics.CosmeticsStore;
import net.brthrhd.cosmetics.Selection;
import net.minecraft.client.Minecraft;
import net.minecraft.client.renderer.entity.state.AvatarRenderState;
import net.minecraft.client.renderer.entity.state.EntityRenderState;
import net.minecraft.core.ClientAsset;
import net.minecraft.core.registries.BuiltInRegistries;
import net.minecraft.resources.Identifier;
import net.minecraft.world.entity.player.PlayerModelPart;
import net.minecraft.world.entity.player.PlayerSkin;
import org.joml.Quaternionf;
import org.joml.Vector3f;

/**
 * Draws the player by themselves in a GUI, wearing whatever is asked for: for V Config's cosmetics page. The render
 * state is made up from scratch rather than read from the player, so it works without a world, shows items before they
 * are put on and leaves armour, held items and the player's real pose out of it.
 */
public final class FigurePreview {
    /** The look of one frame. Lengths in model units (16 to a block), angles in degrees; see WardrobePage.Figure. */
    public static final class Look {
        public float x, y, scale, yaw, pitch, targetX, targetY, targetZ, headYaw, headPitch, time, run, stride, deploy;
        public boolean trail, surge;
        public String head = "", arms = "", legs = "", back = "", cape = "";
    }

    private static final float DEG = (float) (Math.PI / 180);
    /**
     * How fast the runner leaves its afterimages behind, in blocks a second. Far slower than a real sprint, whose
     * trail is several times longer than the page has room for: like this it looks the way the style cards next to it and
     * the launcher show it, close behind the runner.
     */
    private static final float PACE = 1.55f;

    private Supplier<PlayerSkin> skin;
    private Method draw;
    private boolean looked;
    private final Deque<Afterimages.Ghost> trail = new ArrayDeque<>();
    private double way;
    private boolean surge;
    private float before = -1;

    /** graphics is the game's GUI graphics (its class and method names depend on the version), sizes are at GUI scale. */
    public void render(Object graphics, int width, int height, Look look) throws ReflectiveOperationException {
        Method m = method(graphics);
        if (m == null) return;
        AvatarRenderState state = state(look);
        float unit = look.scale * height; // GUI pixels per model unit
        // the renderer puts the feet in the middle of the area, 16 units to a block: go from there to where the page
        // wants the target, seen turned and tilted the way the body will be
        float a = look.yaw * DEG, b = look.pitch * DEG;
        float rx = look.targetX * (float) Math.cos(a) + look.targetZ * (float) Math.sin(a);
        float rz = look.targetZ * (float) Math.cos(a) - look.targetX * (float) Math.sin(a);
        float ry = look.targetY * (float) Math.cos(b) - rz * (float) Math.sin(b);
        float right = (look.x - 0.5f) * width / unit - rx, down = (look.y - 0.5f) * height / unit + ry;
        Vector3f translation = new Vector3f(right / 16, down / 16, 0);
        Quaternionf rotation = new Quaternionf().rotateZ((float) Math.PI).rotateX(-b).rotateY(a);
        m.invoke(graphics, state, unit * 16, translation, rotation, null, 0, 0, width, height);
    }

    private AvatarRenderState state(Look look) {
        AvatarRenderState s = new AvatarRenderState();
        s.entityType = BuiltInRegistries.ENTITY_TYPE.getValue(Identifier.withDefaultNamespace("player"));
        s.boundingBoxWidth = 0.6f;
        s.boundingBoxHeight = 1.8f;
        s.eyeHeight = 1.62f;
        s.lightCoords = 0xF000F0;
        s.ageInTicks = look.time * 20;
        s.bodyRot = 180; // towards the viewer: render() turns the whole picture, so that the afterimages turn with the body
        s.yRot = -look.headYaw; // the game turns the other way
        s.xRot = look.headPitch;
        s.walkAnimationPos = look.stride / 0.6662f;
        s.walkAnimationSpeed = look.run * 0.9f;
        // the cape hangs, breathes a little, and streams out behind a runner
        s.capeLean = look.run * 62 + (1 - look.run) * (3 + 2 * (float) Math.sin(look.time * 1.1));
        s.capeFlap = look.run * 5 * (float) Math.sin(look.stride * 2);

        PlayerSkin base = skin();
        ClientAsset.Texture cape = look.cape.isEmpty() ? null : cape(look.cape);
        s.skin = new PlayerSkin(base.body(), cape, cape, base.model(), base.secure());
        var options = Minecraft.getInstance().options;
        s.showHat = options.isModelPartEnabled(PlayerModelPart.HAT);
        s.showJacket = options.isModelPartEnabled(PlayerModelPart.JACKET);
        s.showLeftPants = options.isModelPartEnabled(PlayerModelPart.LEFT_PANTS_LEG);
        s.showRightPants = options.isModelPartEnabled(PlayerModelPart.RIGHT_PANTS_LEG);
        s.showLeftSleeve = options.isModelPartEnabled(PlayerModelPart.LEFT_SLEEVE);
        s.showRightSleeve = options.isModelPartEnabled(PlayerModelPart.RIGHT_SLEEVE);
        s.showCape = true;

        CosmeticsHolder holder = (CosmeticsHolder) s;
        holder.brthrhd$setCosmetics(new Selection(look.cape, look.head, look.back, look.arms, look.legs, ""));
        holder.brthrhd$setDeploy(look.deploy);
        holder.brthrhd$setGhosts(trail(s, look));
        return s;
    }

    /** The runner's own afterimages: it never leaves the spot, so it is its past that moves back. */
    private List<Afterimages.Ghost> trail(AvatarRenderState s, Look look) {
        float dt = before < 0 ? 0 : Math.max(0, Math.min(0.1f, look.time - before));
        before = look.time;
        if (!look.trail || look.run < 0.5f) {
            trail.clear();
            way = 0;
            return List.of();
        }
        way += dt * PACE * look.run;
        s.z = -way; // forward, for a body that is turned to 180 degrees
        if (surge != look.surge) trail.clear(); // the other style starts over
        surge = look.surge;
        return Afterimages.next(trail, s, true, look.surge ? Afterimages.PAGE_SURGE : Afterimages.PAGE_CLASSIC);
    }

    private static ClientAsset.Texture cape(String id) {
        CosmeticsStore store = BrthrhdCosmeticsCommon.store();
        if (store != null) store.useOwnCape(id);
        return Wearables.cape(id);
    }

    private PlayerSkin skin() {
        Minecraft mc = Minecraft.getInstance();
        if (skin == null) skin = mc.getSkinManager().createLookup(mc.getGameProfile(), false);
        return skin.get();
    }

    /** entity(...) from 26.1, submitEntityRenderState(...) before: found by its shape, which stayed the same. */
    private Method method(Object graphics) {
        if (!looked) {
            looked = true;
            for (Method m : graphics.getClass().getMethods()) {
                Class<?>[] p = m.getParameterTypes();
                if (p.length == 9 && p[0] == EntityRenderState.class && p[1] == float.class && p[5] == int.class && p[8] == int.class) draw = m;
            }
            if (draw == null) BrthrhdCosmeticsCommon.LOG.warn("BRTHRHD Cosmetics: this version can't draw the player on the settings page");
        }
        return draw;
    }
}
