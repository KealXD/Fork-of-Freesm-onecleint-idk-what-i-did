package org.polyfrost.oneconfig.internal.ui.compose

import org.polyfrost.oneconfig.internal.ui.compose.impls.OneConfigUIScreen

/** Whether the world can't be seen because the open page covers all of it, so that nobody has to draw it. */
object HiddenWorld {
    /** The config screen while it is the one on screen. */
    @JvmField
    var screen: OneConfigUIScreen? = null

    private var hidden = false

    /** Asked once at the start of a frame; [thisFrame] repeats the answer for the rest of it. */
    @JvmStatic
    fun nextFrame(): Boolean {
        hidden = screen?.coversWorld() == true
        return hidden
    }

    @JvmStatic
    fun thisFrame(): Boolean = hidden
}
