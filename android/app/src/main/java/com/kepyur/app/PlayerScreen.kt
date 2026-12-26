package com.kepyur.app

import android.app.AlertDialog
import android.content.ActivityNotFoundException
import android.content.ClipData
import android.content.Context
import android.content.Intent
import android.content.res.ColorStateList
import android.graphics.Color
import android.media.MediaPlayer
import android.net.Uri
import android.view.Gravity
import android.view.SurfaceHolder
import android.view.SurfaceView
import android.view.View
import android.widget.FrameLayout
import android.widget.LinearLayout
import android.widget.SeekBar

private const val AWAY_MS = 4000L

/** One recording, full screen. Its buttons go after 4 s of playing, a tap brings them back. close() it before it is removed. */
class PlayerScreen(ctx: Context, private val r: Recording, onBack: () -> Unit, private val onDelete: () -> Unit) : FrameLayout(ctx) {
    private val d = { v: Float -> ctx.dpi(v) }
    private val made = versions(r)
    private var on = made.lastIndex   // (enhanced, where there is one)
    private val uri get() = Uri.parse(made[on].uri)
    private var from = 0; private var goes = true   // where it begins when it is open, and whether it plays
    private var player: MediaPlayer? = MediaPlayer()
    private var ready = false
    private var dragging = false
    private val play = secondaryButton(ctx, "Pause") { toggle() }.apply { minWidth = d(92f) }
    private val at = label(ctx, recTime(0), 13f, 600, K.TEXT, mono = true)
    private val seek = SeekBar(ctx).apply {
        max = (r.seconds * 1000).toInt(); contentDescription = "Position"
        progressTintList = ColorStateList.valueOf(K.TEXT); thumbTintList = ColorStateList.valueOf(K.TEXT)
        progressBackgroundTintList = ColorStateList.valueOf(K.TEXT3)
    }
    private val problem = label(ctx, "This video can't be played.", 15f, 500, K.TEXT2).apply { gravity = Gravity.CENTER; visibility = GONE }
    private val top = LinearLayout(ctx).apply { gravity = Gravity.CENTER_VERTICAL; setPadding(d(8f), 0, d(24f), 0); setBackgroundColor(SHADE) }
    private val bottom = LinearLayout(ctx).apply { gravity = Gravity.CENTER_VERTICAL; setPadding(d(24f), 0, d(24f), 0); setBackgroundColor(SHADE) }
    private val away = Runnable { if (player?.isPlaying == true && !dragging) bars(false) }
    private val tick = object : Runnable {
        override fun run() {
            val p = player ?: return
            if (ready && !dragging && p.isPlaying) { seek.progress = p.currentPosition; at.text = recTime(p.currentPosition / 1000L) }
            postDelayed(this, 200)
        }
    }

    init {
        setBackgroundColor(Color.BLACK)
        val video = SurfaceView(ctx).apply {
            setZOrderMediaOverlay(true)   // over the live picture's, which goes on under it
            holder.addCallback(object : SurfaceHolder.Callback {
                override fun surfaceCreated(h: SurfaceHolder) { shown = h; player?.setDisplay(h); if (!ready) open() else show(seek.progress) }
                override fun surfaceChanged(h: SurfaceHolder, f: Int, w: Int, ht: Int) {}
                override fun surfaceDestroyed(h: SurfaceHolder) { shown = null; pause(); player?.setDisplay(null) }   // (the app is hidden)
            })
        }
        addView(AspectFrame(ctx, if (r.wide) 16f / 9f else 4f / 3f).apply { addView(video, LayoutParams(-1, -1)) }, LayoutParams(-1, -1, Gravity.CENTER))
        addView(problem, LayoutParams(-1, -1))
        setOnClickListener { if (top.visibility == VISIBLE && player?.isPlaying == true) bars(false) else bars(true) }

        top.addView(backButton(ctx, "Recordings", onBack), LinearLayout.LayoutParams(-2, d(48f)))
        top.addView(label(ctx, entryTitle(r), 15f, 600, K.TEXT).apply { gravity = Gravity.CENTER }, LinearLayout.LayoutParams(0, -2, 1f))
        val small = { t: String, click: () -> Unit -> secondaryButton(ctx, t, onClick = click).apply { minHeight = d(48f); minimumHeight = d(48f) } }
        if (made.size > 1) top.addView(Segmented(ctx, made.map { it.name }, on, 42f) { pick(it) }, LinearLayout.LayoutParams(d(220f), -2).apply { marginEnd = d(8f) })
        top.addView(small("Share") { share() })
        top.addView(small("Delete") { ask() }, LinearLayout.LayoutParams(-2, -2).apply { marginStart = d(8f) })
        addView(top, LayoutParams(-1, d(60f), Gravity.TOP))

        bottom.addView(play)
        bottom.addView(at, LinearLayout.LayoutParams(-2, -2).apply { marginStart = d(14f) })
        bottom.addView(seek, LinearLayout.LayoutParams(0, d(48f), 1f))
        bottom.addView(label(ctx, recTime(r.seconds.toLong()), 13f, 600, K.TEXT, mono = true))
        addView(bottom, LayoutParams(-1, d(62f), Gravity.BOTTOM))
        seek.setOnSeekBarChangeListener(object : SeekBar.OnSeekBarChangeListener {
            override fun onProgressChanged(s: SeekBar, ms: Int, user: Boolean) {
                if (!user || !ready) return
                at.text = recTime(ms / 1000L)
                // (while a finger moves: the key picture before it, which is at once there; a key is a second apart)
                player?.seekTo(ms.toLong(), if (dragging) MediaPlayer.SEEK_PREVIOUS_SYNC else MediaPlayer.SEEK_CLOSEST)
            }
            override fun onStartTrackingTouch(s: SeekBar) { dragging = true }
            override fun onStopTrackingTouch(s: SeekBar) { dragging = false; show(s.progress); bars(true) }
        })
        post(tick)
    }

    private var shown: SurfaceHolder? = null

    /** The other video of it, at the same picture: they are alike, frame for frame. */
    private fun pick(i: Int) {
        if (i == on) return
        val p = player ?: return
        if (ready) { goes = p.isPlaying; from = if (goes) p.currentPosition else seek.progress }
        on = i; ready = false
        problem.visibility = GONE
        p.reset(); p.setDisplay(shown)
        open(); bars(true)
    }

    private fun open() {
        val p = player ?: return
        p.setOnPreparedListener {
            ready = true
            if (from > 0) p.seekTo(from.toLong(), MediaPlayer.SEEK_CLOSEST)
            if (goes) p.start()
            state(); bars(true)
        }
        // (the place it gives after the end is near the start, on a vivo V2413)
        p.setOnCompletionListener { seek.progress = seek.max; at.text = recTime(r.seconds.toLong()); state(); bars(true) }
        p.setOnErrorListener { _, what, extra -> failed("$what, $extra"); true }
        try { p.setDataSource(context, uri); p.prepareAsync() } catch (e: Exception) { failed("$e") }
    }

    private fun failed(why: String) {
        Native.log("recording: ${r.name} can't be played: $why")
        ready = false; problem.visibility = VISIBLE; bottom.visibility = GONE; bars(true)
    }

    private fun show(ms: Int) { if (ready) player?.seekTo(ms.toLong(), MediaPlayer.SEEK_CLOSEST) }

    private fun toggle() { if (!ready) return; if (player?.isPlaying == true) pause() else { player?.start(); state(); bars(true) } }   // (at the end: from the start)
    private fun pause() { if (ready && player?.isPlaying == true) player?.pause(); state(); bars(true) }
    private fun state() { play.text = if (player?.isPlaying == true) "Pause" else "Play" }

    private fun bars(on: Boolean) {
        removeCallbacks(away)
        top.visibility = if (on) VISIBLE else GONE
        bottom.visibility = if (on && problem.visibility != VISIBLE) VISIBLE else GONE
        if (on) postDelayed(away, AWAY_MS)
    }

    private fun share() {
        pause()
        val i = Intent(Intent.ACTION_SEND).setType("video/mp4").putExtra(Intent.EXTRA_STREAM, uri).addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
        i.clipData = ClipData.newRawUri(r.name, uri)   // (the grant goes by this)
        try { context.startActivity(Intent.createChooser(i, null)) } catch (e: ActivityNotFoundException) { Native.log("recording: nothing to share to") }
    }

    private fun ask() {
        pause()
        AlertDialog.Builder(context).setTitle(deleteTitle(listOf(r))).setMessage(deleteText(listOf(r)))
            .setPositiveButton("Delete") { _, _ -> onDelete() }.setNegativeButton("Cancel", null).show()
    }

    fun close() {
        removeCallbacks(tick); removeCallbacks(away)
        player?.release(); player = null; ready = false
    }

    private companion object { const val SHADE = 0xB3000000.toInt() }
}
