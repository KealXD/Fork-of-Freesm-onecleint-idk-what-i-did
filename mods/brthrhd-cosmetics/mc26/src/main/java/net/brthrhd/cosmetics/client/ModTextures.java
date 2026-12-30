// SPDX-License-Identifier: GPL-3.0-only
package net.brthrhd.cosmetics.client;

import com.mojang.blaze3d.platform.NativeImage;
import java.io.InputStream;
import java.lang.reflect.Constructor;
import java.lang.reflect.Method;
import java.util.HashSet;
import java.util.Set;
import java.util.function.Supplier;
import net.brthrhd.cosmetics.BrthrhdCosmeticsCommon;
import net.minecraft.client.Minecraft;
import net.minecraft.client.renderer.texture.ExternalTextureProvider;
import net.minecraft.client.renderer.texture.TextureManager;
import net.minecraft.client.renderer.texture.TextureResources;
import net.minecraft.resources.Identifier;

/**
 * Registers the mod's textures straight from its jar, so the mod needs nothing but Fabric Loader
 * (adding mod assets to the game's resources is otherwise Fabric API's job).
 * 26.4 has texture providers; 26.1 to 26.3 still have DynamicTexture, used through reflection.
 */
final class ModTextures {
    private static final Set<Identifier> DONE = new HashSet<>();
    private static Boolean providers;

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
            register(path, NativeImage.read(in));
        } catch (Throwable e) {
            BrthrhdCosmeticsCommon.LOG.warn("BRTHRHD Cosmetics: couldn't load texture {}: {}", file, e.toString());
        }
    }

    /** One that is shown at many sizes and blends its pixels, not picks them. */
    static void ensureSmooth(Identifier path) {
        if (!DONE.add(path)) return;
        String file = "/assets/" + path.getNamespace() + "/" + path.getPath();
        try (InputStream in = ModTextures.class.getResourceAsStream(file)) {
            NativeImage image = NativeImage.read(in);
            TextureManager manager = Minecraft.getInstance().getTextureManager();
            if (hasProviders()) {
                Providers.registerSmooth(manager, path, image);
                return;
            }
            registerDynamic(manager, path, image);
            Object samplers = Class.forName("com.mojang.blaze3d.systems.RenderSystem").getMethod("getSamplerCache").invoke(null);
            for (Method m : samplers.getClass().getMethods()) {
                if (!m.getName().equals("getClampToEdge") || m.getParameterCount() != 1) continue;
                Object texture = texture(path);
                java.lang.reflect.Field sampler = Class.forName("net.minecraft.client.renderer.texture.AbstractTexture").getDeclaredField("sampler");
                sampler.setAccessible(true);
                for (Object filter : m.getParameterTypes()[0].getEnumConstants())
                    if (filter.toString().equals("LINEAR")) sampler.set(texture, m.invoke(samplers, filter));
            }
        } catch (Throwable e) {
            BrthrhdCosmeticsCommon.LOG.warn("BRTHRHD Cosmetics: couldn't load texture {}: {}", file, e.toString());
        }
    }

    /** What the game draws a texture from, whatever this version calls it. */
    static Object view(Identifier path) throws ReflectiveOperationException {
        Object texture = texture(path);
        return texture.getClass().getMethod(hasProviders() ? "textureView" : "getTextureView").invoke(texture);
    }

    private static Object texture(Identifier path) throws ReflectiveOperationException {
        return TextureManager.class.getMethod("getTexture", Identifier.class).invoke(Minecraft.getInstance().getTextureManager(), path);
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
            register(path, image);
            return true;
        } catch (Throwable e) {
            BrthrhdCosmeticsCommon.LOG.warn("BRTHRHD Cosmetics: couldn't load cape {}: {}", path, e.toString());
            return false;
        }
    }

    private static void register(Identifier path, NativeImage image) throws Exception {
        TextureManager manager = Minecraft.getInstance().getTextureManager();
        if (hasProviders()) {
            Providers.register(manager, path, image);
        } else {
            registerDynamic(manager, path, image);
        }
    }

    private static boolean hasProviders() {
        if (providers == null) {
            try {
                Class.forName("net.minecraft.client.renderer.texture.TextureResources", false, ModTextures.class.getClassLoader());
                providers = true;
            } catch (Throwable t) {
                providers = false;
            }
        }
        return providers;
    }

    /** Only loaded on 26.4+, where these classes exist. */
    private static final class Providers {
        static void register(TextureManager manager, Identifier path, NativeImage image) {
            try (image) {
                manager.registerProvider(path, new ExternalTextureProvider(TextureResources.from2dImage(path::toString, image)));
            }
        }

        static void registerSmooth(TextureManager manager, Identifier path, NativeImage image) {
            try (image) {
                manager.registerProvider(path, new ExternalTextureProvider(TextureResources.from2dImage(
                    path::toString, image, com.mojang.blaze3d.systems.RenderSystem.getSamplerCache().getClampToEdge(com.mojang.renderpearl.api.textures.FilterMode.LINEAR))));
            }
        }
    }

    /** new DynamicTexture(label, image) then textureManager.register(path, texture); the texture owns the image. */
    private static void registerDynamic(TextureManager manager, Identifier path, NativeImage image) throws Exception {
        Class<?> dynamic = Class.forName("net.minecraft.client.renderer.texture.DynamicTexture");
        Constructor<?> ctor = dynamic.getConstructor(Supplier.class, NativeImage.class);
        Object texture = ctor.newInstance((Supplier<String>) path::toString, image);
        for (Method m : TextureManager.class.getMethods()) {
            if (m.getName().equals("register") && m.getParameterCount() == 2 && m.getParameterTypes()[0] == Identifier.class
                && m.getParameterTypes()[1].isInstance(texture)) {
                m.invoke(manager, path, texture);
                return;
            }
        }
        throw new NoSuchMethodException("TextureManager.register");
    }
}
