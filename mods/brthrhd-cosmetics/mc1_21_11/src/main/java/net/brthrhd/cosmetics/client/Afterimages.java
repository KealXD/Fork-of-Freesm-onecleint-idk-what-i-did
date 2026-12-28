// SPDX-License-Identifier: GPL-3.0-only
package net.brthrhd.cosmetics.client;

import java.lang.reflect.Field;
import java.lang.reflect.Modifier;
import java.util.ArrayDeque;
import java.util.ArrayList;
import java.util.Deque;
import java.util.List;
import java.util.Map;
import java.util.WeakHashMap;
import net.minecraft.client.renderer.entity.state.AvatarRenderState;
import net.minecraft.world.entity.Entity;

/**
 * The Sandevistan's sprint smear: while a player wearing it sprints, a copy of how they looked is kept every
 * few frames and drawn behind them as a glowing, colour-shifting afterimage. Classic fades out within half a
 * second; Surge leaves a longer, denser, brighter trail.
 */
public final class Afterimages {
    /**
     * How a trail looks: how often a new afterimage is taken and how long one takes to fade (ms), its starting opacity
     * (0-255), its size (1 is the player's) and how much it swells by the time it is gone, how close to the player (blocks)
     * it isn't drawn because it would just tint them, and whether it holds its brightness for a while before fading.
     */
    public record Style(long every, long life, int alpha, float size, float swell, float near, boolean holds) {}

    /** A short, light trail. */
    static final Style CLASSIC = new Style(55, 420, 130, 1f, 0f, 0.3f, false);
    /** A long, dense, bright trail that hangs in the air and swells as it fades. */
    static final Style SURGE = new Style(40, 1300, 170, 1f, 0.12f, 0.3f, true);
    /** The same two on the settings page, where the runner is large, slow and close by. A little smaller, so that
     * the newest ones are inside the body where they overlap it, instead of flickering on its sides. */
    static final Style PAGE_CLASSIC = new Style(80, 440, 165, 0.97f, 0f, 0.1f, false);
    static final Style PAGE_SURGE = new Style(90, 1250, 150, 0.97f, 0.12f, 0.1f, false);

    /** Smoothed ground speed (blocks per tick) above which a sprint counts as "fast": plain sprinting, and
     * sprint-jumping, stay below it; sprinting with Speed II (or Speed I while sprint-jumping) gets above it. */
    static final double FAST = 0.375;

    /**
     * One afterimage: where the player was and a copy of their render state at that moment, how it is drawn, and the
     * body's full pose relative to where they stood (filled in when it is first drawn; all zero until then).
     */
    public record Ghost(long time, double x, double y, double z, AvatarRenderState state, Style style, org.joml.Matrix4f pose) {}

    /** Per frame: the renderer's pose for the player being drawn, before it turns and tilts their body. */
    private static AvatarRenderState baseOf;
    private static final org.joml.Matrix4f BASE = new org.joml.Matrix4f();

    /** Called as a player's drawing starts (the pose stack is then just "where they stand"). */
    public static void begin(AvatarRenderState state, org.joml.Matrix4f pose) {
        baseOf = state;
        BASE.set(pose);
    }

    /** The pose begin() saw for this player in this frame, or null. */
    public static org.joml.Matrix4f base(AvatarRenderState state) {
        return baseOf == state ? BASE : null;
    }

    private static final Map<Entity, Deque<Ghost>> TRAILS = new WeakHashMap<>();
    /** Per player: { last tick seen, smoothed ground speed }. */
    private static final Map<Entity, double[]> SPEED = new WeakHashMap<>();

    /**
     * Whether this player is moving fast enough for the "fast sprint only" option: the local player by their
     * real Speed effect (Speed II or more), anyone else by how fast they actually move (the game doesn't tell
     * clients about other players' effects).
     */
    public static boolean fast(Entity entity) {
        if (entity instanceof net.minecraft.client.player.LocalPlayer me) {
            net.minecraft.world.effect.MobEffectInstance speed = me.getEffect(net.minecraft.world.effect.MobEffects.SPEED);
            if (speed != null && speed.getAmplifier() >= 1) return true;
        }
        double[] s = SPEED.computeIfAbsent(entity, e -> new double[] { -1, 0 });
        if (s[0] != entity.tickCount) {
            s[0] = entity.tickCount;
            double dx = entity.getX() - entity.xo, dz = entity.getZ() - entity.zo;
            s[1] = s[1] * 0.8 + Math.min(Math.sqrt(dx * dx + dz * dz), 2.0) * 0.2;
        }
        return s[1] > FAST;
    }
    private static List<Field> fields;

    private Afterimages() {}

    /** Called each frame for every player drawn: takes a new afterimage when active, and returns the live ones. */
    public static List<Ghost> update(Entity entity, AvatarRenderState state, boolean active, boolean surge) {
        Deque<Ghost> trail = TRAILS.get(entity);
        if (trail == null) {
            if (!active) return List.of();
            trail = new ArrayDeque<>();
            TRAILS.put(entity, trail);
        }
        List<Ghost> live = next(trail, state, active, surge ? SURGE : CLASSIC);
        if (trail.isEmpty()) TRAILS.remove(entity);
        return live;
    }

    /** Moves a trail on to this frame: drops what has faded, takes a new afterimage of state if it's time for one. */
    static List<Ghost> next(Deque<Ghost> trail, AvatarRenderState state, boolean active, Style style) {
        long now = System.currentTimeMillis();
        trail.removeIf(g -> now - g.time() > g.style().life());
        if (active && (trail.isEmpty() || now - trail.peekLast().time() >= style.every())) {
            AvatarRenderState copy = copy(state);
            if (copy != null) trail.addLast(new Ghost(now, state.x, state.y, state.z, copy, style, new org.joml.Matrix4f().zero()));
        }
        return List.copyOf(trail);
    }

    /** The renderer reuses one state object for every frame, so an afterimage needs its own copy. */
    private static AvatarRenderState copy(AvatarRenderState state) {
        try {
            if (fields == null) {
                List<Field> all = new ArrayList<>();
                for (Class<?> c = AvatarRenderState.class; c != null && c != Object.class; c = c.getSuperclass())
                    for (Field f : c.getDeclaredFields()) {
                        int m = f.getModifiers();
                        if (Modifier.isStatic(m) || Modifier.isFinal(m)) continue;
                        f.setAccessible(true);
                        all.add(f);
                    }
                fields = all;
            }
            AvatarRenderState out = new AvatarRenderState();
            for (Field f : fields) f.set(out, f.get(state));
            // an afterimage leaves none of its own, and is just the body: the skin's outer layer would show its
            // see-through parts as dark frames once tinted
            ((CosmeticsHolder) out).brthrhd$setGhosts(List.of());
            out.showHat = out.showJacket = out.showLeftPants = out.showRightPants = out.showLeftSleeve = out.showRightSleeve = false;
            return out;
        } catch (ReflectiveOperationException | RuntimeException e) {
            return null;
        }
    }

    /** A bright colour that shifts with time: every afterimage in a trail has its own. */
    public static int colour(long time) {
        float h = (time % 700L) / 700f * 6f;
        int i = (int) h;
        float f = h - i;
        float r, g, b;
        switch (i) {
            case 0 -> { r = 1; g = f; b = 0; }
            case 1 -> { r = 1 - f; g = 1; b = 0; }
            case 2 -> { r = 0; g = 1; b = f; }
            case 3 -> { r = 0; g = 1 - f; b = 1; }
            case 4 -> { r = f; g = 0; b = 1; }
            default -> { r = 1; g = 0; b = 1 - f; }
        }
        // pastel rather than pure: closer to light than paint
        r = 0.35f + 0.65f * r;
        g = 0.35f + 0.65f * g;
        b = 0.35f + 0.65f * b;
        return ((int) (r * 255) << 16) | ((int) (g * 255) << 8) | (int) (b * 255);
    }
}
