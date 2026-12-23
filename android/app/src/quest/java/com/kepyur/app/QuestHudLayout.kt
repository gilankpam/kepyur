package com.kepyur.app

import kotlin.math.PI
import kotlin.math.tan

// Where the Quest's HUD (QuestHud) puts its pieces on the overlay, and the words in them. In units: the overlay is a
// sheet of 1440 x 1080, FOCAL from the eye (native/quest/view_size.hpp has the same numbers), whatever the picture's size.

const val SHEET_W = 1440f
const val SHEET_H = 1080f
const val FOCAL = 879f

data class Box(val l: Float, val t: Float, val r: Float, val b: Float) {
    val w get() = r - l
    val h get() = b - t
}

/** Settings' Position: the side of the picture the readout is on; the Stats take the opposite one. */
enum class Pos { LEFT, RIGHT, TOP, BOTTOM }
fun posOf(pref: String): Pos = when (pref) { "right" -> Pos.RIGHT; "top" -> Pos.TOP; "bottom" -> Pos.BOTTOM; else -> Pos.LEFT }

/** [tight]: a big picture leaves less room around it. [pad]: the plate's, 0 without one. The boxes include it.
 *  [glow]: how far the warning reaches out from the picture. */
data class HudLayout(val picture: Box, val tight: Boolean, val pad: Float, val readout: Box, val stats: Box,
                     val pillTop: Float, val pillH: Float, val glow: Float)

fun pictureBox(deg: Int): Box {
    val w = 2 * FOCAL * tan(deg * PI.toFloat() / 360)
    val h = w * 3 / 4
    return Box((SHEET_W - w) / 2, (SHEET_H - h) / 2, (SHEET_W + w) / 2, (SHEET_H + h) / 2)
}

/** [bars]: antennas in the readout. [plate]: a dark ground under the texts. [pill]: it shows, so Stats on its side move out. */
fun hudLayout(pos: Pos, deg: Int, bars: Int, plate: Boolean, pill: Boolean): HudLayout {
    val p = pictureBox(deg)
    val tight = p.w > 860
    fun size(normal: Float, tightly: Float) = if (tight) tightly else normal
    val gap = size(26f, 14f)
    val beside = pos == Pos.LEFT || pos == Pos.RIGHT
    val pad = if (!plate) 0f else if (beside) size(8f, 6f) else size(10f, 6f)

    // a box on a side of the picture, [deep] outward from it, [out] further away
    fun dock(side: Pos, deep: Float, out: Float, high: Float = p.h): Box {
        val d = gap + out
        return when (side) {
            Pos.LEFT -> Box(p.l - d - deep, p.t, p.l - d, p.t + high)
            Pos.RIGHT -> Box(p.r + d, p.t, p.r + d + deep, p.t + high)
            Pos.TOP -> Box(p.l, p.t - d - deep, p.r, p.t - d)
            Pos.BOTTOM -> Box(p.l, p.b + d, p.r, p.b + d + deep)
        }
    }
    val readoutDeep = 2 * pad + if (beside) {
        size(102f, 92.4f) + if (bars == 0) 0f else size(14f, 8f) + bars * size(50f, 40f) + (bars - 1) * size(6f, 2f)
    } else {
        38 + if (bars == 0) 0f else size(14f, 10f) + bars * 36 + (bars - 1) * 2
    }
    val pillSide = if (pos == Pos.TOP) Pos.BOTTOM else Pos.TOP
    val pillH = size(48f, 40f)
    val opposite = when (pos) { Pos.LEFT -> Pos.RIGHT; Pos.RIGHT -> Pos.LEFT; Pos.TOP -> Pos.BOTTOM; Pos.BOTTOM -> Pos.TOP }
    val stats = if (beside) dock(opposite, 176 + 2 * pad, 0f, high = 304 + 2 * pad)
                else dock(opposite, 77 + 2 * pad, if (pill) pillH + size(14f, 8f) else 0f)
    return HudLayout(p, tight, pad, dock(pos, readoutDeep, 0f), stats, dock(pillSide, pillH, 0f).t, pillH, size(36f, 20f))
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
