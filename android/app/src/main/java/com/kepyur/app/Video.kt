package com.kepyur.app

import android.content.Context
import android.media.MediaPlayer
import android.media.PlaybackParams
import android.net.Uri
import android.view.SurfaceHolder

/** What the player's controls work on. The main thread's. */
interface Video {
    val ready: Boolean
    val playing: Boolean
    val atMs: Int
    fun play()                              // at the end: from the start
    fun pause()
    fun seek(ms: Int, exact: Boolean)       // not exact: the key picture before it, which is there at once
    fun speed(x: Float)                     // of a paused one: from the next play() on
    fun show(on: SurfaceHolder?)            // null: the app is hidden: it pauses. The surface is free when this returns
    fun close()                             // the surface and the video chip are free when this returns
}

/** Said on the main thread. [ready]: each time its first picture is there. */
class VideoEvents(val ready: () -> Unit, val ended: () -> Unit, val failed: (String) -> Unit)

/** One video, by Android's player. It opens at the first show(). */
class PlainVideo(private val ctx: Context, private val uri: Uri, private val startMs: Int, private var goes: Boolean, private val on: VideoEvents) : Video {
    private var player: MediaPlayer? = MediaPlayer()
    private var opened = false; private var ended = false
    private var to = -1          // where a seek goes that is not there yet
    private var speed = 1f
    override var ready = false; private set
    override val playing get() = if (ready) player?.isPlaying == true else goes   // (or it will, when it is open)
    // (the place it gives after the end is near the start, on a vivo V2413)
    override val atMs get() = when { !ready -> startMs; ended -> player!!.duration; to >= 0 -> to; else -> player!!.currentPosition }

    private fun open(p: MediaPlayer) {
        opened = true
        p.setOnPreparedListener {
            ready = true
            if (startMs > 0 || !goes) seek(startMs, true)
            if (goes) play()
            on.ready()
        }
        p.setOnSeekCompleteListener { to = -1 }
        p.setOnCompletionListener { ended = true; on.ended() }
        p.setOnErrorListener { _, what, extra -> ready = false; goes = false; on.failed("$what, $extra"); true }
        try { p.setDataSource(ctx, uri); p.prepareAsync() } catch (e: Exception) { goes = false; on.failed("$e") }
    }

    override fun play() { goes = true; if (!ready) return; ended = false; player?.start(); pace() }   // (at the end: from the start)
    override fun pause() { goes = false; if (ready && playing) player?.pause() }
    override fun seek(ms: Int, exact: Boolean) {
        if (!ready) return
        to = ms; ended = false
        player?.seekTo(ms.toLong(), if (exact) MediaPlayer.SEEK_CLOSEST else MediaPlayer.SEEK_PREVIOUS_SYNC)
    }
    override fun speed(x: Float) { speed = x; if (ready && playing) pace() }
    private fun pace() {   // (only while it plays: said to a paused one it starts it)
        try { player?.playbackParams = PlaybackParams().setSpeed(speed) } catch (e: RuntimeException) { Native.log("recording: no speed $speed: $e") }
    }

    override fun show(on: SurfaceHolder?) {
        val p = player ?: return
        if (on == null) { pause(); p.setDisplay(null); return }
        p.setDisplay(on)
        if (!opened) open(p) else if (ready) seek(if (ended) atMs - 100 else atMs, true)   // (the picture is drawn anew; right at the end there may be none)
    }
    override fun close() { player?.release(); player = null; ready = false }
}
