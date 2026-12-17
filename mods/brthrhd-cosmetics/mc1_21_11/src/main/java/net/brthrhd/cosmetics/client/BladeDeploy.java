// SPDX-License-Identifier: GPL-3.0-only
package net.brthrhd.cosmetics.client;

import java.util.Map;
import java.util.WeakHashMap;
import net.minecraft.world.entity.LivingEntity;

/**
 * Arm blades flick out when a player swings and stay out for a few seconds after the last swing, then fold
 * away again. Worked out per player each frame on the render thread.
 */
public final class BladeDeploy {
    /** How long the blades stay out after the last swing. */
    private static final long STAY_MS = 3500;
    private static final float OUT_SECONDS = 0.14f;
    private static final float IN_SECONDS = 0.35f;

    private static final class State {
        float out;
        long lastSwing = Long.MIN_VALUE / 2;
        long lastFrame;
    }

    private static final Map<LivingEntity, State> STATES = new WeakHashMap<>();

    private BladeDeploy() {}

    /** 0 folded .. 1 deployed, eased. */
    public static float of(LivingEntity entity) {
        long now = System.currentTimeMillis();
        State s = STATES.computeIfAbsent(entity, e -> new State());
        if (swinging(entity)) s.lastSwing = now;
        float dt = s.lastFrame == 0 ? 0f : Math.min(0.25f, (now - s.lastFrame) / 1000f);
        s.lastFrame = now;
        boolean wantOut = now - s.lastSwing < STAY_MS;
        s.out = wantOut ? Math.min(1f, s.out + dt / OUT_SECONDS) : Math.max(0f, s.out - dt / IN_SECONDS);
        float x = s.out;
        return x * x * (3f - 2f * x);
    }

    private static boolean swinging(LivingEntity e) {
        return e.swinging;
    }
}
