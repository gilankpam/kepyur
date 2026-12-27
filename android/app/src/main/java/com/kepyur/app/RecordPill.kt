package com.kepyur.app

import android.content.Context
import android.graphics.Canvas
import android.graphics.Paint
import android.graphics.RectF
import android.view.View
import android.view.accessibility.AccessibilityNodeInfo

internal const val REC = 0xFFFF4B3E.toInt()
internal const val REC_FILL = 0xFFD8352A.toInt()   // white on it: 4.7 : 1
private const val GROUND = 0xD6040608.toInt()     // as the status pill's
const val PILL_TOUCH = 48f   // dp, both ways at least
const val PILL_MIDDLE = 19f  // dp: what is drawn, from the top of that
const val PILL_H = 26f       // dp: as high as it is drawn

/** The record button: a small pill in the top right corner, left of the battery. Dark with a red dot, or red with the
 *  time; for a while after an end, what became of it. What takes a tap is larger than what is drawn. */
class RecordPill(ctx: Context, onTap: () -> Unit) : View(ctx) {
    private var state = PillState.NO_PICTURE
    private var text = "REC"
    var says = false; private set   // what became of the last one
    val on get() = state == PillState.ON
    /** In picture in picture: a red dot while recording, nothing else. */
    var dotOnly = false
        set(v) { if (v != field) { field = v; requestLayout(); invalidate() } }
    private val fill = Paint(Paint.ANTI_ALIAS_FLAG)
    private val ink = Paint(Paint.ANTI_ALIAS_FLAG).apply { typeface = Fonts.mono(ctx, 600); textSize = ctx.dp(14f) }
    private val h = ctx.dp(PILL_H); private val top = ctx.dp(PILL_MIDDLE - PILL_H / 2); private val side = ctx.dp(11f); private val dot = ctx.dp(11f); private val gap = ctx.dp(7f)

    init {
        isClickable = true; isFocusable = true
        contentDescription = recSpoken(false, 0)
        setOnClickListener { onTap() }
    }

    fun show(state: PillState, seconds: Long, message: String) {
        val t = message.ifEmpty { if (state == PillState.ON) recTime(seconds) else "REC" }
        if (state == this.state && t == text) return
        val wider = pillW(t, message.isNotEmpty()) != pillW(text, says)
        this.state = state; text = t; says = message.isNotEmpty()
        contentDescription = message.ifEmpty { recSpoken(state == PillState.ON, seconds) }
        if (says) announceForAccessibility(message)
        if (wider) requestLayout()
        invalidate()
    }

    // (the time's width, whatever its figures: the font is monospaced)
    private fun pillW(t: String, message: Boolean) = side * 2 + ink.measureText(t) + if (message) 0f else dot + gap

    override fun onMeasure(w: Int, h: Int) = setMeasuredDimension(maxOf(context.dp(PILL_TOUCH), pillW(text, says)).toInt() + 1, context.dpi(PILL_TOUCH))

    override fun onDraw(c: Canvas) {
        val on = state == PillState.ON
        if (dotOnly) {
            if (on) { fill.style = Paint.Style.FILL; fill.color = REC; c.drawCircle(width - dot, top + dot / 2, dot / 2, fill) }
            return
        }
        val w = pillW(text, says)
        val r = RectF(width - w, top, width.toFloat(), top + h)
        val dim = if (state == PillState.NO_PICTURE && !says) 0x80 else 0xFF
        fun color(x: Int) { fill.color = x; if (x != GROUND) fill.alpha = dim }
        fill.style = Paint.Style.FILL; color(if (on) REC_FILL else GROUND)
        c.drawRoundRect(r, h / 2, h / 2, fill)
        if (!on) {
            fill.style = Paint.Style.STROKE; fill.strokeWidth = context.dp(1f); color(K.BUTTON_LINE)
            r.inset(fill.strokeWidth / 2, fill.strokeWidth / 2); c.drawRoundRect(r, h / 2, h / 2, fill)
            fill.style = Paint.Style.FILL
        }
        val cy = top + h / 2
        var x = width - w + side
        if (!says) {
            if (on) { color(K.WHITE); val s = dot * 0.45f; c.drawRoundRect(x + dot / 2 - s, cy - s, x + dot / 2 + s, cy + s, dot / 6, dot / 6, fill) }
            else { color(REC); c.drawCircle(x + dot / 2, cy, dot / 2, fill) }
            x += dot + gap
        }
        ink.color = if (on) K.WHITE else K.TEXT; ink.alpha = dim
        c.drawText(text, x, cy - (ink.ascent() + ink.descent()) / 2, ink)
    }

    override fun getAccessibilityClassName(): CharSequence = "android.widget.Button"

    override fun onInitializeAccessibilityNodeInfo(info: AccessibilityNodeInfo) {
        super.onInitializeAccessibilityNodeInfo(info)
        info.isEnabled = state != PillState.NO_PICTURE
    }
}
