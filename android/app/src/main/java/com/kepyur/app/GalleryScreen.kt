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
class GalleryScreen(ctx: Context, private val recordings: Recordings, private val worker: Executor,
                    private val onOpen: (Recording) -> Unit, onBack: () -> Unit) : LinearLayout(ctx) {
    private val d = { v: Float -> ctx.dpi(v) }
    private var all: List<Recording> = emptyList()
    private val stills = HashMap<String, Bitmap?>()   // (240 KB each, a screenful is 8: kept while the sheet is open)
    private val head = label(ctx, "", 13f, 400, K.TEXT3)
    private val empty = label(ctx, "No recordings yet. Tap REC while you watch.", 15f, 500, K.TEXT2).apply { gravity = Gravity.CENTER; visibility = View.GONE }

    private class Cell(val still: ImageView, val length: TextView, val title: TextView, val line: TextView)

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
            v.contentDescription = "${c.title.text}, ${c.line.text}, ${c.length.text}, raw"
            return v
        }
    }

    init {
        orientation = VERTICAL
        background = box(K.SURFACE, 0f, ctx)
        isClickable = true   // taps must not reach the video underneath
        val bar = LinearLayout(ctx).apply { gravity = Gravity.CENTER_VERTICAL; setPadding(d(8f), 0, d(24f), 0) }
        bar.addView(backButton(ctx, "Back", onBack), LayoutParams(-2, d(48f)))
        bar.addView(label(ctx, "Recordings", 18f, 600, K.TEXT), LayoutParams(0, -2, 1f).apply { marginStart = d(12f) })
        bar.addView(head)
        addView(bar, LayoutParams(-1, d(60f)))
        addView(View(ctx).apply { setBackgroundColor(K.LINE) }, LayoutParams(-1, 1))
        val body = FrameLayout(ctx)
        body.addView(GridView(ctx).apply {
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
    fun load() = worker.execute {
        val found = recordings.all()
        post {
            all = found; head.text = galleryHead(found)
            empty.visibility = if (found.isEmpty()) View.VISIBLE else View.GONE
            adapter.notifyDataSetChanged()
        }
        for (r in found) worker.execute {   // (each by itself: a recording that is to end does not wait for them all)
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
        val length = badge("", true)
        val frame = FrameLayout(context).apply {
            outlineProvider = object : ViewOutlineProvider() {
                override fun getOutline(v: View, o: Outline) = o.setRoundRect(0, 0, v.width, v.height, context.dp(10f))
            }
            clipToOutline = true
            addView(still, FrameLayout.LayoutParams(-1, -1))
            addView(badge("Raw", false), FrameLayout.LayoutParams(-2, -2, Gravity.TOP or Gravity.START).apply { setMargins(d(6f), d(6f), 0, 0) })
            addView(length, FrameLayout.LayoutParams(-2, -2, Gravity.BOTTOM or Gravity.END).apply { setMargins(0, 0, d(6f), d(6f)) })
        }
        addView(frame, LayoutParams(-1, d(118f)))
        val title = label(context, "", 14f, 600, K.TEXT); val line = label(context, "", 12f, 400, K.TEXT3)
        addView(title, LayoutParams(-1, -2).apply { topMargin = d(5f) }); addView(line)
        tag = Cell(still, length, title, line)
    }
}
