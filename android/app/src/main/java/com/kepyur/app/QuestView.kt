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

/** Where the Quest's screen hangs: whether it follows the head or hangs in the room, and its yaw and pitch (radians),
 *  distance (m) and size (1: as it is at first), in this order. native/quest/placement.hpp keeps them within its limits. */
data class ScreenSpots(val follow: Boolean, val at: List<Float>)
val START_SPOTS = ScreenSpots(true, listOf(0f, 0f, 5f, 1f))
fun encodeSpots(s: ScreenSpots): String = (listOf(s.follow) + s.at).joinToString(";")
fun decodeSpots(s: String?): ScreenSpots {
    val parts = s?.split(";") ?: return START_SPOTS
    val follow = parts[0].toBooleanStrictOrNull() ?: return START_SPOTS
    val at = parts.drop(1).mapNotNull { it.toFloatOrNull()?.takeIf(Float::isFinite) }
    return when {
        at.size < parts.size - 1 -> START_SPOTS
        at.size == 4 -> ScreenSpots(follow, at)
        // each mode had its own once, Follow's first, and before that no size
        at.size == 6 || at.size == 8 -> ScreenSpots(follow, (at.chunked(at.size / 2)[if (follow) 0 else 1] + 1f).take(4))
        else -> START_SPOTS
    }
}

/** The sliders over the picture, in their order there (Native.setLook's); their prefs' keys in lower case. */
val LOOK = listOf("Brightness", "Contrast", "Saturation")
