package com.kepyur.app

import android.content.Context
import android.os.Handler
import android.os.Looper
import android.os.SystemClock
import org.json.JSONObject
import java.util.concurrent.Executors

/** The recordings' files are all worked on here, one thing after the other. Not on the radio's thread: the picture would wait
 *  for a video to be finished. One for the process: an activity made anew does not finish what the old one still writes. */
internal val filesThread = Executors.newSingleThreadExecutor()

/** Recording what is watched: when it starts, ends and goes on, and what the pill says. The main thread's; the work is
 *  done on [files], in the order it is asked for. */
class Dvr(ctx: Context, private val prefs: Prefs, private val pill: RecordPill) {
    private val app = ctx.applicationContext
    val recordings = Recordings(app)
    private val ui = Handler(Looper.getMainLooper())
    val files get() = filesThread
    private val flow = RecordFlow()
    private var channel = ""
    private var said = ""
    private var saidUntil = 0L
    private var hz: Double? = null; private var picture = false

    init { files.execute { recordings.finishKilled() } }

    val on get() = flow.now != null
    val busy get() = flow.busy(SystemClock.elapsedRealtime())

    fun tap() = when {
        on -> stop(EndedBy.USER)
        !picture -> say("No picture to record")
        else -> start()
    }

    private fun start() {
        val hz = hz ?: return
        val n = flow.start(hz)
        said = ""
        val name = channel; val wide = prefs.wide; val mbit = prefs.dvrMbit
        show()
        files.execute {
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
        val n = flow.stop(by, SystemClock.elapsedRealtime()) ?: return
        show()
        files.execute {
            val r = n.made ?: return@execute   // (it did not start: said already)
            val s = JSONObject(Native.dvrStop())
            recordings.end(r, s.optDouble("seconds", 0.0))
            Enhancer.poke(app)
            ui.post { over(n, by, s.optString("end"), s.optDouble("seconds", 0.0)) }
        }
    }

    private fun over(n: RecordFlow.Now, by: EndedBy, end: String, seconds: Double) {
        flow.failed(n)
        say(endMessage(by, end, seconds))
    }

    /** What is tuned to is about to change: another channel ends it at once, before the first picture of that. */
    fun tuning(to: Double) { if (flow.tuned(to)) stop(EndedBy.CHANNEL) }

    /** Each status. [watch]: null when nothing is watched. */
    fun poll(watch: Watch?) {
        hz = watch?.let { it.mhz * 1e6 }; picture = watch?.locked == true
        if (watch != null) channel = recChannel(watch.name, watch.mhz)
        flow.now?.let { n ->
            val s = if (n.made != null) JSONObject(Native.dvrStatus()) else JSONObject()   // (till then it is of the one before)
            n.seconds = s.optDouble("seconds", 0.0)
            val end = s.optString("end")
            if (end.isNotEmpty()) stop(endedBy(end))
            else if (watch != null && flow.tuned(watch.mhz * 1e6)) stop(EndedBy.CHANNEL)   // (a scan's end picked another)
        }
        if (flow.again(SystemClock.elapsedRealtime(), hz, picture)) start()
        show()
    }

    private fun say(text: String) { said = text; saidUntil = SystemClock.elapsedRealtime() + 3000; show() }

    private fun show() {
        val n = flow.now
        pill.show(pillState(n != null, picture), (n?.seconds ?: 0.0).toLong(),
            if (n == null && SystemClock.elapsedRealtime() < saidUntil) said else "")
    }
}
