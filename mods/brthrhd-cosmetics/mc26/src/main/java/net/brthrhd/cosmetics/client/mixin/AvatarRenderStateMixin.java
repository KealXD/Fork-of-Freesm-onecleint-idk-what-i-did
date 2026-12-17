// SPDX-License-Identifier: GPL-3.0-only
package net.brthrhd.cosmetics.client.mixin;

import net.brthrhd.cosmetics.Selection;
import net.brthrhd.cosmetics.client.CosmeticsHolder;
import net.minecraft.client.renderer.entity.state.AvatarRenderState;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.Unique;

@Mixin(AvatarRenderState.class)
public class AvatarRenderStateMixin implements CosmeticsHolder {
    @Unique
    private Selection brthrhd$selection = Selection.NONE;

    @Unique
    private float brthrhd$deploy;

    @Override
    public float brthrhd$deploy() {
        return brthrhd$deploy;
    }

    @Override
    public void brthrhd$setDeploy(float deploy) {
        brthrhd$deploy = deploy;
    }

    @Override
    public Selection brthrhd$cosmetics() {
        return brthrhd$selection;
    }

    @Override
    public void brthrhd$setCosmetics(Selection selection) {
        brthrhd$selection = selection == null ? Selection.NONE : selection;
    }
}
