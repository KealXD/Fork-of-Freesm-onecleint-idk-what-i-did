// SPDX-License-Identifier: GPL-3.0-only
package net.brthrhd.cosmetics.client;

import net.brthrhd.cosmetics.Selection;

/** Added to the player render state: what this player wears in the frame being drawn. */
public interface CosmeticsHolder {
    Selection brthrhd$cosmetics();

    void brthrhd$setCosmetics(Selection selection);

    /** How far arm blades are out: 0 folded, 1 fully deployed (they come out when the player swings). */
    float brthrhd$deploy();

    void brthrhd$setDeploy(float deploy);

    /** Afterimages trailing this player (sprinting with the Chrono Spine), oldest first. */
    java.util.List<Afterimages.Ghost> brthrhd$ghosts();

    void brthrhd$setGhosts(java.util.List<Afterimages.Ghost> ghosts);
}
