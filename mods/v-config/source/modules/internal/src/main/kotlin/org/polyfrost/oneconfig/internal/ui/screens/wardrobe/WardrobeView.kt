package org.polyfrost.oneconfig.internal.ui.screens.wardrobe

import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Rect
import androidx.compose.ui.geometry.Size
import org.polyfrost.compose.render.PolyBitmap
import org.polyfrost.oneconfig.api.config.v1.WardrobePage
import org.polyfrost.oneconfig.api.config.v1.WardrobePage.Place
import java.util.concurrent.CompletableFuture
import java.util.concurrent.ConcurrentHashMap
import kotlin.math.PI
import kotlin.math.abs
import kotlin.math.cos
import kotlin.math.exp
import kotlin.math.max
import kotlin.math.min
import kotlin.math.pow
import kotlin.math.sin

internal enum class Act { Open, Home, Wear, Unequip, ShowOthers, TrailOn, TrailClassic, TrailSurge, TrailFast, HackKey, HackTime, HackReadout, HackSound, HackAllow, Status, Leave }

private val PLACES = Place.entries.size

/** How many places are down the left side of the character; the others are down the right. */
internal const val LEFT_PLACES = 4

/** Something that can be pointed at. */
internal data class Hot(
    val rect: Rect, val act: Act, val index: Int = 0, val id: String = "",
    val label: String = "", val tip: String = "", val enabled: Boolean = true,
) {
    val key: String get() = "$act:$index:$id"
}

/** Everything drawn at a fixed spot, worked out once per size. */
internal class Geometry {
    var u = 1f
    val home = Array(PLACES) { Rect.Zero }
    val block = Array(PLACES) { Rect.Zero }
    val tabs = Array(PLACES) { Rect.Zero }
    var back = Rect.Zero
    var leave = Rect.Zero
    var bar = Rect.Zero
    var panel = Rect.Zero
    var grid = Rect.Zero
    var details = Rect.Zero
    var showOthers = Rect.Zero
    var status: List<Rect> = emptyList()
    var trailOn = Rect.Zero
    var trailClassic = Rect.Zero
    var trailSurge = Rect.Zero
    var trailFast = Rect.Zero
    var hacks = Rect.Zero
    var hackKey = Rect.Zero
    var hackKeyButton = Rect.Zero
    var hackTimes: List<Rect> = emptyList()
    var hackReadout = Rect.Zero
    var hackSound = Rect.Zero
    var hackAllow = Rect.Zero
    var columns = 1
    var cellW = 0f
    var cellH = 0f
    var contentH = 0f
}

/**
 * What the wardrobe shows and how it moves: which place is open, what is pointed at, where the camera is going.
 *
 * It is one picture drawn every frame rather than a tree of components, so everything can move together; the launcher's
 * Cosmetics tab (CyberwareView) is laid out and animated the same way, and the two are meant to stay alike.
 */
internal class WardrobeView(
    val page: WardrobePage,
    /** The width of a label, for laying out what comes after it. */
    private val measure: (String, Face, Float) -> Float,
) {
    val figure = WardrobePage.Figure()
    var onLeave: () -> Unit = {}
    var onSound: () -> Unit = {}

    /** Told when the page starts and stops waiting for a key. */
    var onListening: (Boolean) -> Unit = {}
    var keyName: (String) -> String = { it }
    var animated = true

    var width = 0f
        private set
    var height = 0f
        private set
    val geo = Geometry()
    var hots: List<Hot> = emptyList()
        private set

    /** The open place, or null with the whole character in view. */
    var place: Place? = null
        private set
    var lastPlace = Place.HEAD
        private set

    var open = 0f
        private set
    var swap = 1f
        private set
    var boot = 0f
        private set
    var time = 0f
        private set
    var scan = 2f
        private set
    var hoverTime = 0f
        private set
    var scroll = 0f
        private set
    private var scrollTo = 0f

    var hover = -1
        private set

    /** The keyboard moved the hover: show where it is. */
    var keys = false
        private set
    private var mouse: Offset? = null
    var dragging = false
        private set
    var draggingBar = false
        private set
    private var pressed: String? = null
    private var dragFrom = Offset.Zero
    private val heats = HashMap<String, Float>()

    val yaw = Spring()
    val pitch = Spring()
    val zoomed = Spring()
    val cx = Spring()
    val cy = Spring()
    private val tx = Spring()
    private val ty = Spring()
    private val tz = Spring()
    private val headYaw = Spring()
    private val headPitch = Spring()
    private var turn = 0f
    private var tilt = 0f
    private var zoom = 1f
    private var deploy = 0f
    private var run = 0f
    private var stride = 0f

    // what the page says, asked again when its revision changes
    private var seen = Int.MIN_VALUE
    var items: Map<Place, List<WardrobePage.Item>> = emptyMap()
        private set
    private var worn: Map<Place, String> = emptyMap()
    lateinit var settings: WardrobePage.Settings
        private set
    lateinit var quickhack: WardrobePage.Quickhack
        private set
    val hackTimes: IntArray = page.quickhackSeconds()

    /** Waiting for the key to quickhack with. */
    var listening = false
        private set
    var statuses: List<WardrobePage.Status> = emptyList()
        private set
    /** Filled in the background: someone's own cape can be a 4K picture. */
    private val pictures = ConcurrentHashMap<String, Picture>()
    private val asked = HashSet<String>()

    init {
        reload()
    }

    // ---- what is shown

    private fun reload() {
        seen = page.revision()
        items = Place.entries.associateWith { page.items(it) }
        worn = Place.entries.associateWith { page.worn(it) }
        settings = page.settings()
        quickhack = page.quickhack()
        statuses = page.statuses()
        for ((at, list) in items) for (item in list) picture(at, item.id)
        for (id in listOf("icon", "classic", "surge")) picture(Place.TRAIL, id)
    }

    fun wornAt(at: Place): String = worn[at].orEmpty()

    fun itemOf(at: Place, id: String): WardrobePage.Item? = if (id.isEmpty()) null else items[at]?.firstOrNull { it.id == id }

    /** The places there are: only one item leaves afterimages, so their place comes and goes with it. */
    val places: List<Place> get() = if (wornAt(Place.BACK) == page.trailItem()) Place.entries else Place.entries - Place.TRAIL

    /** The picture of an item, or null while it is still loading (or when it has none). */
    fun picture(at: Place, id: String): Picture? {
        val key = "$at:$id"
        if (asked.add(key)) CompletableFuture.runAsync {
            runCatching { page.picture(at, id)?.let(PolyBitmap::decode)?.let(::Picture) }.getOrNull()?.let { pictures[key] = it }
        }
        return pictures[key]
    }

    val hovered: Hot? get() = hots.getOrNull(hover)

    /** The item the details strip is about: the one pointed at, else the one worn. */
    val shownItem: WardrobePage.Item?
        get() = hovered?.takeIf { it.act == Act.Wear }?.let { return itemOf(lastPlace, it.id) } ?: itemOf(lastPlace, wornAt(lastPlace))

    fun heat(key: String): Float = heats[key] ?: 0f

    fun heat(act: Act, index: Int = 0, id: String = ""): Float = heats["$act:$index:$id"] ?: 0f

    fun focused(act: Act, index: Int = 0, id: String = ""): Boolean = keys && hovered?.let { it.act == act && it.index == index && it.id == id } == true

    private fun dress() {
        val f = figure
        f.head = wornAt(Place.HEAD)
        f.arms = wornAt(Place.ARMS)
        f.legs = wornAt(Place.LEGS)
        f.back = wornAt(Place.BACK)
        f.cape = wornAt(Place.CAPE)
        val hot = hovered
        if (place == Place.TRAIL) {
            f.cape = "" // in the way of what the afterimages come from
        } else if (place != null && hot?.act == Act.Wear) {
            when (place) {
                Place.HEAD -> f.head = hot.id
                Place.ARMS -> f.arms = hot.id
                Place.LEGS -> f.legs = hot.id
                Place.BACK -> f.back = hot.id
                Place.CAPE -> f.cape = hot.id
                else -> {}
            }
        }
        // a cape hides most of what is on the back, and the other way round: show the one being picked
        if (place == Place.BACK && f.back.isNotEmpty()) f.cape = ""
        if (place == Place.CAPE) f.back = ""
    }

    // ---- moving between screens

    fun openPlace(to: Place) {
        if (place == to) return
        stopListening()
        place = to
        lastPlace = to
        swap = 0f
        settleCamera()
        scroll = 0f
        scrollTo = 0f
        hover = -1
        rebuild()
        // start where the worn item can be seen
        val at = items[to].orEmpty().indexOfFirst { it.id == wornAt(to) }
        if (at >= 0) {
            val r = cell(at + 1)
            if (r.bottom > geo.grid.bottom) {
                scroll = min(maxScroll, r.bottom - geo.grid.bottom + geo.cellH * 0.4f)
                scrollTo = scroll
            }
        }
        rebuild()
        if (keys) rehover("${Act.Wear}:0:${wornAt(to)}")
        dress()
    }

    fun goHome() {
        val from = place ?: return
        stopListening()
        place = null
        settleCamera()
        hover = -1
        rebuild()
        if (keys) rehover("${Act.Open}:${from.ordinal}:")
        dress()
    }

    private fun settleCamera() {
        turn = 0f
        tilt = 0f
        zoom = 1f
    }

    private fun wear(at: Place, id: String) {
        if (wornAt(at) == id) return
        page.wear(at, id)
        reload()
        scan = 0f
        rebuild()
        dress()
    }

    private fun change(settings: WardrobePage.Settings) {
        page.change(settings)
        reload()
        rebuild()
    }

    private fun change(quickhack: WardrobePage.Quickhack) {
        page.change(quickhack)
        reload()
        rebuild()
    }

    fun stopListening() {
        if (!listening) return
        listening = false
        onListening(false)
        rebuild()
    }

    /** The key to quickhack with was pressed. */
    fun heard(key: String) {
        if (!listening) return
        stopListening()
        onSound()
        change(WardrobePage.Quickhack(key, quickhack.seconds, quickhack.allow, quickhack.readout, quickhack.sound))
    }

    private fun activate(hot: Hot) {
        if (!hot.enabled || hot.act == Act.Status) return
        onSound()
        val s = settings
        val q = quickhack
        when (hot.act) {
            Act.Open -> openPlace(Place.entries[hot.index])
            Act.Home -> goHome()
            Act.Wear -> place?.let { wear(it, hot.id) }
            Act.Unequip -> place?.let { wear(it, "") }
            Act.ShowOthers -> change(WardrobePage.Settings(!s.showOthers, s.trail, s.surge, s.fastOnly))
            Act.TrailOn -> change(WardrobePage.Settings(s.showOthers, !s.trail, s.surge, s.fastOnly))
            Act.TrailClassic -> change(WardrobePage.Settings(s.showOthers, s.trail, false, s.fastOnly))
            Act.TrailSurge -> change(WardrobePage.Settings(s.showOthers, s.trail, true, s.fastOnly))
            Act.TrailFast -> change(WardrobePage.Settings(s.showOthers, s.trail, s.surge, !s.fastOnly))
            Act.HackKey -> if (listening) stopListening() else {
                listening = true
                onListening(true)
                rebuild()
            }
            Act.HackTime -> change(WardrobePage.Quickhack(q.key, hackTimes[hot.index], q.allow, q.readout, q.sound))
            Act.HackReadout -> change(WardrobePage.Quickhack(q.key, q.seconds, q.allow, !q.readout, q.sound))
            Act.HackSound -> change(WardrobePage.Quickhack(q.key, q.seconds, q.allow, q.readout, !q.sound))
            Act.HackAllow -> change(WardrobePage.Quickhack(q.key, q.seconds, !q.allow, q.readout, q.sound))
            Act.Leave -> onLeave()
            Act.Status -> {}
        }
    }

    // ---- layout

    val cellCount: Int get() = items[lastPlace].orEmpty().size + 1

    fun cell(index: Int): Rect {
        val g = geo
        val gap = 10 * g.u
        return box(
            g.grid.left + index % g.columns * (g.cellW + gap), g.grid.top + index / g.columns * (g.cellH + gap) - scroll, g.cellW, g.cellH,
        )
    }

    val maxScroll: Float get() = max(0f, geo.contentH - geo.grid.height)

    fun resize(w: Float, h: Float) {
        if (w == width && h == height || w < 2 || h < 2) return
        width = w
        height = h
        rebuild()
        dress()
        // the character is simply where it belongs, not flying there
        val shot = shotFor(place)
        yaw.jump(shot.yaw + turn - if (boot == 0f) 50f else 0f)
        pitch.jump(shot.pitch + tilt)
        zoomed.jump(shot.scale * zoom)
        cx.jump(shot.cx)
        cy.jump(shot.cy)
        tx.jump(0f)
        ty.jump(shot.ty)
        tz.jump(shot.tz)
        aim()
    }

    private fun rebuild() {
        val before = hovered?.key
        val g = geo
        val w = width
        val h = height
        val u = min(w / 1120f, h / 680f).coerceIn(0.45f, 5f)
        g.u = u
        val margin = 36 * u
        g.leave = box(w - margin - 118 * u, 26 * u, 118 * u, 34 * u)
        g.back = box(margin, 26 * u, 104 * u, 34 * u)
        g.bar = Rect(margin, 118 * u, margin + 12 * u, h - 112 * u)

        // home: places down each side of the character
        val top = 92 * u
        val bottom = h - 74 * u
        val tile = 94 * u
        val head = 24 * u
        val blockH = tile + head
        val near = (w * 0.18f).coerceIn(196 * u, 330 * u)
        val trail = Place.TRAIL in places
        for (at in places) {
            val i = at.ordinal
            val left = i < LEFT_PLACES
            // two on a side sit across from the middle two of four
            val rows = if (left || !trail) 4 else 3
            val row = if (left) i else if (trail) i - LEFT_PLACES else if (at == Place.BACK) 1 else 2
            val inner = near + if (row in 1..rows - 2) 38 * u else 0f
            val outer = min(inner + 306 * u, w / 2 - margin - 26 * u)
            val mid = (top + (bottom - top) * (if (rows == 4) 0.12f + 0.2533f * row else 0.17f + 0.33f * row)).coerceIn(top + blockH / 2, max(top + blockH / 2, bottom - blockH / 2))
            val y = mid - blockH / 2
            g.block[i] = if (left) box(w / 2 - outer, y, outer - inner, blockH) else box(w / 2 + inner, y, outer - inner, blockH)
            g.home[i] = box(if (left) w / 2 - inner - tile else w / 2 + inner, y + head, tile, tile)
        }

        // a place open: tabs, the character, the list
        val tabH = 58 * u
        val tabGap = 8 * u
        val tabTop = (h - (PLACES * tabH + (PLACES - 1) * tabGap)) / 2 + 4 * u
        // (the tabs keep their places when the afterimages' comes or goes, but for the one below it)
        places.forEachIndexed { n, at -> g.tabs[at.ordinal] = box(margin, tabTop + n * (tabH + tabGap), 66 * u, tabH) }
        val panelX = max(w * 0.47f, w - margin - 640 * u).coerceAtMost(w - margin - 470 * u)
        g.panel = Rect(panelX, 78 * u, w - margin, h - 70 * u)
        g.details = Rect(panelX, g.panel.bottom - 148 * u, g.panel.right, g.panel.bottom)
        g.grid = Rect(panelX, g.panel.top + 78 * u, g.panel.right - 14 * u, g.details.top - 16 * u)
        val gap = 10 * u
        g.columns = max(2, ((g.grid.width + gap) / (112 * u + gap)).toInt())
        g.cellW = (g.grid.width - gap * (g.columns - 1)) / g.columns
        g.cellH = g.cellW + 16 * u
        // the implants share their page with what they do
        if (lastPlace == Place.NEURAL) {
            g.cellW = min(g.cellW, 136 * u)
            g.cellH = 120 * u
            g.grid = box(g.grid.left, g.grid.top, g.grid.width, g.cellH)
        }
        val rows = (cellCount + g.columns - 1) / g.columns
        g.contentH = rows * g.cellH + (rows - 1) * gap
        scrollTo = scrollTo.coerceIn(0f, maxScroll)
        scroll = scroll.coerceIn(0f, maxScroll)

        // afterimages
        var y = g.panel.top + 82 * u
        g.trailOn = box(panelX, y, g.panel.width, 46 * u)
        y += 74 * u
        val cardH = (g.panel.bottom - y - 62 * u).coerceIn(120 * u, 230 * u)
        val cardW = (g.panel.width - 14 * u) / 2
        g.trailClassic = box(panelX, y, cardW, cardH)
        g.trailSurge = box(panelX + cardW + 14 * u, y, cardW, cardH)
        g.trailFast = box(panelX, y + cardH + 16 * u, g.panel.width, 46 * u)

        // quickhacks, between the implants and the details
        val room = g.details.top - 16 * u - g.panel.top - 78 * u
        val spare = max(0f, room - 330 * u)
        val step = ((room - 150 * u) / 4).coerceIn(34 * u, 42 * u) + min(spare * 0.12f, 12 * u)
        val row = min(36 * u, step - 2 * u)
        g.hacks = box(panelX, g.panel.top + 78 * u + 120 * u + 12 * u + min(spare * 0.35f, 24 * u), g.panel.width, 22 * u)
        g.hackKey = box(panelX, g.hacks.bottom + 4 * u, g.panel.width, row)
        g.hackKeyButton = box(g.hackKey.right - 170 * u, g.hackKey.top + 2 * u, 170 * u, row - 4 * u)
        val chip = 40 * u
        g.hackTimes = hackTimes.indices.map {
            box(g.panel.right - (hackTimes.size - it) * (chip + 6 * u) + 6 * u, g.hackKey.top + step + 3 * u, chip, row - 6 * u)
        }
        val half = g.panel.width / 2 // what you see and what you hear, side by side
        g.hackReadout = box(panelX, g.hackKey.top + 2 * step, half - 14 * u, row)
        g.hackSound = box(panelX + half, g.hackKey.top + 2 * step, half, row)
        g.hackAllow = box(panelX, g.hackKey.top + 3 * step, g.panel.width, row)

        // footer
        val footY = h - 48 * u
        val footH = 32 * u
        g.showOthers = box(margin, footY, measure("Show other players", SwitchFace, u) + 54 * u, footH)
        var x = w - margin
        g.status = statuses.reversed().map {
            val sw = measure(it.title, StatusFace, u) + 24 * u
            x -= sw
            box(x, footY, sw, footH).also { x -= 16 * u }
        }.reversed()

        hots = listHots()
        rehover(before)
    }

    private fun listHots(): List<Hot> = buildList {
        val g = geo
        val s = settings
        fun state(on: Boolean) = if (on) "on" else "off"
        val open = place
        if (open == null) {
            for (at in places) {
                val what = when {
                    at == Place.TRAIL -> if (!s.trail) "off" else if (s.surge) "Surge" else "Classic"
                    else -> itemOf(at, wornAt(at))?.name ?: "empty"
                }
                add(Hot(g.block[at.ordinal], Act.Open, at.ordinal, label = "${page.name(at)}, $what"))
            }
        } else {
            add(Hot(g.back, Act.Home, label = "Back"))
            for (at in places) add(Hot(g.tabs[at.ordinal], Act.Open, at.ordinal, label = page.name(at), tip = page.name(at)))
            if (open == Place.TRAIL) {
                add(Hot(g.trailOn, Act.TrailOn, label = "Leave afterimages when sprinting, ${state(s.trail)}"))
                add(Hot(g.trailClassic, Act.TrailClassic, label = "Classic", enabled = s.trail))
                add(Hot(g.trailSurge, Act.TrailSurge, label = "Surge", enabled = s.trail))
                add(
                    Hot(
                        g.trailFast, Act.TrailFast, label = "Only when sprinting fast (Speed II), ${state(s.fastOnly)}", enabled = s.trail,
                        tip = "Your afterimages only appear while you sprint with Speed II or faster, not on every sprint. Other players see it the same way.",
                    ),
                )
            } else {
                val view = g.grid.grow(4f)
                val on = wornAt(open)
                fun shown(r: Rect) = if (r.overlaps(view)) r.intersect(view) else Rect(-10f, -10f, -10f, -10f)
                add(Hot(shown(cell(0)), Act.Wear, label = "Nothing"))
                items[open].orEmpty().forEachIndexed { i, item ->
                    add(Hot(shown(cell(i + 1)), Act.Wear, id = item.id, label = item.name + if (item.id == on) ", equipped" else ""))
                }
                if (open == Place.NEURAL) {
                    val q = quickhack
                    add(
                        Hot(
                            g.hackKeyButton, Act.HackKey, label = if (listening) "Press a key or mouse button" else "Quickhack key, ${keyName(q.key)}",
                            tip = if (listening) "Press the key or mouse button to use. Escape keeps ${keyName(q.key)}."
                            else "Press it in game to black out the screen of every player within 20 blocks. It recharges for 15 seconds.",
                        ),
                    )
                    hackTimes.forEachIndexed { i, t ->
                        add(Hot(g.hackTimes[i], Act.HackTime, i, label = "$t ${if (t == 1) "second" else "seconds"}" + if (t == q.seconds) ", selected" else ""))
                    }
                    add(
                        Hot(
                            g.hackReadout, Act.HackReadout, label = "Quickhack HUD, ${state(q.readout)}",
                            tip = "Shows who went dark and when you can go again, next to your crosshair. Switched off, your key just does it and nothing shows.",
                        ),
                    )
                    add(
                        Hot(
                            g.hackSound, Act.HackSound, label = "Quickhack sound, ${state(q.sound)}",
                            tip = "A quiet ding for you when your quickhack hits somebody. Nobody else hears it.",
                        ),
                    )
                    add(
                        Hot(
                            g.hackAllow, Act.HackAllow, label = "Others can quickhack you, ${state(q.allow)}",
                            tip = "Switched off, your screen never goes black, whoever tries.",
                        ),
                    )
                }
                if (itemOf(open, on) != null) {
                    val u = g.u
                    add(Hot(box(g.details.right - 134 * u, g.details.bottom - 50 * u, 118 * u, 34 * u), Act.Unequip, label = "Unequip"))
                }
            }
        }
        add(Hot(g.showOthers, Act.ShowOthers, label = "Show other players, ${state(s.showOthers)}", tip = "Whether you see what other players wear."))
        statuses.forEachIndexed { i, status ->
            add(Hot(g.status[i], Act.Status, i, label = "${status.title}: ${status.text}", tip = status.text))
        }
        add(Hot(g.leave, Act.Leave, label = "All mods"))
    }

    // ---- time

    fun advance(seconds: Float) {
        val dt = seconds.coerceIn(0.001f, 0.05f)
        if (page.revision() != seen) {
            reload()
            if (place != null && place !in places) goHome() // the launcher took off what the open afterimages come from
            rebuild()
            dress()
        }
        if (animated) time += dt
        boot += dt
        hoverTime += dt
        fun toward(value: Float, target: Float, perSecond: Float) =
            if (target > value) min(target, value + perSecond * dt) else max(target, value - perSecond * dt)
        open = toward(open, if (place != null) 1f else 0f, 2.8f)
        swap = toward(swap, 1f, 3.2f)
        if (scan <= 1f) scan += dt * 1.7f
        if (abs(scroll - scrollTo) > 0.3f) {
            scroll += (scrollTo - scroll) * (1 - exp(-16f * dt))
            rebuild()
        }

        // warmth under the pointer
        val hot = hovered?.takeIf { it.enabled }?.key
        if (hot != null) heats.putIfAbsent(hot, 0f)
        val all = heats.entries.iterator()
        while (all.hasNext()) {
            val e = all.next()
            val on = e.key == hot
            e.setValue(toward(e.value, if (on) 1f else 0f, if (on) 9f else 5f))
            if (e.value <= 0f && !on) all.remove()
        }

        // camera
        val shot = shotFor(place)
        val speed = if (dragging) 26f else if (place == null && open <= 0) 6.5f else 7.5f
        val goal = shot.yaw + turn
        if (!dragging) while (abs(goal - yaw.x) > 180) yaw.x += if (goal > yaw.x) 360f else -360f // the short way round
        yaw.step(goal, dt, speed)
        pitch.step((shot.pitch + tilt).coerceIn(-35f, 60f), dt, speed)
        zoomed.step(shot.scale * zoom, dt, speed)
        cx.step(shot.cx, dt, speed)
        cy.step(shot.cy, dt, speed)
        tx.step(0f, dt, speed)
        ty.step(shot.ty, dt, speed)
        tz.step(shot.tz, dt, speed)

        // eyes on the pointer, as far as a neck goes
        var lookYaw = 0f
        var lookPitch = 0f
        var facing = yaw.x % 360f
        facing += if (facing > 180) -360f else if (facing < -180) 360f else 0f
        val at = mouse
        if (abs(facing) < 80 && at != null && place != Place.TRAIL) {
            val head = project(0f, 28f, 0f)
            val much = if (place == Place.HEAD) 0.45f else 1f // small moves look big up close
            lookYaw = ((at.x - head.x) / max(1f, width) * 110 * much - facing).coerceIn(-42f, 42f)
            lookPitch = ((at.y - head.y) / max(1f, height) * 50 * much).coerceIn(-22f, 24f)
        }
        headYaw.step(lookYaw, dt, 7f)
        headPitch.step(lookPitch, dt, 7f)

        // arm blades come out to be looked at
        val arms = place == Place.ARMS || (place == null && hot == "${Act.Open}:${Place.ARMS.ordinal}:")
        val cycle = time % 3.4f
        val out = arms && cycle > 0.5f && cycle < 2.4f
        deploy = toward(deploy, if (out) 1f else 0f, if (out) 7f else 3f)

        // on the afterimages' screen the character runs, leaving them behind
        run = toward(run, if (place == Place.TRAIL && animated) 1f else 0f, 3f)
        stride += dt * 11.5f * run
        aim()
    }

    private fun aim() {
        val f = figure
        f.x = cx.x / width
        f.y = cy.x / height
        f.scale = max(1f, zoomed.x) / height
        f.yaw = yaw.x
        f.pitch = pitch.x
        f.targetX = tx.x
        f.targetY = ty.x
        f.targetZ = tz.x
        f.headYaw = headYaw.x * (1 - run)
        f.headPitch = headPitch.x * (1 - run)
        f.time = time
        f.run = run
        f.stride = stride
        f.deploy = smooth(deploy)
        f.trail = place == Place.TRAIL && settings.trail
        f.surge = settings.surge
    }

    private class Shot(val yaw: Float, val pitch: Float, val scale: Float, val cx: Float, val cy: Float, val ty: Float, val tz: Float = 0f)

    private fun shotFor(at: Place?): Shot {
        val g = geo
        val u = g.u
        val wings = figure.back.endsWith("_wings")
        if (at == null) {
            val sway = if (animated) 4f * sin(time * 0.35f) else 0f
            var scale = (height - 190 * u) / 34f * if (wings) 0.84f else 1f
            var yaw = 16 + sway
            val hot = hovered
            if (hot?.act == Act.Open) { // turn towards what is being pointed at; the right side's places are on the back
                yaw = when (Place.entries[hot.index]) {
                    Place.HEAD -> 22f
                    Place.NEURAL -> 48f
                    Place.ARMS -> 26f
                    Place.LEGS -> 20f
                    else -> -112f
                }
                scale *= 1.03f
            }
            return Shot(yaw, 7f, scale, width / 2, height * 0.5f + 8 * u, 16.4f)
        }
        val x0 = g.tabs[0].right
        val room = g.panel.left - x0
        val x = x0 + room / 2
        val y = height * 0.5f
        fun fit(tall: Float, wide: Float) = min((height - 130 * u) / tall, room / wide)
        return when (at) {
            Place.HEAD -> Shot(28f, 6f, fit(15f, 14f), x, y + 10 * u, 28.6f)
            Place.NEURAL -> Shot(152f, 7f, fit(17f, 15f), x, y + 6 * u, 26.8f, -1f)
            Place.ARMS -> Shot(30f, 6f, fit(23f, 20f), x, y, 17f)
            Place.LEGS -> Shot(32f, 8f, fit(19f, 15f), x, y, 7.5f)
            Place.BACK -> if (wings) Shot(168f, 8f, fit(36f, 43f), x, y, 18f, -3f) else Shot(146f, 8f, fit(20f, 17f), x, y, 19f, -2f)
            Place.CAPE -> Shot(150f, 6f, fit(25f, 19f), x, y, 15f, -2f)
            Place.TRAIL -> Shot(62f, 5f, fit(44f, 42f), x + 0.13f * room, y + 10 * u, 16.5f)
        }
    }

    /** Where a point of the character lands on the page. */
    fun project(x: Float, y: Float, z: Float): Offset {
        val a = yaw.x * PI.toFloat() / 180
        val b = pitch.x * PI.toFloat() / 180
        val dx = x - tx.x
        val dy = y - ty.x
        val dz = z - tz.x
        val rx = dx * cos(a) + dz * sin(a)
        val rz = dz * cos(a) - dx * sin(a)
        val ry = dy * cos(b) - rz * sin(b)
        return Offset(cx.x + rx * zoomed.x, cy.x - ry * zoomed.x)
    }

    // ---- input

    /** Where the character can be turned by dragging. */
    val figureArea: Rect
        get() {
            val g = geo
            if (place == null) {
                val half = max(1f, g.home[Place.BACK.ordinal].left - width / 2)
                return Rect(width / 2 - half, 60 * g.u, width / 2 + half, height - 60 * g.u)
            }
            return Rect(g.tabs[0].right, 60 * g.u, g.panel.left, height - 60 * g.u)
        }

    val overHand: Boolean get() = dragging || hovered?.let { it.enabled && it.act != Act.Status } == true

    private fun indexAt(at: Offset): Int = hots.indexOfFirst { it.rect.contains(at) }

    private fun point(index: Int) {
        if (index == hover) return
        hover = index
        hoverTime = 0f
        dress()
    }

    private fun rehover(key: String?) {
        val at = mouse
        val found = when {
            keys || dragging -> if (key == null) -1 else hots.indexOfFirst { it.key == key }
            at != null -> indexAt(at)
            else -> -1
        }
        val same = found >= 0 && hots[found].key == key
        hover = found
        if (!same) {
            hoverTime = 0f
            if (width > 0) dress()
        }
    }

    fun moved(at: Offset) {
        if (at == mouse) return
        mouse = at
        if (draggingBar) {
            val track = geo.grid.height
            val thumb = track * track / max(track, geo.contentH)
            scroll = ((at.y - geo.grid.top - thumb / 2) / max(1f, track - thumb)).coerceIn(0f, 1f) * maxScroll
            scrollTo = scroll
            rebuild()
            return
        }
        if (dragging) {
            val d = at - dragFrom
            dragFrom = at
            turn += d.x * 0.55f / geo.u
            tilt = (tilt + d.y * 0.3f / geo.u).coerceIn(-40f, 50f)
            return
        }
        keys = false
        point(indexAt(at))
    }

    fun left() {
        mouse = null
        if (!keys && !dragging) point(-1)
    }

    private var lastClick = 0L

    fun pressed(at: Offset) {
        mouse = at
        keys = false
        val u = geo.u
        if (place != null && place != Place.TRAIL && maxScroll > 0 &&
            box(geo.grid.right + 2 * u, geo.grid.top, 14 * u, geo.grid.height).contains(at)
        ) {
            draggingBar = true
            mouse = null
            moved(at)
            return
        }
        point(indexAt(at))
        val hot = hovered
        if (hot != null) {
            pressed = hot.key
        } else if (figureArea.contains(at)) {
            val now = System.nanoTime()
            if (now - lastClick < 350_000_000L) settleCamera()
            lastClick = now
            dragging = true
            dragFrom = at
        }
    }

    fun released(at: Offset) {
        mouse = at
        draggingBar = false
        if (dragging) {
            dragging = false
            return
        }
        val hot = hots.getOrNull(indexAt(at))
        val click = hot != null && hot.key == pressed
        pressed = null
        if (click) activate(hot)
    }

    fun wheel(at: Offset, notches: Float) {
        if (place != null && place != Place.TRAIL && at.x >= geo.panel.left) scrollTo = (scrollTo + notches * geo.cellH * 0.75f).coerceIn(0f, maxScroll)
        else if (figureArea.contains(at)) zoom = (zoom * 1.12f.pow(-notches)).coerceIn(0.7f, 2.2f)
    }

    /** One step out of whatever is open; false when there is nothing to leave but the page. */
    fun stepBack(): Boolean {
        if (listening) {
            stopListening()
            return true
        }
        if (place == null) return false
        onSound()
        goHome()
        return true
    }

    fun press() {
        hovered?.let(::activate)
    }

    fun tab(forward: Boolean) {
        val n = hots.size
        if (n == 0) return
        var i = if (keys) hover else if (forward) -1 else n
        repeat(n) {
            i = (i + if (forward) 1 else -1).mod(n)
            if (hots[i].enabled) {
                keys = true
                point(i)
                reveal()
                return
            }
        }
    }

    fun step(dx: Int, dy: Int) {
        keys = true
        // cells that are scrolled away still count
        val first = hots.indexOfFirst { it.act == Act.Wear }
        fun rectOf(i: Int) = if (hots[i].act == Act.Wear) cell(i - first) else hots[i].rect
        val start = if (hover >= 0) rectOf(hover).center else Offset(width / 2, height / 2)
        val best = hots.indices.filter { it != hover && hots[it].enabled }.mapNotNull { i ->
            val d = rectOf(i).center - start
            val along = d.x * dx + d.y * dy
            val across = if (dx != 0) abs(d.y) else abs(d.x)
            if (along < 4 || across > along * 4) null else i to along + across * 2.2f
        }.minByOrNull { it.second }?.first ?: return
        point(best)
        reveal()
    }

    private fun reveal() {
        if (hovered?.act != Act.Wear) return
        val r = cell(hover - hots.indexOfFirst { it.act == Act.Wear }).translate(0f, scroll - scrollTo)
        if (r.top < geo.grid.top) scrollTo -= geo.grid.top - r.top
        else if (r.bottom > geo.grid.bottom) scrollTo += r.bottom - geo.grid.bottom
        scrollTo = scrollTo.coerceIn(0f, maxScroll)
    }

    val size: Size get() = Size(width, height)

    companion object {
        val SwitchFace = Face(16f, 600, 0.4f)
        val StatusFace = Face(14f, 600, 0.6f)
    }
}
