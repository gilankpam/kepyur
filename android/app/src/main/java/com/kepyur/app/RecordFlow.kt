package com.kepyur.app

import kotlin.math.abs

/** What is being recorded, and whether it goes on by itself after an end. Plain, for the tests; Dvr does the work. */
class RecordFlow {
    class Now(val hz: Double) { @Volatile var made: Recording? = null; var seconds = 0.0 }   // (made: the files' thread's)
    private class Ended(val by: EndedBy, val atMs: Long, val hz: Double)

    var now: Now? = null; private set   // the one being made, from the tap on
    private var ended: Ended? = null    // the last, while it may go on by itself

    fun start(hz: Double) = Now(hz).also { now = it; ended = null }

    /** null: none is being made. */
    fun stop(by: EndedBy, atMs: Long): Now? {
        if (by != EndedBy.ADAPTER && by != EndedBy.FORMAT) ended = null   // (what comes next is another flight)
        val n = now ?: return null
        now = null; ended = Ended(by, atMs, n.hz)
        return n
    }

    /** It did not start. */
    fun failed(n: Now) { if (now === n) now = null }

    /** The radio is about to be tuned [to]: does that end the one being made? */
    fun tuned(to: Double): Boolean {
        if (ended?.let { sameChannel(it.hz, to) } == false) ended = null
        return now?.let { !sameChannel(it.hz, to) } ?: false
    }

    /** One is being made, or may go on by itself yet. */
    fun busy(nowMs: Long) = now != null || ended?.let { goesOn(it.by, it.atMs, nowMs) } == true

    /** Is one to be started by itself now? */
    fun again(nowMs: Long, hz: Double?, picture: Boolean) =
        now == null && ended?.let { restarts(it.by, it.atMs, it.hz, nowMs, hz, picture) } == true
}

/** (The last channel is kept in whole Hz, the radio's own word for it is in MHz.) */
fun sameChannel(a: Double, b: Double) = abs(a - b) < 1000
