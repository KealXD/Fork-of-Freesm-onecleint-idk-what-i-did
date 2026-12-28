package org.polyfrost.oneconfig.internal.ui.screens.wardrobe

import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Rect
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.FilterQuality
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.PathEffect
import androidx.compose.ui.graphics.drawscope.DrawScope
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.IntSize
import org.polyfrost.compose.backend.PolyImageBitmap
import org.polyfrost.compose.render.PolyBitmap
import org.polyfrost.oneconfig.api.config.v1.WardrobePage.Place
import kotlin.math.PI
import kotlin.math.abs
import kotlin.math.cos
import kotlin.math.hypot
import kotlin.math.max
import kotlin.math.min
import kotlin.math.roundToInt
import kotlin.math.sin
import kotlin.random.Random

private const val TAU = (2 * PI).toFloat()

/** Draws a [WardrobeView]: [behind] goes under the character and [front] over it. */
internal class WardrobePainter(private val view: WardrobeView, private val ink: WardrobeInk) {
    private val u: Float get() = ink.u
    private val geo: Geometry get() = view.geo

    /** The still part of the background, baked off thread for the size it was last asked for. */
    @Volatile
    var backdrop: Backdrop? = null

    class Backdrop(val width: Int, val height: Int, val image: PolyImageBitmap, val lines: PolyImageBitmap)

    fun behind(scope: DrawScope) {
        begin(scope)
        val w = view.width
        val h = view.height
        val still = backdrop
        if (still == null) ink.fill(Rect(0f, 0f, w, h), Color(0xFF14060A))
        else scope.drawImage(still.image, dstOffset = IntOffset.Zero, dstSize = IntSize(w.roundToInt(), h.roundToInt()), filterQuality = FilterQuality.Low)
        // the light behind the character, breathing slowly
        val pulse = if (view.animated) 0.5f + 0.5f * sin(view.time * 0.9f) else 0.5f
        val r = h * 0.66f
        ink.faded(smooth(view.boot * 1.4f) * (0.9f + 0.1f * pulse)) {
            val at = Offset(view.cx.x, h * 0.47f)
            ink.clipped(Rect(0f, 0f, w, h)) {
                ink.glow(Rect(at, r), Color(0x5CA81C26))
                ink.glow(Rect(at, r * 0.62f), Color(0x55DC2C32))
            }
        }
        stage(false)
    }

    fun front(scope: DrawScope) {
        begin(scope)
        val w = view.width
        val h = view.height
        scanLight()
        stage(true)
        val home = (1 - view.open * 1.8f).coerceIn(0f, 1f)
        val panel = ((view.open - 0.25f) / 0.75f).coerceIn(0f, 1f)
        if (home > 0) home(home)
        if (panel > 0) {
            if (view.lastPlace == Place.NEURAL) implant(smooth(panel) * smooth(view.swap * 1.6f - 0.6f))
            panel(panel)
        }
        edges(view.boot * 2.4f)
        tip()
        // scan lines over everything, and a bright one rolling down as the screen comes up
        backdrop?.let { scope.drawImage(it.lines, dstOffset = IntOffset.Zero, dstSize = IntSize(w.roundToInt(), h.roundToInt()), filterQuality = FilterQuality.None) }
        if (view.animated && view.boot < 0.7f) {
            val y = h * smooth(view.boot / 0.7f)
            val sweep = Rect(0f, y - 90 * u, w, y)
            ink.fill(sweep, Brush.verticalGradient(listOf(Red.fade(0f), Red.fade(0.2f * (1 - view.boot / 0.7f))), sweep.top, sweep.bottom))
        }
    }

    private fun begin(scope: DrawScope) {
        ink.scope = scope
        ink.alpha = 1f
        ink.u = geo.u
    }

    // ---- pieces

    private fun tile(r: Rect, icon: Picture?, hover: Float, worn: Boolean, empty: Boolean, focus: Boolean) {
        val cut = 13 * u
        val path = plate(r, cut)
        if (hover > 0) for (i in 4 downTo 1) ink.stroke(path, Cyan.fade(0.07f * hover), i * 3.2f * u) // light spilling out from behind
        val high = mix(if (worn) Color(0xFF3A260E) else Color(0xFF341015), Color(0xFF0D3840), hover * 0.85f)
        val low = mix(Color(0xFF13070B), Color(0xFF07181E), hover * 0.85f)
        ink.fill(path, Brush.verticalGradient(listOf(high.fade(0.94f), low.fade(0.94f)), r.top, r.bottom))
        if (empty) hatch(r, cut, mix(Red, Cyan, hover).fade(0.13f))
        else ink.glow(Rect(r.center, min(r.width, r.height) * 0.6f), mix(if (worn) Yellow else Red, Cyan, hover).fade(0.17f + 0.08f * hover))
        if (icon != null) {
            val side = min(r.width, r.height) - 14 * u
            ink.grown(1 + 0.07f * hover, r.center) { ink.picture(icon, Rect(r.center, side / 2)) }
        }
        val edge = mix(if (worn) Yellow else Color(0xFF8A2C30), Cyan, hover)
        ink.stroke(path, edge.fade(if (worn || hover > 0) 1f else 0.85f), (if (worn) 1.6f else 1.2f) * u + 0.5f * hover * u)
        // the machined corner
        ink.line(r.topLeft - Offset(0.6f * u, 0f), r.topLeft + Offset(16 * u, 0f), edge, 2.4f * u)
        ink.line(r.topLeft - Offset(0f, 0.6f * u), r.topLeft + Offset(0f, 16 * u), edge, 2.4f * u)
        if (worn) {
            val tag = Path().apply {
                moveTo(r.right - 20 * u, r.top)
                lineTo(r.right, r.top)
                lineTo(r.right, r.top + 20 * u)
                close()
            }
            ink.fill(tag, mix(Yellow, Cyan, hover))
            val c = r.topRight + Offset(-6.6f * u, 6.8f * u)
            ink.lines(listOf(c + Offset(-3.2f * u, -0.6f * u), c + Offset(-0.8f * u, 1.9f * u), c + Offset(3.6f * u, -3f * u)), InkBlack, 1.7f * u)
        }
        if (focus) ink.stroke(plate(r.grow(4 * u), cut + 2 * u), Text, 1.4f * u)
    }

    /** Diagonal lines filling a plate, cut to its shape. */
    private fun hatch(r: Rect, cut: Float, color: Color) {
        var s = r.left + r.top + 9 * u // each line is where x + y is the same
        val end = r.right + r.bottom - cut
        val path = Path()
        while (s < end) {
            val x0 = max(r.left, s - r.bottom)
            val x1 = min(r.right, s - r.top)
            if (x1 > x0) {
                path.moveTo(x0, s - x0)
                path.lineTo(x1, s - x1)
            }
            s += 9 * u
        }
        ink.stroke(path, color, 1.2f * u)
    }

    private fun button(r: Rect, text: String, hover: Float, solid: Boolean, focus: Boolean) {
        val path = plate(r, 9 * u)
        val main = mix(if (solid) Yellow else Red, Cyan, hover)
        ink.fill(path, if (solid) main else mix(Color(0xFF2C0D12), Color(0xFF0B3038), hover).fade(0.92f))
        ink.stroke(path, main, 1.3f * u)
        ink.write(r, Side.Middle, text, Face(16f, 700, 0.8f), if (solid) InkBlack else mix(Text, Cyan, hover))
        if (focus) ink.stroke(plate(r.grow(4 * u), 11 * u), Text, 1.4f * u)
    }

    private fun switch(r: Rect, text: String, on: Boolean, hover: Float, enabled: Boolean, focus: Boolean) = ink.faded(if (enabled) 1f else 0.4f) {
        val track = box(r.left, r.center.y - 9 * u, 38 * u, 18 * u)
        val main = mix(if (on) Yellow else RedDim, Cyan, hover)
        val path = plate(track, 6 * u)
        ink.fill(path, (if (on) mix(Color(0xFF4A4506), Color(0xFF0B3038), hover) else Color(0xFF1C090D)).fade(0.95f))
        ink.stroke(path, main, 1.3f * u)
        val knob = box(if (on) track.right - 18 * u else track.left + 3 * u, track.top + 3 * u, 15 * u, 12 * u)
        ink.fill(plate(knob, if (on) 4 * u else 0f), main)
        ink.write(Rect(r.left + 48 * u, r.top, r.right + 6 * u, r.bottom), Side.Left, text, WardrobeView.SwitchFace, mix(if (on) Text else Muted, Cyan, hover))
        if (focus) ink.stroke(Rect(r.left - 6 * u, r.top, r.right + 4 * u, r.bottom), Text, 1.4f * u)
    }

    private fun shade(r: Rect, color: Color, from: Float, to: Float, vertical: Boolean = false) {
        val stops = listOf(color.fade(from), color.fade(to))
        ink.fill(r, if (vertical) Brush.verticalGradient(stops, r.top, r.bottom) else Brush.horizontalGradient(stops, r.left, r.right))
    }

    // ---- the stage

    private fun stage(front: Boolean) {
        val appear = easeOut((view.boot - 0.1f) / 0.8f)
        if (appear <= 0) return
        val h = view.height
        if (!front) ink.faded(appear) {
            // a dial behind the character
            val c = Offset(view.cx.x, h * 0.5f)
            val r = h * 0.365f * (0.9f + 0.1f * appear)
            val spin = view.time * 3f
            ink.ring(c, r, Red.fade(0.2f), u)
            ink.scope.drawCircle(
                Red.fade(0.22f), r - 26 * u, c, alpha = ink.alpha, style = Stroke(u, pathEffect = PathEffect.dashPathEffect(floatArrayOf(5 * u, 4 * u))),
            )
            val minor = Path()
            val major = Path()
            for (i in 0 until 120) {
                val a = (spin + i * 3) * TAU / 360
                val way = Offset(sin(a), -cos(a))
                val from = c + way * (r - 5 * u)
                val to = c + way * (r - (if (i % 10 == 0) 16 else 10) * u)
                (if (i % 10 == 0) major else minor).apply { moveTo(from.x, from.y); lineTo(to.x, to.y) }
            }
            ink.stroke(minor, Red.fade(0.24f), u)
            ink.stroke(major, Red.fade(0.62f), 1.6f * u)
            val outer = Rect(c, r + 12 * u)
            for (i in 0 until 3) ink.scope.drawArc(
                Red.fade(0.6f), spin * 2.2f - i * 120, -38f * appear, false, outer.topLeft, outer.size, alpha = ink.alpha, style = Stroke(2.2f * u),
            )
        }

        // the platform: rings lying on the floor, in the same space as the character
        val turn = view.time * 0.22f
        fun on(a: Float, radius: Float) = view.project(cos(a) * radius, 0f, sin(a) * radius)
        val yaw = view.yaw.x * TAU / 360
        fun isFront(a: Float) = -cos(a) * sin(yaw) + sin(a) * cos(yaw) > 0
        ink.faded(appear) {
            if (!front) {
                val middle = view.project(0f, 0f, 0f)
                val rx = 15.2f * view.zoomed.x
                val ry = rx * max(0.04f, abs(sin(view.pitch.x * TAU / 360)))
                ink.glow(Rect(middle.x - rx, middle.y - ry, middle.x + rx, middle.y + ry), Color(0xC8F0484A))
            }
            fun ring(radius: Float, color: Color, thick: Float, parts: Int, gap: Float, offset: Float) {
                val path = Path()
                val span = TAU / parts
                val steps = max(2, 96 / parts)
                for (part in 0 until parts) {
                    var pen = false
                    for (i in 0..steps) {
                        val a = offset + part * span + span * (1 - gap) * i / steps
                        if (isFront(a) != front) {
                            pen = false
                            continue
                        }
                        val at = on(a, radius)
                        if (pen) path.lineTo(at.x, at.y) else path.moveTo(at.x, at.y)
                        pen = true
                    }
                }
                ink.stroke(path, color.fade(0.22f), thick * 4 * u)
                ink.stroke(path, color, thick * u)
            }
            ring(12.2f, Red.fade(0.95f), 1.8f, 1, 0f, 0f)
            ring(13.6f, Red.fade(0.55f), 1.2f, 6, 0.3f, turn)
            ring(9.4f, Red.fade(0.35f), 1f, 24, 0.5f, -turn * 1.6f)
            val ticks = Path()
            for (i in 0 until 48) {
                val a = -turn + i * TAU / 48
                if (isFront(a) != front) continue
                val from = on(a, 14.6f)
                val to = on(a, if (i % 4 == 0) 16.2f else 15.3f)
                ticks.moveTo(from.x, from.y)
                ticks.lineTo(to.x, to.y)
            }
            ink.stroke(ticks, Red.fade(0.7f), 1.3f * u)
        }
    }

    /** The light that sweeps up the character when something is put on. */
    private fun scanLight() {
        val t = view.scan
        if (t > 1f || !view.animated) return
        val y = view.project(0f, -1f + 37f * t, 0f).y
        val half = 12.5f * view.zoomed.x
        val strength = sin(t * PI.toFloat()).coerceAtLeast(0f)
        val left = max(view.cx.x - half, if (view.place != null) geo.tabs[0].right else 0f)
        val right = min(view.cx.x + half, if (view.place != null) geo.panel.left - 6 * u else view.width)
        if (right <= left) return
        ink.faded(strength) {
            val band = Rect(left, y, right, y + 46 * u)
            ink.glow(Rect(left, y - 26 * u, right, y + 26 * u), Cyan.fade(0.42f))
            shade(band, Cyan, 0.16f, 0f, vertical = true)
            val mid = (left + right) / 2
            val clear = Cyan.fade(0f)
            ink.fill(Rect(left, y - u, mid, y + u), Brush.horizontalGradient(listOf(clear, Cyan), left, mid))
            ink.fill(Rect(mid, y - u, right, y + u), Brush.horizontalGradient(listOf(Cyan, clear), mid, right))
        }
    }

    // ---- home

    private class Anchor(val x: Float, val y: Float, val z: Float)

    /** Where a place's wire ends on the character. */
    private fun anchorOf(at: Place) = when (at) {
        Place.HEAD -> Anchor(-2.5f, 29.5f, 4f)
        Place.NEURAL -> Anchor(-4.1f, 26.6f, -1f)
        Place.ARMS -> Anchor(-6.5f, 15f, 2f)
        Place.LEGS -> Anchor(-2.2f, 5f, 2f)
        Place.BACK -> Anchor(4.2f, 21.5f, -2f)
        Place.TRAIL -> Anchor(4f, 15f, -2f)
        Place.CAPE -> Anchor(4f, 8.5f, -2f)
    }

    /** An id nobody here knows (from a newer launcher, say) is nothing worn. */
    private fun isFilled(at: Place) = if (at == Place.TRAIL) view.wearsTrailItem && view.settings.trail else view.itemOf(at, view.wornAt(at)) != null

    private fun heatOf(at: Place) = view.heat(Act.Open, at.ordinal)

    private fun wire(at: Place, amount: Float) {
        if (amount <= 0) return
        val i = at.ordinal
        val left = i < LEFT_PLACES
        val tile = geo.home[i]
        val hover = heatOf(at)
        val end = anchorOf(at).let { view.project(it.x, it.y, it.z) }
        val start = Offset(if (left) tile.right else tile.left, tile.center.y)
        // straight out of the tile, then at an angle to the body
        val dx = abs(end.x - start.x)
        val dy = abs(end.y - start.y)
        val straight = max(14 * u, dx - min(dy, dx * 0.62f))
        val elbow = Offset(start.x + if (left) straight else -straight, start.y)
        val l1 = (elbow - start).getDistance()
        val l2 = (end - elbow).getDistance()
        val total = l1 + l2
        fun along(t: Float): Offset {
            val d = t * total
            return if (d <= l1) start + (elbow - start) * (if (l1 > 0) d / l1 else 0f) else elbow + (end - elbow) * (if (l2 > 0) (d - l1) / l2 else 0f)
        }
        val drawn = buildList {
            add(start)
            if (amount * total > l1) add(elbow)
            add(along(amount))
        }
        val filled = isFilled(at)
        val color = mix(if (filled) Yellow else Red, Cyan, hover)
        // pointing at one place quiets the others
        val others = Place.entries.filter { it != at }.maxOf(::heatOf)
        ink.faded(1 - 0.72f * others * (1 - hover)) {
            ink.lines(drawn, Color(0x96080204), 4 * u)
            if (hover > 0) ink.lines(drawn, Cyan.fade(0.18f * hover), 6 * u)
            ink.lines(drawn, color.fade(0.62f + 0.38f * hover), 1.3f * u)
            ink.fill(box(start.x - if (left) 0f else 4 * u, start.y - 7 * u, 4 * u, 14 * u), color) // plug at the tile
            if (amount >= 1) {
                // a signal travelling down it
                val t = (view.time * (0.35f + 0.5f * hover) + i * 0.37f) % 1.8f
                if (view.animated && t < 1) {
                    val p = along(t)
                    ink.dot(p, 5 * u, color.fade(0.25f))
                    ink.dot(p, 1.9f * u, mix(color, Color.White, 0.5f))
                }
                // the socket
                val beat = if (view.animated) 0.5f + 0.5f * sin(view.time * 2.4f + i) else 0.5f
                ink.dot(end, 5.6f * u, Color(0xD7100407))
                ink.ring(end, 5.6f * u, color, 1.5f * u)
                ink.dot(end, 2.3f * u, color)
                ink.ring(end, (7 + 6 * beat) * u, color.fade(0.45f * (1 - beat) + 0.3f * hover), 1.1f * u)
            }
        }
    }

    /** Corners closing in on the part of the body a place is about. */
    private fun bracket(at: Place, amount: Float) {
        if (amount <= 0.01f) return
        val (low, high) = when (at) {
            Place.HEAD -> Anchor(-5f, 23.5f, -5f) to Anchor(5f, 34f, 5f)
            Place.NEURAL -> Anchor(-4.6f, 23.5f, -5f) to Anchor(4.6f, 32.5f, 0f)
            Place.ARMS -> Anchor(-9.5f, 11f, -2.5f) to Anchor(9.5f, 24.5f, 2.5f)
            Place.LEGS -> Anchor(-4.5f, -0.5f, -2.5f) to Anchor(4.5f, 12.5f, 2.5f)
            Place.CAPE -> Anchor(-5f, 7f, -5f) to Anchor(5f, 24.5f, -2f)
            else -> Anchor(-5f, 11.5f, -4f) to Anchor(5f, 25f, -1f)
        }
        val corners = (0 until 8).map {
            view.project(if (it and 1 != 0) high.x else low.x, if (it and 2 != 0) high.y else low.y, if (it and 4 != 0) high.z else low.z)
        }
        val r = Rect(corners.minOf { it.x }, corners.minOf { it.y }, corners.maxOf { it.x }, corners.maxOf { it.y }).grow((4 + 16 * (1 - amount)) * u)
        val arm = min(18 * u, min(r.width, r.height) / 3)
        fun corner(p: Offset, sx: Float, sy: Float) = ink.lines(listOf(p + Offset(sx * arm, 0f), p, p + Offset(0f, sy * arm)), Cyan.fade(amount), 2 * u)
        corner(r.topLeft, 1f, 1f)
        corner(r.topRight, -1f, 1f)
        corner(r.bottomLeft, 1f, -1f)
        corner(r.bottomRight, -1f, -1f)
    }

    private fun block(at: Place, hover: Float) {
        val i = at.ordinal
        val left = i < LEFT_PLACES
        val block = geo.block[i]
        val tile = geo.home[i]
        val on = if (at == Place.TRAIL) null else view.itemOf(at, view.wornAt(at))
        val s = view.settings
        val able = view.wearsTrailItem
        val filled = if (at == Place.TRAIL) able && s.trail else on != null

        // wide wings reach behind the words: keep those readable
        val dark = Color(0xFF0C0407)
        val top = block.top - 5 * u
        val fade = listOf(dark.fade(0f), dark.fade(0.72f), dark.fade(0.84f))
        val words = if (left) Rect(block.left, top, tile.left, tile.bottom) else Rect(tile.right, top, block.right, tile.bottom)
        ink.fill(words, Brush.horizontalGradient(if (left) fade else fade.reversed(), words.left, words.right))
        ink.fill(Rect(tile.left, top, tile.right, tile.top), dark.fade(0.84f))

        // heading with a rule running out to the edge
        val side = if (left) Side.Right else Side.Left
        val heading = Face(17f, 700, 2.2f)
        val title = view.page.name(at).uppercase()
        val titleW = ink.widthOf(title, heading)
        val titleRect = box(block.left, block.top - 2 * u, block.width, 20 * u)
        ink.write(titleRect, side, title, heading, mix(Red, Cyan, hover))
        val ruleY = titleRect.center.y + u
        val rule = mix(Line, Cyan, hover * 0.7f)
        val x0 = if (left) block.right - titleW - 12 * u else block.left + titleW + 12 * u
        val x1 = if (left) block.left else block.right
        ink.line(Offset(x0, ruleY), Offset(x1, ruleY), rule, 1.2f * u)
        ink.line(Offset(x1, ruleY), Offset(x1 + (if (left) 14 else -14) * u, ruleY), rule, 3 * u)

        val focus = view.focused(Act.Open, i)
        if (at == Place.TRAIL) {
            ink.faded(if (filled) 1f else 0.55f) { tile(tile, view.picture(at, "icon"), hover, filled, false, focus) }
        } else {
            tile(tile, on?.let { view.picture(at, it.id) }, hover, filled, on == null, focus)
            if (on == null) cross(tile.center, 9 * u, mix(Red, Cyan, hover), 2 * u)
        }

        // what is in it
        val gap = 14 * u
        val text = if (left) Rect(block.left, tile.top, tile.left - gap, tile.bottom) else Rect(tile.right + gap, tile.top, block.right, tile.bottom)
        val items = view.items[at].orEmpty()
        val name: String
        val note: String
        if (at == Place.TRAIL) {
            name = if (!filled) "Off" else if (s.surge) "Surge" else "Classic"
            note = if (!able) "Needs the Sandevistan" else if (s.trail && s.fastOnly) "Speed II sprints" else "When you sprint"
        } else {
            name = on?.name ?: "Empty"
            note = if (at == Place.NEURAL && on != null) "Key ${view.keyName(view.quickhack.key)}, ${view.quickhack.seconds} s" else on?.type ?: "${items.size} available"
        }
        ink.write(box(text.left, text.top + 7 * u, text.width, 28 * u), side, name, Face(23f, 700, 0.2f), mix(if (filled) Text else Muted, Cyan, hover))
        ink.write(box(text.left, text.top + 35 * u, text.width, 20 * u), side, note, Face(15f, 600, 0.2f), if (filled && note == "Cyberware") Yellow else Muted)
        if (at != Place.TRAIL && items.isNotEmpty()) {
            // one pip per item that fits here, the worn one lit
            val pip = min(7 * u, (text.width - 2 * u) / items.size - 2.4f * u)
            val pitch = pip + 2.4f * u
            val from = if (left) text.right - items.size * pitch + 2.4f * u else text.left
            if (pip > 1.5f * u) items.forEachIndexed { n, item ->
                val lit = item.id == on?.id
                ink.fill(box(from + n * pitch, text.top + 68 * u, pip, 5 * u), if (lit) mix(Yellow, Cyan, hover) else mix(RedDim, Cyan, hover * 0.5f))
            }
        }
    }

    private fun cross(c: Offset, arm: Float, color: Color, width: Float) {
        ink.line(c - Offset(arm, 0f), c + Offset(arm, 0f), color, width)
        ink.line(c - Offset(0f, arm), c + Offset(0f, arm), color, width)
    }

    private fun home(amount: Float) {
        for (at in Place.entries) bracket(at, if (view.place == null) heatOf(at) * smooth(view.boot * 2f - 1f) else 0f)
        for (at in Place.entries) wire(at, easeOut((view.boot - 0.55f - at.ordinal * 0.05f) / 0.55f) * smooth(amount * 1.6f - 0.6f))
        for (at in Place.entries) {
            val shown = easeOut((view.boot - 0.18f - at.ordinal * 0.06f) / 0.5f) * amount
            ink.faded(shown) { ink.moved((if (at.ordinal < LEFT_PLACES) -1 else 1) * 46 * u * (1 - shown), 0f) { block(at, heatOf(at)) } }
        }

        // how many places are filled
        val filled = Place.entries.count { it != Place.TRAIL && isFilled(it) }
        val bar = geo.bar
        ink.faded(easeOut((view.boot - 0.3f) / 0.6f) * amount) {
            val gap = 5 * u
            val places = Place.entries.size - 1 // all but the afterimages
            val seg = (bar.height - (places - 1) * gap) / places
            for (i in 0 until places) {
                val r = box(bar.left, bar.bottom - (i + 1) * seg - i * gap, bar.width, seg)
                if (i < filled) {
                    ink.fill(r.grow(3 * u, 2 * u), Yellow.fade(0.12f))
                    ink.fill(r, Yellow)
                } else {
                    ink.fill(r, Color(0xC81C090D))
                    ink.stroke(r, Line, 1.2f * u)
                }
            }
            ink.write(box(bar.left, bar.bottom + 6 * u, 60 * u, 26 * u), Side.Left, "$filled/$places", Face(20f, 700), if (filled > 0) Yellow else Muted)
        }
    }

    // ---- a place, open

    private fun panel(amount: Float) {
        val h = view.height
        val panel = geo.panel
        val at = view.lastPlace
        // the character goes dark behind the list
        val dark = Color(0xFF0D0407)
        val strength = 0.985f * smooth(amount)
        shade(Rect(panel.left - 70 * u, 0f, panel.left - 6 * u, h), dark, 0f, strength)
        ink.fill(Rect(panel.left - 6 * u, 0f, view.width, h), dark.fade(strength))

        ink.faded(smooth(amount)) {
            ink.moved((1 - easeOut(amount)) * 90 * u, 0f) {
                ink.write(box(panel.left, panel.top - 12 * u, panel.width, 48 * u), Side.Left, view.page.name(at).uppercase(), Face(42f, 700, 1.5f), Red)
                val small = Face(17f, 600, 0.2f)
                ink.write(box(panel.left + u, panel.top + 34 * u, panel.width - 120 * u, 22 * u), Side.Left, view.page.caption(at), small, Muted)
                if (at != Place.TRAIL) ink.write(
                    box(panel.right - 134 * u, panel.top + 34 * u, 120 * u, 22 * u), Side.Right, view.items[at].orEmpty().size.let { if (it == 1) "1 item" else "$it items" }, small, Muted,
                )
                val ruleY = panel.top + 63 * u
                ink.line(Offset(panel.left, ruleY), Offset(panel.right, ruleY), RedDim, 1.2f * u)
                ink.line(Offset(panel.left, ruleY), Offset(panel.left + 54 * u, ruleY), Red, 3 * u)
                if (at == Place.TRAIL) trailPanel()
                else {
                    items(amount)
                    if (at == Place.NEURAL) quickhacks()
                    details()
                }
            }
        }

        // the other places
        shade(Rect(0f, 0f, geo.tabs[0].right + 46 * u, h), Color(0xFF0B0407), 0.8f * smooth(amount), 0f)
        ink.faded(smooth(amount)) { ink.moved(-(1 - easeOut(amount)) * 60 * u, 0f) { for (to in Place.entries) tab(to) } }
    }

    private fun tab(at: Place) {
        val r = geo.tabs[at.ordinal]
        val open = at == view.lastPlace
        val hover = if (open) 0f else heatOf(at)
        val path = plate(r, 9 * u)
        val near = if (open) Color(0xF055161B) else mix(Color(0xE1240B10), Color(0xEB0B3038), hover)
        ink.fill(path, Brush.horizontalGradient(listOf(near, Color(0xE114070B)), r.left, r.right))
        ink.stroke(path, if (open) Red else mix(Line, Cyan, hover), (if (open) 1.6f else 1.2f) * u)
        if (open) ink.fill(box(r.left - 5 * u, r.top, 3 * u, r.height), Red)
        val icon = if (at == Place.TRAIL) view.picture(at, "icon") else view.itemOf(at, view.wornAt(at))?.let { view.picture(at, it.id) }
        if (icon != null) {
            val dim = at == Place.TRAIL && !(view.wearsTrailItem && view.settings.trail)
            ink.picture(icon, Rect(r.center, r.height / 2 - 5 * u), if (dim) 0.5f else 1f)
        } else {
            ink.write(r.grow(-4 * u, 0f), Side.Middle, view.page.name(at).uppercase(), Face(14f, 700, 0.8f), mix(Muted, Cyan, hover))
        }
        if (view.focused(Act.Open, at.ordinal)) ink.stroke(plate(r.grow(4 * u), 11 * u), Text, 1.4f * u)
    }

    private fun items(amount: Float) {
        val at = view.lastPlace
        val list = view.items[at].orEmpty()
        val on = view.wornAt(at)
        val grid = geo.grid
        ink.clipped(Rect(grid.left - 6 * u, grid.top - 6 * u, grid.right + 6 * u, grid.bottom + 4 * u)) {
            for (i in 0 until view.cellCount) {
                val r = view.cell(i)
                if (r.bottom < grid.top - 10 * u || r.top > grid.bottom + 10 * u) continue
                val shown = easeOut(view.swap * 2.2f - i % geo.columns * 0.1f - i / geo.columns * 0.14f)
                ink.faded(shown) {
                    ink.moved(0f, 16 * u * (1 - shown)) {
                        val item = list.getOrNull(i - 1)
                        val id = item?.id.orEmpty()
                        val hover = if (view.place == null) 0f else view.heat(Act.Wear, 0, id)
                        val worn = on == id
                        tile(r, null, hover, worn, item == null, view.focused(Act.Wear, 0, id))
                        val picture = box(r.left, r.top + 2 * u, r.width, r.height - 24 * u)
                        if (item != null) {
                            view.picture(at, item.id)?.let {
                                ink.grown(1 + 0.08f * hover, picture.center) { ink.picture(it, Rect(picture.center, min(picture.width, picture.height + 8 * u) / 2 - 11 * u)) }
                            }
                            if (item.own && !worn) ink.fill(box(r.right - 11 * u, r.top + 5 * u, 6 * u, 6 * u), mix(Red, Cyan, hover))
                        } else {
                            val c = picture.center
                            val color = mix(if (worn) Yellow else Red, Cyan, hover)
                            ink.ring(c, 14 * u, color, 2.2f * u)
                            ink.line(c + Offset(-10 * u, 10 * u), c + Offset(10 * u, -10 * u), color, 2.2f * u)
                        }
                        ink.write(
                            box(r.left + 7 * u, r.bottom - 25 * u, r.width - 20 * u, 20 * u), Side.Left, item?.name ?: "Nothing", Face(15f, 600),
                            mix(if (worn) Yellow else Text, Cyan, hover),
                        )
                    }
                }
            }
        }
        if (view.maxScroll > 0) {
            val track = grid.height
            val thumb = max(24 * u, track * track / geo.contentH)
            ink.fill(box(grid.right + 9 * u, grid.top, 3 * u, track), Line)
            ink.fill(box(grid.right + 8 * u, grid.top + (track - thumb) * view.scroll / view.maxScroll, 5 * u, thumb), if (view.draggingBar) Cyan else Red)
            // there is more below
            if (view.scroll < view.maxScroll - 2)
                shade(Rect(grid.left - 6 * u, grid.bottom - 26 * u, grid.right + 6 * u, grid.bottom + 4 * u), Color(0xFF0D0407), 0f, 0.85f * smooth(amount), vertical = true)
        }
    }

    private fun details() {
        val r = geo.details
        val at = view.lastPlace
        val pointed = view.hovered?.takeIf { it.act == Act.Wear }
        val item = if (pointed?.id?.isEmpty() == true) null else view.shownItem
        val worn = item != null && item.id == view.wornAt(at)
        val path = plate(r, 14 * u)
        ink.fill(path, Brush.horizontalGradient(listOf(Color(0xEB2A0C11), Color(0xEB12060A)), r.left, r.right))
        ink.stroke(path, if (worn) mix(Line, Yellow, 0.45f) else if (item != null) mix(Line, Cyan, 0.45f) else Line, 1.2f * u)
        ink.fill(box(r.left, r.top, 3 * u, r.height), if (worn) Yellow else if (item != null) Cyan else RedDim)

        val inner = Rect(r.left + 18 * u, r.top + 12 * u, r.right - 18 * u, r.bottom - 14 * u)
        if (item == null) {
            ink.write(box(inner.left, inner.top, inner.width, 30 * u), Side.Left, "Nothing equipped", Face(25f, 700), Muted)
            ink.wrap(Offset(inner.left, inner.top + 34 * u), inner.width, "Point at something to try it on.", Face(17f, 500), Muted, 2)
            return
        }
        val big = Face(27f, 700, 0.2f)
        val nameW = min(ink.widthOf(item.name, big), inner.width * 0.6f)
        ink.write(box(inner.left, inner.top - 2 * u, nameW, 32 * u), Side.Left, item.name, big, Text)
        val small = Face(14f, 700, 0.9f)
        fun chip(x: Float, y: Float, text: String, color: Color, solid: Boolean): Float {
            val c = box(x, y, ink.widthOf(text, small) + 14 * u, 20 * u)
            val shape = plate(c, 5 * u)
            if (solid) ink.fill(shape, color)
            ink.stroke(shape, color, 1.1f * u)
            ink.write(c, Side.Middle, text, small, if (solid) InkBlack else color)
            return c.width + 7 * u
        }
        val cyber = item.type == "Cyberware"
        chip(inner.left + nameW + 12 * u, inner.top + 5 * u, item.type.uppercase(), if (cyber) Yellow else Red, cyber)
        ink.wrap(Offset(inner.left, inner.top + 33 * u), inner.width, item.about, Face(17f, 500), Color(0xFFE3C4BE), 2)

        var x = inner.left
        for (trait in item.traits) {
            val text = trait.uppercase()
            if (x + ink.widthOf(text, small) + 14 * u > r.right - 146 * u) break
            x += chip(x, inner.bottom - 22 * u, text, Color(0xFFC88D86), false)
        }
        val unequip = view.hots.firstOrNull { it.act == Act.Unequip }
        if (worn && pointed == null && unequip != null) button(unequip.rect, "UNEQUIP", view.heat(Act.Unequip), false, view.focused(Act.Unequip))
        else ink.write(
            box(r.right - 180 * u, r.bottom - 48 * u, 162 * u, 32 * u), Side.Right,
            if (worn) "EQUIPPED" else if (view.keys) "ENTER TO EQUIP" else "CLICK TO EQUIP", Face(16f, 700, 1f), if (worn) Yellow else Cyan,
        )
    }

    private fun trailPanel() {
        val s = view.settings
        if (!view.wearsTrailItem) {
            val r = geo.trailWear
            val path = plate(r, 12 * u)
            ink.fill(path, Color(0xD7332C07))
            ink.stroke(path, Yellow, 1.3f * u)
            ink.fill(box(r.left, r.top, 4 * u, r.height), Yellow)
            val button = box(r.right - 112 * u, r.top + 13 * u, 96 * u, r.height - 26 * u)
            ink.write(Rect(r.left + 20 * u, r.top, button.left - 10 * u, r.bottom), Side.Left, "Only the Sandevistan leaves afterimages", Face(18f, 600, 0.2f), Text)
            button(button, "EQUIP", view.heat(Act.WearTrailItem), true, view.focused(Act.WearTrailItem))
        }
        switch(geo.trailOn, "Leave afterimages when sprinting", s.trail, view.heat(Act.TrailOn), true, view.focused(Act.TrailOn))
        ink.faded(if (s.trail) 1f else 0.4f) {
            ink.write(box(geo.trailClassic.left, geo.trailClassic.top - 25 * u, 200 * u, 20 * u), Side.Left, "STYLE", Face(15f, 700, 2f), Red)
            card(geo.trailClassic, Act.TrailClassic, "classic", "Classic", "Short and light", !s.surge)
            card(geo.trailSurge, Act.TrailSurge, "surge", "Surge", "Long, dense and bright", s.surge)
        }
        switch(geo.trailFast, "Only when sprinting fast (Speed II)", s.fastOnly, view.heat(Act.TrailFast), s.trail, view.focused(Act.TrailFast))
    }

    private fun quickhacks() {
        val q = view.quickhack
        ink.write(geo.hacks, Side.Left, "QUICKHACKS", Face(15f, 700, 2f), Red)
        val ruleX = geo.hacks.left + ink.widthOf("QUICKHACKS", Face(15f, 700, 2f)) + 12 * u
        ink.line(Offset(ruleX, geo.hacks.center.y + u), Offset(geo.hacks.right, geo.hacks.center.y + u), Line, 1.2f * u)
        val label = Face(17f, 600, 0.3f)
        ink.write(Rect(geo.hackKey.left, geo.hackKey.top, geo.hackKeyButton.left - 10 * u, geo.hackKey.bottom), Side.Left, "Quickhack key", label, Text)

        // the key: a cap that lights up while it waits for a new one
        val r = geo.hackKeyButton
        val hover = view.heat(Act.HackKey)
        val wait = view.listening
        val beat = if (view.animated) 0.5f + 0.5f * sin(view.time * 5f) else 1f
        val main = if (wait) Cyan else mix(Yellow, Cyan, hover)
        val path = plate(r, 8 * u)
        if (wait) for (i in 3 downTo 1) ink.stroke(path, Cyan.fade(0.10f * beat), i * 3 * u)
        ink.fill(path, (if (wait) Color(0xFF0B3038) else mix(Color(0xFF2A2008), Color(0xFF0B3038), hover)).fade(0.95f))
        ink.stroke(path, main, 1.3f * u)
        ink.write(
            r.grow(-8 * u, 0f), Side.Middle, if (wait) "PRESS A KEY" else view.keyName(q.key).uppercase(), Face(17f, 700, 0.8f),
            if (wait) Cyan.fade(0.55f + 0.45f * beat) else mix(Yellow, Cyan, hover),
        )
        if (view.focused(Act.HackKey)) ink.stroke(plate(r.grow(4 * u), 10 * u), Text, 1.4f * u)

        // how long
        val first = geo.hackTimes.first()
        ink.write(Rect(geo.panel.left, first.top, first.left - 10 * u, first.bottom), Side.Left, "Blackout, seconds", label, Text)
        geo.hackTimes.forEachIndexed { i, c ->
            val on = view.hackTimes[i] == q.seconds
            val warm = view.heat(Act.HackTime, i)
            val shape = plate(c, 7 * u)
            ink.fill(shape, if (on) mix(Yellow, Cyan, warm) else mix(Color(0xFF240C11), Color(0xFF0B3038), warm).fade(0.95f))
            ink.stroke(shape, if (on) mix(Yellow, Cyan, warm) else mix(RedDim, Cyan, warm), 1.2f * u)
            ink.write(c, Side.Middle, view.hackTimes[i].toString(), Face(17f, 700), if (on) InkBlack else mix(Text, Cyan, warm))
            if (view.focused(Act.HackTime, i)) ink.stroke(plate(c.grow(4 * u), 9 * u), Text, 1.4f * u)
        }
        switch(geo.hackReadout, "Quickhack HUD", q.readout, view.heat(Act.HackReadout), true, view.focused(Act.HackReadout))
        switch(geo.hackSound, "Quickhack sound", q.sound, view.heat(Act.HackSound), true, view.focused(Act.HackSound))
        switch(geo.hackAllow, "Others can quickhack you", q.allow, view.heat(Act.HackAllow), true, view.focused(Act.HackAllow))
    }

    /** An implant can't be seen, so its page shows where it sits: contacts under the skull and leads down the spine. */
    private fun implant(amount: Float) {
        if (amount <= 0.01f) return
        val trying = view.hovered?.takeIf { it.act == Act.Wear }
        val on = trying?.id ?: view.wornAt(Place.NEURAL)
        val filled = view.itemOf(Place.NEURAL, on) != null
        val color = if (!filled) RedDim else if (trying != null && on != view.wornAt(Place.NEURAL)) Cyan else Yellow
        ink.faded(amount * if (filled) 1f else 0.55f) {
            fun at(x: Float, y: Float, z: Float) = view.project(x, y, z)
            val c = at(0f, 26f, -4.3f)
            val k = view.zoomed.x
            if (filled) ink.glow(Rect(c, 5.5f * k), color.fade(0.34f))
            LEADS.forEachIndexed { i, lead ->
                for (side in if (lead.size > 0 && lead[0] == 0f) ONE_SIDE else BOTH_SIDES) {
                    val points = (lead.indices step 3).map { at(lead[it] * side, lead[it + 1], lead[it + 2]) }
                    ink.lines(points, Color(0x96080204), 4 * u)
                    ink.lines(points, color.fade(0.85f), 1.5f * u)
                    ink.dot(points.last(), 2.6f * u, color)
                    if (!filled || !view.animated) continue
                    // signals running out along the leads
                    val t = (view.time * 0.55f + i * 0.21f) % 1.4f
                    if (t >= 1f) continue
                    val step = t * (points.size - 1)
                    val from = step.toInt().coerceAtMost(points.size - 2)
                    val p = points[from] + (points[from + 1] - points[from]) * (step - from)
                    ink.dot(p, 4.5f * u, color.fade(0.3f))
                    ink.dot(p, 1.8f * u, mix(color, Color.White, 0.6f))
                }
            }
            val beat = if (view.animated) (view.time * 0.8f) % 1f else 0.4f
            ink.dot(c, 1.15f * k, Color(0xE6100407))
            ink.ring(c, 1.15f * k, color, 1.8f * u)
            ink.ring(c, 0.62f * k, color.fade(0.8f), 1.3f * u)
            ink.dot(c, 0.3f * k, color)
            if (filled) ink.ring(c, (1.15f + 1.9f * beat) * k, color.fade(0.55f * (1 - beat)), 1.2f * u)
        }
    }

    private fun card(r: Rect, act: Act, picture: String, name: String, note: String, on: Boolean) {
        val hover = if (view.settings.trail) view.heat(act) else 0f
        tile(r, null, hover, on, false, view.focused(act))
        view.picture(Place.TRAIL, picture)?.let {
            val area = Rect(r.left + 2 * u, r.top + 2 * u, r.right - 2 * u, r.bottom - 42 * u)
            val fit = min(area.width / it.width, area.height / it.height)
            val w = it.width * fit
            val h = it.height * fit
            ink.picture(it, box(area.center.x - w / 2, area.center.y - h / 2, w, h))
        }
        ink.write(box(r.left + 12 * u, r.bottom - 46 * u, r.width - 24 * u, 24 * u), Side.Left, name, Face(20f, 700), mix(if (on) Yellow else Text, Cyan, hover))
        ink.write(box(r.left + 12 * u, r.bottom - 25 * u, r.width - 34 * u, 18 * u), Side.Left, note, Face(14f, 600), Muted)
    }

    // ---- around the edges

    private fun edges(amount: Float) = ink.faded(smooth(amount)) {
        val w = view.width
        val h = view.height
        val margin = 36 * u
        val dark = Color(0xFF080305)
        shade(Rect(0f, 0f, w, 78 * u), dark, 0.82f, 0f, vertical = true)
        val open = smooth(view.open)
        ink.faded(1 - open) {
            ink.write(box(margin, 14 * u, w * 0.5f, 44 * u), Side.Left, "COSMETICS", Face(38f, 700, 3f), Red)
            ink.write(
                box(margin + u, 56 * u, w - 2 * margin - 160 * u, 22 * u), Side.Left, "What you wear in game. Everyone with BRTHRHD Cosmetics sees it.",
                Face(17f, 600, 0.2f), Muted,
            )
        }
        ink.faded(open) {
            val hover = view.heat(Act.Home)
            val r = geo.back
            button(r, "", hover, false, view.focused(Act.Home))
            val c = Offset(r.left + 20 * u, r.center.y)
            val color = mix(Text, Cyan, hover)
            ink.lines(listOf(c + Offset(4 * u, -6 * u), c + Offset(-3 * u, 0f), c + Offset(4 * u, 6 * u)), color, 2.2f * u)
            ink.write(Rect(r.left + 30 * u, r.top, r.right - 6 * u, r.bottom), Side.Middle, "BACK", Face(16f, 700, 0.8f), color)
        }
        button(geo.leave, "ALL MODS", view.heat(Act.Leave), false, view.focused(Act.Leave))

        shade(Rect(0f, h - 86 * u, w, h - 43 * u), dark, 0f, 0.8f, vertical = true)
        shade(Rect(0f, h - 43 * u, w, h), dark, 0.8f, 0.92f, vertical = true)
        ink.line(Offset(margin, h - 57 * u), Offset(w - margin, h - 57 * u), Line, 1.2f * u)
        switch(geo.showOthers, "Show other players", view.settings.showOthers, view.heat(Act.ShowOthers), true, view.focused(Act.ShowOthers))
        view.statuses.forEachIndexed { i, status ->
            val r = geo.status.getOrNull(i) ?: return@forEachIndexed
            val color = when (status.level) {
                1 -> Green
                2 -> Yellow
                3 -> Red
                else -> RedDim
            }
            val c = Offset(r.left + 7 * u, r.center.y)
            ink.dot(c, 7 * u, color.fade(0.25f))
            ink.dot(c, 3.6f * u, color)
            ink.write(Rect(r.left + 20 * u, r.top, r.right + 6 * u, r.bottom), Side.Left, status.title, WardrobeView.StatusFace, mix(Muted, Cyan, view.heat(Act.Status, i)))
            if (view.focused(Act.Status, i)) ink.stroke(Rect(r.left - 6 * u, r.top, r.right + 4 * u, r.bottom), Text, 1.4f * u)
        }
    }

    private fun tip() {
        val hot = view.hovered?.takeIf { it.tip.isNotEmpty() } ?: return
        val quick = hot.act == Act.Open
        ink.faded(smooth((view.hoverTime - if (quick) 0.05f else 0.3f) / 0.14f)) {
            val face = Face(16f, 600, 0.1f)
            val size = ink.layout(hot.tip, face, 320 * u, 8).size
            val lineEnd = (0 until ink.layout(hot.tip, face, 320 * u, 8).lineCount).maxOf { ink.layout(hot.tip, face, 320 * u, 8).getLineRight(it) }
            val w = lineEnd + 26 * u
            val h = size.height + 16 * u
            val r = hot.rect
            val at = when {
                quick -> Offset(r.right + 10 * u, r.center.y - h / 2)
                r.center.y > view.height / 2 -> Offset(r.left, r.top - h - 10 * u)
                else -> Offset(r.left, r.bottom + 10 * u)
            }
            val b = box(at.x.coerceIn(12 * u, max(12 * u, view.width - 12 * u - w)), at.y, w, h)
            val path = plate(b, 9 * u)
            ink.fill(path, Color(0xF608161B))
            ink.stroke(path, Cyan, 1.2f * u)
            ink.wrap(Offset(b.left + 13 * u, b.top + 8 * u), 320 * u, hot.tip, face, Color(0xFFD6FBFF))
        }
    }

    companion object {
        private val ONE_SIDE = floatArrayOf(1f)
        private val BOTH_SIDES = floatArrayOf(1f, -1f)

        /** The implant's leads as x y z along the back of the head and body; those off the middle are on both sides. */
        private val LEADS = listOf(
            floatArrayOf(0f, 27.1f, -4.3f, 0f, 30.6f, -4.3f),
            floatArrayOf(0f, 24.9f, -4.3f, 0f, 24f, -2.4f, 0f, 15.5f, -2.4f),
            floatArrayOf(0.8f, 26.8f, -4.3f, 1.9f, 27.9f, -4.3f, 1.9f, 29.6f, -4.3f),
            floatArrayOf(1.1f, 26f, -4.3f, 3.2f, 26f, -4.3f, 4.3f, 26.8f, -3.4f, 4.3f, 27.6f, -1.2f),
            floatArrayOf(0.8f, 25.2f, -4.3f, 1.5f, 24.4f, -4.3f, 1.5f, 23.4f, -2.4f, 2.6f, 22.2f, -2.4f, 2.6f, 19.5f, -2.4f),
        )

        /** The gradient, measuring grid, darker corners and film grain (which keeps the dark gradients from banding). */
        fun bake(w: Int, h: Int, u: Float): Backdrop {
            val step = 38 * u
            val vertical = lines(w, step)
            val horizontal = lines(h, step)
            val main = step * 4
            val arm = 3.5f * u
            val far = hypot(w.toFloat(), h.toFloat()) / 2
            val random = Random(77)
            val grain = FloatArray(128 * 128) { (random.nextInt(9) * if (random.nextBoolean()) 1 else -1) * 0.5f }
            val px = ByteArray(w * h * 4)
            for (y in 0 until h) {
                val t = y / h.toFloat()
                val a = if (t < 0.55f) t / 0.55f else (t - 0.55f) / 0.45f
                val r0 = if (t < 0.55f) 16 + 11 * a else 27 - 17 * a
                val g0 = if (t < 0.55f) 5 + 2 * a else 7 - 3 * a
                val b0 = if (t < 0.55f) 9 + 3 * a else 12 - 5 * a
                val crossY = near(y, h, main)
                for (x in 0 until w) {
                    var lineA = if (vertical[x] || horizontal[y]) 0.043f else 0f
                    val crossX = near(x, w, main)
                    if ((crossX <= arm && crossY < 0.51f) || (crossY <= arm && crossX < 0.51f)) lineA = 0.17f
                    val out = ((hypot(x - w / 2f, y - h / 2f) / far - 0.45f) / 0.55f).coerceIn(0f, 1f) * 0.65f
                    val n = grain[(y and 127) * 128 + (x and 127)]
                    val o = (y * w + x) * 4
                    px[o] = channel((r0 + (255 - r0) * lineA) * (1 - out) + n)
                    px[o + 1] = channel((g0 + (86 - g0) * lineA) * (1 - out) + n)
                    px[o + 2] = channel((b0 + (79 - b0) * lineA) * (1 - out) + n)
                    px[o + 3] = -1
                }
            }
            // every third line a touch darker, one pixel wide and stretched
            val every = max(3, (h / 300f).roundToInt())
            val dark = ByteArray(h * 4)
            for (y in 0 until h step every) for (k in 0 until max(1, every / 3)) if (y + k < h) dark[(y + k) * 4 + 3] = 26
            return Backdrop(w, h, PolyImageBitmap(PolyBitmap(w, h, px)), PolyImageBitmap(PolyBitmap(1, h, dark)))
        }

        private fun channel(v: Float) = v.roundToInt().coerceIn(0, 255).toByte()

        /** How far a pixel is from the closest of the lines [step] apart, one of which runs through the middle. */
        private fun near(at: Int, size: Int, step: Float): Float {
            val d = abs(at + 0.5f - size / 2f) % step
            return min(d, step - d)
        }

        private fun lines(size: Int, step: Float) = BooleanArray(size) { near(it, size, step) < 0.51f }
    }
}
