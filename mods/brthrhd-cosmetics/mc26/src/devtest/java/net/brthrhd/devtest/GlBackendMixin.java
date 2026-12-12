// SPDX-License-Identifier: GPL-3.0-only
package net.brthrhd.devtest;

import org.lwjgl.sdl.SDLVideo;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Redirect;

/** Test runs only (never shipped): Xvfb has no sRGB-capable framebuffers, so don't ask for one. */
@Mixin(targets = "com.mojang.renderpearl.backend.opengl.GlBackend")
public class GlBackendMixin {
    @Redirect(method = "createWindow", at = @At(value = "INVOKE", target = "Lorg/lwjgl/sdl/SDLVideo;SDL_GL_SetAttribute(II)Z", ordinal = 4))
    private boolean brthrhd$noSrgb(int attr, int value) {
        return SDLVideo.SDL_GL_SetAttribute(attr, 0);
    }
}
