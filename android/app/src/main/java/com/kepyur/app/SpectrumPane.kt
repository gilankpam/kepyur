package com.kepyur.app

import android.content.Context
import android.graphics.Canvas
import android.graphics.DashPathEffect
import android.graphics.Paint
import android.graphics.Path
import android.text.TextUtils
import android.util.TypedValue
import android.view.Gravity
import android.view.View
import android.view.accessibility.AccessibilityNodeInfo
import android.widget.FrameLayout
import android.widget.ImageView
import android.widget.LinearLayout
import android.widget.TextView
import kotlin.math.abs

private const val TOP_DB = 45f   // the chart's fixed scale, dB over the floor; higher is clipped

/** The scan screen's left area: the band picture of the looping scan (Native.spectrum), its max hold, the sweep line,
 *  the channels under it, and a label per listed pilot that picks it. */
class SpectrumPane(ctx: Context, private val onPick: (Pilot) -> Unit, private val onLowBand: (Boolean) -> Unit) : FrameLayout(ctx) {
    private val chart = Chart(ctx)
    private var lowBand = false
    private val chip = object : TextView(ctx) {
        override fun onInitializeAccessibilityNodeInfo(info: AccessibilityNodeInfo) {
            super.onInitializeAccessibilityNodeInfo(info)
            info.className = "android.widget.ToggleButton"; info.isCheckable = true; info.isChecked = lowBand
        }
    }
    private val chipOn = box(K.SELECTED, 8f, ctx, K.ACCENT)
    private val chipOff = box(K.RAISED, 8f, ctx, K.LINE)
    private var hold: FloatArray? = null
    private val tags = ArrayList<FrameLayout>()   // peak labels, reused; the pilot each picks is its tag
    private var tagChannels: List<Channel>? = null
    private var tagLow = false

    private fun dp(v: Float) = context.dp(v)

    init {
        isClickable = true   // taps on the chart must not reach the picture under it
        setBackgroundColor(K.CARD_GROUND)
        addView(chart, LayoutParams(-1, -1))
        val bar = LinearLayout(ctx).apply { gravity = Gravity.CENTER_VERTICAL }
        bar.addView(ImageView(ctx).apply { setImageDrawable(ctx.getDrawable(R.drawable.ic_spectrum)!!.mutate().apply { setTint(K.TEXT) }) },
            LinearLayout.LayoutParams(ctx.dpi(16f), ctx.dpi(16f)).apply { marginStart = ctx.dpi(4f) })
        bar.addView(label(ctx, "Spectrum", 16f, 600, K.TEXT), LinearLayout.LayoutParams(0, -2, 1f).apply { marginStart = ctx.dpi(8f) })
        bar.addView(chip.apply {
            text = "Low band"; typeface = Fonts.mono(ctx, 500); setTextSize(TypedValue.COMPLEX_UNIT_SP, 13f)
            gravity = Gravity.CENTER; setPadding(ctx.dpi(12f), 0, ctx.dpi(12f), 0); minWidth = ctx.dpi(44f)
            isClickable = true; isFocusable = true
            setOnClickListener { setLow(!lowBand); onLowBand(lowBand) }
        }, LinearLayout.LayoutParams(-2, ctx.dpi(44f)))
        addView(bar, LayoutParams(-1, ctx.dpi(44f)).apply { setMargins(ctx.dpi(12f), ctx.dpi(8f), ctx.dpi(16f), 0) })
        setLow(false, force = true)
    }

    private fun setLow(on: Boolean, force: Boolean = false) {
        if (on == lowBand && !force) return
        lowBand = on
        chip.background = if (on) chipOn else chipOff
        chip.setTextColor(if (on) K.ACCENT else K.TEXT2)
    }

    /** The max hold starts again (a new scan session). */
    fun resetHold() { hold = null }

    /** Each status while the screen is up. s null (the radio not open): an empty chart. accentMhz: the label there
     *  (±4 MHz) is the watched / last picked one. */
    fun show(s: Spectrum?, pilots: List<Pilot>, lowBand: Boolean, accentMhz: Double?, channels: List<Channel>) {
        setLow(lowBand)
        if (lowBand != tagLow || channels !== tagChannels) {
            tagLow = lowBand; tagChannels = channels
            chart.channels(axisChannels(lowBand, channels).sortedBy { it.mhz })
        }
        val axis = spectrumAxis(lowBand)
        if (s != null) hold = maxHold(hold, s.db)
        chart.set(s, hold, axis)
        val labels = if (s == null) emptyList() else peakLabels(pilots, s, axis, channels)
        for ((i, l) in labels.withIndex()) {
            val t = if (i < tags.size) tags[i] else newTag().also { tags.add(it); addView(it, 1, LayoutParams(-2, -2)) }   // below the bar: the Low band chip wins the overlap
            t.tag = l.pilot
            val tv = t.getChildAt(0) as TextView
            val on = accentMhz != null && abs(l.pilot.mhz - accentMhz) <= 4.0
            if (!TextUtils.equals(tv.text, l.text) || t.measuredWidth == 0) {
                tv.text = l.text; t.contentDescription = "Watch ${l.text} MHz"
                t.measure(MeasureSpec.UNSPECIFIED, MeasureSpec.UNSPECIFIED)
            }
            if (tv.isSelected != on) {   // restyle only on a change
                tv.isSelected = on
                tv.background = tagBox(on)   // one each: a drawable shared by views of other sizes draws at the wrong bounds
                tv.setTextColor(if (on) K.ON_ACCENT else K.TEXT)
            }
            t.visibility = VISIBLE
        }
        placed = labels; place()
        for (i in labels.size until tags.size) tags[i].visibility = GONE
    }

    private var placed: List<PeakLabel> = emptyList()
    private fun place() {
        for ((i, l) in placed.withIndex()) {
            val t = tags[i]
            t.translationX = chart.xOf(l.mhz) - t.measuredWidth / 2f
            t.translationY = chart.yOf(l.db) - t.measuredHeight
        }
    }

    private fun tagBox(on: Boolean) = if (on) box(K.ACCENT, 5f, context, K.ACCENT) else box(K.RAISED, 5f, context, K.BUTTON_LINE)

    // a pill on the bottom of a ≥44 dp target, the target's bottom on the curve
    private fun newTag() = FrameLayout(context).apply {
        minimumHeight = context.dpi(44f); minimumWidth = context.dpi(44f)
        setPadding(0, 0, 0, context.dpi(4f))
        isClickable = true; isFocusable = true
        setOnClickListener { v -> (v.tag as? Pilot)?.let(onPick) }
        addView(label(context, "", 11f, 600, K.TEXT, mono = true).apply {
            background = tagBox(false); setPadding(context.dpi(6f), context.dpi(2f), context.dpi(6f), context.dpi(2f))
        }, LayoutParams(-2, -2, Gravity.BOTTOM or Gravity.CENTER_HORIZONTAL))
    }

    /** Grid, curves and the axis rows, drawn; the paths are rebuilt only when a new picture comes. */
    private inner class Chart(ctx: Context) : View(ctx) {
        var axisChs: List<Channel> = emptyList()
        private var names: Array<String> = emptyArray()
        private var freqs: Array<String> = emptyArray()
        private var s: Spectrum? = null
        private var holdDb: FloatArray? = null
        private var lo = 5630.0
        private var hi = 5955.0
        private var l = 0f; private var t = 0f; private var r = 0f; private var b = 0f
        private val live = Path(); private val fill = Path(); private val old = Path(); private val held = Path()
        private val stroke = Paint(Paint.ANTI_ALIAS_FLAG).apply { style = Paint.Style.STROKE; strokeJoin = Paint.Join.ROUND }
        private val fillPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply { color = (K.ACCENT and 0xFFFFFF) or 0x1A000000 }
        private val dash = DashPathEffect(floatArrayOf(dp(2f), dp(3f)), 0f)
        private val tick = DashPathEffect(floatArrayOf(dp(3f), dp(3f)), 0f)
        private fun sp(v: Float) = TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_SP, v, resources.displayMetrics)
        private val axisText = Paint(Paint.ANTI_ALIAS_FLAG).apply { typeface = Fonts.mono(ctx, 400); textSize = sp(10f); color = K.TEXT3 }
        private val nameText = Paint(Paint.ANTI_ALIAS_FLAG).apply {
            typeface = Fonts.mono(ctx, 600); textSize = sp(10f); color = K.TEXT2; textAlign = Paint.Align.CENTER
        }
        private val ascent = -axisText.fontMetrics.ascent

        fun channels(chs: List<Channel>) {
            axisChs = chs
            names = Array(chs.size) { chs[it].name }; freqs = Array(chs.size) { chs[it].mhz.toString() }
            invalidate()
        }

        fun set(s: Spectrum?, hold: FloatArray?, axis: ClosedFloatingPointRange<Double>) {
            this.s = s; holdDb = hold; lo = axis.start; hi = axis.endInclusive
            build(); invalidate()
        }

        fun xOf(mhz: Double) = (l + (mhz - lo) / (hi - lo) * (r - l)).toFloat()
        fun yOf(db: Float) = b - db.coerceIn(0f, TOP_DB) / TOP_DB * (b - t)

        override fun onSizeChanged(w: Int, h: Int, ow: Int, oh: Int) {
            l = dp(12f + 40f); t = dp(8f + 44f + 30f); r = w - dp(16f); b = h - dp(6f + 18f + 22f)
            build(); place()   // (the labels sit by the chart's size)
        }

        // NaN (never seen, as at the axis ends) breaks a line; the pass under way (left of at) bright and filled
        private fun build() {
            live.rewind(); fill.rewind(); old.rewind(); held.rewind()
            val s = s ?: return
            if (r <= l || b <= t) return
            val at = s.atMhz
            var liveOn = false; var oldOn = false; var holdOn = false; var lastX = 0f
            val hd = holdDb
            for (i in s.db.indices) {
                val mhz = s.mhzAt(i)
                if (mhz !in lo..hi) continue
                val x = xOf(mhz); val v = s.db[i]
                val isLive = at <= 0.0 || mhz <= at || (at < 5640.0 && mhz > 5640.0)   // (a pass ends in the low part: the main band is this pass's)
                if (liveOn && (v.isNaN() || !isLive)) { fill.lineTo(lastX, b); fill.close(); liveOn = false }
                if (v.isNaN() || isLive) oldOn = false
                val hv = if (hd != null && i < hd.size) hd[i] else Float.NaN   // (no boxing: this runs per bin)
                if (hv.isNaN()) holdOn = false
                else { val y = yOf(hv); if (holdOn) held.lineTo(x, y) else { held.moveTo(x, y); holdOn = true } }
                if (v.isNaN()) continue
                val y = yOf(v)
                if (isLive) {
                    if (liveOn) { live.lineTo(x, y); fill.lineTo(x, y) }
                    else { live.moveTo(x, y); fill.moveTo(x, b); fill.lineTo(x, y); liveOn = true }
                    lastX = x
                } else if (oldOn) old.lineTo(x, y) else { old.moveTo(x, y); oldOn = true }
            }
            if (liveOn) { fill.lineTo(lastX, b); fill.close() }
        }

        override fun onDraw(c: Canvas) {
            if (r <= l || b <= t) return
            stroke.pathEffect = null; stroke.strokeWidth = dp(1f)
            stroke.color = K.ROW_LINE
            for (k in 0..2) { val y = t + (b - t) * (1 + 2 * k) / 7f; c.drawLine(l, y, r, y, stroke) }
            stroke.color = K.LINE; c.drawLine(l, b, r, b, stroke)

            c.drawPath(fill, fillPaint)
            stroke.color = K.BUTTON_LINE; stroke.strokeWidth = dp(1.5f); c.drawPath(old, stroke)
            stroke.color = K.TEXT3; stroke.strokeWidth = dp(1f); stroke.pathEffect = dash; c.drawPath(held, stroke)
            stroke.pathEffect = null
            stroke.color = K.ACCENT; stroke.strokeWidth = dp(1.75f); c.drawPath(live, stroke)
            val at = s?.atMhz ?: 0.0
            if (at > 0.0 && at in lo..hi) {
                stroke.color = (K.TEXT and 0xFFFFFF) or 0x8C000000.toInt(); stroke.strokeWidth = dp(1f)
                val x = xOf(at); c.drawLine(x, t, x, b, stroke)
            }

            // MHz at each axis channel (a label that would touch the one before it is left out), then the names
            val rowY = b + dp(18f)
            c.drawText("MHz", l - dp(40f), b + dp(4f) + ascent, axisText)
            c.drawText("Race", l - dp(40f), rowY + dp(5f) + ascent, axisText)
            stroke.color = K.LINE; stroke.strokeWidth = dp(1f); stroke.pathEffect = tick
            c.drawLine(l, rowY, r, rowY, stroke)
            stroke.pathEffect = null; stroke.color = K.TEXT3
            var lastRight = Float.NEGATIVE_INFINITY
            for (i in names.indices) {
                val x = xOf(axisChs[i].mhz.toDouble())
                val w = axisText.measureText(freqs[i])
                if (x - w / 2 >= lastRight + dp(4f)) { c.drawText(freqs[i], x - w / 2, b + dp(4f) + ascent, axisText); lastRight = x + w / 2 }
                c.drawLine(x, rowY, x, rowY + dp(5f), stroke)
                c.drawText(names[i], x, rowY + dp(5f) + ascent, nameText)
            }
        }
    }
}
