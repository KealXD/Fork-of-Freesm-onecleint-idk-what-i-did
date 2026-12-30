// SPDX-License-Identifier: GPL-3.0-only
package net.brthrhd.cosmetics.client;

import com.mojang.blaze3d.platform.NativeImage;
import com.mojang.blaze3d.systems.RenderSystem;
import com.mojang.blaze3d.textures.FilterMode;
import java.io.InputStream;
import java.util.HashSet;
import java.util.Set;
import net.brthrhd.cosmetics.BrthrhdCosmeticsCommon;
import net.minecraft.client.Minecraft;
import net.minecraft.client.renderer.texture.DynamicTexture;
import net.minecraft.resources.Identifier;

/**
 * Registers the mod's textures straight from its jar, so the mod needs nothing but Fabric Loader
 * (adding mod assets to the game's resources is otherwise Fabric API's job).
 */
final class ModTextures {
    private static final Set<Identifier> DONE = new HashSet<>();

    private ModTextures() {}

    /** Render thread only. */
    static void ensure(Identifier path) {
        if (!DONE.add(path)) return;
        String file = "/assets/" + path.getNamespace() + "/" + path.getPath();
        try (InputStream in = ModTextures.class.getResourceAsStream(file)) {
            if (in == null) {
                BrthrhdCosmeticsCommon.LOG.warn("BRTHRHD Cosmetics: missing texture {}", file);
                return;
            }
            // the texture takes ownership of the image
            NativeImage image = NativeImage.read(in);
            Minecraft.getInstance().getTextureManager().register(path, new DynamicTexture(path::toString, image));
        } catch (Exception e) {
            BrthrhdCosmeticsCommon.LOG.warn("BRTHRHD Cosmetics: couldn't load texture {}: {}", file, e.toString());
        }
    }

    /** One that is shown at many sizes and blends its pixels, not picks them. */
    static void ensureSmooth(Identifier path) {
        if (DONE.contains(path)) return;
        ensure(path);
        if (Minecraft.getInstance().getTextureManager().getTexture(path) instanceof DynamicTexture t)
            ((net.brthrhd.cosmetics.client.mixin.AbstractTextureAccessor) t).brthrhd$setSampler(RenderSystem.getSamplerCache().getClampToEdge(FilterMode.LINEAR));
    }

    /** A cape someone drew (PNG bytes). Render thread. False if the image isn't usable as a cape. */
    static boolean ensureCape(Identifier path, byte[] png) {
        if (DONE.contains(path)) return true;
        try {
            NativeImage image = NativeImage.read(new java.io.ByteArrayInputStream(png));
            if (image.getWidth() != image.getHeight() * 2 || image.getWidth() < 64 || image.getWidth() > 4096) {
                image.close();
                return false;
            }
            CapeElytra.fix(image);
            DONE.add(path);
            Minecraft.getInstance().getTextureManager().register(path, new DynamicTexture(path::toString, image));
            return true;
        } catch (Exception e) {
            BrthrhdCosmeticsCommon.LOG.warn("BRTHRHD Cosmetics: couldn't load cape {}: {}", path, e.toString());
            return false;
        }
    }
}
