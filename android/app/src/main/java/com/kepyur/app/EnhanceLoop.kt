package com.kepyur.app

/** What Native.enhancePiece says. */
data class Piece(val what: String, val done: Int, val pieces: Int, val seconds: Double, val why: String)

/** What the loop needs of the phone. One recording is open at a time. */
interface EnhanceWork {
    fun seconds(): Double                  // a clock
    fun world(): World
    fun queue(): List<Recording>           // toEnhance()
    fun open(r: Recording): String         // "" or what went wrong
    fun piece(): Piece                     // blocks for seconds
    fun close()
    fun finish(r: Recording, seconds: Double): Check     // looks it over; LIKE: it is shown now, and written down
    fun ready(r: Recording): Boolean       // no pause after an error
    fun trouble(r: Recording): Boolean     // an error: a pause, longer each time; false: it was tried often enough
    fun fine(r: Recording)                 // no errors in a row any more
    fun leave(r: Recording, why: String)
    fun drop(r: Recording)                 // what was made of it so far
}

sealed interface Next {
    data object Go : Next                  // call step() again
    data class Waits(val on: Wait) : Next  // later
    data object End : Next                 // there is nothing to do
}

/** Enhancing, a step at a time. Where it was is in the files, not here: a new one goes on with them. [begun]: one is open, and
 *  its first piece takes seconds. */
class EnhanceLoop(private val work: EnhanceWork, private val begun: () -> Unit = {}) {
    var progress: Progress? = null; private set
    var queued = 0; private set
    private var hand: Recording? = null    // it is open
    private var hot = false
    private var took = 0.0; private var made = 0.0   // seconds of work, and of the video that came of it

    /** Decides, and makes a piece if it may. */
    fun step(): Next {
        val queue = work.queue()
        queued = queue.size
        hand?.let { h -> queue.find { it.id == h.id }?.let { hand = it } ?: run { release(); work.drop(h) } }   // (not wanted any more, or deleted)
        val first = queue.firstOrNull(work::ready)
        if (hand?.asked == 0L && first != null && first.asked > 0) release()   // (it goes on afterwards)
        val ready = hand ?: first
        val r = ready ?: queue.firstOrNull() ?: return end()
        val p = progress?.takeIf { it.id == r.id }
        if (p == null) progress = null
        val left = r.seconds * if (p == null || p.pieces == 0) 1.0 else 1.0 - p.done.toDouble() / p.pieces
        val wait = waitsFor(work.world(), needBytes(left, r.mbit), hot, r.asked > 0)
        hot = wait == Wait.HOT
        if (wait != null) { release(); return Next.Waits(wait) }
        if (ready == null) return Next.Waits(Wait.LATER)
        if (hand == null) {
            if (work.open(r).isNotEmpty()) return trouble(r)   // (another app may have all of the phone's decoders for now)
            hand = r
            if (p == null) progress = Progress(r.id, 0, 0, -1)
            begun()
        }
        val from = work.seconds()
        val s = work.piece()
        when {
            s.what == "more" && s.why.isNotEmpty() -> return trouble(r)   // (opened anew: a decoder that broke stays broken)
            s.what == "more" || s.what == "done" -> {
                val before = if (p == null || p.pieces == 0) s.done - 1 else p.done
                took += work.seconds() - from
                if (s.pieces > 0) made += r.seconds * (s.done - before).coerceAtLeast(0) / s.pieces
                val own = if (s.pieces > 0) r.seconds * (s.pieces - s.done) / s.pieces else 0.0
                val rest = queue.filter { it.id != r.id }.sumOf { it.seconds } + own
                progress = Progress(r.id, s.done, s.pieces, secondsLeft(took, made, rest), secondsLeft(took, made, own))
                if (s.what == "more") { work.fine(r); return Next.Go }
                release()
                val check = work.finish(r, s.seconds)
                if (check == Check.LIKE || check == Check.STOPPED || work.queue().none { it.id == r.id }) return Next.Go   // (or the user stopped it meanwhile)
                if (check == Check.UNREADABLE) return trouble(r)
                work.leave(r, "failed")
            }
            s.what == "failed" -> {
                release()
                if (s.why == "full") return Next.Waits(Wait.SPACE)
                work.leave(r, "failed")
            }
            else -> release()   // (stopped: maybe closed under us, see Enhancer.letGo)
        }
        return Next.Go
    }

    private fun trouble(r: Recording): Next { release(); if (!work.trouble(r)) work.leave(r, "failed"); return Next.Go }

    fun release() { if (hand != null) work.close(); hand = null }
    private fun end(): Next { release(); progress = null; queued = 0; return Next.End }
}
