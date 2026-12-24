package com.kepyur.app

import kotlin.math.roundToInt

/** The Passthrough opacity: 10-100 % in 5 % steps (at 0 the room is black and still costs passthrough's CPU). */
const val PASSTHROUGH_STEPS = 18
fun passthroughAt(step: Int): Int = 10 + 5 * step.coerceIn(0, PASSTHROUGH_STEPS)
fun passthroughStep(pct: Int): Int = ((pct - 10) / 5).coerceIn(0, PASSTHROUGH_STEPS)

/** The camera's rate for the headset's refresh: while a picture is coming, else 0 (nothing to follow). */
fun videoFps(rs: RadioStatus): Int = rs.watch?.takeIf { it.locked && it.fps > 0 }?.fps?.roundToInt() ?: 0

/** The Quest's menu window went: `panelShown` after it. Closed by the user on the start screen ([held]) it counts
 *  as still shown, so the next status does not reopen it; closed by the app ([shown] already false) nothing
 *  changes, as [held] is the last render's and may be stale. */
fun panelAfterMenuClosed(shown: Boolean, held: Boolean): Boolean = shown && held

/** Where the Quest's screen hangs: whether it follows the head, and for that and for hanging in the room its yaw and
 *  pitch (radians) and distance (m), in this order. native/quest/placement.hpp keeps them within its limits. */
data class ScreenSpots(val follow: Boolean, val at: List<Float>)
val START_SPOTS = ScreenSpots(true, listOf(0f, 0f, 5f, 0f, 0f, 5f))
fun encodeSpots(s: ScreenSpots): String = (listOf(s.follow) + s.at).joinToString(";")
fun decodeSpots(s: String?): ScreenSpots {
    val parts = s?.split(";") ?: return START_SPOTS
    val follow = parts[0].toBooleanStrictOrNull() ?: return START_SPOTS
    val at = parts.drop(1).mapNotNull { it.toFloatOrNull()?.takeIf(Float::isFinite) }
    return if (parts.size == 7 && at.size == 6) ScreenSpots(follow, at) else START_SPOTS
}

/** The sliders over the Quest's picture, in their order there (Native.setLook's); their prefs' keys in lower case. */
val LOOK = listOf("Brightness", "Contrast", "Saturation")

/** What the Quest's Settings adds. */
class QuestOptions(val statsOn: Boolean, val onStats: (Boolean) -> Unit)
