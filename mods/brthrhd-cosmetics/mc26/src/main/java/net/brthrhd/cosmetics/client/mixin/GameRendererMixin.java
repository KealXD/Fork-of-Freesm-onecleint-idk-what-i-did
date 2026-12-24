// SPDX-License-Identifier: GPL-3.0-only
package net.brthrhd.cosmetics.client.mixin;

import com.llamalad7.mixinextras.sugar.Local;
import net.brthrhd.cosmetics.client.HudCanvas;
import net.minecraft.client.gui.GuiGraphicsExtractor;
import net.minecraft.client.renderer.GameRenderer;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

/** 26.1, where the HUD is still drawn from here: see HudMixin. */
@Mixin(value = GameRenderer.class, priority = 1500)
public abstract class GameRendererMixin {
    @Inject(method = "extractGui(Lnet/minecraft/client/DeltaTracker;ZZ)V", at = @At(value = "INVOKE", target = "Lnet/minecraft/client/gui/Gui;extractRenderState(Lnet/minecraft/client/gui/GuiGraphicsExtractor;Lnet/minecraft/client/DeltaTracker;)V", shift = At.Shift.AFTER), require = 0)
    private void brthrhd$quickhacks(CallbackInfo ci, @Local(name = "graphics") GuiGraphicsExtractor graphics) {
        HudCanvas.draw(graphics);
    }
}
