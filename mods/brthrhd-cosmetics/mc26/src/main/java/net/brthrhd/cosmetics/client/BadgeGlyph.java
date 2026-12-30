// SPDX-License-Identifier: GPL-3.0-only
package net.brthrhd.cosmetics.client;

import com.mojang.blaze3d.font.GlyphInfo;
import net.minecraft.client.gui.font.GlyphRenderTypes;
import net.minecraft.client.gui.font.glyphs.BakedGlyph;
import net.minecraft.client.gui.font.glyphs.BakedSheetGlyph;
import net.minecraft.resources.Identifier;

/** A letter that is a picture. 26.4 has other names for what a texture is than 26.1 to 26.3, so those are passed on unseen. */
final class BadgeGlyph {
    private BadgeGlyph() {}

    static BakedGlyph of(Identifier texture, float advance, float left, float right, float up, float down) {
        ModTextures.ensureSmooth(texture);
        try {
            return (BakedGlyph) BakedSheetGlyph.class.getConstructors()[0].newInstance(GlyphInfo.simple(advance), GlyphRenderTypes.createForColorTexture(texture),
                                                                                    ModTextures.view(texture), 0f, 1f, 0f, 1f, left, right, up, down);
        } catch (ReflectiveOperationException e) {
            throw new IllegalStateException(e);
        }
    }
}
