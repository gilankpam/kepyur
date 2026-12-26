package com.kepyur.app

import android.content.Context
import android.content.res.ColorStateList
import android.graphics.Color
import android.graphics.drawable.GradientDrawable
import android.net.Uri
import android.os.Bundle
import android.view.Gravity
import android.view.MotionEvent
import android.view.SurfaceHolder
import android.view.SurfaceView
import android.view.View
import android.view.ViewConfiguration
import android.view.accessibility.AccessibilityNodeInfo
import android.widget.Button
import android.widget.FrameLayout
import android.widget.ImageButton
import android.widget.ImageView
import android.widget.LinearLayout
import android.widget.SeekBar
import android.widget.Toast
import java.time.LocalDateTime
import java.util.concurrent.Executor
import kotlin.math.abs

private const val AWAY_MS = 4000L

interface PlayerActions {
    fun back()
    fun enhance(id: String)
    fun stop(id: String)
    fun delete(r: Recording)
    fun comparing()            // it began or ended
}

/** One recording, full screen: the enhanced video, else the original; or both, cut at a line to drag (Compare). Its buttons go after
 *  4 s of playing, a tap brings them back. [auto]: the setting Auto enhance; [recording]: one is being made. close() it before it is removed. */
class PlayerScreen(ctx: Context, first: Entry, private val recordings: Recordings, private val files: Executor, private val auto: () -> Boolean,
                   private val recording: () -> Boolean, compare: Boolean, private val on: PlayerActions) : FrameLayout(ctx) {
    private val d = { v: Float -> ctx.dpi(v) }
    private var e = first
    private val total = (e.r.seconds * 1000).toInt()
    private var video: Video? = null
    private var surface: SurfaceHolder? = null
    private var closed = false
    private var speed = 0      // of SPEEDS
    private var dragging = false
    var comparing = compare && canCompare(e.r, recording()); private set
    private var cut = 0.5f     // where the line is, 0..1 of the picture

    private fun glass(text: String, icon: Int?, desc: String? = null, click: () -> Unit) = barButton(context, text, icon, desc, line = K.GLASS_LINE, fill = K.GLASS, onClick = click)
    private val badge = chip(ctx)
    private val line = label(ctx, "", 12f, 400, K.TEXT2).cut()
    private val enhance = barButton(ctx, "Enhance", R.drawable.ic_enhance, fg = K.ON_ACCENT, line = K.ACCENT, fill = K.ACCENT) {
        e = e.copy(r = e.r.copy(asked = 1, leave = "")); on.enhance(e.r.id); renew(); bars(true)   // (what is written down is read in a second)
    }
    private val workText = label(ctx, "", 12f, 500, K.WORK_TEXT)
    private val part = PartBar(ctx)
    private val work = LinearLayout(ctx).apply {
        gravity = Gravity.CENTER_VERTICAL; setPadding(d(14f), 0, 0, 0); background = box(0xB3080B0E.toInt(), 10f, ctx, K.WORK_LINE)
        addView(LinearLayout(ctx).apply { orientation = LinearLayout.VERTICAL; addView(workText); addView(part, LinearLayout.LayoutParams(-1, d(4f)).apply { topMargin = d(5f) }) }, LinearLayout.LayoutParams(d(176f), -2))
        addView(barButton(ctx, "", R.drawable.ic_close, "Stop enhancing", fg = K.TEXT2, line = 0) { e = e.copy(r = e.r.copy(asked = 0, leave = "stopped")); on.stop(e.r.id); renew(); bars(true) }, LinearLayout.LayoutParams(d(44f), d(44f)))
    }
    private val compareButton = glass("Compare", R.drawable.ic_compare) { compare(true) }

    private val play = ImageButton(ctx).apply { background = box(Color.WHITE, 24f, ctx); setPadding(0, 0, 0, 0); imageTintList = ColorStateList.valueOf(K.SURFACE); setOnClickListener { toggle() } }
    private val at = label(ctx, playTime(0), 13f, 500, K.TEXT, mono = true)
    private val rate = glass(SPEEDS[0].second, null) { speed = (speed + 1) % SPEEDS.size; video?.speed(SPEEDS[speed].first); state(); bars(true) } as Button
    private val seek = SeekBar(ctx).apply {
        max = total; contentDescription = "Position"
        progressTintList = ColorStateList.valueOf(K.ACCENT); thumbTintList = ColorStateList.valueOf(Color.WHITE); progressBackgroundTintList = ColorStateList.valueOf(0x99FFFFFF.toInt())
    }
    private val problem = label(ctx, "This video can't be played.", 15f, 500, K.TEXT2).apply { gravity = Gravity.CENTER; visibility = GONE }
    private fun shade(way: GradientDrawable.Orientation, dark: Int) = GradientDrawable(way, intArrayOf(dark, 0))
    private val dark = View(ctx).apply { background = shade(GradientDrawable.Orientation.TOP_BOTTOM, 0xB8000000.toInt()) }
    private val top = LinearLayout(ctx).apply { setPadding(d(6f), d(8f), d(12f), 0) }
    private val done = barButton(ctx, "Done", null, fg = K.ON_ACCENT, line = K.ACCENT, fill = K.ACCENT) { compare(false) }
    private fun side(text: String, desc: String, fg: Int, line: Int, fill: Int, to: Float) = (barButton(context, text, null, desc, fg, line, fill) { cut(to); bars(true) } as Button)
        .apply { typeface = Fonts.mono(context, 600); textSize = 12f; letterSpacing = 0.04f }
    private val labels = LinearLayout(ctx).apply {
        gravity = Gravity.CENTER_VERTICAL
        addView(side("ORIGINAL", "Show only the original", K.TEXT, K.GLASS_LINE, K.GLASS, 1f), LinearLayout.LayoutParams(-2, d(44f)))
        addView(label(ctx, "Drag the line to compare. Tap a label to see it whole.", 12f, 400, K.TEXT).apply { gravity = Gravity.CENTER; maxLines = 2; setPadding(d(8f), 0, d(8f), 0) }, LinearLayout.LayoutParams(0, -2, 1f))
        addView(side("ENHANCED", "Show only the enhanced video", K.ACCENT, K.ACCENT_LINE, 0xD90E2A3A.toInt(), 0f), LinearLayout.LayoutParams(-2, d(44f)))
    }
    private val handle = ImageView(ctx).apply {
        setImageResource(R.drawable.ic_drag); imageTintList = ColorStateList.valueOf(K.SURFACE); setPadding(d(12f), d(12f), d(12f), d(12f))
        background = box(Color.WHITE, 22f, ctx); elevation = ctx.dp(6f); isFocusable = true; contentDescription = "Comparison line"
        accessibilityDelegate = object : AccessibilityDelegate() {   // (for TalkBack a slider)
            override fun onInitializeAccessibilityNodeInfo(v: View, i: AccessibilityNodeInfo) {
                super.onInitializeAccessibilityNodeInfo(v, i)
                i.className = SeekBar::class.java.name
                i.rangeInfo = AccessibilityNodeInfo.RangeInfo.obtain(AccessibilityNodeInfo.RangeInfo.RANGE_TYPE_PERCENT, 0f, 100f, cut * 100)
                i.addAction(AccessibilityNodeInfo.AccessibilityAction.ACTION_SCROLL_FORWARD); i.addAction(AccessibilityNodeInfo.AccessibilityAction.ACTION_SCROLL_BACKWARD)
            }
            override fun performAccessibilityAction(v: View, action: Int, args: Bundle?): Boolean {
                val step = when (action) { AccessibilityNodeInfo.ACTION_SCROLL_FORWARD -> 0.05f; AccessibilityNodeInfo.ACTION_SCROLL_BACKWARD -> -0.05f; else -> return super.performAccessibilityAction(v, action, args) }
                cut(cut + step)
                return true
            }
        }
    }
    /** Over the picture and as large: a finger that moves takes the line with it, one that taps is the player's. */
    private val over = AspectFrame(ctx, if (e.r.wide) 16f / 9f else 4f / 3f).apply {
        clipChildren = false   // (the handle at an edge)
        addView(labels, LayoutParams(-1, -2, Gravity.TOP).apply { topMargin = d(8f) })
        addView(handle, LayoutParams(d(44f), d(44f), Gravity.CENTER_VERTICAL or Gravity.START))
        val slop = ViewConfiguration.get(ctx).scaledTouchSlop
        var from = 0f; var moves = false
        setOnTouchListener { _, t ->
            when (t.actionMasked) {
                MotionEvent.ACTION_DOWN -> { from = t.x; moves = false }
                MotionEvent.ACTION_MOVE -> { if (abs(t.x - from) > slop) moves = true; if (moves) cut(t.x / width) }
                MotionEvent.ACTION_UP -> if (!moves) this@PlayerScreen.performClick()
            }
            true
        }
        addOnLayoutChangeListener { _, _, _, _, _, _, _, _, _ -> post {   // (Done has its width by then)
            val m = labelMargin(width, this@PlayerScreen.width, done.width, d(12f))
            (labels.layoutParams as LayoutParams).let { if (it.leftMargin != m) { it.leftMargin = m; it.rightMargin = m; labels.requestLayout() } }
            cut(cut)
        } }
    }
    private val bottom = LinearLayout(ctx).apply { orientation = LinearLayout.VERTICAL; gravity = Gravity.BOTTOM; setPadding(d(16f), 0, d(16f), d(10f)); background = shade(GradientDrawable.Orientation.BOTTOM_TOP, 0xC7000000.toInt()) }

    private val away = Runnable { if (video?.playing == true && !dragging) bars(false) }
    private val tick = object : Runnable {
        override fun run() {
            video?.let { if (it.playing && !dragging) place(it.atMs) }
            postDelayed(this, 200)
        }
    }
    private val look = object : Runnable {   // what becomes of it while one looks
        override fun run() {
            if (e.r.enhanced == null) files.execute {
                val r = recordings.find(e.r.id)
                val now = r?.let { Entry(it, recordings.hasNotes(it)) }
                post { if (!closed && now != null) { val before = e; e = now; if (before.r.enhanced == null && now.r.enhanced != null) begin(video?.atMs ?: 0, video?.playing ?: true) } }
            }
            renew()
            postDelayed(this, 1000)
        }
    }

    init {
        setBackgroundColor(Color.BLACK); clipChildren = false
        val view = SurfaceView(ctx).apply {
            setZOrderMediaOverlay(true)   // over the live picture's, which goes on under it
            holder.addCallback(object : SurfaceHolder.Callback {
                override fun surfaceCreated(h: SurfaceHolder) { surface = h; video?.show(h) ?: begin(0, true) }
                override fun surfaceChanged(h: SurfaceHolder, f: Int, w: Int, ht: Int) {}
                override fun surfaceDestroyed(h: SurfaceHolder) { surface = null; video?.show(null); state(); bars(true) }   // (the app is hidden)
            })
        }
        addView(AspectFrame(ctx, if (e.r.wide) 16f / 9f else 4f / 3f).apply { addView(view, LayoutParams(-1, -1)) }, LayoutParams(-1, -1, Gravity.CENTER))
        addView(problem, LayoutParams(-1, -1))
        setOnClickListener { bars(!(dark.visibility == VISIBLE && video?.playing == true)) }
        addView(dark, LayoutParams(-1, d(96f), Gravity.TOP))
        addView(over, LayoutParams(-1, -1, Gravity.CENTER))

        val row = { start: Float -> LinearLayout.LayoutParams(-2, d(44f)).apply { marginStart = d(start) } }
        val square = { start: Float -> LinearLayout.LayoutParams(d(44f), d(44f)).apply { marginStart = d(start) } }
        top.addView(barButton(ctx, "", R.drawable.ic_back, "Back", line = 0) { on.back() }, square(0f))
        top.addView(LinearLayout(ctx).apply {
            orientation = LinearLayout.VERTICAL; gravity = Gravity.CENTER_VERTICAL
            addView(LinearLayout(ctx).apply { gravity = Gravity.CENTER_VERTICAL; addView(label(ctx, entryTitle(e.r), 15f, 600, K.TEXT, mono = true).cut()); addView(badge, row(8f).apply { height = -2 }) })
            addView(line)
        }, LinearLayout.LayoutParams(0, d(44f), 1f).apply { marginStart = d(6f) })
        top.addView(enhance, row(6f)); top.addView(work, row(6f)); top.addView(compareButton, row(6f))
        top.addView(glass("", R.drawable.ic_share, "Share") { pause(); shareVideos(ctx, listOf(e.r)) }, square(6f))
        top.addView(glass("", R.drawable.ic_delete, "Delete") { pause(); confirmDelete(ctx, listOf(e.r)) { on.delete(e.r) } }, square(6f))
        addView(top, LayoutParams(-1, -2, Gravity.TOP))
        addView(done, LayoutParams(-2, d(44f), Gravity.TOP or Gravity.END).apply { topMargin = d(8f); marginEnd = d(12f) })

        bottom.addView(seek, LinearLayout.LayoutParams(-1, d(44f)))
        bottom.addView(LinearLayout(ctx).apply {
            gravity = Gravity.CENTER_VERTICAL
            addView(barButton(ctx, "", R.drawable.ic_back5, "Back 5 seconds", line = 0) { by(-5000) }, square(0f))
            addView(play, LinearLayout.LayoutParams(d(48f), d(48f)).apply { marginStart = d(6f) })
            addView(barButton(ctx, "", R.drawable.ic_forward5, "Forward 5 seconds", line = 0) { by(5000) }, square(6f))
            addView(at, LinearLayout.LayoutParams(-2, -2).apply { marginStart = d(14f) })
            addView(label(ctx, " / ${playTime(e.r.seconds.toLong())}", 13f, 500, K.TEXT2, mono = true), LinearLayout.LayoutParams(0, -2, 1f))
            addView(rate, row(0f).apply { width = d(60f) })
        })
        addView(bottom, LayoutParams(-1, d(110f), Gravity.BOTTOM))
        seek.setOnSeekBarChangeListener(object : SeekBar.OnSeekBarChangeListener {
            override fun onProgressChanged(s: SeekBar, ms: Int, user: Boolean) {
                if (!user) return
                at.text = playTime(ms / 1000L)
                // (while a finger moves: the key picture before it, which is at once there; a key is a second apart)
                video?.seek(ms, !dragging)
            }
            override fun onStartTrackingTouch(s: SeekBar) { dragging = true }
            override fun onStopTrackingTouch(s: SeekBar) { dragging = false; video?.seek(s.progress, true); bars(true) }
        })
        state(); renew(); bars(true)
        post(tick); postDelayed(look, 1000)
    }

    /** From one to both or back, at the same moment. */
    private fun compare(both: Boolean) {
        if (both == comparing || both && !canCompare(e.r, recording())) return
        val ms = video?.atMs ?: 0; val plays = video?.playing ?: true
        comparing = both; cut = 0.5f
        on.comparing()   // (first: enhancing lets the video chip go)
        begin(ms, plays); state(); bars(true)
    }
    /** Back: ends comparing. false: it was not. */
    fun back(): Boolean = comparing.also { if (it) compare(false) }
    private var recorded = recording()
    /** Said again and again. A recording goes first. */
    fun recording(now: Boolean) { if (now && comparing) compare(false); if (now != recorded) { recorded = now; renew() } }

    private fun cut(to: Float) {
        cut = to.coerceIn(0f, 1f)
        (video as? PairVideo)?.line = cut
        handle.translationX = cut * over.width - d(22f)
    }

    /** The best video there is or both, from there on. (The two are alike, picture for picture.) */
    private fun begin(ms: Int, plays: Boolean) {
        video?.close()
        problem.visibility = GONE
        val events = VideoEvents(ready = { state(); bars(true) }, ended = { place(total); state(); bars(true) }, failed = ::failed)
        val (first, last) = versions(e.r).run { Uri.parse(first().uri) to Uri.parse(last().uri) }
        video = (if (comparing) PairVideo(context, first, last, ms, plays, events) else PlainVideo(context, last, ms, plays, events)).also { it.speed(SPEEDS[speed].first); surface?.let(it::show) }
        cut(cut)
        renew()
    }

    private fun failed(why: String) {
        Native.log("recording: ${e.r.name} can't be ${if (comparing) "compared" else "played"}: $why")
        if (comparing) { Toast.makeText(context, "Can't compare on this phone now.", Toast.LENGTH_LONG).show(); compare(false); return }
        problem.visibility = VISIBLE; bars(true)
    }

    private fun place(ms: Int) { seek.progress = ms; at.text = playTime(ms / 1000L) }
    private fun by(ms: Int) { val v = video ?: return; if (!v.ready) return; val to = jump(v.atMs, ms, total); v.seek(to, true); place(to); bars(true) }
    private fun toggle() { val v = video ?: return; if (v.playing) v.pause() else { if (seek.progress >= total) { v.seek(0, true); place(0) }; v.play() }; state(); bars(true) }
    private fun pause() { video?.pause(); state(); bars(true) }

    private fun state() {
        val goes = video?.playing == true
        play.setImageResource(if (goes) R.drawable.ic_pause else R.drawable.ic_play); play.contentDescription = if (goes) "Pause" else "Play"
        rate.text = SPEEDS[speed].second; rate.contentDescription = "Playback speed ${rate.text}"
    }

    /** What the top says. */
    private fun renew() {
        val p = Enhancer.progress; val m = markOf(e, auto(), p, Enhancer.waiting); val t = workLine(e, m, p, Enhancer.waiting)
        if (m == Mark.ENHANCED) badge.show(m, p) else { badge.text = "RAW"; badge.setTextColor(K.TEXT2); badge.background = box(0x99040608.toInt(), 6f, context, 0x40FFFFFF) }
        val l = playerLine(e.r, LocalDateTime.now(), recording())
        if (line.text.toString() != l) line.text = l
        work.visibility = if (t.isEmpty()) GONE else VISIBLE; workText.text = t; part.part = if (m == Mark.ENHANCING) percent(p) / 100f else 0f
        enhance.visibility = if (t.isEmpty() && m != Mark.ENHANCED) VISIBLE else GONE; enhance.usable(canEnhance(e.r, e.notes))
        compareButton.usable(canCompare(e.r, recording()))
    }

    private fun bars(on: Boolean) {
        removeCallbacks(away)
        dark.visibility = if (on) VISIBLE else GONE
        top.visibility = if (on && !comparing) VISIBLE else GONE
        for (v in listOf(labels, done)) v.visibility = if (!comparing) GONE else if (on) VISIBLE else INVISIBLE
        over.visibility = if (comparing) VISIBLE else GONE   // (the handle stays, as the line does)
        bottom.visibility = if (on && problem.visibility != VISIBLE) VISIBLE else GONE
        if (on) postDelayed(away, AWAY_MS)
    }

    fun close() {
        closed = true
        for (r in listOf(tick, away, look)) removeCallbacks(r)
        video?.close(); video = null
    }
}
