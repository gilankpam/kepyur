package com.kepyur.app

import kotlin.math.roundToInt

/** What is made of a recording: a video like it, frame for frame. */
data class Enhanced(val uri: String, val name: String, val bytes: Long)

fun enhancedName(name: String): String = name.removeSuffix(".mp4") + " enhanced.mp4"

/** What decides whether enhancing may run now. [thermal]: PowerManager's THERMAL_STATUS_... */
data class World(val recording: Boolean, val watching: Boolean, val battery: Int, val charging: Boolean,
                 val thermal: Int, val freeBytes: Long)
enum class Wait { RECORDING, WATCHING, BATTERY, HOT, SPACE, LATER }   // LATER: after an error

const val HOT_FROM = 2   // THERMAL_STATUS_MODERATE: "the user can tell"; and then only on again with none

/** null: it may run. [wasHot]: it waits for the phone to cool down already. [asked]: by the user, who knows how full the battery is. */
fun waitsFor(w: World, needBytes: Long, wasHot: Boolean, asked: Boolean = false): Wait? = when {
    w.recording -> Wait.RECORDING
    w.watching -> Wait.WATCHING
    w.battery < 20 && !w.charging && !asked -> Wait.BATTERY
    w.thermal >= (if (wasHot) 1 else HOT_FROM) -> Wait.HOT
    w.freeBytes < needBytes -> Wait.SPACE
    else -> null
}

/** The enhanced version's Mbit/s for a recording's: less than 8 would be seen (enhance.h). */
fun enhancedMbit(mbit: Int) = mbit.coerceAtLeast(8)
/** The room a recording's enhanced version wants free: its bits, and a fifth (a noisy one took 14 % more than was asked). */
fun needBytes(seconds: Double, mbit: Int): Long = (seconds * enhancedMbit(mbit) * 150_000).toLong() + KEEP_FREE

/** Is there what it takes, and nothing made yet? */
fun canEnhance(r: Recording, notes: Boolean) = r.done && r.original && r.enhanced == null && notes
/** Is it to be enhanced? [auto]: the setting. */
fun wanted(r: Recording, notes: Boolean, auto: Boolean) = canEnhance(r, notes) && (r.asked > 0 || auto && r.leave.isEmpty())

/** Those that are to be enhanced, in their order: first what the user asked for, as they asked, then the oldest. */
fun toEnhance(all: List<Recording>, auto: Boolean, hasNotes: (Recording) -> Boolean): List<Recording> =
    all.filter { wanted(it, hasNotes(it), auto) }.sortedWith(compareBy({ it.asked == 0L }, { it.asked }, { it.startedMs }))

/** A recording as it is after a look at which of its videos are there still. null: none, it goes. One whose enhanced version
 *  the user deleted is not enhanced again. */
fun seen(r: Recording, original: Boolean, enhanced: Boolean): Recording? {
    val o = r.original && original; val e = r.enhanced?.takeIf { enhanced }
    return if (!o && e == null) null else r.copy(original = o, enhanced = e, leave = if (r.enhanced != null && e == null) "deleted" else r.leave)
}

/** Did the app end by a fault of its own, for an ApplicationExitInfo's reason (CRASH, CRASH_NATIVE, ANR, INITIALIZATION_FAILURE)?
 *  Else the system or the user ended it. */
fun ownFault(reason: Int) = reason in 4..7

/** Seconds until it is tried again, after [tries] that came to nothing; null: it is given up. Long, for what goes by itself: another
 *  app that has the video chip, a camera for one. */
fun pauseAfter(tries: Int): Int? = when (tries) { 1 -> 60; 2 -> 1800; else -> null }

/** A recording's tries in a row that came to nothing, and when (by the phone's clock) the next one may be. */
data class Tries(val n: Int = 0, val atMs: Long = 0) {
    fun due(nowMs: Long) = nowMs >= atMs || atMs - nowMs > (pauseAfter(n) ?: 0) * 1000L   // (or the clock was put back)
    fun next(nowMs: Long): Tries? = pauseAfter(n + 1)?.let { Tries(n + 1, nowMs + it * 1000L) }
}
fun encodeTries(t: Tries) = "${t.n} ${t.atMs}"
fun decodeTries(s: String): Tries = s.trim().split(' ').map { it.toLongOrNull() }.let { (it + null + null).let { (n, at) -> if (n == null || at == null) Tries() else Tries(n.toInt(), at) } }

/** Is an enhanced version what it should be? */
enum class Check { LIKE, DIFFERENT, UNREADABLE, STOPPED }   // UNREADABLE: for now. STOPPED: nobody knows, it was not looked at to the end

/** What the job does when Android runs it: it starts the [service] (true: that is allowed), which nobody stops for having its
 *  app hidden or the phone warm. A vivo V2413 stops a job a second after its app is hidden. */
enum class Wake { DONE, AGAIN, WORK }   // AGAIN: later, in case the service was killed. WORK: in the job
fun wake(left: Boolean, running: Boolean, waiting: Wait?, service: () -> Boolean): Wake = when {
    !left -> Wake.DONE
    running || waiting != null || service() -> Wake.AGAIN
    else -> Wake.WORK
}

/** One of Android's own questions: was it put, and does Kepyur have what it asks for? */
data class Asked(val asked: Boolean, val allowed: Boolean) { val open get() = !asked && !allowed }
enum class Ask { NOTIFICATION, BACKGROUND }
/** Auto enhance was set [on] or off: what to ask now. The notification shows that it works; without the background some phones
 *  stop it with the screen off. Each once: a no stays a no. */
fun asks(on: Boolean, notes: Asked, background: Asked): Ask? = when {
    !on -> null
    notes.open -> Ask.NOTIFICATION
    background.open -> Ask.BACKGROUND
    else -> null
}

/** The one in hand. [secondsLeft]: for all that wait, [own]: for this one alone; -1: not known yet. */
data class Progress(val id: String, val done: Int, val pieces: Int, val secondsLeft: Int, val own: Int = -1)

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
    queued == 0 -> ""
    waiting == Wait.RECORDING -> "Waits until the recording ends"
    waiting == Wait.WATCHING -> "Waits until you stop watching"
    waiting == Wait.BATTERY -> "Waits for the charger: battery low"
    waiting == Wait.HOT -> "Waits for the phone to cool down"
    waiting == Wait.SPACE -> "Not enough space to enhance"
    waiting == Wait.LATER -> "Will try again later"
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
