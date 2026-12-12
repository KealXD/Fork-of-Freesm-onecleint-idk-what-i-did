// SPDX-License-Identifier: GPL-3.0-only
package net.brthrhd.cosmetics.client;

import net.brthrhd.cosmetics.Selection;

/** Added to the player render state: what this player wears in the frame being drawn. */
public interface CosmeticsHolder {
    Selection brthrhd$cosmetics();

    void brthrhd$setCosmetics(Selection selection);
}
