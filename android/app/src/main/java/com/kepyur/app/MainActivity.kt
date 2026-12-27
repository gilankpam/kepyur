package com.kepyur.app

import android.Manifest
import android.annotation.SuppressLint
import android.app.Activity
import android.app.AlertDialog
import android.app.PendingIntent
import android.app.PictureInPictureParams
import android.content.ActivityNotFoundException
import android.content.BroadcastReceiver
import android.content.ClipData
import android.content.ClipboardManager
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.content.pm.PackageManager
import android.content.res.Configuration
import android.graphics.Color
import android.graphics.Rect
import android.hardware.usb.UsbDevice
import android.hardware.usb.UsbDeviceConnection
import android.hardware.usb.UsbManager
import android.net.Uri
import android.os.BatteryManager
import android.os.Build
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.os.PowerManager
import android.os.SystemClock
import android.provider.Settings
import android.util.Rational
import android.view.Gravity
import android.view.SurfaceHolder
import android.view.SurfaceView
import android.view.View
import android.view.ViewConfiguration
import android.view.ViewGroup
import android.view.WindowInsets
import android.view.WindowInsetsController
import android.view.WindowManager
import android.view.animation.AccelerateInterpolator
import android.view.animation.DecelerateInterpolator
import android.widget.FrameLayout
import android.widget.Toast
import org.json.JSONObject
import java.util.concurrent.Executors
import kotlin.math.abs

/**
 * kepyur: one screen. The video fills it; around and over it static, a warning glow and the HUD (Hud).
 * Start-up and errors show a status card, then the last channel watched comes back by itself (none: the scan screen).
 * The scan screen is the channel panel docked on the right with the band's spectrum on the left: opening it starts the
 * looping scan; a pick watches, leaving without one goes back to the channel watched before (none: idle, the panel
 * held open as the start screen). A tap on the picture shows or hides Channels / HUD / Settings / Picture (its
 * sliders over the video); a drag on the HUD moves it; a swipe in from the right edge opens the scan screen.
 * With no adapter it is the same view: the last frame, or static when there was none, the red glow and "Adapter unplugged",
 * and all of the menu but Channels. Plugged in, the radio starts and goes to the last channel.
 * Home while watching: the video goes on in a small window (picture in picture; not on the Quest).
 *
 * Test mode (for the first hardware check):  adb shell am start -n com.kepyur.app/.MainActivity --es mode usbtest
 */
open class MainActivity : Activity() {
    private val tag = "kepyur"
    private val ui = Handler(Looper.getMainLooper())
    private val worker = Executors.newSingleThreadExecutor()
    private lateinit var usb: UsbManager

    internal var state = AppState.NO_ADAPTER
    private var errorTitle = ""
    private var errorDetail = ""
    private var errorBody = ""
    private var device: UsbDevice? = null
    private var conn: UsbDeviceConnection? = null
    private var expectReenumerate = false
    private var mode = "normal"
    private val testPlan = ArrayDeque<Pair<Int, Double>>()
    private var testRunning = false
    private val testResults = mutableListOf<String>()

    // views
    internal lateinit var root: FrameLayout
    private lateinit var videoFrame: AspectFrame
    internal lateinit var overlay: AspectFrame  // static, over the picture: the same shape
    private lateinit var pictureLayer: FrameLayout   // one layer so the channel panel can slide the picture and its overlays together
    internal lateinit var glow: Glow
    internal lateinit var hud: Hud
    internal var lastHud: Pair<VideoState, RadioStatus>? = null
    internal var carded = false   // the status card is up
    private var fit = Fit(1f)     // the HUD's on this screen
    private lateinit var controls: Controls
    private lateinit var sliders: PictureSliders   // the phone's; the Quest's are in its strip
    internal var statsOn = false   // not saved
    internal open val records get() = true   // it has the record button and the recordings
    internal var dvr: Dvr? = null; private set
    internal var gallery: GalleryScreen? = null; private set
    private var player: PlayerScreen? = null   // over the gallery
    internal var pill: RecordPill? = null; private set
    private lateinit var staticView: StaticView
    private val tracker = SignalTracker()
    private var lastWatchKey = ""
    internal lateinit var card: StatusCard
    internal lateinit var panel: ChannelPanel   // the Quest swaps in its window's
    internal var panelHeld = false   // the panel is the start screen (nothing to go back to): it can't be closed
    internal lateinit var spectrum: SpectrumPane       // the Quest swaps in its window's
    internal lateinit var baseSpectrum: SpectrumPane   // the one in root, beside the panel
    internal var scanSession = false   // the scan screen opened and no pick since: leaving goes back to resumeHz
    internal var resumeHz: Double? = null   // what was watched when the scan screen opened
    internal var panelShown = false
    private var lastJson = "{}"  // the last status, replayed while there is no radio
    private val frozen get() = keepsVideo(state)   // no adapter, or plugged in and starting
    internal val channels by lazy { parseChannels(Native.channels()) }
    private val decel = DecelerateInterpolator()
    private val accel = AccelerateInterpolator()
    private var watchingHz = 0.0

    private val permAction = "com.kepyur.app.USB_PERMISSION"

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        usb = getSystemService(USB_SERVICE) as UsbManager
        mode = intent?.getStringExtra("mode") ?: "normal"
        Native.init(getExternalFilesDir(null)!!.absolutePath + "/kepyur.log")
        Native.setStrips(prefs.strips)  // the native Radio lives for the whole process
        Native.setStabilize(prefs.stabilize)
        Native.setRidge(prefs.ridge)
        look()
        Native.setDiversity(diversityMode())
        Native.setWatchRate(rateSel(prefs.analogRate))
        Native.log("start, mode=$mode, ${Build.MANUFACTURER} ${Build.MODEL} Android ${Build.VERSION.RELEASE}")
        buildUi()
        val f = IntentFilter().apply {
            addAction(UsbManager.ACTION_USB_DEVICE_ATTACHED)
            addAction(UsbManager.ACTION_USB_DEVICE_DETACHED)
        }
        if (Build.VERSION.SDK_INT >= 33) {
            registerReceiver(usbReceiver, f, RECEIVER_EXPORTED)
            registerReceiver(permReceiver, IntentFilter(permAction), RECEIVER_NOT_EXPORTED)
        } else {
            registerReceiver(usbReceiver, f)
            registerReceiver(permReceiver, IntentFilter(permAction))
        }
        ui.post(poll)
        connect()
        intent?.let { debugExtras(it) }
    }

    override fun onNewIntent(intent: Intent) {
        super.onNewIntent(intent)
        intent.getStringExtra("mode")?.let { mode = it }
        if (intent.action == UsbManager.ACTION_USB_DEVICE_ATTACHED) connect()
        debugExtras(intent)
    }

    /** adb shell am start -n com.kepyur.app/.MainActivity --ei watchrate 1|2|3|-1 --ef gain 30 --ei antennas 1|2 --es diversity combine|best --ef record 3
     *  --es scan all                      scan (any value)
     *  --ef watch 5769                    tune there and decode it, found or not
     *  --ez front false|true              the picture through the compositor's queue, or the front buffer (default)
     *  --ez strips false|true             on the front buffer or a Quest layer: each field or frame whole, or in strips (until the
     *                                     setting, Video > Low latency, is next changed or the app restarted)
     *  --es dvr start|stop                 the record button
     *  --ez undc false|true               analog: the adapter's DC filter undone (Blind spot repair), on by default
     *  (gain 999: each system's own way again, the default; < 0: the chip's AGC) */
    private fun debugExtras(i: Intent) {
        if (i.hasExtra("front")) {
            front = i.getBooleanExtra("front", true)
            videoView?.holder?.let { giveSurface(it) }
            Native.log("debug: front buffer $front")
        }
        if (i.hasExtra("strips")) {
            Native.setStrips(i.getBooleanExtra("strips", true))
            Native.log("debug: strips ${i.getBooleanExtra("strips", true)}")
        }
        i.getStringExtra("dvr")?.let { want -> dvr?.let { if (it.on != (want == "start")) it.tap() } }
        if (i.hasExtra("undc")) {
            Native.setBlindSpotRepair(i.getBooleanExtra("undc", true))
            Native.log("debug: blind spot repair ${i.getBooleanExtra("undc", true)}")
        }
        if (i.hasExtra("scan") && state == AppState.RUNNING) {
            Native.log("debug: scan ${i.getStringExtra("scan")}")
            openScan()
        }
        if (i.hasExtra("watch") && state == AppState.RUNNING) {
            watchingHz = i.getFloatExtra("watch", 5769f) * 1e6
            Native.log("debug: watch ${watchingHz / 1e6} MHz")
            watch(watchingHz)
        }
        if (i.hasExtra("gain")) {
            val g = i.getFloatExtra("gain", -1f).toDouble()
            Native.setGain(g)
            Native.log("debug: gain ${if (g < 0) "AGC" else if (g >= 999) "auto" else "$g dB"}")
            if (watchingHz > 0 && state == AppState.RUNNING && !i.hasExtra("watchrate")) watch(watchingHz)
        }
        if (i.hasExtra("antennas") || i.hasExtra("diversity")) {  // (neither is stored: the setting is back at the next start)
            val mode = when {
                i.getStringExtra("diversity") == "best" -> Native.DIV_BEST
                i.getStringExtra("diversity") == "combine" || i.getIntExtra("antennas", 1) == 2 -> Native.DIV_COMBINE
                else -> Native.DIV_ONE
            }
            Native.setDiversity(mode)
            Native.log("debug: diversity $mode")
            if (watchingHz > 0 && state == AppState.RUNNING && !i.hasExtra("watchrate")) watch(watchingHz)
        }
        if (i.hasExtra("watchrate")) {
            val r = i.getIntExtra("watchrate", 2)
            Native.setWatchRate(r)
            Native.log("debug: watch rate_sel $r")
            if (watchingHz > 0 && state == AppState.RUNNING) watch(watchingHz)
        }
        if (i.hasExtra("record")) {
            val secs = i.getFloatExtra("record", 3f).toDouble()
            val name = "rec-" + java.text.SimpleDateFormat("HHmmss", java.util.Locale.US).format(java.util.Date())
            Native.record(secs, getExternalFilesDir(null)!!.absolutePath + "/" + name)
        }
    }

    override fun onResume() {
        super.onResume()
        hideSystemBars()
    }

    // ---------------------------------------------------------------------------------------- picture in picture
    private val hasPip by lazy { videoView != null && packageManager.hasSystemFeature(PackageManager.FEATURE_PICTURE_IN_PICTURE) }
    // (not from the gallery: Home there leaves the phone to the recordings, unless one is being made)
    private val pipReady get() = hasPip && state == AppState.RUNNING && watched != null && !rests(false, gallery != null, dvr?.busy == true)
    private var pipSet: PictureInPictureParams? = null

    private fun pipParams() = PictureInPictureParams.Builder()
        .setAspectRatio(if (prefs.wide) Rational(16, 9) else Rational(4, 3))
        .setSourceRectHint(Rect().also { videoFrame.getGlobalVisibleRect(it) })
        .apply { if (Build.VERSION.SDK_INT >= 31) setAutoEnterEnabled(pipReady) }.build()

    /** What Home does, for Android 12 on, which has to know it ahead. */
    private fun updatePip() {
        if (Build.VERSION.SDK_INT < 31 || !hasPip || isInPictureInPictureMode) return
        val p = pipParams()
        if (p != pipSet) { pipSet = p; setPictureInPictureParams(p) }
    }

    override fun onUserLeaveHint() {
        super.onUserLeaveHint()
        if (Build.VERSION.SDK_INT < 31 && pipReady) enterPictureInPictureMode(pipParams())
    }

    override fun onPictureInPictureModeChanged(on: Boolean, c: Configuration) {
        super.onPictureInPictureModeChanged(on, c)
        Native.log("picture in picture ${if (on) "on" else "off"}")
        if (on) { closeTune(); closeSettings(); closeGallery(); controls.hide(); sliders.hide(); dropDrag(); if (panelShown) showPanel(false) }
        videoView?.holder?.let { giveSurface(it) }
        placePicture()
        updatePip()   // expanded: the radio may have gone meanwhile
    }

    // the small window through the compositor's queue: it is not at the display's own size, and its latency does not matter
    private fun giveSurface(h: SurfaceHolder) {
        if (!h.surface.isValid) return
        val direct = front && !isInPictureInPictureMode
        if (direct && queued) {   // hidden and shown: a new surface, which comes back here (surfaceCreated)
            queued = false
            videoView?.run { visibility = View.INVISIBLE; visibility = View.VISIBLE }
            return
        }
        queued = !direct
        Native.setSurface(h.surface, direct)
    }

    override fun onStart() {
        super.onStart()
        hidden = false; updateRest()
        gallery?.load()   // (another app may have deleted some)
    }

    private var hidden = true
    private var resting = false
    private var recorded = false
    /** Where nobody sees the live picture the phone has better things to do (the recordings) than to decode it. */
    private fun updateRest() {
        val d = dvr ?: return
        val rest = rests(hidden, gallery != null, d.busy)
        if (resting && !rest) tracker.tuned(SystemClock.elapsedRealtime(), resumed = true)   // no "Signal lost" for it
        resting = rest
        Native.setRest(rest)   // (each time: the radio may be another one)
        Enhancer.watching = watches(hidden, gallery != null, player?.comparing == true, state == AppState.OPENING || state == AppState.RUNNING)
        player?.recording(d.busy)
        Enhancer.recording = d.busy
        if (recorded && !d.on) gallery?.load()   // (it ended by itself; the list is read after its files are done)
        recorded = d.on
    }

    override fun onStop() {
        dropDrag()
        dvr?.stop(EndedBy.HIDDEN)
        hidden = true; updateRest()
        if (dvr != null) Enhancer.poke(this)   // (now: soon Android would refuse it)
        super.onStop()
    }

    override fun onDestroy() {
        ui.removeCallbacksAndMessages(null)
        player?.close()
        unregisterReceiver(usbReceiver)
        unregisterReceiver(permReceiver)
        worker.execute { Native.close() }
        conn?.close()
        super.onDestroy()
    }

    // ---------------------------------------------------------------------------------------- USB
    private fun ours(d: UsbDevice) = // T4U v3, T3U, T3U Plus; BUFFALO WI-U3-866DHP; Realtek's own 8812BU id
        (d.vendorId == 0x2357 && d.productId in setOf(0x0115, 0x012d, 0x0138)) ||
            (d.vendorId == 0x0411 && d.productId == 0x03d0) ||
            (d.vendorId == 0x0bda && d.productId == 0xb812)

    internal fun connect() {
        if (state == AppState.OPENING || state == AppState.RUNNING) return
        val d = usb.deviceList.values.firstOrNull { ours(it) }
        if (d == null) {
            setState(if (expectReenumerate) AppState.SWITCHING else AppState.NO_ADAPTER)
            return
        }
        device = d
        if (!usb.hasPermission(d)) {
            setState(AppState.PERMISSION)
            val pi = PendingIntent.getBroadcast(
                this, 0, Intent(permAction).setPackage(packageName),
                PendingIntent.FLAG_MUTABLE or PendingIntent.FLAG_UPDATE_CURRENT
            )
            usb.requestPermission(d, pi)
            return
        }
        val c = usb.openDevice(d)
        if (c == null) {
            fail("Could not open the adapter", "Is another app using it? Close other USB or Wi-Fi tools, then unplug the adapter and plug it back in.", "UsbManager.openDevice returned null")
            return
        }
        conn = c
        val fd = c.fileDescriptor
        Native.log("adapter ${d.deviceName} ${"%04x:%04x".format(d.vendorId, d.productId)} fd=$fd")
        setState(AppState.OPENING)
        worker.execute {
            val sw = Native.usb3Switch(fd)
            if (sw.startsWith("requested")) {
                // the adapter drops off the bus and comes back as SuperSpeed: a new device, a new permission
                ui.post {
                    expectReenumerate = true
                    c.close(); conn = null
                    setState(AppState.SWITCHING)
                    ui.removeCallbacks(switchTimeout)
                    ui.postDelayed(switchTimeout, 4000)
                }
                return@execute
            }
            val err = Native.open(fd)
            ui.post {
                expectReenumerate = false
                when {
                    err.isNotEmpty() -> fail("The radio did not start", "Unplug the adapter, plug it back in and try again.", err)
                    !Native.superspeed() -> setState(AppState.USB2)
                    else -> {
                        val back = frozen
                        setState(AppState.RUNNING)
                        startWork()
                        // the radio is up (an app start, a replug): back to the last channel; the scan screen
                        // is for when nothing was ever watched
                        if (mode != "usbtest") prefs.last?.let { pick(it, resumed = back) } ?: openScan()
                    }
                }
            }
        }
    }

    // On a Quest 3S about half the switches never come back: the adapter is on, but its USB 3 link does not come up,
    // and only a replug (its power off) ends that. Good ones take 0.5 s, a few up to 3 s; a later one still connects.
    private val switchTimeout = Runnable {
        if (state != AppState.SWITCHING) return@Runnable
        if (usb.deviceList.values.any { ours(it) }) { connect(); return@Runnable }
        expectReenumerate = false
        fail("The adapter is stuck", "Unplug the adapter, wait 3 seconds, then plug it back in. It can take a few tries.",
            "It did not come back after the switch to USB 3")
    }

    private fun startWork() {
        if (mode == "usbtest") {
            testPlan.clear(); testResults.clear()
            testPlan.add(1 to 60.0)   // 40 MS/s for 60 s
            testPlan.add(2 to 60.0)   // 20 MS/s for 60 s
            nextTest()
        }   // otherwise the channel panel (sheetFor) offers the scan
    }

    private fun nextTest() {
        val t = testPlan.removeFirstOrNull()
        if (t == null) {
            testRunning = false
            Native.log("usbtest: all done: ${testResults.joinToString(" | ")}")
            mode = "normal"
            // no scan, no panel under an open Settings: back to the last channel, else idle
            val last = prefs.last
            Native.log("usbtest: " + if (last != null) "back to the last channel" else "idle")
            if (last != null) pick(last)
            return
        }
        testRunning = true
        Native.log("usbtest: rate_sel ${t.first} for ${t.second} s")
        Native.streamTest(t.first, t.second)
    }

    private fun closeRadio() {
        worker.execute { Native.close() }
        conn?.close(); conn = null
    }

    private val usbReceiver = object : BroadcastReceiver() {
        override fun onReceive(ctx: Context, i: Intent) {
            val d: UsbDevice? = if (Build.VERSION.SDK_INT >= 33)
                i.getParcelableExtra(UsbManager.EXTRA_DEVICE, UsbDevice::class.java)
            else @Suppress("DEPRECATION") i.getParcelableExtra(UsbManager.EXTRA_DEVICE)
            if (d == null || !ours(d)) return
            when (i.action) {
                UsbManager.ACTION_USB_DEVICE_DETACHED -> {
                    Native.log("adapter detached${if (expectReenumerate) " (USB 3 switch)" else ""}")
                    if (!expectReenumerate) endTest()
                    dvr?.stop(EndedBy.ADAPTER)
                    if (state == AppState.RUNNING || state == AppState.OPENING || state == AppState.USB2) closeRadio()
                    if (!expectReenumerate) setState(AppState.NO_ADAPTER)
                }
                UsbManager.ACTION_USB_DEVICE_ATTACHED -> {
                    Native.log("adapter attached")
                    if (state != AppState.RUNNING && state != AppState.OPENING) {
                        state = AppState.NO_ADAPTER
                        connect()
                    }
                }
            }
        }
    }

    private val permReceiver = object : BroadcastReceiver() {
        override fun onReceive(ctx: Context, i: Intent) {
            val ok = i.getBooleanExtra(UsbManager.EXTRA_PERMISSION_GRANTED, false)
            Native.log("usb permission ${if (ok) "granted" else "denied"}")
            if (ok) {
                state = AppState.NO_ADAPTER
                connect()
            } else fail("Permission was denied", "Kepyur needs the adapter to receive video. Try again and tap Allow when Android asks.", "USB permission denied")
        }
    }

    // every tune restarts the tracker's "tuning" and "back" timers
    private fun watch(hz: Double, resumed: Boolean = false) {
        dvr?.tuning(hz)
        endTest(); tracker.tuned(SystemClock.elapsedRealtime(), resumed); Native.watch(hz)
    }

    // a USB test cut short (unplug, a scan or watch): not rerun on the next open, the start panel back
    private fun endTest() {
        if (mode != "usbtest") return
        Native.log("usbtest: interrupted")
        testRunning = false; testPlan.clear(); mode = "normal"
    }

    // a row or Last used: the user's own choice
    internal fun pick(t: Tuned, resumed: Boolean = false) {
        if (state != AppState.RUNNING) return
        scanSession = false; resumeHz = null   // a pick ends the scan session: nothing to go back to
        watch(t.hz, resumed && t == watched)   // (the frozen picture is that channel's)
        watchingHz = t.hz
        prefs.remember(t)
        showPanel(false)
    }

    /** The scan screen: the looping scan, nothing watched. A new session remembers what was watched to go back to. */
    internal fun openScan() {
        if (state != AppState.RUNNING) return
        endTest()
        if (!scanSession) {
            resumeHz = if (watched != null) watchingHz else null
            scanSession = true
        }
        dvr?.stop(EndedBy.SCAN)
        Native.survey(prefs.lowBand)
        showPanel(true)
    }

    /** Back, the panel's close, a tap beside it: no pick, so back to what was watched before the scan (none: idle). */
    internal fun leaveScan() {
        if (!scanSession) { showPanel(false); return }
        scanSession = false
        resumeHz?.let { pick(Tuned(it)) } ?: Native.stopScan()
    }

    internal var tune: TuneScreen? = null
    internal var watched: Tuned? = null   // from the last status, for the tune screen's tuned cell

    internal open fun closeTune() { tune?.let { root.removeView(it) }; tune = null }

    internal fun newTune(ctx: Context) = TuneScreen(ctx, channels, prefs.recent, watched,
        { picked -> closeTune(); pick(picked) },
        { closeTune(); showPanel(true) })   // back: the channel list, as it was

    internal open fun openTune() {
        if (state != AppState.RUNNING || tune != null) return
        val t = newTune(this)
        tune = t
        // above the video and the panel; the status card stays on top
        root.addView(t, root.indexOfChild(card), FrameLayout.LayoutParams(-1, -1))
    }

    internal fun fail(title: String, body: String, detail: String) {
        errorTitle = title; errorDetail = detail; errorBody = body
        Native.log("error: $title: $detail")
        setState(AppState.ERROR)
    }

    // ---------------------------------------------------------------------------------------- polling
    private var polls = 0
    private val poll = object : Runnable {
        override fun run() {
            if (state == AppState.RUNNING) render(Native.status())
            else if (frozen) renderFrozen()
            dvr?.poll(if (state == AppState.RUNNING) lastRs?.watch else null)
            showPill()
            updateRest()
            // (without an adapter; or what it waited for is over. Not in flight: it asks Android about every recording)
            if (dvr != null && !hidden && !Enhancer.watching && !Enhancer.recording && ++polls % 20 == 0) Enhancer.poke(this@MainActivity)
            ui.postDelayed(this, 250)
        }
    }

    // the last watch as it was; of a scan or a test nothing is left
    private fun renderFrozen() = render(if (watched != null) lastJson else "{}")

    private fun render(json: String) {
        lastJson = json
        val s = JSONObject(json)
        val m = s.optString("mode")
        val rs = parseStatus(json)
        lastRs = rs
        testLine = if (m == "test") (s.optJSONObject("test")?.let { "%.0f MS/s  %.0f s  banks %d / %d  gaps %d  restarts %d  dropped %d".format(java.util.Locale.US,
            it.optDouble("rate_msps"), it.optDouble("seconds"), it.optLong("banks"), it.optLong("expected"),
            it.optLong("seq_gaps"), it.optLong("restarts"), it.optLong("queue_dropped")) } ?: "Starting\u2026") else if (testRunning) "Starting\u2026" else null
        settings?.refresh(state == AppState.RUNNING, testLine)
        watchingHz = if (m == "watch") s.optDouble("watch_hz") else watchingHz
        pace(rs)
        // a changed channel (scan end, Stop, a pick) is a new tune: no "Signal lost" for it
        val watching = if (m == "watch") rs.watch?.let { Tuned(it.mhz * 1e6) } else null
        watched = watching
        val key = watching?.hz?.toString() ?: ""
        // and a scan's (or Stop's) pick is remembered like the user's own
        if (key != lastWatchKey && watching != null) { tracker.tuned(SystemClock.elapsedRealtime()); prefs.remember(watching) }
        lastWatchKey = key
        val v = tracker.update(rs, SystemClock.elapsedRealtime(), frozen, state).let { if (resting) atRest(it) else it }
        showHud(v, rs)
        staticView.running = v.showStatic
        // the usb test runs idle: the panel stays out of its way
        val sheet = if (testRunning) Sheet.NONE else sheetFor(state, m)
        panelHeld = !frozen && panelHeldFor(sheet, scanSession, resumeHz != null)
        panel.closable = !panelHeld
        if (panelHeld && !panelShown) showPanel(true)
        // test sequencing
        if (testRunning && m == "idle") {
            s.optJSONObject("test")?.let { if (it.optBoolean("done")) { testResults.add(it.toString()); nextTest() } }
        }
        panel.render(rs, watching, channels, prefs.last, prefs.wide, prefs.lowBand)
        if (spectrum.isShown) {   // not into a hidden pane (the Quest's, while its menu is closed or on another page)
            val axis = spectrumAxis(prefs.lowBand)
            spectrum.show(parseSpectrum(Native.spectrum(axis.start, axis.endInclusive)), rs.pilots, prefs.lowBand,
                (resumeHz ?: prefs.last?.hz)?.div(1e6), channels)
        }
        updatePip()
        rendered(rs)
    }

    internal open fun showHud(v: VideoState, rs: RadioStatus) {
        lastHud = v to rs
        glow.show(v.edge, v.pulse)
        controls.setChannel(v.channel.substringBefore(" ·"))
        placeControls()
        drawHud()
    }

    /** The side of the picture the HUD is on, or would be dropped at. */
    internal open val hudPos: Pos get() = drag.to ?: posOf(prefs.readoutPos)
    /** Held, it was taken from there. */
    internal open val hudFrom: Pos? get() = drag.from
    internal open val hudHot get() = false
    internal open val plate get() = false

    internal fun drawHud() {
        val (v, rs) = lastHud ?: return
        if (carded) return
        val small = isInPictureInPictureMode   // no room but for the pill's title
        val stats = statsOn && !panelShown && !small
        hud.show(HudState(if (small) v.copy(pill = v.pill?.copy(detail = "")) else v, hudPos, plate,
            prefs.readout && !panelShown && !small, if (stats) sysStats(rs) else emptyList(), if (stats) stageStats(rs) else emptyList(),
            hot = hudHot, from = hudFrom,
            battery = getSystemService(BatteryManager::class.java).getIntProperty(BatteryManager.BATTERY_PROPERTY_CAPACITY).takeIf { it in 0..100 },
            wide = prefs.wide, aside = if (controls.up) (dpi(CONTROLS_W) + controlsMargin) / fit.px else 0f))
    }

    private val drag = HudDrag()
    private val finger = FirstFinger()

    /** Where a finger takes the HUD; null: it is not shown. */
    private fun hudBox(): Box? {
        val v = lastHud?.first ?: return null
        if (carded || panelShown || !prefs.readout) return null
        return hudLayout(posOf(prefs.readoutPos), v.antennas.size, plate, prefs.wide, fit).readout
    }

    /** The HUD goes back where it was taken from. */
    private fun dropDrag() {
        if (drag.from != null) finger.drop()
        drag.cancel()
        drawHud()
    }

    /** The status card comes or goes: nothing around it, and no 2 s hold of the glow. */
    internal open fun cardUp(up: Boolean) {
        carded = up
        showPill()
        if (up) { hud.show(null); glow.clear() }
    }

    /** The end of each status render. */
    internal open fun rendered(rs: RadioStatus) {}

    // ---------------------------------------------------------------------------------------- UI
    private fun setState(s: AppState) {
        state = s
        dropDrag()
        controls.setRadio(s == AppState.RUNNING)
        if (s != AppState.RUNNING) { closeTune(); if (panelShown) showPanel(false) }   // no stale panel after a replug
        if (s == AppState.RUNNING || frozen) { card.visibility = View.GONE; cardUp(false) } else {
            closeSettings(); closeGallery(); controls.hide(); sliders.hide()
            card.visibility = View.VISIBLE
            staticView.running = false; cardUp(true)
        }
        val again = { c: Context -> primaryButton(c, "Try again", R.drawable.ic_refresh) { closeRadio(); state = AppState.NO_ADAPTER; connect() } }
        when (s) {
            AppState.USB2 -> showCard(CardSpec(R.drawable.ic_warning, Tone.CAUTION, "The adapter is running at USB 2",
                "Video needs USB 3. Plug it into a USB-C port that supports USB 3, with a USB 3 OTG cable (look for the SS mark). Most charging cables and hubs are USB 2 only.",
                null, listOf(again, { c: Context -> secondaryButton(c, "How to check your cable") { showCableHelp(c) } })))
            AppState.ERROR -> showCard(CardSpec(R.drawable.ic_warning, Tone.CRITICAL, errorTitle, errorBody, errorDetail,
                listOf(again, { c: Context -> secondaryButton(c, "Copy details") { copyDetails(c) } })))
            else -> {}
        }
        if (frozen) renderFrozen()   // the pill at once
        updatePip()
    }

    /** The status card; its buttons are made for the context they show in. */
    internal open fun showCard(c: CardSpec) = card.show(c.icon, c.tone, c.title, c.body, c.detail, c.buttons.map { it(this) })

    internal fun showCableHelp(ctx: Context) {
        AlertDialog.Builder(ctx)
            .setTitle("How to check your cable")
            .setMessage("USB 3 cables and ports are marked SS (a USB symbol with \u201cSS\u201d, often blue inside). Use a USB 3 OTG cable from the adapter straight into a phone USB-C port that supports USB 3. A charging cable, a USB 2 OTG adapter or a hub usually means USB 2.")
            .setPositiveButton("OK", null).show()
    }

    internal fun copyDetails(ctx: Context) = copy(ctx, "Kepyur details", "$errorTitle\n$errorDetail\n\n${logReport()}", "Copied")

    /** Settings' Report a problem. */
    internal fun copyLog(ctx: Context) = copy(ctx, "Kepyur log", logReport(), "Log copied")

    private fun copy(ctx: Context, label: String, text: String, toast: String) {
        (getSystemService(CLIPBOARD_SERVICE) as ClipboardManager).setPrimaryClip(ClipData.newPlainText(label, text))
        Toast.makeText(ctx, toast, Toast.LENGTH_SHORT).show()
    }

    /** A header and the recent log, as one code block (Report.kt). */
    private fun logReport(): String {
        val header = listOf("Kepyur ${version()}", "${Build.MANUFACTURER} ${Build.MODEL}", "Android ${Build.VERSION.RELEASE}", adapterLabel())
            .filter { it.isNotBlank() }.joinToString(" · ")
        return reportText(header, logTail(getExternalFilesDir(null)!!))
    }

    private fun version() = packageManager.getPackageInfo(packageName, 0).versionName ?: ""
    private fun adapterLabel() = lastRs?.takeIf { it.chip.isNotEmpty() }?.let { "${it.chip} · USB ${if (it.usb3) 3 else 2}" } ?: ""

    @SuppressLint("ClickableViewAccessibility")
    private fun buildUi() {
        root = FrameLayout(this).apply { setBackgroundColor(Color.BLACK) }
        videoFrame = AspectFrame(this, aspect)
        videoFrame.addView(makeVideo(), FrameLayout.LayoutParams(-1, -1))
        pictureLayer = FrameLayout(this)
        pictureLayer.addView(videoFrame, FrameLayout.LayoutParams(-1, -1, Gravity.CENTER))
        overlay = AspectFrame(this, aspect)
        staticView = StaticView(this)
        overlay.addView(staticView, FrameLayout.LayoutParams(-1, -1))
        pictureLayer.addView(overlay, FrameLayout.LayoutParams(-1, -1, Gravity.CENTER))
        glow = Glow(this)
        hud = Hud(this)
        for (v in listOf(glow, hud)) pictureLayer.addView(v, FrameLayout.LayoutParams(-1, -1))
        root.addView(pictureLayer, FrameLayout.LayoutParams(-1, -1))
        controls = Controls(this, { openScan() }, { prefs.readout = !prefs.readout; settingChanged("readout") },
            if (records) ({ openGallery() }) else null, { openSettings() }, { openSliders() }, { drawHud() })
        controls.setHud(prefs.readout)
        root.addView(controls, FrameLayout.LayoutParams(-2, -2))
        if (records) {
            pill = RecordPill(this) { dvr?.tap() }.also {
                root.addView(it, FrameLayout.LayoutParams(-2, -2, Gravity.TOP or Gravity.END))
                dvr = Dvr(this, prefs, it)
            }
        }
        sliders = PictureSliders(this, { i, v -> prefs.setLook(i, v); look() }, { prefs.wide = it; placePicture() }, { sliders.hide() })
        root.addView(sliders, FrameLayout.LayoutParams(-1, -1))

        // width 0 until the first layout sizes it, so it never flashes in; the spectrum fills what the panel leaves
        spectrum = newSpectrum(this).apply { visibility = View.GONE; alpha = 0f }
        baseSpectrum = spectrum
        root.addView(spectrum, FrameLayout.LayoutParams(0, -1, Gravity.START))
        panel = newPanel(this)
        root.addView(panel, FrameLayout.LayoutParams(0, -1, Gravity.END))

        // a swipe in from the right edge: show the list, also over the HUD; a drag that starts on the rest of the HUD moves
        // it; else a tap: hide the list
        val slop = ViewConfiguration.get(this).scaledTouchSlop
        var downX = 0f; var downY = 0f
        fun atEdge(x: Float) = x > root.width - dp(48f)
        root.setOnTouchListener { _, e ->
            val (touch, x, y) = finger.on(e)
            val ux = fit.visible.l + x / fit.px; val uy = fit.visible.t + y / fit.px
            when (touch) {
                Touch.DOWN -> { downX = x; downY = y; drag.down(ux, uy, hudBox().takeUnless { atEdge(x) }, posOf(prefs.readoutPos)) }
                Touch.MOVE -> {
                    val was = drag.to
                    if (drag.move(ux, uy, slop / fit.px, prefs.wide)) {
                        if (was == null) controls.hide()
                        if (was != drag.to) drawHud()
                        if (was == null) hud.carry(fit.visible.l + downX / fit.px, fit.visible.t + downY / fit.px)
                        hud.carry(ux, uy)
                    }
                }
                Touch.UP -> {
                    val to = drag.up()
                    val dx = x - downX; val dy = y - downY
                    if (to != null) { prefs.readoutPos = to.pref; placeControls(); drawHud() }
                    else if (atEdge(downX) && dx < -dp(60f) && abs(dy) < abs(dx)) openScan()
                    else if (abs(dx) < dp(10f) && abs(dy) < dp(10f)) {
                        if (!panelShown) controls.toggle() else if (!panelHeld) leaveScan()
                    }
                }
                Touch.CANCEL -> dropDrag()
                Touch.NONE -> {}
            }
            true
        }
        card = StatusCard(this)
        root.addView(card, FrameLayout.LayoutParams(-1, -1))   // above everything, hidden while running
        root.addOnLayoutChangeListener { _, _, _, r, b, _, _, oldR, oldB -> if (r != oldR || b != oldB) layoutPanel() }
        showRoot(root)
    }

    /** Where the screen goes: the activity's window here. */
    internal open fun showRoot(root: FrameLayout) = setContentView(root)

    /** The picture's view: a SurfaceView the radio draws into. */
    internal open fun makeVideo(): View {
        return SurfaceView(this).also { videoView = it }.apply {
            holder.addCallback(object : SurfaceHolder.Callback {
                override fun surfaceCreated(h: SurfaceHolder) = giveSurface(h)
                override fun surfaceChanged(h: SurfaceHolder, f: Int, w: Int, ht: Int) = giveSurface(h)
                override fun surfaceDestroyed(h: SurfaceHolder) { queued = false; Native.setSurface(null, front) }
            })
        }
    }

    // The display's refresh follows the video as the Quest's does (quest/refresh_rate.hpp: a whole multiple of the
    // measured fps, a new rate taken after 3 s), asked as this window's mode. Battery Saver, heat and the phone's own
    // refresh setting still come first: a hot vivo V2413 holds 90 Hz whatever is asked.
    private var shownHz = 0f               // last told to the screen (Native.setRefresh)
    private var videoView: SurfaceView? = null   // null: no phone picture (the Quest asks its headset, QuestXr)
    private var queued = false             // the surface was drawn into by the CPU, which keeps it: EGL cannot take it any more
    private var front = true               // debug (--ez front false): through the compositor's queue

    /** Each status: the display's mode for the video, and its actual rate for the latency's "screen" stage. */
    private fun pace(rs: RadioStatus) {
        if (videoView == null) return
        @Suppress("DEPRECATION") val d = windowManager.defaultDisplay
        val now = d.mode
        val modes = d.supportedModes.filter { it.physicalWidth == now.physicalWidth && it.physicalHeight == now.physicalHeight }
        val fps = videoFps(rs)
        val hz = Native.refreshFor(modes.map { it.refreshRate }.toFloatArray(), fps)
        modes.firstOrNull { it.refreshRate == hz }?.let { m ->
            window.attributes = window.attributes.apply { preferredDisplayModeId = m.modeId }
            Native.log("display: holding mode ${m.modeId} ($hz Hz) for the video's $fps fps")
        }
        if (d.refreshRate != shownHz) { shownHz = d.refreshRate; Native.setRefresh(shownHz) }
    }

    // Stop pauses the scan and keeps the session (and the screen); Scan starts it again
    internal fun newPanel(ctx: Context) = ChannelPanel(ctx, { p -> pick(Tuned(p.mhz * 1e6)) }, { openScan() }, { Native.stopScan() },
        { openTune() }, { leaveScan() }, { pick(it) }, { openSettings() }, Native::snapshot,
        if (menusOpenRecordings) ({ openGallery() }) else null)

    // a running scan goes over to the other band at once; a paused one when Scan starts it again
    internal fun newSpectrum(ctx: Context) = SpectrumPane(ctx, { p -> pick(Tuned(p.mhz * 1e6)) }, { on ->
        prefs.lowBand = on
        if (lastRs?.mode == "scan") Native.survey(on)
    })

    internal val prefs by lazy { Prefs(this) }

    internal var settings: SettingsScreen? = null
    private var lastRs: RadioStatus? = null
    private var testLine: String? = null

    @Deprecated("Deprecated in Java")
    override fun onBackPressed() {
        when {
            sliders.open -> sliders.hide()
            recordingsBack() -> {}
            gallery != null -> closeGallery()
            settings != null -> closeSettings()
            tune != null -> { closeTune(); showPanel(true) }
            panelShown && !panelHeld -> leaveScan()
            else -> @Suppress("DEPRECATION") super.onBackPressed()
        }
    }

    /** Back, in the player or in what the gallery has open; false: there was nothing of that, the gallery itself is to go. */
    internal fun recordingsBack(): Boolean {
        val p = player ?: return gallery?.back() == true
        if (!p.back()) closePlayer()
        return true
    }

    internal open fun closeSettings() { settings?.let { root.removeView(it) }; settings = null }

    internal fun newSettings(ctx: Context, quest: Boolean = false): SettingsScreen {
        return SettingsScreen(ctx, prefs, version(), { if (state == AppState.NO_ADAPTER) "No adapter" else adapterLabel() }, { settingChanged(it) }, { startUsbTest() }, { copyLog(ctx) },
            { settingsBack() }, quest, statsOn, { statsOn = it; drawHud() }, dvr?.recordings?.let { it::freeBytes },
            if (menusOpenRecordings) ({ openGallery() }) else null) { lastRs?.watchMsps ?: 0.0 }
    }

    private fun diversityMode() = if (prefs.diversity == "best") Native.DIV_BEST else Native.DIV_COMBINE

    internal open fun settingChanged(key: String) {
        when (key) {
            "readout" -> { controls.setHud(prefs.readout); drawHud() }
            "diversity" -> { Native.setDiversity(diversityMode()); Native.log("settings: diversity ${prefs.diversity}") }
            "strips" -> { Native.setStrips(prefs.strips); Native.log("settings: strips ${prefs.strips}") }  // (from the next field or frame)
            "analog_rate" -> { Native.setWatchRate(rateSel(prefs.analogRate)); Native.log("settings: analog rate ${prefs.analogRate}") }
            "ridge" -> { Native.setRidge(prefs.ridge); Native.log("settings: weak signal boost ${prefs.ridge}") }
            "auto_enhance" -> { Native.log("settings: auto enhance ${prefs.autoEnhance}"); Enhancer.halt(); Enhancer.poke(this); askNext() }
            "keep_original" -> Native.log("settings: keep the original ${prefs.keepOriginal}")
            "stabilize" -> { Native.setStabilize(prefs.stabilize); Native.log("settings: stabilize ${prefs.stabilize}") }  // (from the next field)
        }
        // the decoder is rebuilt by a new watch; the readout follows prefs on the next poll
        // (watchingHz outlives the watch: only a watch in the last status is rebuilt)
        if ((key == "diversity" || key == "analog_rate") && lastRs?.watch != null && state == AppState.RUNNING) watch(watchingHz)
    }

    private var askedFor = false   // the user has a recording enhanced by hand
    /** Android's questions, for Auto enhance and for one enhanced by hand, one after the other. */
    internal open fun askNext() {
        val notes = Asked(prefs.askedNotes, Build.VERSION.SDK_INT < 33 || checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) == PackageManager.PERMISSION_GRANTED)
        val back = Asked(prefs.askedBackground, getSystemService(PowerManager::class.java).isIgnoringBatteryOptimizations(packageName))
        when (asks(prefs.autoEnhance || askedFor, notes, back)) {
            Ask.NOTIFICATION -> { prefs.askedNotes = true; if (Build.VERSION.SDK_INT >= 33) requestPermissions(arrayOf(Manifest.permission.POST_NOTIFICATIONS), 1) }
            Ask.BACKGROUND -> {
                prefs.askedBackground = true
                try { startActivity(Intent(Settings.ACTION_REQUEST_IGNORE_BATTERY_OPTIMIZATIONS, Uri.parse("package:$packageName"))) }
                catch (e: ActivityNotFoundException) { Native.log("enhancing: this phone has no question for the background") }
            }
            null -> {}
        }
    }
    override fun onRequestPermissionsResult(code: Int, what: Array<String>, given: IntArray) { super.onRequestPermissionsResult(code, what, given); askNext() }

    /** Settings' Back. */
    internal open fun settingsBack() = closeSettings()

    internal fun startUsbTest() {
        if (state != AppState.RUNNING) return   // the test needs the radio (the Quest's Settings opens without it)
        dvr?.stop(EndedBy.SCAN)
        if (!testRunning) {   // a second tap before the next status would restart the plan
            mode = "usbtest"; startWork()
            settings?.refresh(true, "Starting\u2026")
        }
    }

    internal fun look() { val (b, c, s) = prefs.look; Native.setLook(b, c, s) }

    private fun openSliders() {
        controls.hide()
        sliders.show(posOf(prefs.readoutPos), prefs.look, prefs.wide)
    }

    /** The channel list and Settings lead to the recordings (else the phone's menu does). */
    internal open val menusOpenRecordings get() = false

    internal open fun openGallery() {
        val d = dvr ?: return
        if (gallery != null) return
        dropDrag(); controls.hide(); sliders.hide()
        root.addView(newGallery(this, d), root.indexOfChild(card), FrameLayout.LayoutParams(-1, -1))
    }

    /** To be put into a FrameLayout: the player goes over it there. */
    internal fun newGallery(ctx: Context, d: Dvr): GalleryScreen {
        if (gallery != null) dropGallery()   // (the Quest's old window may still have one)
        val g = GalleryScreen(ctx, d.recordings, d.files, { prefs.autoEnhance }, { d.busy }, object : GalleryActions {
            override fun open(e: Entry, compare: Boolean) = openPlayer(e, compare)
            override fun enhance(ids: List<String>) = enhanceNow(ids)
            override fun stop(id: String) = stopNow(id)
            override fun delete(all: List<Recording>) = deleteNow(all)
            override fun back() = galleryBack()
        })
        gallery = g
        updateRest(); Enhancer.poke(this)
        g.post { g.load() }   // (once it is in its window: the stills are read for one that is)
        return g
    }

    private fun enhanceNow(ids: List<String>) {
        Enhancer.askFor(this, ids); gallery?.load()
        askedFor = true; askNext()
    }

    private fun deleteNow(all: List<Recording>) {
        val d = dvr ?: return
        d.files.execute {
            val stay = all.count { Enhancer.letGo(it.id); !d.recordings.delete(it) }
            ui.post { gallery?.load(); if (stay > 0) Toast.makeText(gallery?.context ?: this, notDeletedText(stay), Toast.LENGTH_LONG).show() }
        }
    }

    private fun stopNow(id: String) { Enhancer.takeBack(this, id); gallery?.load() }

    private fun openPlayer(e: Entry, compare: Boolean) {
        val d = dvr ?: return; val g = gallery ?: return
        if (player != null) return
        val p = PlayerScreen(g.context, e, d.recordings, d.files, { prefs.autoEnhance }, { d.busy }, compare, object : PlayerActions {
            override fun back() = closePlayer()
            override fun enhance(id: String) = enhanceNow(listOf(id))
            override fun stop(id: String) = stopNow(id)
            override fun delete(r: Recording) { closePlayer(); deleteNow(listOf(r)) }
            override fun comparing() = updateRest()
        })
        player = p
        updateRest()   // (it may compare from the start)
        (g.parent as FrameLayout).run { addView(p, indexOfChild(g) + 1, FrameLayout.LayoutParams(-1, -1)) }
    }

    private fun View.leave() { (parent as? ViewGroup)?.removeView(this) }
    private fun closePlayer() { player?.let { it.close(); it.leave() } ?: return; player = null; updateRest() }
    internal fun dropGallery() { closePlayer(); gallery?.leave(); gallery = null; updateRest() }
    internal open fun closeGallery() = dropGallery()
    /** The gallery's Back. */
    internal open fun galleryBack() = closeGallery()

    internal open fun openSettings() {
        if (settings != null) return
        dropDrag(); sliders.hide()
        val s = newSettings(this)
        settings = s
        s.refresh(state == AppState.RUNNING, testLine)
        root.addView(s, root.indexOfChild(card), FrameLayout.LayoutParams(-1, -1))   // above the sheets, under the status card
    }

    private val aspect get() = if (prefs.wide) 16f / 9f else 4f / 3f

    /** The picture's shape, and around it the HUD's and the glow's place. */
    internal open fun placePicture() {
        if (root.width == 0 || root.height == 0) return
        videoFrame.aspect = aspect; overlay.aspect = aspect
        val w = root.width.toFloat(); val h = root.height.toFloat()
        fit = if (isInPictureInPictureMode) phoneFit(w, h, prefs.wide, PIP_HUD) else phoneFit(w, h, prefs.wide)
        hud.place(fit, phone = true)
        glow.place(fit, fit.visible, GLOW_PHONE)
        sliders.place(fit)
        showPill()
        drawHud()
    }

    /** The record button is there with the live picture (Settings and the like lie over it). */
    internal open fun showPill() { pill?.run {
        dotOnly = isInPictureInPictureMode
        visibility = if (carded || panelShown) View.GONE else View.VISIBLE
        val (end, top) = if (dotOnly) dpi(4f) to 0 else pillAt(fit, dp(1f))
        val lp = layoutParams as FrameLayout.LayoutParams
        if (lp.marginEnd != end || lp.topMargin != top) { lp.marginEnd = end; lp.topMargin = top; layoutParams = lp }
    } }

    private var controlsMargin = 0

    // Opposite the HUD, centred in the letterbox; over the picture's edge when the letterbox is too narrow.
    private fun placeControls() {
        val letterbox = (root.width - videoFrame.width) / 2
        val g = Gravity.CENTER_VERTICAL or if (posOf(prefs.readoutPos) == Pos.RIGHT) Gravity.START else Gravity.END
        val m = if (letterbox < dpi(CONTROLS_W + 8)) dpi(8f) else (letterbox - dpi(CONTROLS_W)) / 2
        val lp = controls.layoutParams as FrameLayout.LayoutParams
        if (lp.gravity == g && lp.marginStart == m && lp.marginEnd == m) return
        lp.gravity = g; lp.marginStart = m; lp.marginEnd = m
        controls.layoutParams = lp
        controlsMargin = m
    }

    private fun panelWidth() = maxOf(dpi(260f), root.width * 340 / 880)
    // the picture slides into its left letterbox so it sits flush with the screen edge, beside the panel
    private fun pictureShift() = -(root.width - videoFrame.width) / 2f

    internal open fun layoutPanel() {
        val w = panelWidth()
        panel.layoutParams = (panel.layoutParams as FrameLayout.LayoutParams).apply { width = w }
        panel.translationX = if (panelShown) 0f else w.toFloat()
        baseSpectrum.layoutParams = (baseSpectrum.layoutParams as FrameLayout.LayoutParams).apply { width = (root.width - w).coerceAtLeast(0) }
        pictureLayer.translationX = if (panelShown) pictureShift() else 0f
        placePicture()
    }

    internal open fun showPanel(show: Boolean) {
        panelShown = show
        showPill()
        if (show) { controls.hide(); sliders.hide(); dropDrag() } else drawHud()
        val ms = dur(if (show) 240 else 200)
        val ip = if (show) decel else accel
        panel.animate().translationX(if (show) 0f else panelWidth().toFloat()).setDuration(ms).setInterpolator(ip).start()
        pictureLayer.animate().translationX(if (show) pictureShift() else 0f).setDuration(ms).setInterpolator(ip).start()
        if (show) baseSpectrum.visibility = View.VISIBLE
        baseSpectrum.animate().alpha(if (show) 1f else 0f).setDuration(ms).setInterpolator(ip)
            .withEndAction { if (!panelShown) baseSpectrum.visibility = View.GONE }.start()
    }

    private fun hideSystemBars() {
        window.insetsController?.let {
            it.hide(WindowInsets.Type.systemBars())
            it.systemBarsBehavior = WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
        }
    }
}

/** A status card: what it says, and its buttons as factories (the Quest shows them in another window's context). */
data class CardSpec(val icon: Int, val tone: Tone, val title: String, val body: String, val detail: String?,
                    val buttons: List<(Context) -> android.widget.Button>)

/** Keeps its child at a fixed aspect ratio, as large as fits. */
class AspectFrame(ctx: Context, aspect: Float) : FrameLayout(ctx) {
    var aspect = aspect
        set(v) { if (v != field) { field = v; requestLayout() } }
    override fun onMeasure(widthMeasureSpec: Int, heightMeasureSpec: Int) {
        val w = MeasureSpec.getSize(widthMeasureSpec)
        val h = MeasureSpec.getSize(heightMeasureSpec)
        var cw = w
        var ch = (w / aspect).toInt()
        if (ch > h) { ch = h; cw = (h * aspect).toInt() }
        super.onMeasure(MeasureSpec.makeMeasureSpec(cw, MeasureSpec.EXACTLY), MeasureSpec.makeMeasureSpec(ch, MeasureSpec.EXACTLY))
    }
}
