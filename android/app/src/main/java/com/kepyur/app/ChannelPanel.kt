package com.kepyur.app

import android.content.Context
import android.graphics.Bitmap
import android.graphics.drawable.GradientDrawable
import android.graphics.drawable.InsetDrawable
import android.text.TextUtils
import android.util.TypedValue
import android.view.Gravity
import android.view.View
import android.widget.Button
import android.widget.FrameLayout
import android.widget.ImageView
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.TextView
import java.nio.ByteBuffer
import kotlin.math.abs

/** What an empty list says under its title. Low band is remembered, so it may be on from another day. */
fun emptyText(scanning: Boolean, lowBand: Boolean) = when {
    lowBand -> "Only the low band is scanned. Turn off Low band for the usual channels."
    scanning -> "Still scanning. A channel shows up here as soon as a video transmitter powers on."
    else -> "Tap Scan to look again."
}

const val SNAP_W = 240; const val SNAP_H = 180   // dsp/snapshot.h
const val LIVE_S = 15L   // heard this lately: live

/** The channel was not heard lately (the scan stopped): its picture is an old one, and dimmed. */
fun isStale(p: Pilot) = p.ageS > LIVE_S

// pilots come only from scans: a channel watched from Last used or by hand gets a row of its own, first
fun panelRows(pilots: List<Pilot>, w: Watch?): List<Pilot> =
    if (w == null || pilots.any { abs(it.mhz - w.mhz) < 4 }) pilots
    else listOf(Pilot(w.mhz, w.name, "", w.bars, 0)) + pilots

fun countText(mode: String, n: Int): String = when (mode) { "scan" -> "$n on air"; "idle" -> "paused"; else -> "" }

fun label(ctx: Context, text: String, sp: Float, weight: Int, color: Int, mono: Boolean = false) = TextView(ctx).apply {
    this.text = text
    typeface = if (mono) Fonts.mono(ctx, weight) else Fonts.sans(ctx, weight)
    setTextSize(TypedValue.COMPLEX_UNIT_SP, sp); setTextColor(color); maxLines = 1
}

// setText re-lays the view out even for the same words; status comes 4 times a second
private fun TextView.put(t: String) { if (!TextUtils.equals(text, t)) text = t }

// a pilot's own name, else the channel table's
fun pilotLabel(p: Pilot, channels: List<Channel>) =
    channelLabel(p.name.ifBlank { nearestChannel(channels, p.mhz)?.name ?: "" }, p.mhz)

/** Right-docked list of what the scan found, Stop while scanning and Scan otherwise. While nothing is watched it is
 *  the start screen: held open, Last used on top. */
class ChannelPanel(ctx: Context, private val onPick: (Pilot) -> Unit, onRescan: () -> Unit, onStop: () -> Unit,
                   private val onTuneManually: () -> Unit, onClose: () -> Unit, private val onLast: (Tuned) -> Unit,
                   onSettings: () -> Unit, private val snapshot: (Long) -> ByteArray?,
                   onRecordings: (() -> Unit)? = null) : LinearLayout(ctx) {
    private class Row(val p: Pilot, val view: LinearLayout, val bar: View, val pic: ImageView, val name: TextView,
                      val bars: SignalBars) { var on: Boolean? = null; var shown: Bitmap? = null }

    private val count = label(ctx, "", 12f, 500, K.TEXT3, mono = true)
    private val rows = LinearLayout(ctx)
    private val list = ScrollView(ctx)
    private val empty = LinearLayout(ctx)
    private val items = ArrayList<Row>()
    private val pics = HashMap<Long, Bitmap>()   // the listed channels' pictures by number (the rows are made anew with each pass)
    private val close = ImageView(ctx)
    private val lastRow = LinearLayout(ctx)
    private val lastName = label(ctx, "", 14f, 600, K.ACCENT, mono = true)
    private val lastBadge = FrameLayout(ctx)
    private var last: Tuned? = null
    private val stop = small(secondaryButton(ctx, "Stop") { onStop() })
    private val scan = small(primaryButton(ctx, "Scan", R.drawable.ic_refresh) { onRescan() })
    private val emptyTitle = label(ctx, "", 18f, 600, K.TEXT)
    private val emptyBody = label(ctx, "", 13f, 400, K.TEXT2)

    /** False while the panel is the start screen: no X, nothing behind it to go back to. */
    var closable = true
        set(v) { if (field != v) { field = v; close.visibility = if (v) VISIBLE else GONE } }

    private fun dp(v: Float) = context.dpi(v)
    private fun line() = View(context).apply { setBackgroundColor(K.LINE) }
    private fun small(b: Button) = b.apply { setTextSize(TypedValue.COMPLEX_UNIT_SP, 14f); setPadding(dp(12f), 0, dp(12f), 0) }

    init {
        orientation = VERTICAL
        isClickable = true   // taps on the panel must not reach the picture (a tap there closes the panel)
        // only the left edge shows a line: the others sit just outside the view
        background = InsetDrawable(box(K.SURFACE, 0f, ctx, K.LINE), 0, -dp(1f), -dp(1f), -dp(1f))
        setPadding(0, 0, 0, 0)   // the inset would otherwise become negative padding

        val header = LinearLayout(ctx).apply { gravity = Gravity.CENTER_VERTICAL; setPadding(dp(16f), dp(6f), dp(6f), dp(4f)) }
        header.addView(label(ctx, "Channels", 18f, 600, K.TEXT))
        header.addView(count, LayoutParams(0, -2, 1f).apply { marginStart = dp(10f) })
        if (onRecordings != null) header.addView(ImageView(ctx).apply {
            setImageDrawable(ctx.getDrawable(R.drawable.ic_recordings)!!.mutate().apply { setTint(K.TEXT2) })
            setPadding(dp(13f), dp(13f), dp(13f), dp(13f))
            contentDescription = "Recordings"
            setOnClickListener { onRecordings() }
        }, LayoutParams(dp(48f), dp(48f)))
        header.addView(ImageView(ctx).apply {
            setImageDrawable(ctx.getDrawable(R.drawable.ic_gear)!!.mutate().apply { setTint(K.TEXT2) })
            setPadding(dp(13f), dp(13f), dp(13f), dp(13f))
            contentDescription = "Settings"
            setOnClickListener { onSettings() }
        }, LayoutParams(dp(48f), dp(48f)))
        header.addView(close.apply {
            setImageDrawable(ctx.getDrawable(R.drawable.ic_close)!!.mutate().apply { setTint(K.TEXT2) })
            setPadding(dp(13f), dp(13f), dp(13f), dp(13f))
            contentDescription = "Close channel list"
            setOnClickListener { onClose() }
        }, LayoutParams(dp(48f), dp(48f)))
        addView(header)

        addView(line(), LayoutParams(-1, dp(1f)))
        lastRow.apply {
            gravity = Gravity.CENTER_VERTICAL; setPadding(dp(16f), 0, dp(16f), 0)
            setBackgroundColor(K.SELECTED); visibility = GONE
            setOnClickListener { last?.let(onLast) }
            addView(ImageView(ctx).apply { setImageDrawable(ctx.getDrawable(R.drawable.ic_clock)!!.mutate().apply { setTint(K.TEXT3) }) },
                LayoutParams(dp(18f), dp(18f)))
            addView(LinearLayout(ctx).apply {
                orientation = VERTICAL
                addView(label(ctx, "Last used", 12f, 500, K.TEXT3))
                addView(lastName, LayoutParams(-2, -2).apply { topMargin = dp(4f) })
            }, LayoutParams(0, -2, 1f).apply { marginStart = dp(10f) })
            addView(lastBadge)
        }
        addView(lastRow, LayoutParams(-1, dp(62f)))
        rows.orientation = VERTICAL
        rows.dividerDrawable = GradientDrawable().apply { setColor(K.ROW_LINE); setSize(0, dp(1f)) }
        rows.showDividers = SHOW_DIVIDER_MIDDLE or SHOW_DIVIDER_END
        list.addView(rows)
        empty.apply { orientation = VERTICAL; gravity = Gravity.CENTER; setPadding(dp(20f), dp(12f), dp(20f), dp(12f)) }
        empty.addView(emptyTitle.apply { gravity = Gravity.CENTER })
        empty.addView(emptyBody.apply {
            maxLines = 3; gravity = Gravity.CENTER; setLineSpacing(0f, 1.45f)
        }, LayoutParams(-2, -2).apply { topMargin = dp(8f) })
        addView(FrameLayout(ctx).apply {
            addView(list, FrameLayout.LayoutParams(-1, -1))
            addView(empty, FrameLayout.LayoutParams(-1, -1))
        }, LayoutParams(-1, 0, 1f))

        addView(line(), LayoutParams(-1, dp(1f)))
        addView(LinearLayout(ctx).apply {
            setPadding(dp(12f), dp(10f), dp(12f), dp(10f))
            addView(stop, LayoutParams(-2, dp(48f)).apply { marginEnd = dp(8f) })
            addView(scan, LayoutParams(-2, dp(48f)).apply { marginEnd = dp(8f) })
            addView(small(secondaryButton(ctx, "Tune manually", R.drawable.ic_grid) { onTuneManually() }), LayoutParams(0, dp(48f), 1f))
        })
    }

    fun render(s: RadioStatus, watching: Tuned?, channels: List<Channel>, last: Tuned?, wide: Boolean, lowBand: Boolean) {
        val scanning = s.mode == "scan"
        // Last used: one tap back to it while nothing is watched
        val showLast = watching == null && last != null
        lastRow.visibility = if (showLast) VISIBLE else GONE
        if (showLast && last != this.last) {
            this.last = last
            lastName.put(channelLabel(nearestChannel(channels, last!!.hz / 1e6)?.name ?: "", last.hz / 1e6))
            lastBadge.removeAllViews(); lastBadge.addView(sourceBadge(context, "Analog"))
        }
        count.put(countText(s.mode, s.pilots.size))
        stop.visibility = if (scanning) VISIBLE else GONE
        scan.visibility = if (scanning) GONE else VISIBLE
        val ps = panelRows(s.pilots, if (watching != null) s.watch else null)
        val nothing = ps.isEmpty()
        if (nothing) {
            emptyTitle.put(if (scanning) "Nothing on air yet" else "Scan paused")
            emptyBody.put(emptyText(scanning, lowBand))
        }
        empty.visibility = if (nothing) VISIBLE else GONE
        list.visibility = if (nothing) GONE else VISIBLE

        pics.keys.retainAll(ps.mapTo(HashSet()) { it.pic })
        // ages and bars tick every status; the rows themselves only change when the list does
        if (!sameRows(ps)) {
            rows.removeAllViews(); items.clear()
            for (p in ps) items.add(row(p, channels).also { rows.addView(it.view, LayoutParams(-1, dp(62f))) })
        }
        for ((i, r) in items.withIndex()) {
            val p = ps[i]
            val on = watching != null && abs(watching.hz - p.mhz * 1e6) < 4e6
            val pic = picture(p.pic)
            if (r.shown !== pic) { r.shown = pic; r.pic.setImageBitmap(pic) }
            r.pic.alpha = if (isStale(p)) 0.35f else 1f
            // the camera's 4:3 as the picture is shown: stretched to 16:9, else cropped to the box
            r.pic.scaleType = if (wide) ImageView.ScaleType.FIT_XY else ImageView.ScaleType.CENTER_CROP
            if (r.on != on) {   // restyle only on a change: setTextColor and setBackgroundColor allocate
                r.on = on
                r.view.isSelected = on   // said by a screen reader
                r.name.setTextColor(if (on) K.ACCENT else K.TEXT)
                r.bar.setBackgroundColor(if (on) K.ACCENT else 0)
                r.view.setBackgroundColor(if (on) K.SELECTED else 0)
            }
            if (r.bars.level != p.bars) r.bars.level = p.bars
        }
    }

    /** The picture with this number; null: none (yet), or its channel has just left the list. */
    private fun picture(id: Long): Bitmap? = if (id == 0L) null else pics[id] ?: snapshot(id)?.let { px ->
        Bitmap.createBitmap(SNAP_W, SNAP_H, Bitmap.Config.ARGB_8888)
            .apply { copyPixelsFromBuffer(ByteBuffer.wrap(px)) }.also { pics[id] = it }
    }

    private fun sameRows(ps: List<Pilot>) = ps.size == items.size && items.indices.all {
        val a = items[it].p; val b = ps[it]
        a.mhz == b.mhz && a.name == b.name && a.std == b.std
    }

    private fun row(p: Pilot, channels: List<Channel>): Row {
        val v = LinearLayout(context).apply {
            gravity = Gravity.CENTER_VERTICAL
            setOnClickListener { onPick(p) }   // whole row is the target
        }
        val bar = View(context)
        v.addView(bar, LayoutParams(dp(3f), -1))
        val pic = ImageView(context).apply {   // (without a picture: its ground)
            background = box(K.RAISED, 5f, context); foreground = box(0, 5f, context, K.LINE)
            clipToOutline = true
        }
        v.addView(pic, LayoutParams(dp(76f), dp(43f)).apply { marginStart = dp(9f) })
        val name = label(context, pilotLabel(p, channels), 15f, 600, K.TEXT, mono = true)
        v.addView(name, LayoutParams(0, -2, 1f).apply { marginStart = dp(12f) })
        val bars = SignalBars(context)
        v.addView(bars, LayoutParams(-2, -2).apply { marginStart = dp(10f); marginEnd = dp(16f) })
        return Row(p, v, bar, pic, name, bars)
    }
}
