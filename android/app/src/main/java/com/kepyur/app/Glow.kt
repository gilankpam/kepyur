package com.kepyur.app

import android.content.Context
import android.graphics.Canvas
import android.graphics.LinearGradient
import android.graphics.Paint
import android.graphics.RadialGradient
import android.graphics.Shader
import android.view.View

/** The warning: a soft light from its frame's edge, strongest there. Around the Quest's picture, none of it over it; in
 *  from the edges of a phone's screen. It comes, goes and pulses by EdgeFade. In HudLayout's units.
 *  The phone's has a copy on the web, web/app/src/stage/Glow.svelte: a change goes in both. */
class Glow(ctx: Context) : View(ctx) {
    private val fade = EdgeFade(this)
    private val paint = Paint()   // no antialiasing: the parts meet without a seam
    private var fit: Fit? = null   // null: not placed yet
    private var frame = SHEET
    private var reach = GLOW_QUEST
    private var made: Tone? = null   // the tone the parts are made for; null: make them
    private var parts = emptyList<Pair<Box, Shader>>()

    fun place(fit: Fit, frame: Box, reach: Reach) {
        if (fit == this.fit && frame == this.frame && reach == this.reach) return
        this.fit = fit; this.frame = frame; this.reach = reach; made = null
        invalidate()
    }

    fun show(t: Tone, pulse: Boolean) = fade.show(t, pulse)
    fun clear() = fade.clear()

    // shortcut: first guess at the strength and its falloff, tune in the headset
    private fun make() {
        made = fade.tone
        val rgb = toneColor(fade.tone) and 0xFFFFFF
        val f = frame; val (x, y) = reach
        // outward: bright at the picture, then a long faint tail, which the HUD's texts lie on
        val colours = (if (x < 0) floatArrayOf(0.9f, 0.55f, 0.26f, 0.08f, 0f) else floatArrayOf(1f, 0.72f, 0.42f, 0.2f, 0.07f, 0f))
            .map { ((it * 255).toInt() shl 24) or rgb }.toIntArray()
        val at = if (x < 0) null else floatArrayOf(0f, 0.07f, 0.2f, 0.42f, 0.7f, 1f)   // null: evenly apart
        fun side(b: Box, x0: Float, y0: Float, x1: Float, y1: Float) =
            b to LinearGradient(x0, y0, x1, y1, colours, at, Shader.TileMode.CLAMP)
        val (l, r, t, b) = glowSides(f, reach)
        parts = listOf(side(l, f.l, 0f, f.l - x, 0f), side(r, f.r, 0f, f.r + x, 0f), side(t, 0f, f.t, 0f, f.t - y), side(b, 0f, f.b, 0f, f.b + y))
        if (x < 0) return   // inward the sides cross in the corners: brighter there
        fun corner(b: Box, cx: Float, cy: Float) = b to RadialGradient(cx, cy, x, colours, at, Shader.TileMode.CLAMP)
        parts = parts + listOf(corner(Box(f.l - x, f.t - y, f.l, f.t), f.l, f.t), corner(Box(f.r, f.t - y, f.r + x, f.t), f.r, f.t),
            corner(Box(f.l - x, f.b, f.l, f.b + y), f.l, f.b), corner(Box(f.r, f.b, f.r + x, f.b + y), f.r, f.b))
    }

    override fun onDetachedFromWindow() {
        fade.stop()
        super.onDetachedFromWindow()
    }

    override fun onDraw(c: Canvas) {
        val fit = fit ?: return
        if (fade.tone == Tone.NONE) return
        if (made != fade.tone) make()
        c.scale(fit.px, fit.px); c.translate(-fit.visible.l, -fit.visible.t)
        val a = (255 * fade.strength()).toInt()   // one for all the parts
        for ((b, shader) in parts) {
            paint.shader = shader; paint.alpha = a
            c.drawRect(b.l, b.t, b.r, b.b, paint)
        }
        fade.drawn()
    }
}
