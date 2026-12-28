package com.kepyur.app

import kotlin.math.PI
import kotlin.math.roundToInt
import kotlin.math.tan

// Where the HUD (Hud) puts its pieces, and the words in them. In units: a sheet of 1440 x 1080. On the Quest it is the
// overlay, FOCAL from the eye (native/quest/view_size.hpp has the same numbers), at the screen's own distance (5 m).
// The web has a copy, web/app/src/lib/hudlayout.js: a change goes in both.

const val SHEET_W = 1440f
const val SHEET_H = 1080f
const val FOCAL = 879f
private const val PICTURE_DEG = 34   // the picture's width on the sheet at 4:3: the sheet has the screen's size and distance

data class Box(val l: Float, val t: Float, val r: Float, val b: Float) {
    val w get() = r - l
    val h get() = b - t
}

/** The saved position (Prefs.readoutPos; a hand moves it): the side of the picture the readout is on. The Stats are to
 *  its left or right, opposite a readout there: over and under it is the Quest's strip's place. */
enum class Pos { LEFT, RIGHT, TOP, BOTTOM; val pref get() = name.lowercase() }
fun posOf(pref: String): Pos = when (pref) { "right" -> Pos.RIGHT; "top" -> Pos.TOP; "bottom" -> Pos.BOTTOM; else -> Pos.LEFT }

// The sliders over the picture (LOOK's, then the ratio's): a row's ends and height.
const val SLIDER_L = 500f; const val SLIDER_R = 940f; const val SLIDER_H = 48f

/** The HUD against the user's canvas, whose sizes it is laid out and drawn in: at full size it was too big in the headset. */
const val HUD_SCALE = 0.5f
private const val PHONE_HUD = 0.6f   // shortcut: first guess, tune on the phone
const val PIP_HUD = 1.4f             // the pill alone, in the small window. shortcut: as above

val SHEET = Box(0f, 0f, SHEET_W, SHEET_H)

/** How the sheet lies on a view, their middles together: [px] a unit; [visible]: the part of it on the view (it can be
 *  larger than the sheet); [hud]: the HUD's scale. */
data class Fit(val px: Float, val visible: Box = SHEET, val hud: Float = HUD_SCALE)

/** On a phone's screen of [w] x [h] px the sheet's picture is the video's, as large as fits. */
fun phoneFit(w: Float, h: Float, wide: Boolean, hud: Float = PHONE_HUD): Fit {
    val p = pictureBox(wide)
    val px = minOf(w / p.w, h / p.h)
    val halfW = w / px / 2; val halfH = h / px / 2
    return Fit(px, Box(SHEET_W / 2 - halfW, SHEET_H / 2 - halfH, SHEET_W / 2 + halfW, SHEET_H / 2 + halfH), hud)
}

/** Moved, never resized, to lie in [v] with a [margin] (its outline is drawn up to 8 outside it); one larger than that
 *  starts at its left and top. */
fun Box.within(v: Box, margin: Float = 9f): Box {
    val x = maxOf(minOf(l, v.r - margin - w), v.l + margin)
    val y = maxOf(minOf(t, v.b - margin - h), v.t + margin)
    return Box(x, y, x + w, y + h)
}

/** How far the glow goes from its frame, at the sides and at the top and bottom: out of it, or into it (< 0). */
data class Reach(val sideways: Float, val upright: Float)
val GLOW_QUEST = Reach(190f, 190f)     // out of the picture, behind the HUD
val GLOW_PHONE = Reach(-110f, -56f)    // in from the screen's edges. shortcut: first guess, tune on the phone

/** The glow's left, right, top and bottom parts. */
fun glowSides(f: Box, reach: Reach): List<Box> {
    val (x, y) = reach
    return if (x > 0) listOf(Box(f.l - x, f.t, f.l, f.b), Box(f.r, f.t, f.r + x, f.b), Box(f.l, f.t - y, f.r, f.t), Box(f.l, f.b, f.r, f.b + y))
        else listOf(Box(f.l, f.t, f.l - x, f.b), Box(f.r + x, f.t, f.r, f.b), Box(f.l, f.t, f.r, f.t - y), Box(f.l, f.b + y, f.r, f.b))
}

/** [pad]: the plate's, 0 without one, in the canvas's size; the boxes include it. [scale]: the canvas's (Fit.hud). */
data class HudLayout(val picture: Box, val pad: Float, val readout: Box, val stats: Box, val pillTop: Float, val pillH: Float,
                     val scale: Float)

/** [wide]: 16:9, as high as at 4:3. */
fun pictureBox(wide: Boolean = false): Box {
    val h = 2 * FOCAL * tan(PICTURE_DEG * PI.toFloat() / 360) * 3 / 4
    val w = if (wide) h * 16 / 9 else h * 4 / 3
    return Box((SHEET_W - w) / 2, (SHEET_H - h) / 2, (SHEET_W + w) / 2, (SHEET_H + h) / 2)
}

/** [bars]: antennas in the readout. [plate]: a dark ground under the texts. What would leave the view is pushed back in,
 *  over the picture if need be. [aside]: units kept free at the view's edge on the Stats' side (the phone's buttons). */
fun hudLayout(pos: Pos, bars: Int, plate: Boolean, wide: Boolean = false, fit: Fit = Fit(1f), aside: Float = 0f): HudLayout {
    val p = pictureBox(wide)
    val gap = 26f
    val beside = pos == Pos.LEFT || pos == Pos.RIGHT
    val pad = if (!plate) 0f else if (beside) 8f else 10f
    val cx = SHEET_W / 2; val cy = SHEET_H / 2

    // a box at the middle of a side of the picture, [deep] outward from it and [long] beside it
    fun dock(side: Pos, deep: Float, long: Float): Box {
        val half = long / 2
        return when (side) {
            Pos.LEFT -> Box(p.l - gap - deep, cy - half, p.l - gap, cy + half)
            Pos.RIGHT -> Box(p.r + gap, cy - half, p.r + gap + deep, cy + half)
            Pos.TOP -> Box(cx - half, p.t - gap - deep, cx + half, p.t - gap)
            Pos.BOTTOM -> Box(cx - half, p.b + gap, cx + half, p.b + gap + deep)
        }
    }
    val long = fit.hud * if (beside) p.h else p.w
    val readoutDeep = fit.hud * (2 * pad + if (beside) {
        102 + if (bars == 0) 0 else 14 + bars * 50 + (bars - 1) * 6
    } else {
        38 + if (bars == 0) 0 else 14 + bars * 36 + (bars - 1) * 2
    })
    val pillSide = if (pos == Pos.TOP) Pos.BOTTOM else Pos.TOP
    val pillH = fit.hud * 48
    val v = fit.visible
    val stats = dock(if (pos == Pos.RIGHT) Pos.LEFT else Pos.RIGHT, fit.hud * (176 + 2 * pad), fit.hud * (304 + 2 * pad))
        .within(if (aside == 0f) v else if (pos == Pos.RIGHT) v.copy(l = v.l + aside + 2) else v.copy(r = v.r - aside - 2))
    return HudLayout(p, pad, dock(pos, readoutDeep, long).within(v), stats, dock(pillSide, pillH, long).within(v).t, pillH, fit.hud)
}

/** The channel's label (channelLabel): what is big and what is small under it. Without a name the frequency is big. */
fun heading(channel: String): Pair<String, String> =
    if (" · " in channel) channel.substringBefore(" · ") to channel.substringAfter(" · ") else valueUnit(channel)

/** "31 dB" -> "31", "dB"; "lost" -> "lost", "". */
fun valueUnit(text: String): Pair<String, String> = text.substringBefore(" ") to text.substringAfter(" ", "")

fun sysStats(s: RadioStatus): List<Pair<String, String>> = listOf(
    "CPU" to "${Math.round(s.dspLoad * 100)} %", "DROP" to "${s.dropped} / ${s.decodeDropped}", "GAIN" to "${Math.round(s.gainDb)} dB")

/** The latency's stages; not their total, which the readout shows. */
fun stageStats(s: RadioStatus): List<Pair<String, String>> =
    s.latency.filterKeys { it != "total" }.map { it.key to "${Math.round(it.value)} ms" }

/** The battery in the phone's top right corner: its icon, as high as the box, and a figure of up to "100%". In units. */
fun batteryBox(fit: Fit): Box {
    val r = fit.visible.r - 20; val t = fit.visible.t + 14   // clear of the screen's round corner
    return Box(r - (34 + 4 * 14.4f) * fit.hud, t + 5 * fit.hud, r, t + 19 * fit.hud)   // (IBM Plex Mono: 0.6 of its size wide)
}

/** Where the record button goes, level with the battery and left of it: the space right of it and above it, px. [dp]: px in one. */
fun pillAt(fit: Fit, dp: Float): Pair<Int, Int> {
    val b = batteryBox(fit); val v = fit.visible
    return ((v.r - b.l) * fit.px + 6 * dp).roundToInt() to (((b.t + b.b) / 2 - v.t) * fit.px - PILL_MIDDLE * dp).roundToInt()
}

/** The device's battery, %. */
fun batteryTone(pct: Int): Tone = if (pct <= 10) Tone.CRITICAL else if (pct <= 20) Tone.CAUTION else Tone.TEXT
