// SPDX-License-Identifier: GPL-3.0-only
package net.brthrhd.cosmetics.client.mixin;

import com.llamalad7.mixinextras.sugar.Local;
import net.brthrhd.cosmetics.client.HudCanvas;
import net.minecraft.client.gui.GuiGraphics;
import net.minecraft.client.renderer.GameRenderer;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

/**
 * Quickhacks go over the whole HUD, and under menus. This also runs with the HUD hidden. OneConfig (and so VanillaHUD
 * and EvergreenHUD) draws right after the game's own HUD, in the same place: the higher priority comes after it.
 */
@Mixin(value = GameRenderer.class, priority = 1500)
public abstract class HudMixin {
    @Inject(method = "render", at = @At(value = "INVOKE", target = "Lnet/minecraft/client/gui/Gui;render(Lnet/minecraft/client/gui/GuiGraphics;Lnet/minecraft/client/DeltaTracker;)V", shift = At.Shift.AFTER))
    private void brthrhd$quickhacks(CallbackInfo ci, @Local GuiGraphics graphics) {
        HudCanvas.draw(graphics);
    }
}
