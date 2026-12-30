// SPDX-License-Identifier: GPL-3.0-only
package net.brthrhd.cosmetics.client;

import com.mojang.blaze3d.font.GlyphInfo;
import net.minecraft.client.Minecraft;
import net.minecraft.client.gui.font.GlyphRenderTypes;
import net.minecraft.client.gui.font.glyphs.BakedGlyph;
import net.minecraft.client.gui.font.glyphs.BakedSheetGlyph;
import net.minecraft.resources.Identifier;

/** A letter that is a picture. */
final class BadgeGlyph {
    private BadgeGlyph() {}

    static BakedGlyph of(Identifier texture, float advance, float left, float right, float up, float down) {
        ModTextures.ensureSmooth(texture);
        return new BakedSheetGlyph(GlyphInfo.simple(advance), GlyphRenderTypes.createForColorTexture(texture),
                                   Minecraft.getInstance().getTextureManager().getTexture(texture).getTextureView(), 0, 1, 0, 1, left, right, up, down);
    }
}
