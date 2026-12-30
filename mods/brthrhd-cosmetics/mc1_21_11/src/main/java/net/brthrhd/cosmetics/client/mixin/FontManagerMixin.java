// SPDX-License-Identifier: GPL-3.0-only
package net.brthrhd.cosmetics.client.mixin;

import net.brthrhd.cosmetics.BrthrhdCosmeticsCommon;
import net.brthrhd.cosmetics.client.Badges;
import net.minecraft.client.gui.GlyphSource;
import net.minecraft.network.chat.FontDescription;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfoReturnable;

/** The font the badges next to names are letters of: see Badges. */
@Mixin(targets = "net.minecraft.client.gui.font.FontManager$CachedFontProvider")
public abstract class FontManagerMixin {
    @Inject(method = "getGlyphSource(Lnet/minecraft/network/chat/FontDescription;)Lnet/minecraft/client/gui/GlyphSource;", at = @At("HEAD"), cancellable = true)
    private void brthrhd$badges(FontDescription font, CallbackInfoReturnable<GlyphSource> cir) {
        try {
            GlyphSource source = Badges.source(font);
            if (source != null) cir.setReturnValue(source);
        } catch (Throwable t) {
            BrthrhdCosmeticsCommon.failedOnce(t);
        }
    }
}
