package com.kepyur.app

import android.content.Context
import android.graphics.Canvas
import android.graphics.Paint
import android.graphics.drawable.GradientDrawable
import android.view.View

/** 7 dp bars on all four edges of the screen, one tone (A07-Warnings). Left and right carry a gradient glow; top and
 *  bottom lie over the picture (it fills the height), where the OSD rows are, so they are the bar alone. Only Critical
 *  pulses. */
class EdgeStripes(ctx: Context) : View(ctx) {
    private val d = ctx.dp(1f)
    private val bar = Paint()

    private val fade = EdgeFade(this)
    private var colour = 0
    private val glowL = GradientDrawable().apply { orientation = GradientDrawable.Orientation.LEFT_RIGHT }
    private val glowR = GradientDrawable().apply { orientation = GradientDrawable.Orientation.RIGHT_LEFT }

    fun show(t: Tone, pulse: Boolean) = fade.show(t, pulse)

    private fun recolour() {
        val c = toneColor(fade.tone)
        if (c == colour) return
        colour = c
        val cs = intArrayOf((c and 0xFFFFFF) or (140 shl 24), c and 0xFFFFFF)   // 55 % to clear
        glowL.colors = cs; glowR.colors = cs
    }

    override fun onDetachedFromWindow() {
        fade.stop()
        super.onDetachedFromWindow()
    }

    override fun onDraw(c: Canvas) {
        if (fade.tone == Tone.NONE) return
        recolour()
        val a = fade.strength()
        val w = width.toFloat(); val h = height.toFloat(); val b = 7 * d
        bar.color = toneColor(fade.tone); bar.alpha = (255 * a).toInt()
        c.drawRect(0f, 0f, b, h, bar)
        c.drawRect(w - b, 0f, w, h, bar)
        c.drawRect(b, 0f, w - b, b, bar)       // top and bottom between the side bars: no corner drawn twice
        c.drawRect(b, h - b, w - b, h, bar)
        val g = (28 * d).toInt(); val bi = b.toInt()
        glowL.setBounds(bi, 0, bi + g, height); glowR.setBounds(width - bi - g, 0, width - bi, height)
        glowL.alpha = (255 * a).toInt(); glowR.alpha = glowL.alpha
        glowL.draw(c); glowR.draw(c)
        if (fade.pulsing) postInvalidateDelayed(40)
    }
}
