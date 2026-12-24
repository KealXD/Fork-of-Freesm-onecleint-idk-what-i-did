package org.polyfrost.oneconfig.internal.ui.screens.wardrobe

import androidx.compose.foundation.focusable
import androidx.compose.foundation.layout.Box
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.SideEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableLongStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.setValue
import androidx.compose.runtime.withFrameNanos
import androidx.compose.ui.ExperimentalComposeUiApi
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.graphics.RectangleShape
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.input.key.Key
import androidx.compose.ui.input.key.KeyEventType
import androidx.compose.ui.input.key.isShiftPressed
import androidx.compose.ui.input.key.key
import androidx.compose.ui.input.key.onKeyEvent
import androidx.compose.ui.input.key.onPreviewKeyEvent
import androidx.compose.ui.input.key.type
import androidx.compose.ui.input.key.utf16CodePoint
import androidx.compose.ui.input.pointer.PointerButton
import androidx.compose.ui.input.pointer.PointerEventType
import androidx.compose.ui.input.pointer.PointerIcon
import androidx.compose.ui.input.pointer.pointerHoverIcon
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.layout.onSizeChanged
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.rememberTextMeasurer
import androidx.compose.ui.unit.IntSize
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.delay
import kotlinx.coroutines.withContext
import org.polyfrost.compose.host.controller.isFromController
import org.polyfrost.compose.text.Font
import org.polyfrost.design.ui.internal.components.ReducedMotion
import org.polyfrost.oneconfig.api.config.v1.WardrobePage
import org.polyfrost.oneconfig.api.platform.v1.Platform
import org.polyfrost.oneconfig.api.ui.v1.keybind.internal.KeybindCodec
import org.polyfrost.oneconfig.internal.ui.api.ConfigRegistry
import org.polyfrost.oneconfig.internal.ui.keybind.KeybindRecordingBus
import org.polyfrost.oneconfig.internal.ui.navigation.graph.ModConfigRoute
import org.polyfrost.oneconfig.internal.ui.navigation.graph.ModsGraph
import org.polyfrost.oneconfig.internal.ui.screens.ConfigPreviewHost
import org.polyfrost.oneconfig.internal.ui.shell.LocalShell
import org.polyfrost.oneconfig.internal.ui.shell.ShellController
import org.polyfrost.oneconfig.internal.ui.sound.UiSoundEvent
import org.polyfrost.oneconfig.internal.ui.sound.UiSounds
import java.util.ServiceLoader

/** The wardrobe on screen, for keys that are handled before the interface sees them. */
object WardrobeHost {
    internal var view: WardrobeView? = null

    /** True while the wardrobe fills the window and nothing behind it shows through. */
    @JvmStatic
    @Volatile
    var covers = false
        internal set

    /** One step out of whatever is open in the wardrobe; false when there is no wardrobe or nothing open in it. */
    fun stepBack(): Boolean = view?.stepBack() == true
}

/** Keys by the names they are saved under, which are the same in every Minecraft version. */
private object KeyNames {
    private val codec: KeybindCodec? by lazy {
        runCatching { ServiceLoader.load(KeybindCodec::class.java, KeybindCodec::class.java.classLoader).firstOrNull() }.getOrNull()
    }

    fun ofKey(code: Int): String? = if (code <= 0) null else codec?.keyName(code)

    fun ofMouse(button: Int): String? = codec?.mouseName(button)

    /** What the keyboard says on it. */
    fun shown(name: String): String {
        val keys = Platform.compatibility().keys()
        val text = runCatching {
            if (name.startsWith("key.mouse.")) codec?.mouseButton(name)?.let(keys::mouseName) else codec?.keyCode(name)?.let(keys::keyName)
        }.getOrNull()
        return text?.takeIf { it.isNotBlank() } ?: name.substringAfterLast('.')
    }
}

/** The page the open config shows instead of its options, if it has one. */
@Composable
internal fun openWardrobe(shell: ShellController): WardrobePage? {
    shell.navigation.historyRevision // the route itself isn't observable, its history is
    if (shell.warming || shell.layout.minimal) return null
    val route = shell.navigation.currentRoute as? ModConfigRoute ?: return null
    ConfigRegistry.revision
    return ConfigRegistry.findTree(route.id)?.getMetadata<Any>(WardrobePage.METADATA) as? WardrobePage
}

/** [page] over the whole window. [solid] is false while it fades; each time it is [opened] that takes [enterMillis]. */
@OptIn(ExperimentalComposeUiApi::class)
@Composable
internal fun Wardrobe(page: WardrobePage, visible: Boolean, solid: Boolean, opened: Int, enterMillis: Int, modifier: Modifier = Modifier) {
    val shell = LocalShell.current
    val family = remember(page) {
        val fonts = listOf(500, 600, 700).mapNotNull { weight -> page.font(weight)?.let { Font("wardrobe-$weight", it, FontWeight(weight)) } }
        if (fonts.isEmpty()) FontFamily.Default else FontFamily(fonts)
    }
    val measurer = rememberTextMeasurer(0)
    val ink = remember(measurer, family) { WardrobeInk(measurer, family) }
    val view = remember(page) {
        WardrobeView(page) { text, face, u -> ink.u = u; ink.widthOf(text, face) }
    }
    val painter = remember(view, ink) { WardrobePainter(view, ink) }
    val preview = remember(view) { page.figure(view.figure) }
    val frame = remember { mutableLongStateOf(0L) }
    var hand by remember { mutableStateOf(false) }
    var label by remember { mutableStateOf("") }
    var size by remember { mutableStateOf(IntSize.Zero) }
    val focus = remember { FocusRequester() }
    val shown by rememberUpdatedState(visible)

    SideEffect {
        view.animated = !ReducedMotion.enabled
        view.onSound = { UiSounds.play(UiSoundEvent.CLICK) }
        view.onLeave = {
            WardrobeHost.covers = false // before the page goes, so the world is back behind the next one
            if (shell.navigation.canGoBack()) shell.navigation.back() else shell.navigation.navigate(ModsGraph)
        }
        view.keyName = KeyNames::shown
    }
    DisposableEffect(view) {
        // while the page waits for a key, every key and button is for it: also the ones that would close it
        val escape: () -> Unit = { view.stopListening() }
        val mouse: (Int, Boolean) -> Unit = { button, down ->
            if (down) {
                if (button == Platform.compatibility().keys().mouseButtonLeft) view.stopListening()
                else KeyNames.ofMouse(button)?.let(view::heard)
            }
        }
        view.onListening = { on ->
            KeybindRecordingBus.clearEscapeHandler(escape)
            KeybindRecordingBus.clearMouseHandler(mouse)
            if (on) {
                KeybindRecordingBus.setEscapeHandler(escape)
                KeybindRecordingBus.setMouseHandler(mouse)
            }
        }
        WardrobeHost.view = view
        onDispose {
            view.stopListening()
            if (WardrobeHost.view === view) {
                WardrobeHost.view = null
                WardrobeHost.covers = false
            }
        }
    }
    LaunchedEffect(view, solid, opened) {
        WardrobeHost.covers = false
        if (!solid) return@LaunchedEffect
        delay(enterMillis + 100L)
        repeat(2) { withFrameNanos { } } // drawn for certain by now
        WardrobeHost.covers = true
    }
    LaunchedEffect(view, visible) { if (visible) runCatching { focus.requestFocus() } else view.stopListening() }
    LaunchedEffect(view) {
        var last = 0L
        while (true) withFrameNanos { now ->
            if (view.width > 0 && shown) {
                view.advance(if (last == 0L) 0.016f else (now - last) / 1e9f)
                hand = view.overHand
                label = view.hovered?.label.orEmpty()
                frame.longValue = now
            }
            last = now
        }
    }
    LaunchedEffect(painter, size) {
        if (size.width <= 1 || size.height <= 1) return@LaunchedEffect
        val u = view.geo.u
        if (painter.backdrop != null) delay(120) // the old one stretches while the window is being resized
        painter.backdrop = withContext(Dispatchers.Default) { WardrobePainter.bake(size.width, size.height, u) }
    }

    Box(
        modifier
            .onSizeChanged {
                size = it
                view.resize(it.width.toFloat(), it.height.toFloat())
            }
            .focusRequester(focus)
            .onPreviewKeyEvent { event ->
                if (!view.listening) return@onPreviewKeyEvent false
                if (event.type == KeyEventType.KeyDown) {
                    if (event.isFromController || event.key == Key.Escape) view.stopListening()
                    else KeyNames.ofKey(event.utf16CodePoint)?.let(view::heard)
                }
                true
            }
            .onKeyEvent { event ->
                if (event.type != KeyEventType.KeyDown) return@onKeyEvent false
                when (event.key) {
                    Key.DirectionLeft -> view.step(-1, 0)
                    Key.DirectionRight -> view.step(1, 0)
                    Key.DirectionUp -> view.step(0, -1)
                    Key.DirectionDown -> view.step(0, 1)
                    Key.Tab -> view.tab(!event.isShiftPressed)
                    Key.Enter, Key.NumPadEnter, Key.Spacebar -> view.press()
                    Key.Backspace -> return@onKeyEvent view.stepBack()
                    else -> return@onKeyEvent false
                }
                true
            }
            .focusable()
            .semantics { contentDescription = label.ifEmpty { "Cosmetics" } }
            .pointerHoverIcon(if (hand) PointerIcon.Hand else PointerIcon.Default)
            .pointerInput(view) {
                awaitPointerEventScope {
                    while (true) {
                        val event = awaitPointerEvent()
                        val change = event.changes.firstOrNull() ?: continue
                        val at = change.position
                        when (event.type) {
                            PointerEventType.Move, PointerEventType.Enter -> view.moved(at)
                            PointerEventType.Exit -> view.left()
                            PointerEventType.Press -> {
                                runCatching { focus.requestFocus() }
                                if (event.button == PointerButton.Secondary) view.stepBack()
                                else if (event.button == null || event.button == PointerButton.Primary) view.pressed(at)
                            }
                            PointerEventType.Release -> if (event.button == null || event.button == PointerButton.Primary) view.released(at)
                            PointerEventType.Scroll -> view.wheel(at, change.scrollDelta.y)
                        }
                        change.consume()
                    }
                }
            },
    ) {
        Box(Modifier.matchParentSize().drawBehind { frame.longValue; if (view.width > 0) painter.behind(this) })
        val host = ConfigPreviewHost.content
        if (preview != null && host != null) {
            host(preview, 0f, RectangleShape, Modifier.matchParentSize().graphicsLayer {
                // it flickers on like a projection
                frame.longValue
                val skip = view.animated && view.boot < 0.35f && (view.boot * 40).toInt() % 3 == 0
                alpha = smooth(view.boot * 2.2f) * if (skip) 0.4f else 1f
            })
        }
        Box(Modifier.matchParentSize().drawBehind { frame.longValue; if (view.width > 0) painter.front(this) })
    }
}
