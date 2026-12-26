package com.kepyur.app

import kotlin.math.roundToInt

/** What is made of a recording: a video like it, frame for frame. */
data class Enhanced(val uri: String, val name: String, val bytes: Long)

fun enhancedName(name: String): String = name.removeSuffix(".mp4") + " enhanced.mp4"

/** What decides whether enhancing may run now. [thermal]: PowerManager's THERMAL_STATUS_... */
data class World(val auto: Boolean, val recording: Boolean, val watching: Boolean, val battery: Int, val charging: Boolean,
                 val thermal: Int, val freeBytes: Long)
enum class Wait { OFF, RECORDING, WATCHING, BATTERY, HOT, SPACE }

const val HOT_FROM = 2   // THERMAL_STATUS_MODERATE: "the user can tell"; and then only on again with none

/** null: it may run. [wasHot]: it waits for the phone to cool down already. */
fun waitsFor(w: World, needBytes: Long, wasHot: Boolean): Wait? = when {
    !w.auto -> Wait.OFF
    w.recording -> Wait.RECORDING
    w.watching -> Wait.WATCHING
    w.battery < 20 && !w.charging -> Wait.BATTERY
    w.thermal >= (if (wasHot) 1 else HOT_FROM) -> Wait.HOT
    w.freeBytes < needBytes -> Wait.SPACE
    else -> null
}

/** The enhanced version's Mbit/s for a recording's: less than 8 would be seen (enhance.h). */
fun enhancedMbit(mbit: Int) = mbit.coerceAtLeast(8)
/** The room a recording's enhanced version wants free: its bits, and a fifth (a noisy one took 14 % more than was asked). */
fun needBytes(seconds: Double, mbit: Int): Long = (seconds * enhancedMbit(mbit) * 150_000).toLong() + KEEP_FREE

/** Those that are to be enhanced, in their order. */
fun toEnhance(all: List<Recording>, hasNotes: (Recording) -> Boolean): List<Recording> =
    all.filter { it.done && it.original && it.enhanced == null && it.leave.isEmpty() && hasNotes(it) }.sortedBy { it.startedMs }
fun nextToEnhance(all: List<Recording>, hasNotes: (Recording) -> Boolean): Recording? = toEnhance(all, hasNotes).firstOrNull()

/** A recording as it is after a look at which of its videos are there still. null: none, it goes. One whose enhanced version
 *  the user deleted is not enhanced again. */
fun seen(r: Recording, original: Boolean, enhanced: Boolean): Recording? {
    val o = r.original && original; val e = r.enhanced?.takeIf { enhanced }
    return if (!o && e == null) null else r.copy(original = o, enhanced = e, leave = if (r.enhanced != null && e == null) "deleted" else r.leave)
}

/** Did the app end by a fault of its own, for an ApplicationExitInfo's reason (CRASH, CRASH_NATIVE, ANR, INITIALIZATION_FAILURE)?
 *  Else the system or the user ended it. */
fun ownFault(reason: Int) = reason in 4..7

/** Auto enhance was set [on] or off: ask Android's own question, whether Kepyur may run in the background? Some phones stop it with
 *  the screen off otherwise. Once: a no stays a no. */
fun asksBackground(on: Boolean, asked: Boolean, allowed: Boolean) = on && !asked && !allowed

/** The one in hand. [secondsLeft]: for all that wait, -1: not known yet. */
data class Progress(val id: String, val done: Int, val pieces: Int, val secondsLeft: Int)

/** [took] seconds of work made [made] seconds of video; so much more for [left] of it. */
fun secondsLeft(took: Double, made: Double, left: Double): Int = if (made <= 0) -1 else (left * took / made).roundToInt()

fun entryLabel(r: Recording, p: Progress?): String = when {
    r.enhanced != null -> "Enhanced"
    p?.id == r.id -> "Enhancing ${if (p.pieces > 0) (p.done * 100 / p.pieces).coerceAtMost(99) else 0} %"
    r.leave == "failed" -> "Could not be enhanced"
    else -> "Raw"
}

/** The gallery's line. [queued]: how many are to be enhanced, the one in hand too. */
fun enhanceLine(waiting: Wait?, p: Progress?, queued: Int): String = when {
    queued == 0 || waiting == Wait.OFF -> ""
    waiting == Wait.RECORDING -> "Waits until the recording ends"
    waiting == Wait.WATCHING -> "Waits until you stop watching"
    waiting == Wait.BATTERY -> "Waits for the charger: battery low"
    waiting == Wait.HOT -> "Waits for the phone to cool down"
    waiting == Wait.SPACE -> "Not enough space to enhance"
    p == null -> ""
    else -> "Enhancing" + (if (queued > 1) " $queued recordings" else "") + when {
        p.secondsLeft < 0 -> ""
        p.secondsLeft < 90 -> ", about a minute left"
        else -> ", about ${(p.secondsLeft + 30) / 60} minutes left"
    }
}

/** A video of a recording's, as the player offers it; the last one first. */
data class Version(val name: String, val uri: String)
fun versions(r: Recording): List<Version> =
    listOfNotNull(if (r.original) Version("Original", r.uri) else null, r.enhanced?.let { Version("Enhanced", it.uri) })

fun deleteText(r: Recording): String =
    if (versions(r).size > 1) "Both videos, the original and the enhanced one, are removed from the phone too." else "The video is removed from the phone too."
