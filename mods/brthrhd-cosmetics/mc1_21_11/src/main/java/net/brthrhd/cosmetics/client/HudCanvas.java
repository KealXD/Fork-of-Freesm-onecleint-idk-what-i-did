// SPDX-License-Identifier: GPL-3.0-only
package net.brthrhd.cosmetics.client;

import net.brthrhd.cosmetics.BrthrhdCosmeticsCommon;
import net.minecraft.client.gui.Font;
import net.minecraft.client.gui.GuiGraphics;
import org.joml.Matrix3x2fStack;

/** Draws quickhacks with this version's GUI graphics. */
public record HudCanvas(GuiGraphics graphics) implements Quickhacking.Canvas {
    public static void draw(GuiGraphics graphics) {
        try {
            Quickhacking.draw(new HudCanvas(graphics));
        } catch (Throwable t) {
            BrthrhdCosmeticsCommon.failedOnce(t);
        }
    }

    @Override
    public int width() {
        return graphics.guiWidth();
    }

    @Override
    public int height() {
        return graphics.guiHeight();
    }

    @Override
    public void fill(int x0, int y0, int x1, int y1, int argb) {
        graphics.fill(x0, y0, x1, y1, argb);
    }

    @Override
    public void text(Font font, String s, int x, int y, int argb) {
        graphics.drawString(font, s, x, y, argb, false);
    }

    @Override
    public Matrix3x2fStack pose() {
        return graphics.pose();
    }

    @Override
    public void above() {
        graphics.nextStratum();
    }
}
