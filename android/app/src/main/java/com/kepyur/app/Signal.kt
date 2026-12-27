package com.kepyur.app

import java.util.Locale
import kotlin.math.max
import kotlin.math.min

// shortcut: first guess, tune on hardware (all of these)
const val WEAK_DB_ANALOG = 15f    // the 2-bar line
const val BAR_FULL_DB = 40f
const val LAT_RISE_MS = 30.0      // over the lowest latency since this lock
const val FPS_DROP = 0.9          // of the highest fps since this lock, but no more than the video standard has
const val BACK_MS = 1500L
const val TUNING_MS = 2000L

enum class Tone { NONE, TEXT, MUTED, ACCENT, CAUTION, CRITICAL }   // edges: worst wins by this order
data class AntennaRow(val letter: String, val text: String, val fraction: Float, val tone: Tone,
                      val active: Boolean = false)  // Diversity "Best": this antenna is the one receiving
data class Pill(val title: String, val detail: String, val tone: Tone)
data class VideoState(val channel: String, val antennas: List<AntennaRow>, val fps: String, val fpsTone: Tone,
                      val lat: String, val latTone: Tone, val edge: Tone, val pulse: Boolean,  // edge: all four sides
                      val pill: Pill?, val showStatic: Boolean)

/** While the picture is not decoded (rests) nothing of it is news: no warning, no pill, no static. Not for a missing adapter: that is. (The Quest shows it beside the recordings.) */
fun atRest(v: VideoState): VideoState = v.copy(antennas = emptyList(), edge = Tone.NONE, pulse = false, pill = null, showStatic = false)

/** A camera's own rate, pictures a second: after a stall the fields that waited come at once, and one reading is higher. */
private fun fpsOf(std: String) = when (std) { "PAL" -> 50.0; "NTSC" -> 59.94; else -> Double.POSITIVE_INFINITY }

class SignalTracker {
    private var tunedAt: Long? = null
    private var lockedSinceTune = false
    private var wasLocked = false
    private var backUntil = Long.MIN_VALUE
    private var minLat = Double.POSITIVE_INFINITY
    private var maxFps = 0.0
    private var lastDropped = 0L

    /** [resumed]: the channel watched before the adapter was unplugged: its last picture stays, not static. */
    fun tuned(nowMs: Long, resumed: Boolean = false) {
        tunedAt = nowMs; if (!resumed) lockedSinceTune = false; wasLocked = false; backUntil = Long.MIN_VALUE
    }

    /** [unplugged]: no radio; [s] is the last status there was, and [state] how far the adapter is on its way. */
    fun update(s: RadioStatus, nowMs: Long, unplugged: Boolean, state: AppState = AppState.NO_ADAPTER): VideoState {
        val w = s.watch
        val locked = !unplugged && w?.locked == true
        if (locked && !wasLocked) {  // a new lock: fresh baselines
            if (lockedSinceTune) backUntil = nowMs + BACK_MS
            lockedSinceTune = true; minLat = Double.POSITIVE_INFINITY; maxFps = 0.0; lastDropped = w!!.dropped
        }
        wasLocked = locked
        val waiting = w != null && !locked && !unplugged
        val tuning = waiting && tunedAt?.let { nowMs - it < TUNING_MS } == true
        val searching = waiting && !tuning && !lockedSinceTune
        val lost = waiting && !tuning && lockedSinceTune

        // nothing live: a warning, but not while the radio starts with no old picture on screen
        val gone = unplugged && (state == AppState.NO_ADAPTER || lockedSinceTune)

        val snr = s.antSnrDb.ifEmpty { listOfNotNull(s.snrDb) }
        val antennas = (if (unplugged) snr.ifEmpty { listOf(Double.NaN, Double.NaN) } else snr).mapIndexed { i, db ->   // (no status yet: the adapter has two)
            val letter = ('A' + i).toString()
            when {
                lost || gone -> AntennaRow(letter, "lost", 0f, Tone.CRITICAL)
                !locked && !searching -> AntennaRow(letter, "—", 0f, Tone.MUTED)
                db.isNaN() -> AntennaRow(letter, "—", 0f, Tone.CAUTION)  // a dead antenna on a live link is a warning
                else -> AntennaRow(letter, "%.0f dB".format(Locale.US, db), (db / BAR_FULL_DB).toFloat().coerceIn(0f, 1f),
                                   if (searching || db < WEAK_DB_ANALOG) Tone.CAUTION else Tone.TEXT)
            }.copy(active = s.antActive == i)
        }

        var edge = Tone.NONE   // all four edges: the picture, not the antennas (their rows say those)
        fun both(t: Tone) { edge = maxOf(edge, t) }
        var fpsTone = Tone.MUTED; var latTone = Tone.MUTED
        if (locked) {
            w!!
            fpsTone = Tone.TEXT; latTone = Tone.TEXT
            if (w.poor) both(Tone.CAUTION)   // the decoder calls the picture hard to fly on
            if (w.latencyMs > 0) {  // 0: not measured yet
                if (w.latencyMs > minLat + LAT_RISE_MS) latTone = Tone.CAUTION
                minLat = min(minLat, w.latencyMs)
            }
            val fpsDrop = w.fps < FPS_DROP * min(maxFps, fpsOf(w.std))
            if (fpsDrop || w.dropped > lastDropped) fpsTone = Tone.CAUTION   // a dropped frame alone: the readout, not the edges
            maxFps = max(maxFps, w.fps); lastDropped = w.dropped
            if (fpsDrop || latTone == Tone.CAUTION) both(Tone.CAUTION)
            if (nowMs < backUntil) both(Tone.ACCENT)
        }
        // "unstable": faulting now
        val usbBad = w != null && w.usb == "unstable" && !unplugged
        if (usbBad) { both(Tone.CRITICAL); fpsTone = Tone.CAUTION }
        if (lost || gone) both(Tone.CRITICAL)

        val ch = w?.let { channelLabel(it.name, it.mhz) } ?: ""
        val pill = when {
            unplugged -> when (state) {
                AppState.NO_ADAPTER -> Pill("Adapter unplugged", "", Tone.CRITICAL)
                AppState.PERMISSION -> Pill("Allow the adapter", "tap Allow when Android asks", Tone.ACCENT)
                else -> Pill("Starting the radio…", "", Tone.ACCENT)
            }
            s.mode == "scan" -> Pill("Scanning…", "step ${s.scanStep} of ${s.scanSteps}", Tone.TEXT)
            usbBad -> Pill("USB link unstable", "", Tone.CRITICAL)
            tuning -> Pill("Tuning", ch, Tone.TEXT)
            searching -> Pill("Searching", ch, Tone.CAUTION)
            lost -> Pill("Signal lost", "picture returns by itself", Tone.CRITICAL)
            s.mode == "idle" && s.pilots.isEmpty() -> Pill("No signal", "", Tone.TEXT)
            else -> null
        }
        return VideoState(ch, antennas,
            if (locked) "%.1f".format(Locale.US, w!!.fps) else "—", fpsTone,
            if (locked) "%.0f ms".format(Locale.US, w!!.latencyMs) else "—", latTone,
            // static only until this channel's first picture: after a loss the last frame stays (where it went down)
            edge, edge == Tone.CRITICAL || edge == Tone.CAUTION, pill, !locked && !lockedSinceTune)
    }
}

enum class AppState { NO_ADAPTER, PERMISSION, SWITCHING, OPENING, RUNNING, USB2, ERROR }
enum class Sheet { STATUS_CARD, PANEL, NONE }   // PANEL: the channel panel held open as the start screen

// With no adapter, and until the radio is up, the video view is there all the same (the last frame or static, the glow, a
// pill), with its menu; not where the user has to act (an error, USB 2).
fun keepsVideo(state: AppState): Boolean =
    state == AppState.NO_ADAPTER || state == AppState.PERMISSION || state == AppState.SWITCHING || state == AppState.OPENING

fun sheetFor(state: AppState, mode: String): Sheet = when {
    keepsVideo(state) -> Sheet.NONE
    state != AppState.RUNNING -> Sheet.STATUS_CARD
    mode == "idle" -> Sheet.PANEL
    else -> Sheet.NONE
}

// In a scan session the panel can be left when there is a channel to go back to; outside one, while it is the start screen.
fun panelHeldFor(sheet: Sheet, scanSession: Boolean, canResume: Boolean): Boolean =
    if (scanSession) !canResume else sheet == Sheet.PANEL
