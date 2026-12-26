package com.kepyur.app

import android.content.Context
import android.os.Handler
import android.os.Looper
import android.os.SystemClock
import org.json.JSONObject
import java.util.concurrent.Executor

/** Recording what is watched: when it starts, ends and goes on, and what the pill says. The main thread's; the work is
 *  done on [worker], in the order it is asked for. */
class Dvr(ctx: Context, private val worker: Executor, private val prefs: Prefs, private val pill: RecordPill) {
    val recordings = Recordings(ctx.applicationContext)
    private val ui = Handler(Looper.getMainLooper())
    private class Now(val hz: Double) { var made: Recording? = null; var seconds = 0.0 }   // (made: the worker's)
    private class Ended(val by: EndedBy, val atMs: Long, val hz: Double, val channel: String)

    private var now: Now? = null       // the one being made, from the tap on
    private var ended: Ended? = null   // the last, while it may go on by itself
    private var channel = ""
    private var said = ""
    private var saidUntil = 0L
    private var hz: Double? = null; private var picture = false

    init { worker.execute { recordings.finishKilled() } }

    val on get() = now != null

    fun tap() = when {
        on -> stop(EndedBy.USER)
        !picture -> say("No picture to record")
        else -> start()
    }

    private fun start() {
        val hz = hz ?: return
        val n = Now(hz)
        now = n; ended = null; said = ""
        val name = channel; val wide = prefs.wide; val mbit = prefs.dvrMbit
        show()
        worker.execute {
            var why = ""
            if (recordings.freeBytes() < KEEP_FREE) why = "full"
            else {
                val (r, file) = recordings.begin(name, hz / 1e6, wide, mbit) ?: (null to null)
                if (r == null || file == null) why = "no place for the video"
                else file.use {
                    why = Native.dvrStart(it.fd, recordings.dir(r).path, mbit, wide)
                    if (why.isEmpty()) n.made = r else recordings.delete(r)
                }
            }
            if (why.isNotEmpty()) ui.post { over(n, endedBy(why), why, 0.0) }
        }
    }

    /** Nothing happens when none is being made. */
    fun stop(by: EndedBy) {
        if (by == EndedBy.USER || by == EndedBy.CHANNEL || by == EndedBy.SCAN) ended = null   // (the pilot went on to something else)
        val n = now ?: return
        now = null
        ended = Ended(by, SystemClock.elapsedRealtime(), n.hz, channel)
        show()
        worker.execute {
            val r = n.made ?: return@execute   // (it did not start: said already)
            val s = JSONObject(Native.dvrStop())
            recordings.end(r, s.optDouble("seconds", 0.0))
            ui.post { over(n, by, s.optString("end"), s.optDouble("seconds", 0.0)) }
        }
    }

    private fun over(n: Now, by: EndedBy, end: String, seconds: Double) {
        if (now === n) now = null
        say(endMessage(by, end, seconds))
    }

    /** What is tuned to is about to change: another channel ends it at once, before the first picture of that. */
    fun tuning(to: Double) { if (now?.hz != to) stop(EndedBy.CHANNEL) else ended = null }

    /** Each status. [watch]: null when nothing is watched. */
    fun poll(watch: Watch?) {
        hz = watch?.let { it.mhz * 1e6 }; picture = watch?.locked == true
        if (watch != null) channel = recChannel(watch.name, watch.mhz)
        now?.let { n ->
            val s = JSONObject(Native.dvrStatus())
            n.seconds = s.optDouble("seconds", 0.0)
            val end = s.optString("end")
            if (end.isNotEmpty()) stop(endedBy(end))
            else if (watch != null && hz != n.hz) stop(EndedBy.CHANNEL)   // (a scan's end picked another)
        }
        ended?.let { if (now == null && restarts(it.by, it.atMs, it.hz, SystemClock.elapsedRealtime(), hz, picture)) start() }
        show()
    }

    private fun say(text: String) { said = text; saidUntil = SystemClock.elapsedRealtime() + 3000; show() }

    private fun show() {
        val n = now
        pill.show(pillState(n != null, picture), (n?.seconds ?: 0.0).toLong(),
            if (n == null && SystemClock.elapsedRealtime() < saidUntil) said else "")
    }
}
