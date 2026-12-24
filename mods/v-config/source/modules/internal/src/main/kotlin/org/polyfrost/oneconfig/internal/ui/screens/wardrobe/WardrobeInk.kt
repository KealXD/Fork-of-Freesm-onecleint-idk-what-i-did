package org.polyfrost.oneconfig.internal.ui.screens.wardrobe

import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Rect
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.ColorFilter
import androidx.compose.ui.graphics.FilterQuality
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.StrokeJoin
import androidx.compose.ui.graphics.drawscope.DrawScope
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.drawscope.clipRect
import androidx.compose.ui.graphics.drawscope.scale
import androidx.compose.ui.graphics.drawscope.translate
import androidx.compose.ui.graphics.lerp
import androidx.compose.ui.text.TextLayoutResult
import androidx.compose.ui.text.TextMeasurer
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.drawText
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Constraints
import androidx.compose.ui.unit.Density
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.IntSize
import androidx.compose.ui.unit.TextUnit
import androidx.compose.ui.unit.TextUnitType
import org.polyfrost.compose.backend.PolyImageBitmap
import org.polyfrost.compose.render.PolyBitmap
import kotlin.math.ceil
import kotlin.math.exp
import kotlin.math.hypot
import kotlin.math.max
import kotlin.math.min
import kotlin.math.roundToInt

internal val Red = Color(0xFFFF4D45)
internal val RedDim = Color(0xFF8C2F31)
internal val Line = Color(0xFF551F24)
internal val Cyan = Color(0xFF5EF6FF)
internal val Yellow = Color(0xFFFCEE0A)
internal val Text = Color(0xFFF6E4DF)
internal val Muted = Color(0xFFB98681)
internal val InkBlack = Color(0xFF120609)
internal val Green = Color(0xFF59F0A8)

internal fun mix(a: Color, b: Color, t: Float): Color = if (t <= 0f) a else if (t >= 1f) b else lerp(a, b, t)

internal fun Color.fade(a: Float): Color = copy(alpha = (alpha * a).coerceIn(0f, 1f))

internal fun smooth(t: Float): Float = t.coerceIn(0f, 1f).let { it * it * (3 - 2 * it) }

/** Fast out of the gate, soft landing. */
internal fun easeOut(t: Float): Float = (1 - t.coerceIn(0f, 1f)).let { 1 - it * it * it }

internal fun Rect.grow(x: Float, y: Float = x): Rect = Rect(left - x, top - y, right + x, bottom + y)

internal fun box(x: Float, y: Float, w: Float, h: Float): Rect = Rect(x, y, x + w, y + h)

/** A panel with its bottom right corner cut off. */
internal fun plate(r: Rect, cut: Float): Path = Path().apply {
    moveTo(r.left, r.top)
    lineTo(r.right, r.top)
    lineTo(r.right, r.bottom - cut)
    lineTo(r.right - cut, r.bottom)
    lineTo(r.left, r.bottom)
    close()
}

/** A value that follows its target like a critically damped spring, solved exactly so any frame rate looks the same. */
internal class Spring {
    var x = 0f
    var v = 0f

    fun step(target: Float, dt: Float, speed: Float) {
        val d = x - target
        val e = exp(-speed * dt)
        val c = v + speed * d
        x = target + (d + c * dt) * e
        v = (v - speed * c * dt) * e
    }

    fun jump(target: Float) {
        x = target
        v = 0f
    }
}

/** A picture and smaller copies of it, so it can be drawn well below its own size without shimmering. */
internal class Picture(private val full: PolyBitmap) {
    val width: Int get() = full.width
    val height: Int get() = full.height

    private val sizes = HashMap<Int, PolyImageBitmap>()

    /** Resampled once per size by averaging, with alpha weighted colours. */
    fun at(px: Int): PolyImageBitmap {
        if (px >= full.width) return sizes.getOrPut(full.width) { PolyImageBitmap(full) }
        if (sizes.size > 12) sizes.clear()
        return sizes.getOrPut(px) {
            val w = max(1, px)
            val h = max(1, (px.toLong() * full.height / full.width).toInt())
            val src = full.pixels
            val out = ByteArray(w * h * 4)
            for (y in 0 until h) for (x in 0 until w) {
                val x0 = x.toFloat() * full.width / w
                val x1 = (x + 1f) * full.width / w
                val y0 = y.toFloat() * full.height / h
                val y1 = (y + 1f) * full.height / h
                var r = 0f; var g = 0f; var b = 0f; var a = 0f; var area = 0f
                for (sy in y0.toInt() until min(full.height, ceil(y1).toInt())) {
                    val wy = min(y1, sy + 1f) - max(y0, sy.toFloat())
                    for (sx in x0.toInt() until min(full.width, ceil(x1).toInt())) {
                        val share = wy * (min(x1, sx + 1f) - max(x0, sx.toFloat()))
                        val i = (sy * full.width + sx) * 4
                        val pa = (src[i + 3].toInt() and 255) * share
                        r += (src[i].toInt() and 255) * pa
                        g += (src[i + 1].toInt() and 255) * pa
                        b += (src[i + 2].toInt() and 255) * pa
                        a += pa
                        area += share
                    }
                }
                val o = (y * w + x) * 4
                if (a > 0f) {
                    out[o] = (r / a).roundToInt().toByte()
                    out[o + 1] = (g / a).roundToInt().toByte()
                    out[o + 2] = (b / a).roundToInt().toByte()
                    out[o + 3] = (a / area).roundToInt().coerceAtMost(255).toByte()
                }
            }
            PolyImageBitmap(PolyBitmap(w, h, out))
        }
    }
}

/** A soft round light at full strength, white: tinted and faded when drawn. */
internal val glowSprite: PolyImageBitmap by lazy {
    val n = 256
    val px = ByteArray(n * n * 4) { -1 }
    for (y in 0 until n) for (x in 0 until n) {
        val t = (1f - hypot(x + .5f - n / 2f, y + .5f - n / 2f) / (n / 2f)).coerceIn(0f, 1f)
        px[(y * n + x) * 4 + 3] = (t * t * (3 - 2 * t) * 255f).roundToInt().toByte()
    }
    PolyImageBitmap(PolyBitmap(n, n, px))
}

internal enum class Side { Left, Middle, Right }

internal class Face(val size: Float, val weight: Int, val spacing: Float = 0f)

/** Drawing with an opacity that nests, and one line labels that shrink a little before they get cut short. */
internal class WardrobeInk(private val measurer: TextMeasurer, private val family: FontFamily) {
    lateinit var scope: DrawScope
    var alpha = 1f
    var u = 1f

    private data class TextKey(val text: String, val size: Float, val weight: Int, val spacing: Float, val width: Int, val lines: Int)

    private val layouts = object : LinkedHashMap<TextKey, TextLayoutResult>(128, .75f, true) {
        override fun removeEldestEntry(eldest: MutableMap.MutableEntry<TextKey, TextLayoutResult>) = size > 400
    }

    inline fun faded(by: Float, block: () -> Unit) {
        val before = alpha
        alpha *= by.coerceIn(0f, 1f)
        if (alpha > 0.002f) block()
        alpha = before
    }

    inline fun moved(x: Float, y: Float, crossinline block: () -> Unit) = scope.translate(x, y) { block() }

    inline fun grown(by: Float, around: Offset, crossinline block: () -> Unit) = scope.scale(by, by, around) { block() }

    inline fun clipped(r: Rect, crossinline block: () -> Unit) = scope.clipRect(r.left, r.top, r.right, r.bottom) { block() }

    fun fill(r: Rect, color: Color) = scope.drawRect(color, r.topLeft, r.size, alpha = alpha)

    fun fill(r: Rect, brush: Brush) = scope.drawRect(brush, r.topLeft, r.size, alpha = alpha)

    fun fill(path: Path, color: Color) = scope.drawPath(path, color, alpha = alpha)

    fun fill(path: Path, brush: Brush) = scope.drawPath(path, brush, alpha = alpha)

    fun stroke(path: Path, color: Color, width: Float, cap: StrokeCap = StrokeCap.Butt) =
        scope.drawPath(path, color, alpha = alpha, style = Stroke(width, cap = cap, join = StrokeJoin.Miter))

    fun stroke(r: Rect, color: Color, width: Float) = scope.drawRect(color, r.topLeft, r.size, alpha = alpha, style = Stroke(width))

    fun line(a: Offset, b: Offset, color: Color, width: Float, cap: StrokeCap = StrokeCap.Butt) =
        scope.drawLine(color, a, b, width, cap, alpha = alpha)

    fun lines(points: List<Offset>, color: Color, width: Float) {
        val path = Path()
        points.forEachIndexed { i, p -> if (i == 0) path.moveTo(p.x, p.y) else path.lineTo(p.x, p.y) }
        stroke(path, color, width)
    }

    fun dot(c: Offset, radius: Float, color: Color) = scope.drawCircle(color, radius, c, alpha = alpha)

    fun ring(c: Offset, radius: Float, color: Color, width: Float) = scope.drawCircle(color, radius, c, alpha = alpha, style = Stroke(width))

    fun glow(r: Rect, color: Color) = scope.drawImage(
        glowSprite, dstOffset = IntOffset(r.left.roundToInt(), r.top.roundToInt()), dstSize = IntSize(r.width.roundToInt(), r.height.roundToInt()),
        alpha = alpha, colorFilter = ColorFilter.tint(color),
    )

    fun picture(p: Picture, r: Rect, strength: Float = 1f) {
        val w = max(1, r.width.roundToInt())
        val h = max(1, r.height.roundToInt())
        scope.drawImage(
            p.at(w), dstOffset = IntOffset(r.left.roundToInt(), r.top.roundToInt()), dstSize = IntSize(w, h),
            alpha = alpha * strength, filterQuality = FilterQuality.Low,
        )
    }

    fun layout(text: String, face: Face, width: Float = Float.MAX_VALUE, lines: Int = 1, size: Float = face.size * u): TextLayoutResult {
        val limit = if (width >= 100_000f) Constraints.Infinity else max(1, ceil(width).toInt())
        return layouts.getOrPut(TextKey(text, size, face.weight, face.spacing * u, limit, lines)) {
            measurer.measure(
                text,
                TextStyle(
                    fontFamily = family, fontWeight = FontWeight(face.weight), fontSize = TextUnit(size, TextUnitType.Sp),
                    letterSpacing = if (face.spacing == 0f) TextUnit.Unspecified else TextUnit(face.spacing * u, TextUnitType.Sp),
                ),
                overflow = TextOverflow.Ellipsis, softWrap = lines > 1, maxLines = lines,
                constraints = Constraints(maxWidth = limit), density = Density(1f),
            )
        }
    }

    fun widthOf(text: String, face: Face): Float = layout(text, face).size.width.toFloat()

    fun write(r: Rect, side: Side, text: String, face: Face, color: Color) {
        if (text.isEmpty() || alpha <= 0.002f || r.width < 2f) return
        var size = face.size * u
        while (layout(text, face, size = size).size.width > r.width + 1 && size > face.size * u * 0.78f) size *= 0.95f
        val natural = layout(text, face, size = size)
        val shown = if (natural.size.width > r.width + 1) layout(text, face, r.width, size = size) else natural
        val x = when (side) {
            Side.Left -> r.left
            Side.Middle -> r.center.x - shown.size.width / 2f
            Side.Right -> r.right - shown.size.width
        }
        scope.drawText(shown, color, Offset(x.roundToInt().toFloat(), (r.center.y - shown.size.height / 2f).roundToInt().toFloat()), alpha = alpha)
    }

    /** As many lines as fit; returns the height used. */
    fun wrap(at: Offset, width: Float, text: String, face: Face, color: Color, lines: Int = 8): Size {
        val shown = layout(text, face, width, lines)
        scope.drawText(shown, color, Offset(at.x.roundToInt().toFloat(), at.y.roundToInt().toFloat()), alpha = alpha)
        return Size(shown.size.width.toFloat(), shown.size.height.toFloat())
    }
}
