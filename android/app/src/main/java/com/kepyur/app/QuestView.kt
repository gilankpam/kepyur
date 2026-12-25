package com.kepyur.app

import kotlin.math.roundToInt

/** The least the room shows, %: at 0 it is black and still costs passthrough's CPU. */
const val PASSTHROUGH_MIN = 10

/** The camera's rate for the headset's refresh: while a picture is coming, else 0 (nothing to follow). */
fun videoFps(rs: RadioStatus): Int = rs.watch?.takeIf { it.locked && it.fps > 0 }?.fps?.roundToInt() ?: 0

/** The Quest's menu window went: `panelShown` after it. Closed by the user on the start screen ([held]) it counts
 *  as still shown, so the next status does not reopen it; closed by the app ([shown] already false) nothing
 *  changes, as [held] is the last render's and may be stale. */
fun panelAfterMenuClosed(shown: Boolean, held: Boolean): Boolean = shown && held

/** Where the Quest's screen hangs: whether it follows the head, and for that and for hanging in the room its yaw and
 *  pitch (radians), distance (m) and size (1: as it is at first), in this order. native/quest/placement.hpp keeps them within its limits. */
data class ScreenSpots(val follow: Boolean, val at: List<Float>)
val START_SPOTS = ScreenSpots(true, listOf(0f, 0f, 5f, 1f, 0f, 0f, 5f, 1f))
fun encodeSpots(s: ScreenSpots): String = (listOf(s.follow) + s.at).joinToString(";")
fun decodeSpots(s: String?): ScreenSpots {
    val parts = s?.split(";") ?: return START_SPOTS
    val follow = parts[0].toBooleanStrictOrNull() ?: return START_SPOTS
    val at = parts.drop(1).mapNotNull { it.toFloatOrNull()?.takeIf(Float::isFinite) }
    return when {
        parts.size == 9 && at.size == 8 -> ScreenSpots(follow, at)
        parts.size == 7 && at.size == 6 -> ScreenSpots(follow, at.take(3) + 1f + at.drop(3) + 1f)   // saved before there was a size
        else -> START_SPOTS
    }
}

/** The sliders over the picture, in their order there (Native.setLook's); their prefs' keys in lower case. */
val LOOK = listOf("Brightness", "Contrast", "Saturation")
