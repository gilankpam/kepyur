package com.kepyur.app

import android.view.Surface

/** The native radio (native/jni/kepyur_jni.cpp). */
object Native {
    init { System.loadLibrary("kepyur") }

    @JvmStatic external fun init(logPath: String)
    /** USB 2 -> 3 switch on this fd: "requested" means the adapter is re-enumerating now. */
    @JvmStatic external fun usb3Switch(fd: Int): String
    /** Blocking (~5 s). Returns "" on success, else a message. */
    @JvmStatic external fun open(fd: Int): String
    @JvmStatic external fun close()
    @JvmStatic external fun superspeed(): Boolean
    const val DIV_ONE = 0      // setDiversity (kp::Diversity's order)
    const val DIV_COMBINE = 1
    const val DIV_BEST = 2
    /** Scan into the list of pilots (status "pilots"), then watch: the pilot at [preferHz] if listed (0: what is being
     *  watched), else the best of this scan, else [preferHz] anyway, else idle. A watched channel a whole scan no longer
     *  sees is dropped from the list and not watched again (radio.h scan). */
    @JvmStatic external fun scan(preferHz: Double)
    /** End a scan now: watch what it has found so far, else idle. Does nothing outside a scan. */
    @JvmStatic external fun stopScan()
    /** The looping scan (the Scan screen): pass after pass over the low band when [lowBand], else the
     *  main one, nothing watched. For the other band while it runs: it goes over there at once. scan(), watch() and stopScan() end it. */
    @JvmStatic external fun survey(lowBand: Boolean)
    /** Tune to [hz] and decode it, whether or not a scan found anything there. */
    @JvmStatic external fun watch(hz: Double)
    /** The standard 5.8 GHz channels as JSON, [{"name":"R1","mhz":5658}, ...]: for tuning to one by name. */
    @JvmStatic external fun channels(): String
    @JvmStatic external fun streamTest(rateSel: Int, seconds: Double)
    /** The rate watch uses (2 = 20 MS/s, 1 = 40 MS/s with the chip tuned beside the channel), from the next watch on. */
    @JvmStatic external fun setWatchRate(rateSel: Int)
    /** Gain from the next tune on: 999 = Auto (the default: a fixed gain that goes down while clipped); 0..49 = fixed, dB;
     *  < 0 = the chip's AGC. */
    @JvmStatic external fun setGain(db: Double)
    /** Settings' Stabilize: the picture steadied from the picture alone (zoomed 15 %, no strips while on), from the
     *  next field on. */
    @JvmStatic external fun setStabilize(on: Boolean)
    /** Settings' Weak signal boost: at 20 and 40 MS/s the carrier followed, torn lines held and the noise filter;
     *  under where that has a picture, and at 10 MS/s, a picture without colour or fine detail where there was snow
     *  (Radio::set_ridge). The decoder starts again when it changes. */
    @JvmStatic external fun setRidge(on: Boolean)
    /** The analog picture's look, -100 to 100 each (0: as it is sent), on the running decoder. */
    @JvmStatic external fun setLook(brightness: Int, contrast: Int, saturation: Int)
    /** The adapter's two antennas, from the next watch on. DIV_COMBINE: both combined (through fades, more CPU).
     *  DIV_BEST: the better one at a time (about one antenna's CPU; the status says which: "ant_active").
     *  DIV_ONE: antenna A (debug). */
    @JvmStatic external fun setDiversity(mode: Int)
    /** Debug: save the next [seconds] of watched IQ as [prefix].cs16 + .json (two antennas: + [prefix]-b.cs16). */
    @JvmStatic external fun record(seconds: Double, prefix: String)
    /** JSON. "watch" (while watching): mhz, name, locked, fps, bars, antennas, latency_ms, load, dropped, usb, picture.
     *  The rest is the decoder's and the pipeline's detail (native/radio/radio.h). */
    @JvmStatic external fun status(): String
    /** The band picture lo..hi MHz as JSON: {"first_mhz","bin_mhz","at_mhz","db":[F|null,...]} (dB over the floor, null:
     *  not seen); "{}" when the radio is not open. */
    @JvmStatic external fun spectrum(loMhz: Double, hiMhz: Double): String

    /** The scan's picture of a pilot by its number (status "pilots", "pic"), 240 x 180 RGBA; null once it is gone. */
    @JvmStatic external fun snapshot(id: Long): ByteArray?
    /** front: draw straight into the display's buffer where the phone can (no compositor queue, some tearing). */
    @JvmStatic external fun setSurface(surface: Surface?, front: Boolean)
    /** Settings' Low latency: the picture in strips where the front buffer is drawn into (the default), or whole. */
    @JvmStatic external fun setStrips(on: Boolean)
    /** Nobody sees the picture: the watch goes on, but nothing is decoded until this is off again. */
    @JvmStatic external fun setRest(on: Boolean)
    /** Debug: the adapter's DC filter undone on the watched stream (on by default), from the next samples. */
    @JvmStatic external fun setBlindSpotRepair(on: Boolean)
    /** The surface given is a Quest layer: it takes strips too, each posted as it comes. */
    @JvmStatic external fun setLayerStrips(on: Boolean)
    /** The display's refresh rate now (the latency's "screen" stage). */
    @JvmStatic external fun setRefresh(hz: Float)
    /** The refresh to ask for now, of `rates`, for the video's measured fps (quest::refresh_for, quest::RefreshHold:
     *  once, a change after 3 s); 0: nothing to ask. */
    @JvmStatic external fun refreshFor(rates: FloatArray, fps: Int): Float
    /** Records what is watched into [fd], an empty file open "rw" that stays the caller's; its notes and its index into
     *  [dir]. "" or what went wrong. Blocks for milliseconds. */
    @JvmStatic external fun dvrStart(fd: Int, dir: String, mbit: Int, wide: Boolean): String
    /** {"on","seconds","dropped","end"}: "seconds" is 0 until its first picture; "on" false with an "end" when it ended by
     *  itself ("format": PAL to NTSC or back, "full": no room, else an error). It still wants dvrStop() then. */
    @JvmStatic external fun dvrStatus(): String
    /** Ends it and makes the file whole: the same JSON, "seconds" the video's length, 0: there is none, -1: there is, but it
     *  could not be made whole (no room), dvrFinish() later. Blocking: seconds. */
    @JvmStatic external fun dvrStop(): String
    /** Makes a recording whole whose app was killed: its seconds, 0 when there is nothing of it to keep, -1 when
     *  it could not be done now. */
    @JvmStatic external fun dvrFinish(fd: Int, dir: String): Double
    /** The enhanced version of the finished video [videoFd] into [outFd], a file open "rw", empty the first time; both stay
     *  the caller's. [dir] has its notes, and gets enhanced.index and enhanced.state: with those it goes on where it was
     *  when the app was killed. "" or what went wrong. One at a time. Blocks for up to a second.
     *  [crashed]: the app's last end was a crash. Being killed does not count against the piece it was at. */
    @JvmStatic external fun enhanceOpen(videoFd: Int, outFd: Int, dir: String, wide: Boolean, mbit: Int, threads: Int, crashed: Boolean): String
    /** Makes the next ten seconds of it, blocking: {"what","done","pieces","seconds","why"}. "what": "more": call again;
     *  "done": the file is whole, "seconds" long; "stopped"; "failed": for "why", which is "full" for want of room. */
    @JvmStatic external fun enhancePiece(): String
    /** From any thread: the piece in hand, or the next one, comes back at once with "stopped". What was done stays. */
    @JvmStatic external fun enhanceStop()
    @JvmStatic external fun enhanceClose()
    @JvmStatic external fun log(msg: String)
}
