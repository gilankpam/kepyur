package com.kepyur.app

import android.app.ActivityManager
import android.app.job.JobInfo
import android.app.job.JobScheduler
import android.content.ComponentName
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.os.BatteryManager
import android.os.Build
import android.os.ParcelFileDescriptor
import android.os.PowerManager
import android.os.Process
import android.os.SystemClock
import org.json.JSONObject
import java.util.concurrent.Callable

/** Recordings are enhanced here, by themselves, on one thread of the lowest priority. Android lets it run only for a host:
 *  EnhanceService, started while the app can be seen, or EnhanceJob, which goes on after the app was killed. */
object Enhancer {
    interface Host {
        val isJob: Boolean
        fun changed()                 // from the thread, each piece and each wait: progress, waiting, queued
        fun ended(left: Boolean)      // from the thread: it has stopped; [left]: with something to do
    }

    @Volatile var progress: Progress? = null; private set
    @Volatile var waiting: Wait? = null; private set
    @Volatile var queued = 0; private set
    val running get() = thread != null

    /** The live picture is in front, or being recorded: the work stops within a field. (Said again and again, by the
     *  activity's poll: a piece may begin just as it is said.) */
    @Volatile var watching = false; set(v) { field = v; if (v) halt() }
    @Volatile var recording = false; set(v) { field = v; if (v) halt() }

    @Volatile private var thread: Thread? = null
    @Volatile private var stopping = false
    private val lock = Object()       // held while the native work is opened, at a piece or closed

    /** false: it runs already. */
    @Synchronized fun run(ctx: Context, host: Host): Boolean {
        if (thread != null) return false
        stopping = false
        val app = ctx.applicationContext
        thread = Thread({ loop(app, host) }, "enhance").also { it.start() }
        return true
    }

    /** The host has to go. What was done stays. */
    fun stop() { stopping = true; halt(); thread?.interrupt() }

    /** The user asks for these, or takes one back: by their hand it goes with Auto enhance off too (EnhanceRules.kt, wanted). */
    fun askFor(ctx: Context, ids: List<String>) = change(ctx) { files ->
        val now = System.currentTimeMillis()
        ids.mapNotNull(files::find).sortedBy { it.startedMs }.forEachIndexed { i, r -> files.ask(r.id, now + i) }
        halt()
    }
    fun takeBack(ctx: Context, id: String) = change(ctx) { files ->
        files.stopped(id); letGo(id)
        files.find(id)?.let { if (it.enhanced == null) files.dropEnhanced(it) }
    }
    private fun change(ctx: Context, f: (Recordings) -> Unit) { filesThread.execute { f(Recordings(ctx.applicationContext)) }; poke(ctx) }   // (one that is at its end just now: the activity pokes again)

    /** The piece in hand ends; what comes next is decided anew. */
    fun halt() { if (running) Native.enhanceStop() }

    /** On Dvr's file thread: nothing works on this recording's files any more. */
    fun letGo(id: String) {
        if (open != id) return
        Native.enhanceStop()
        synchronized(lock) { Native.enhanceClose(); open = null }
    }
    @Volatile private var open: String? = null   // the one whose files are in use, from before they are opened

    private fun loop(app: Context, host: Host) {
        Process.setThreadPriority(Process.THREAD_PRIORITY_BACKGROUND)   // (its native threads are started with it too)
        lateinit var loop: EnhanceLoop
        fun say(on: Wait?) { progress = loop.progress; queued = loop.queued; waiting = on; host.changed() }
        loop = EnhanceLoop(PhoneWork(app)) { say(null) }
        var left = false
        var hotSince = 0L
        try {
            while (true) {
                if (stopping) { left = true; break }
                val n = loop.step()
                say((n as? Next.Waits)?.on)
                if (n == Next.End) break
                if (n is Next.Waits) {   // (hot: up to half an hour. A vivo V2413 took 12 minutes after a flight of 17)
                    val now = SystemClock.elapsedRealtime()
                    if (hotSince == 0L) hotSince = now
                    if (n.on != Wait.HOT || now - hotSince > 1_800_000) { left = true; break }
                    try { Thread.sleep(10_000) } catch (e: InterruptedException) { }
                } else hotSince = 0
            }
        } catch (e: Exception) { Native.log("enhancing: $e"); left = true
        } finally {
            loop.release()
            Native.log("enhancing: ${if (left) "stopped, ${waiting ?: "its host goes"}" else "nothing left"}")
            thread = null
            if (!host.isJob) if (left) planJob(app, asked) else dropJob(app)   // (a job is planned anew by its host)
            host.ended(left)
        }
    }

    /** Starts it if there is something to do and nothing against it. Only while the app can be seen, or just went: else
     *  Android refuses the service, and the job does it. */
    fun poke(ctx: Context) {
        if (running) return
        val app = ctx.applicationContext
        filesThread.execute {
            if (running) return@execute
            if (!look(PhoneWork(app))) return@execute dropJob(app)
            planJob(app, asked)   // (first: the app may be killed at any time)
            if (waiting == null) startService(app)
        }
    }

    /** Android runs the job. [done]: it is over, true: and to be run again. */
    fun wake(ctx: Context, job: Host, done: (Boolean) -> Unit) = filesThread.execute {
        val app = ctx.applicationContext
        val left = running || look(PhoneWork(app))
        when (wake(left, running, waiting) { !serviceFails && startService(app) }) {
            Wake.DONE -> done(false)
            Wake.AGAIN -> done(true)
            Wake.WORK -> if (!run(app, job)) done(true)
        }
    }

    /** Is there something to do? And [waiting]: what is against it now. */
    private fun look(w: PhoneWork): Boolean {
        val all = w.recordings.all(); val q = w.list(all)
        queued = q.size
        val next = q.firstOrNull(w::ready)
        waiting = (next ?: q.firstOrNull())?.let { waitsFor(w.world(), needBytes(it.seconds, it.mbit), waiting == Wait.HOT, it.asked > 0) } ?: Wait.LATER.takeIf { next == null }
        if (q.isEmpty()) { waiting = null; progress = null }
        w.dropUnwanted(all)
        return q.isNotEmpty()
    }
    @Volatile private var asked = false   // is there one the user asked for?

    /** It could be started, but not be what it is: its time for today is used up. */
    @Volatile var serviceFails = false

    private fun startService(app: Context) = try { app.startForegroundService(Intent(app, EnhanceService::class.java)); true }
        catch (e: Exception) { Native.log("enhancing: no service now: $e"); false }   // (ForegroundServiceStartNotAllowedException)

    private const val JOB = 1
    private fun planJob(ctx: Context, asked: Boolean) {
        ctx.getSystemService(JobScheduler::class.java).schedule(JobInfo.Builder(JOB, ComponentName(ctx, EnhanceJob::class.java))
            .setPersisted(true).setRequiresBatteryNotLow(!asked).setMinimumLatency(60_000)
            .setBackoffCriteria(60_000, JobInfo.BACKOFF_POLICY_LINEAR).build())
    }
    private fun dropJob(ctx: Context) = ctx.getSystemService(JobScheduler::class.java).cancel(JOB)

    private class PhoneWork(private val ctx: Context) : EnhanceWork {
        val recordings = Recordings(ctx)
        private val prefs = Prefs(ctx)
        // the list and the files are only touched on one thread, the recorder's
        private fun <T> onFiles(f: () -> T): T = filesThread.submit(Callable { f() }).get()

        fun list(all: List<Recording> = recordings.all()) = toEnhance(all, prefs.autoEnhance, recordings::hasNotes).also { asked = it.any { r -> r.asked > 0 } }
        /** What was begun of those that are not to be enhanced any more (Auto enhance was turned off). */
        fun dropUnwanted(all: List<Recording>) { for (r in all) if (r.enhanced == null && recordings.begun(r) && !wanted(r, recordings.hasNotes(r), prefs.autoEnhance)) recordings.dropEnhanced(r) }
        override fun queue() = onFiles { list() }
        override fun seconds() = SystemClock.elapsedRealtime() / 1000.0
        override fun world(): World {
            val b = ctx.registerReceiver(null, IntentFilter(Intent.ACTION_BATTERY_CHANGED))
            val level = b?.getIntExtra(BatteryManager.EXTRA_LEVEL, -1) ?: -1
            return World(recording, watching,
                if (level < 0) 100 else level * 100 / b!!.getIntExtra(BatteryManager.EXTRA_SCALE, 100),
                b != null && b.getIntExtra(BatteryManager.EXTRA_PLUGGED, 0) != 0,
                ctx.getSystemService(PowerManager::class.java).currentThermalStatus, recordings.freeBytes())
        }

        override fun open(r: Recording): String {
            open = r.id
            val files: Pair<ParcelFileDescriptor?, ParcelFileDescriptor?> = onFiles { recordings.open(r) to recordings.beginEnhanced(r) }
            val threads = (Runtime.getRuntime().availableProcessors() / 2).coerceIn(2, 4)
            val (from, to) = files
            val why = synchronized(lock) {
                (if (from == null || to == null) "no file" else if (open == null) "it was deleted"
                else Native.enhanceOpen(from.fd, to.fd, recordings.dir(r).path, r.wide, enhancedMbit(r.mbit), threads, crashed)).also { if (it.isNotEmpty()) open = null }
            }
            from?.close(); to?.close()
            Native.log("enhancing: ${r.name}: ${why.ifEmpty { "$threads threads" }}")
            return why
        }

        // (before Android 11 it does not say: then it counts)
        private val crashed by lazy {
            Build.VERSION.SDK_INT < 30 || ctx.getSystemService(ActivityManager::class.java)
                .getHistoricalProcessExitReasons(null, 0, 1).firstOrNull()?.let { ownFault(it.reason) } == true
        }

        override fun piece(): Piece = synchronized(lock) {
            if (open == null) Piece("stopped", 0, 0, 0.0, "")   // (letGo)
            else JSONObject(Native.enhancePiece()).run { Piece(getString("what"), getInt("done"), getInt("pieces"), getDouble("seconds"), getString("why")) }
        }
        override fun close() = synchronized(lock) { Native.enhanceClose(); open = null }

        override fun finish(r: Recording, seconds: Double): Check {
            val c = recordings.isLike(r) { watching || recording || stopping }   // (seconds of reading: not on the files' thread, a recording could not begin)
            return if (c == Check.LIKE && !onFiles { recordings.endEnhanced(r, seconds, !prefs.keepOriginal) }) Check.UNREADABLE else c
        }
        override fun ready(r: Recording) = recordings.tries(r).due(System.currentTimeMillis())
        override fun trouble(r: Recording) = onFiles { recordings.trouble(r) }
        override fun fine(r: Recording) = onFiles { recordings.fine(r) }
        override fun leave(r: Recording, why: String) { onFiles { recordings.leave(r, why) } }
        override fun drop(r: Recording) { onFiles { recordings.dropEnhanced(r) } }
    }
}
