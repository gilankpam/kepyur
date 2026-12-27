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
import android.widget.ImageView
import android.widget.LinearLayout
import android.widget.ListView
import android.widget.PopupWindow
import java.time.LocalDateTime
import java.util.concurrent.Executor

interface GalleryActions {
    fun open(e: Entry, compare: Boolean)
    fun enhance(ids: List<String>)
    fun stop(id: String)
    fun delete(all: List<Recording>)
    fun back()
}

/** Full-screen sheet: Kepyur's own recordings by day, newest first. A tap plays one; what else can be done is in each one's menu, or
 *  for several after Select. [auto]: the setting Auto enhance; [recording]: one is being made. */
class GalleryScreen(ctx: Context, private val recordings: Recordings, private val files: Executor, private val auto: () -> Boolean,
                    private val recording: () -> Boolean, private val on: GalleryActions) : LinearLayout(ctx) {
    private val d = { v: Float -> ctx.dpi(v) }
    private var all: List<Entry> = emptyList()
    private var rows: List<Row> = emptyList()
    private var selected: Set<String>? = null         // null: a tap plays
    private val stills = HashMap<String, Bitmap?>()   // (350 to 460 KB each, a screenful is 8: kept while the sheet is open)

    private val head = label(ctx, "", 12f, 400, K.TEXT3, mono = true)
    private val work = label(ctx, "", 12f, 500, K.WORK_TEXT).apply {   // what is enhanced, or why it waits
        gravity = Gravity.CENTER_VERTICAL; background = box(K.SELECTED, 18f, ctx, K.WORK_LINE); setPadding(d(12f), 0, d(12f), 0); visibility = View.GONE
        setCompoundDrawables(ctx.getDrawable(R.drawable.ic_enhance)!!.mutate().apply { setTint(K.ACCENT); setBounds(0, 0, d(14f), d(14f)) }, null, null, null); compoundDrawablePadding = d(8f)
    }
    private val empty = label(ctx, "No recordings yet. Tap REC while you watch.", 15f, 500, K.TEXT2).apply { gravity = Gravity.CENTER; visibility = View.GONE }
    private val select = barButton(ctx, "Select", null) { choose(emptySet()) }
    private val browsing = bar(K.SURFACE)
    private val selecting = bar(K.SELECTING)
    private val count = label(ctx, "", 18f, 600, K.TEXT)
    private val enhance = barButton(ctx, "Enhance", R.drawable.ic_enhance, fg = K.ACCENT, line = K.WORK_LINE) { on.enhance(able().map { it.r.id }); choose(null) }
    private val share = barButton(ctx, "Share", R.drawable.ic_share) { shareVideos(ctx, chosen().map { it.r }) }
    private val delete = barButton(ctx, "Delete", R.drawable.ic_delete, fg = K.DELETE, line = K.DELETE_LINE) {
        confirmDelete(ctx, chosen().map { it.r }) { on.delete(chosen().map { it.r }); choose(null) }
    }

    private fun chosen() = all.filter { it.r.id in selected.orEmpty() }
    private fun able() = chosen().filter { (Act.ENHANCE to true) in menuOf(it, markOf(it, auto(), Enhancer.progress, Enhancer.waiting), false) }

    private fun choose(ids: Set<String>?) {
        selected = ids
        browsing.visibility = if (ids == null) VISIBLE else GONE; selecting.visibility = if (ids == null) GONE else VISIBLE
        count.text = "${ids?.size ?: 0} selected"
        enhance.usable(able().isNotEmpty()); share.usable(!ids.isNullOrEmpty()); delete.usable(!ids.isNullOrEmpty())
        renew()
    }

    /** Back: ends selecting. false: there was nothing to end. */
    fun back(): Boolean = (selected != null).also { if (it) choose(null) }

    private val adapter = object : BaseAdapter() {
        override fun getCount() = rows.size
        override fun getItem(i: Int) = rows[i]
        override fun getItemId(i: Int) = i.toLong()
        override fun getViewTypeCount() = 2
        override fun getItemViewType(i: Int) = if (rows[i] is Row.Day) 0 else 1
        override fun areAllItemsEnabled() = false
        override fun isEnabled(i: Int) = false   // (the tiles take the taps)
        override fun getView(i: Int, old: View?, parent: ViewGroup): View = when (val r = rows[i]) {
            is Row.Day -> (old as android.widget.TextView? ?: label(context, "", 12f, 600, K.TEXT3).apply { letterSpacing = 0.06f; setPadding(0, d(14f), 0, d(10f)) }).apply { text = r.name }
            is Row.Tiles -> (old as LinearLayout? ?: LinearLayout(context).apply {
                setPadding(0, 0, 0, d(12f))
                repeat(IN_A_ROW) { addView(Tile(), LayoutParams(0, -2, 1f).apply { if (it > 0) marginStart = d(14f) }) }
            }).also { v -> for (n in 0 until IN_A_ROW) (v.getChildAt(n) as Tile).show(r.of.getOrNull(n)) }
        }
    }
    private val list = ListView(ctx)

    /** What changes while one looks, in place. */
    private fun renew() = tiles { mark() }
    private fun tiles(f: Tile.() -> Unit) { for (i in 0 until list.childCount) (list.getChildAt(i) as? LinearLayout)?.let { for (n in 0 until it.childCount) (it.getChildAt(n) as Tile).f() } }

    private var seen: Pair<String?, Int>? = null
    private val tick = object : Runnable {
        override fun run() {
            val text = enhanceLine(Enhancer.waiting, Enhancer.progress, Enhancer.queued)
            if (work.text.toString() != text) { work.text = text; work.visibility = if (text.isEmpty()) GONE else VISIBLE }
            renew()
            val now = Enhancer.progress?.id to Enhancer.queued
            if (seen != null && seen != now) load()   // (one is done, or left)
            seen = now
            postDelayed(this, 1000)
        }
    }
    override fun onAttachedToWindow() { super.onAttachedToWindow(); post(tick) }
    override fun onDetachedFromWindow() { removeCallbacks(tick); menu?.dismiss(); super.onDetachedFromWindow() }

    private fun bar(ground: Int) = LinearLayout(context).apply { gravity = Gravity.CENTER_VERTICAL; setPadding(d(6f), 0, d(16f), 0); setBackgroundColor(ground) }
    private fun gap() = LayoutParams(-2, d(44f)).apply { marginStart = d(8f) }

    init {
        orientation = VERTICAL
        background = box(K.SURFACE, 0f, ctx)
        isClickable = true   // taps must not reach the video underneath
        browsing.addView(barButton(ctx, "", R.drawable.ic_back, "Back", fg = K.TEXT2, line = 0) { on.back() }, LayoutParams(d(44f), d(44f)))
        browsing.addView(LinearLayout(ctx).apply { orientation = VERTICAL; addView(label(ctx, "Recordings", 18f, 600, K.TEXT)); addView(head) }, LayoutParams(0, -2, 1f).apply { marginStart = d(8f) })
        browsing.addView(work, LayoutParams(-2, d(36f)))
        browsing.addView(select, gap())
        selecting.addView(barButton(ctx, "", R.drawable.ic_close, "Stop selecting", fg = K.TEXT2, line = 0) { choose(null) }, LayoutParams(d(44f), d(44f)))
        selecting.addView(count, LayoutParams(0, -2, 1f).apply { marginStart = d(8f) })
        for (b in listOf(enhance, share, delete)) selecting.addView(b, gap())
        selecting.visibility = GONE; select.visibility = GONE
        for (b in listOf(browsing, selecting)) addView(b, LayoutParams(-1, d(60f)))
        addView(View(ctx).apply { setBackgroundColor(K.ROW_LINE) }, LayoutParams(-1, 1))
        val body = FrameLayout(ctx)
        body.addView(list.apply {
            divider = null; setPadding(d(24f), d(4f), d(24f), d(12f)); clipToPadding = false; isVerticalScrollBarEnabled = false
            adapter = this@GalleryScreen.adapter
        }, FrameLayout.LayoutParams(-1, -1))
        body.addView(empty, FrameLayout.LayoutParams(-1, -1))
        addView(body, LayoutParams(-1, 0, 1f))
    }

    /** The list anew, then the stills one by one as they are read. */
    fun load() = files.execute {
        val found = recordings.all().map { Entry(it, recordings.hasNotes(it)) }
        post {
            all = found; rows = galleryRows(found, LocalDateTime.now())
            head.text = galleryHead(found.map { it.r }); select.visibility = if (found.isEmpty()) GONE else VISIBLE
            empty.visibility = if (found.isEmpty()) VISIBLE else GONE
            adapter.notifyDataSetChanged()
            selected?.let { choose(if (found.isEmpty()) null else stillThere(it, found)) }
        }
        for ((r) in found) files.execute {   // (each by itself: a recording that is to end does not wait for them all)
            if (!isAttachedToWindow || stills.containsKey(r.id)) return@execute
            val b = recordings.still(r)?.let { BitmapFactory.decodeFile(it.path, BitmapFactory.Options().apply { inPreferredConfig = Bitmap.Config.RGB_565 }) }
            post { stills[r.id] = b; tiles { picture(r.id) } }   // (not the list anew: that takes a tap from under the finger)
        }
    }

    private var menu: PopupWindow? = null
    private fun menu(e: Entry, at: View) {
        val body = LinearLayout(context).apply { orientation = VERTICAL; background = box(K.MENU, 12f, context, K.BUTTON_LINE); setPadding(d(6f), d(6f), d(6f), d(6f)) }
        val w = PopupWindow(body, d(196f), 0, true).apply { elevation = context.dp(12f) }.also { menu = it }
        for ((act, yes) in menuOf(e, markOf(e, auto(), Enhancer.progress, Enhancer.waiting), recording())) {
            val (text, icon, colour) = when (act) {
                Act.ENHANCE -> Triple("Enhance", R.drawable.ic_enhance, K.ACCENT)
                Act.STOP -> Triple("Stop enhancing", R.drawable.ic_close, K.TEXT)
                Act.COMPARE -> Triple("Compare", R.drawable.ic_compare, K.TEXT)
                Act.SHARE -> Triple("Share", R.drawable.ic_share, K.TEXT)
                Act.DELETE -> Triple("Delete", R.drawable.ic_delete, K.DELETE)
            }
            if (act == Act.DELETE) body.addView(View(context).apply { setBackgroundColor(K.LINE) }, LayoutParams(-1, d(1f)).apply { topMargin = d(4f); bottomMargin = d(4f) })
            body.addView(barButton(context, text, icon, fg = colour, line = 0) {
                w.dismiss()
                when (act) {
                    Act.ENHANCE -> on.enhance(listOf(e.r.id))
                    Act.STOP -> on.stop(e.r.id)
                    Act.COMPARE -> on.open(e, true)
                    Act.SHARE -> shareVideos(context, listOf(e.r))
                    Act.DELETE -> confirmDelete(context, listOf(e.r)) { on.delete(listOf(e.r)) }
                }
            }.apply { (this as android.widget.Button).gravity = Gravity.CENTER_VERTICAL or Gravity.START; usable(yes) }, LayoutParams(-1, d(44f)))
        }
        body.measure(View.MeasureSpec.makeMeasureSpec(w.width, View.MeasureSpec.EXACTLY), 0)
        w.height = body.measuredHeight   // (told, it goes up where there is no room below; "as high as it is" is cut off there)
        w.showAsDropDown(at, 0, -d(4f), Gravity.END)
    }

    private inner class Tile : LinearLayout(context) {
        private var e: Entry? = null
        private val still = ImageView(context).apply { scaleType = ImageView.ScaleType.CENTER_CROP; setBackgroundColor(K.VOID) }
        private val made = chip(context); private val length = chip(context)
        private val part = PartBar(context)
        private val check = ImageView(context).apply { setPadding(d(2f), d(2f), d(2f), d(2f)) }
        private val title = label(context, "", 13f, 600, K.TEXT, mono = true).cut()
        private val line = label(context, "", 12f, 400, K.TEXT3).cut()
        private val more = barButton(context, "", R.drawable.ic_more, fg = K.TEXT2, line = 0) { e?.let { menu(it, moreView()) } }
        private fun moreView(): View = more
        private val frame = object : FrameLayout(context) {
            override fun onMeasure(w: Int, h: Int) = super.onMeasure(w, MeasureSpec.makeMeasureSpec(MeasureSpec.getSize(w) * 9 / 16, MeasureSpec.EXACTLY))
        }

        init {
            orientation = VERTICAL
            isClickable = true; isFocusable = true
            setOnClickListener { e?.let { x -> selected?.let { choose(if (x.r.id in it) it - x.r.id else it + x.r.id) } ?: on.open(x, false) } }
            setOnLongClickListener { e?.let { x -> if (selected == null) choose(setOf(x.r.id)) }; true }
            frame.outlineProvider = object : ViewOutlineProvider() { override fun getOutline(v: View, o: Outline) = o.setRoundRect(0, 0, v.width, v.height, context.dp(10f)) }
            frame.clipToOutline = true
            fun put(v: View, w: Int, h: Int, where: Int, m: Float = 6f) = frame.addView(v, FrameLayout.LayoutParams(w, h, where).apply { setMargins(d(m), d(m), d(m), d(m)) })
            put(still, -1, -1, 0, 0f)
            put(made, -2, -2, Gravity.TOP or Gravity.START); put(length, -2, -2, Gravity.BOTTOM or Gravity.END)
            put(part, -1, d(3f), Gravity.BOTTOM, 0f); put(check, d(24f), d(24f), Gravity.TOP or Gravity.END)
            addView(frame, LayoutParams(-1, -2))
            addView(LinearLayout(context).apply {
                addView(LinearLayout(context).apply { orientation = VERTICAL; setPadding(0, d(6f), 0, 0); addView(title); addView(line) }, LayoutParams(0, -2, 1f))
                addView(more, LayoutParams(d(44f), d(44f)).apply { marginEnd = -d(10f) })
            }, LayoutParams(-1, -2))
            clipChildren = false
        }

        fun show(e: Entry?) {
            this.e = e
            visibility = if (e == null) INVISIBLE else VISIBLE
            if (e == null) return
            still.setImageBitmap(stills[e.r.id])
            length.text = playTime(e.r.seconds.toLong()); title.text = entryTitle(e.r)
            more.contentDescription = "More for ${title.text}"
            mark()
        }

        fun picture(of: String) { if (e?.r?.id == of) still.setImageBitmap(stills[of]) }

        fun mark() {
            val e = e ?: return; val p = Enhancer.progress; val m = markOf(e, auto(), p, Enhancer.waiting); val chosen = selected?.let { e.r.id in it }
            made.show(m, p)
            part.visibility = if (m == Mark.ENHANCING) VISIBLE else GONE; part.part = percent(p) / 100f
            val t = tileLine(e, m, Enhancer.waiting)
            if (line.text.toString() != t) line.text = t
            line.setTextColor(if (m == Mark.FAILED) K.CAUTION else K.TEXT3)
            more.visibility = if (chosen == null) VISIBLE else INVISIBLE
            check.visibility = if (chosen == null) GONE else VISIBLE
            if (chosen != isSelected || check.background == null) {
                isSelected = chosen == true
                check.background = box(if (isSelected) K.ACCENT else 0x80040608.toInt(), 12f, context, K.TEXT, 2f)
                check.setImageDrawable(if (isSelected) context.getDrawable(R.drawable.ic_check)!!.mutate().apply { setTint(K.ON_ACCENT) } else null)
                frame.foreground = if (isSelected) box(0, 10f, context, K.ACCENT, 3f) else null
            }
            contentDescription = listOf(title.text, t, length.text, badge(m, p).lowercase()).filter { it.isNotEmpty() }.joinToString(", ")
        }
    }
}
