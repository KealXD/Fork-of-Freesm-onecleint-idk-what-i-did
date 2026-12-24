package org.polyfrost.oneconfig.internal.mixin.render;

//? if > 1.8.9 {
import net.minecraft.client.renderer.GameRenderer;
import org.polyfrost.oneconfig.internal.ui.compose.HiddenWorld;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.ModifyVariable;

/** While a page covers the whole window, frames are drawn as on the title screen: without the world and the HUD behind it. */
@Mixin(GameRenderer.class)
public class Mixin_HiddenWorld {
    //? if >= 26.1 {
    @ModifyVariable(method = "extract", at = @At("HEAD"), argsOnly = true, ordinal = 0)
    private boolean oneconfig$extractLevel(boolean level) {
        return level && !HiddenWorld.nextFrame();
    }
    //?}

    //? if < 26.3 {
    /*@ModifyVariable(method = "render", at = @At("HEAD"), argsOnly = true, ordinal = 0)
    private boolean oneconfig$renderLevel(boolean level) {
        //? if >= 26.1 {
        return level && !HiddenWorld.thisFrame();
        //?} else
        //return level && !HiddenWorld.nextFrame();
    }
    *///?}
}
//?} else {
/*import net.minecraft.SharedConstants;
import org.spongepowered.asm.mixin.Mixin;

@Mixin(SharedConstants.class)
public class Mixin_HiddenWorld {}
*///?}
