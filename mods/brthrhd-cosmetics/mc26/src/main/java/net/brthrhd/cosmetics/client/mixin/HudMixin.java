// SPDX-License-Identifier: GPL-3.0-only
package net.brthrhd.cosmetics.client.mixin;

import com.llamalad7.mixinextras.sugar.Local;
import net.brthrhd.cosmetics.client.HudCanvas;
import net.minecraft.client.gui.Gui;
import net.minecraft.client.gui.GuiGraphicsExtractor;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

/**
 * Quickhacks go over the whole HUD, and under menus. This also runs with the HUD hidden. OneConfig (and so VanillaHUD
 * and EvergreenHUD) draws right after the game's own HUD, in the same place: the higher priority comes after it.
 */
@Mixin(value = Gui.class, priority = 1500)
public abstract class HudMixin {
    @Inject(method = "extractRenderState(Lnet/minecraft/client/DeltaTracker;ZZ)V", at = @At(value = "INVOKE", target = "Lnet/minecraft/client/gui/Hud;extractRenderState(Lnet/minecraft/client/gui/GuiGraphicsExtractor;)V", shift = At.Shift.AFTER), require = 0)
    private void brthrhd$quickhacks(CallbackInfo ci, @Local(name = "graphics") GuiGraphicsExtractor graphics) {
        HudCanvas.draw(graphics);
    }

    /** 26.2 and 26.3. */
    @Inject(method = "extractRenderState(Lnet/minecraft/client/DeltaTracker;ZZ)V", at = @At(value = "INVOKE", target = "Lnet/minecraft/client/gui/Hud;extractRenderState(Lnet/minecraft/client/gui/GuiGraphicsExtractor;Lnet/minecraft/client/DeltaTracker;)V", shift = At.Shift.AFTER), require = 0)
    private void brthrhd$quickhacksBefore26_4(CallbackInfo ci, @Local(name = "graphics") GuiGraphicsExtractor graphics) {
        HudCanvas.draw(graphics);
    }
}
