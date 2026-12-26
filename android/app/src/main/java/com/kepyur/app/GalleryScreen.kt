package com.kepyur.app

import android.content.Context
import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.graphics.Outline
import android.view.Gravity
import android.view.View
import android.view.ViewGroup
import android.view.ViewOutlineProvider
import android.widget.BaseAdapter
import android.widget.FrameLayout
import android.widget.GridView
import android.widget.ImageView
import android.widget.LinearLayout
import android.widget.TextView
import java.time.LocalDateTime
import java.util.concurrent.Executor

/** Full-screen sheet: Kepyur's own recordings, newest first. A tap plays one. */
class GalleryScreen(ctx: Context, private val recordings: Recordings, private val files: Executor,
                    private val onOpen: (Recording) -> Unit, onBack: () -> Unit) : LinearLayout(ctx) {
    private val d = { v: Float -> ctx.dpi(v) }
    private var all: List<Recording> = emptyList()
    private val stills = HashMap<String, Bitmap?>()   // (240 KB each, a screenful is 8: kept while the sheet is open)
    private val head = label(ctx, "", 13f, 400, K.TEXT3)
    private val work = label(ctx, "", 13f, 400, K.TEXT2)   // what is enhanced, or why it waits
    private val empty = label(ctx, "No recordings yet. Tap REC while you watch.", 15f, 500, K.TEXT2).apply { gravity = Gravity.CENTER; visibility = View.GONE }

    private class Cell(val still: ImageView, val label: TextView, val length: TextView, val title: TextView, val line: TextView)

    private val adapter = object : BaseAdapter() {
        override fun getCount() = all.size
        override fun getItem(i: Int) = all[i]
        override fun getItemId(i: Int) = i.toLong()
        override fun getView(i: Int, old: View?, parent: ViewGroup): View {
            val v = old ?: cell()
            val c = v.tag as Cell; val r = all[i]
            c.still.setImageBitmap(stills[r.id])
            c.length.text = recTime(r.seconds.toLong())
            c.title.text = entryTitle(r); c.line.text = entryLine(r, LocalDateTime.now())
            mark(v, r)
            return v
        }
    }

    /** What is made of it: that changes while one looks. */
    private fun mark(v: View, r: Recording) {
        val c = v.tag as Cell; val text = entryLabel(r, Enhancer.progress)
        if (c.label.text != text) { c.label.text = text; c.label.setTextColor(if (r.enhanced != null) K.ACCENT else K.TEXT2) }
        v.contentDescription = "${c.title.text}, ${c.line.text}, ${c.length.text}, $text"
    }

    private var seen: Pair<String?, Int>? = null
    private val tick = object : Runnable {
        override fun run() {
            val text = enhanceLine(Enhancer.waiting, Enhancer.progress, Enhancer.queued)
            if (work.text != text) { work.text = text; work.visibility = if (text.isEmpty()) View.GONE else View.VISIBLE }
            for (i in 0 until grid.childCount) all.getOrNull(grid.firstVisiblePosition + i)?.let { mark(grid.getChildAt(i), it) }
            val now = Enhancer.progress?.id to Enhancer.queued
            if (seen != null && seen != now) load()   // (one is done, or left)
            seen = now
            postDelayed(this, 1000)
        }
    }
    override fun onAttachedToWindow() { super.onAttachedToWindow(); post(tick) }
    override fun onDetachedFromWindow() { removeCallbacks(tick); super.onDetachedFromWindow() }

    private val grid = GridView(ctx)

    init {
        orientation = VERTICAL
        background = box(K.SURFACE, 0f, ctx)
        isClickable = true   // taps must not reach the video underneath
        val bar = LinearLayout(ctx).apply { gravity = Gravity.CENTER_VERTICAL; setPadding(d(8f), 0, d(24f), 0) }
        bar.addView(backButton(ctx, "Back", onBack), LayoutParams(-2, d(48f)))
        bar.addView(LinearLayout(ctx).apply {
            orientation = VERTICAL
            addView(label(ctx, "Recordings", 18f, 600, K.TEXT)); addView(work)
        }, LayoutParams(0, -2, 1f).apply { marginStart = d(12f) })
        work.visibility = View.GONE
        bar.addView(head)
        addView(bar, LayoutParams(-1, d(60f)))
        addView(View(ctx).apply { setBackgroundColor(K.LINE) }, LayoutParams(-1, 1))
        val body = FrameLayout(ctx)
        body.addView(grid.apply {
            numColumns = 4
            horizontalSpacing = d(14f); verticalSpacing = d(16f)
            setPadding(d(24f), d(12f), d(24f), d(12f)); clipToPadding = false
            adapter = this@GalleryScreen.adapter
            setOnItemClickListener { _, _, i, _ -> onOpen(all[i]) }
        }, FrameLayout.LayoutParams(-1, -1))
        body.addView(empty, FrameLayout.LayoutParams(-1, -1))
        addView(body, LayoutParams(-1, 0, 1f))
    }

    /** The list anew, then the stills one by one as they are read. */
    fun load() = files.execute {
        val found = recordings.all()
        post {
            all = found; head.text = galleryHead(found)
            empty.visibility = if (found.isEmpty()) View.VISIBLE else View.GONE
            adapter.notifyDataSetChanged()
        }
        for (r in found) files.execute {   // (each by itself: a recording that is to end does not wait for them all)
            if (!isAttachedToWindow || stills.containsKey(r.id)) return@execute
            val b = recordings.still(r)?.let { BitmapFactory.decodeFile(it.path, BitmapFactory.Options().apply { inPreferredConfig = Bitmap.Config.RGB_565 }) }
            post { stills[r.id] = b; adapter.notifyDataSetChanged() }
        }
    }

    private fun badge(text: String, mono: Boolean) = label(context, text, 12f, 600, if (mono) K.TEXT else K.TEXT2, mono).apply {
        background = box(0xD6040608.toInt(), 6f, context, if (mono) 0 else K.BUTTON_LINE)
        setPadding(d(7f), d(2f), d(7f), d(2f))
    }

    private fun cell(): View = LinearLayout(context).apply {
        orientation = VERTICAL
        val still = ImageView(context).apply { scaleType = ImageView.ScaleType.CENTER_CROP; setBackgroundColor(K.VOID) }
        val length = badge("", true); val made = badge("", false)
        val frame = FrameLayout(context).apply {
            outlineProvider = object : ViewOutlineProvider() {
                override fun getOutline(v: View, o: Outline) = o.setRoundRect(0, 0, v.width, v.height, context.dp(10f))
            }
            clipToOutline = true
            addView(still, FrameLayout.LayoutParams(-1, -1))
            addView(made, FrameLayout.LayoutParams(-2, -2, Gravity.TOP or Gravity.START).apply { setMargins(d(6f), d(6f), 0, 0) })
            addView(length, FrameLayout.LayoutParams(-2, -2, Gravity.BOTTOM or Gravity.END).apply { setMargins(0, 0, d(6f), d(6f)) })
        }
        addView(frame, LayoutParams(-1, d(118f)))
        val title = label(context, "", 14f, 600, K.TEXT); val line = label(context, "", 12f, 400, K.TEXT3)
        addView(title, LayoutParams(-1, -2).apply { topMargin = d(5f) }); addView(line)
        tag = Cell(still, made, length, title, line)
    }
}
