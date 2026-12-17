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
 * The Chrono Spine's sprint smear: while a player wearing it sprints, a copy of how they looked is kept every
 * few frames and drawn behind them as a glowing, colour-shifting afterimage that fades out within half a second.
 */
public final class Afterimages {
    /** How often a new afterimage is taken while sprinting. */
    static final long EVERY_MS = 55;
    /** How long one takes to fade. */
    public static final long LIFE_MS = 420;

    /** One afterimage: where the player was and a copy of their render state at that moment. */
    public record Ghost(long time, double x, double y, double z, AvatarRenderState state) {}

    private static final Map<Entity, Deque<Ghost>> TRAILS = new WeakHashMap<>();
    private static List<Field> fields;

    private Afterimages() {}

    /** Called each frame for every player drawn: takes a new afterimage when active, and returns the live ones. */
    public static List<Ghost> update(Entity entity, AvatarRenderState state, boolean active) {
        Deque<Ghost> trail = TRAILS.get(entity);
        if (trail == null) {
            if (!active) return List.of();
            trail = new ArrayDeque<>();
            TRAILS.put(entity, trail);
        }
        long now = System.currentTimeMillis();
        while (!trail.isEmpty() && now - trail.peekFirst().time() > LIFE_MS) trail.pollFirst();
        if (active && (trail.isEmpty() || now - trail.peekLast().time() >= EVERY_MS)) {
            AvatarRenderState copy = copy(state);
            if (copy != null) trail.addLast(new Ghost(now, state.x, state.y, state.z, copy));
        }
        if (trail.isEmpty()) {
            TRAILS.remove(entity);
            return List.of();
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
