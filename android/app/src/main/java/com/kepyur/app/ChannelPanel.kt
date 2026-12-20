package com.kepyur.app

import android.content.Context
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
import kotlin.math.abs

fun rowState(p: Pilot, watching: Boolean): Pair<String, Tone> = when {
    watching -> "Watching" to Tone.ACCENT
    p.ageS <= 15 -> "Live" to Tone.MUTED
    else -> "seen ${p.ageS}s ago" to Tone.CAUTION
}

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
                   onSettings: () -> Unit) : LinearLayout(ctx) {
    private class Row(val p: Pilot, val view: LinearLayout, val bar: View, val name: TextView, val state: TextView,
                      val bars: SignalBars) { var tone: Tone? = null }

    private val count = label(ctx, "", 12f, 500, K.TEXT3, mono = true)
    private val rows = LinearLayout(ctx)
    private val list = ScrollView(ctx)
    private val empty = LinearLayout(ctx)
    private val items = ArrayList<Row>()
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

    fun render(s: RadioStatus, watching: Tuned?, channels: List<Channel>, last: Tuned?) {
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
            emptyBody.put(if (scanning) "Still scanning. A channel shows up here as soon as a video transmitter powers on."
                          else "Tap Scan to look again.")
        }
        empty.visibility = if (nothing) VISIBLE else GONE
        list.visibility = if (nothing) GONE else VISIBLE

        // ages and bars tick every status; the rows themselves only change when the list does
        if (!sameRows(ps)) {
            rows.removeAllViews(); items.clear()
            for (p in ps) items.add(row(p, channels).also { rows.addView(it.view, LayoutParams(-1, dp(62f))) })
        }
        for ((i, r) in items.withIndex()) {
            val p = ps[i]
            val on = watching != null && abs(watching.hz - p.mhz * 1e6) < 4e6
            val (word, tone) = rowState(p, on)
            r.state.put(word)
            if (r.tone != tone) {   // restyle only on a change: setTextColor and setBackgroundColor allocate
                r.tone = tone
                r.state.setTextColor(toneColor(tone))
                r.name.setTextColor(if (on) K.ACCENT else K.TEXT)
                r.bar.setBackgroundColor(if (on) K.ACCENT else 0)
                r.view.setBackgroundColor(if (on) K.SELECTED else 0)
            }
            if (r.bars.level != p.bars) r.bars.level = p.bars
        }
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
        val name = label(context, pilotLabel(p, channels), 15f, 600, K.TEXT, mono = true)
        val state = label(context, "", 12f, 500, K.TEXT3)
        val col = LinearLayout(context).apply { orientation = VERTICAL }
        col.addView(name)
        col.addView(LinearLayout(context).apply {
            gravity = Gravity.CENTER_VERTICAL
            addView(sourceBadge(context, p.std.ifEmpty { "Analog" }))
            addView(state, LayoutParams(-2, -2).apply { marginStart = dp(8f) })
        }, LayoutParams(-2, -2).apply { topMargin = dp(6f) })
        v.addView(col, LayoutParams(0, -2, 1f).apply { marginStart = dp(13f) })
        val bars = SignalBars(context)
        v.addView(bars, LayoutParams(-2, -2).apply { marginStart = dp(10f); marginEnd = dp(16f) })
        return Row(p, v, bar, name, state, bars)
    }
}
