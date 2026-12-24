package com.kepyur.app

import android.content.Context
import android.graphics.Canvas
import android.graphics.LinearGradient
import android.graphics.Paint
import android.graphics.RadialGradient
import android.graphics.Shader
import android.view.View

/** The warning: a soft light around the picture, strongest at its edge, and none of it over it but where there is no
 *  room beside it (glowReach: a phone's top and bottom). It comes, goes and pulses by EdgeFade. In HudLayout's units. */
class Glow(ctx: Context) : View(ctx) {
    private val fade = EdgeFade(this)
    private val paint = Paint()   // no antialiasing: the parts meet without a seam
    private var fit: Fit? = null   // null: not placed yet
    private var p = pictureBox()
    private var made: Tone? = null   // the tone the parts are made for; null: make them
    private var parts = emptyList<Pair<Box, Shader>>()

    fun place(fit: Fit, wide: Boolean) {
        val picture = pictureBox(wide)
        if (picture == p && fit == this.fit) return
        p = picture; this.fit = fit; made = null
        invalidate()
    }

    fun show(t: Tone, pulse: Boolean) = fade.show(t, pulse)
    fun clear() = fade.clear()

    // shortcut: first guess at the strength and its falloff, tune in the headset
    private fun make(visible: Box) {
        made = fade.tone
        val rgb = toneColor(fade.tone) and 0xFFFFFF
        val colours = floatArrayOf(0.9f, 0.55f, 0.26f, 0.08f, 0f).map { ((it * 255).toInt() shl 24) or rgb }.toIntArray()
        val g = glowReach(p, visible)
        // from the picture's edge ([x0], [y0]) to where it ends, whichever way that is
        fun part(x0: Float, y0: Float, x1: Float, y1: Float) = Box(minOf(x0, x1), minOf(y0, y1), maxOf(x0, x1), maxOf(y0, y1))
        fun beside(x: Float, reach: Float) =
            part(x, p.t, x + reach, p.b) to LinearGradient(x, 0f, x + reach, 0f, colours, null, Shader.TileMode.CLAMP)
        fun along(y: Float, reach: Float) =
            part(p.l, y, p.r, y + reach) to LinearGradient(0f, y, 0f, y + reach, colours, null, Shader.TileMode.CLAMP)
        // only where both its sides go out, equally far
        fun corner(x: Float, y: Float, sideways: Float, upright: Float, dx: Int, dy: Int) = if (sideways < 0 || upright < 0) null
            else part(x, y, x + dx * sideways, y + dy * upright) to RadialGradient(x, y, sideways, colours, null, Shader.TileMode.CLAMP)
        parts = listOfNotNull(beside(p.l, -g.l), beside(p.r, g.r), along(p.t, -g.t), along(p.b, g.b),
            corner(p.l, p.t, g.l, g.t, -1, -1), corner(p.r, p.t, g.r, g.t, 1, -1),
            corner(p.l, p.b, g.l, g.b, -1, 1), corner(p.r, p.b, g.r, g.b, 1, 1))
    }

    override fun onDetachedFromWindow() {
        fade.stop()
        super.onDetachedFromWindow()
    }

    override fun onDraw(c: Canvas) {
        val fit = fit ?: return
        if (fade.tone == Tone.NONE) return
        if (made != fade.tone) make(fit.visible)
        c.scale(fit.px, fit.px); c.translate(-fit.visible.l, -fit.visible.t)
        val a = (255 * fade.strength()).toInt()   // one for all the parts
        for ((b, shader) in parts) {
            paint.shader = shader; paint.alpha = a
            c.drawRect(b.l, b.t, b.r, b.b, paint)
        }
        fade.drawn()
    }
}
