package com.kepyur.app

/** A video that has no more pictures. */
const val NO_MORE = Long.MAX_VALUE

enum class PairStep { SHOW, DROP_A, DROP_B, WAIT, END }

/** Two videos with the same pictures: what to do with the next decoded one of each. [a], [b]: their times in us, null: not
 *  decoded yet. [from]: earlier ones are not wanted (a seek). Only pictures of the same time are ever shown together. */
fun pairStep(a: Long?, b: Long?, from: Long = 0): PairStep = when {
    a == NO_MORE || b == NO_MORE -> PairStep.END
    a == null || b == null -> PairStep.WAIT
    a < b || a < from -> PairStep.DROP_A
    b < a -> PairStep.DROP_B
    else -> PairStep.SHOW
}

/** A place in ms, as the player's controls and Android's player have it, is the picture within that ms: they cut the rest off. */
fun placeUs(ms: Int): Long = ms * 1000L + 999

/** How a decoder is made ready for another place. [fed]: it was given something since its start or the last time; [gave]: something came
 *  out of it since its start. */
enum class Anew { NOTHING, FLUSH, START }
fun anew(fed: Boolean, gave: Boolean): Anew = when {
    !fed -> Anew.NOTHING
    gave -> Anew.FLUSH
    else -> Anew.START   // (flushed this early it would lose the format it was started with: MediaCodec's documentation)
}

/** Where a video is, in us, at a time of System.nanoTime(). */
class PlayClock {
    private var at = 0L; private var since = 0L; private var speed = 1f
    var runs = false; private set
    fun at(nowNs: Long) = if (runs) at + ((nowNs - since) / 1000 * speed.toDouble()).toLong() else at
    fun start(atUs: Long, nowNs: Long) { at = atUs; since = nowNs; runs = true }
    fun stop(nowNs: Long) { at = at(nowNs); runs = false }
    fun speed(x: Float, nowNs: Long) { at = at(nowNs); since = nowNs; speed = x }
}

enum class Due { EARLY, NOW, LATE }

/** Is it time for a pair? One that is late is left out, on both sides. After [IN_A_ROW] of them one is shown all the same (and the
 *  clock is to start from it): a phone that is too slow plays slower, and does not stand still. */
class Pace {
    var shown = 0; private set
    var leftOut = 0; private set
    private var row = 0

    fun of(pairUs: Long, clockUs: Long): Due = when {
        pairUs > clockUs -> Due.EARLY
        clockUs - pairUs > LATE_US && row < IN_A_ROW -> { row++; leftOut++; Due.LATE }
        else -> { row = 0; shown++; Due.NOW }
    }

    private companion object {
        const val LATE_US = 20_000L   // a PAL field, the longest a picture of ours stands
        const val IN_A_ROW = 10
    }
}
