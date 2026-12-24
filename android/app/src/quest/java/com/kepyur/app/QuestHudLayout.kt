package com.kepyur.app

import kotlin.math.PI
import kotlin.math.tan

// Where the Quest's HUD (QuestHud) puts its pieces on the overlay, and the words in them. In units: the overlay is a
// sheet of 1440 x 1080, FOCAL from the eye (native/quest/view_size.hpp has the same numbers), at the screen's own distance (5 m).

const val SHEET_W = 1440f
const val SHEET_H = 1080f
const val FOCAL = 879f
const val PICTURE_DEG = 34   // the picture's width on the sheet: the screen has one size, seen nearer or farther

data class Box(val l: Float, val t: Float, val r: Float, val b: Float) {
    val w get() = r - l
    val h get() = b - t
}

/** Settings' Position: the side of the picture the readout is on; the Stats take the opposite one. */
enum class Pos { LEFT, RIGHT, TOP, BOTTOM }
fun posOf(pref: String): Pos = when (pref) { "right" -> Pos.RIGHT; "top" -> Pos.TOP; "bottom" -> Pos.BOTTOM; else -> Pos.LEFT }

/** The HUD against the user's canvas, whose sizes it is laid out and drawn in: at full size it was too big in the headset. */
const val HUD_SCALE = 0.5f

/** [pad]: the plate's, 0 without one, in the canvas's size; the boxes include it. [glow]: how far the warning reaches
 *  out from the picture. */
data class HudLayout(val picture: Box, val pad: Float, val readout: Box, val stats: Box, val pillTop: Float, val pillH: Float,
                     val glow: Float)

fun pictureBox(deg: Int): Box {
    val w = 2 * FOCAL * tan(deg * PI.toFloat() / 360)
    val h = w * 3 / 4
    return Box((SHEET_W - w) / 2, (SHEET_H - h) / 2, (SHEET_W + w) / 2, (SHEET_H + h) / 2)
}

/** The middle of the strip (QuestBar): close under the picture, or over it when the readout is under; beyond the status
 *  pill and the Stats while they show on that side. */
fun stripCentre(pos: Pos, deg: Int, plate: Boolean, pill: Boolean, stats: Boolean): Float {
    val l = hudLayout(pos, deg, 0, plate, pill)
    val over = pos == Pos.BOTTOM
    fun out(t: Float, b: Float) = if (over) l.picture.t - t else b - l.picture.b   // how far from the picture it reaches
    val taken = if (pos != Pos.TOP && pos != Pos.BOTTOM) 0f   // the pill is over the picture, the Stats beside it
        else maxOf(if (pill) out(l.pillTop, l.pillTop + l.pillH) else 0f, if (stats) out(l.stats.t, l.stats.b) else 0f)
    val y = if (taken > 0) taken + 26 else 34f
    return if (over) l.picture.t - y else l.picture.b + y
}

/** What the strip's opacity button says. */
fun roomLabel(pct: Int): String = if (pct > 0) "Room opacity $pct % · may drop frames" else "Room opacity: off"

/** [bars]: antennas in the readout. [plate]: a dark ground under the texts. [pill]: it shows, so Stats on its side move out. */
fun hudLayout(pos: Pos, deg: Int, bars: Int, plate: Boolean, pill: Boolean): HudLayout {
    val p = pictureBox(deg)
    val gap = 26f
    val beside = pos == Pos.LEFT || pos == Pos.RIGHT
    val pad = if (!plate) 0f else if (beside) 8f else 10f
    val cx = SHEET_W / 2; val cy = SHEET_H / 2

    // a box at the middle of a side of the picture, [deep] outward from it and [long] beside it, [out] further away
    fun dock(side: Pos, deep: Float, long: Float, out: Float = 0f): Box {
        val d = gap + out; val half = long / 2
        return when (side) {
            Pos.LEFT -> Box(p.l - d - deep, cy - half, p.l - d, cy + half)
            Pos.RIGHT -> Box(p.r + d, cy - half, p.r + d + deep, cy + half)
            Pos.TOP -> Box(cx - half, p.t - d - deep, cx + half, p.t - d)
            Pos.BOTTOM -> Box(cx - half, p.b + d, cx + half, p.b + d + deep)
        }
    }
    val long = HUD_SCALE * if (beside) p.h else p.w
    val readoutDeep = HUD_SCALE * (2 * pad + if (beside) {
        102 + if (bars == 0) 0 else 14 + bars * 50 + (bars - 1) * 6
    } else {
        38 + if (bars == 0) 0 else 14 + bars * 36 + (bars - 1) * 2
    })
    val pillSide = if (pos == Pos.TOP) Pos.BOTTOM else Pos.TOP
    val pillH = HUD_SCALE * 48
    val opposite = when (pos) { Pos.LEFT -> Pos.RIGHT; Pos.RIGHT -> Pos.LEFT; Pos.TOP -> Pos.BOTTOM; Pos.BOTTOM -> Pos.TOP }
    val stats = if (beside) dock(opposite, HUD_SCALE * (176 + 2 * pad), HUD_SCALE * (304 + 2 * pad))
                else dock(opposite, HUD_SCALE * (77 + 2 * pad), long, if (pill) pillH + HUD_SCALE * 14 else 0f)
    return HudLayout(p, pad, dock(pos, readoutDeep, long), stats, dock(pillSide, pillH, long).t, pillH, 36f)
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
