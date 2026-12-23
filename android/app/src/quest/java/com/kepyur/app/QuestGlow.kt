package com.kepyur.app

import android.content.Context
import android.graphics.Canvas
import android.graphics.LinearGradient
import android.graphics.Paint
import android.graphics.RadialGradient
import android.graphics.Shader
import android.view.View

/** The Quest's warning: a soft light around the picture, strongest at its edge, none of it over it. It comes, goes and
 *  pulses as the phone's stripes do (EdgeFade). In QuestHudLayout's units. */
class QuestGlow(ctx: Context) : View(ctx) {
    private val fade = EdgeFade(this)
    private val paint = Paint()   // no antialiasing: the parts meet without a seam
    private var p = Box(0f, 0f, 0f, 0f)
    private var reach = 0f
    private var made: Tone? = null   // the tone the parts are made for; null: make them
    private var parts = emptyList<Pair<Box, Shader>>()

    fun place(picture: Box, width: Float) {
        if (picture == p && width == reach) return
        p = picture; reach = width; made = null
        invalidate()
    }

    fun show(t: Tone, pulse: Boolean) = fade.show(t, pulse)
    fun clear() = fade.clear()

    // shortcut: first guess at the strength and its falloff, tune in the headset
    private fun make() {
        made = fade.tone
        val rgb = toneColor(fade.tone) and 0xFFFFFF
        val colours = floatArrayOf(0.9f, 0.55f, 0.26f, 0.08f, 0f).map { ((it * 255).toInt() shl 24) or rgb }.toIntArray()
        val g = reach
        fun side(b: Box, x0: Float, y0: Float, x1: Float, y1: Float) =
            b to LinearGradient(x0, y0, x1, y1, colours, null, Shader.TileMode.CLAMP)
        fun corner(b: Box, x: Float, y: Float) = b to RadialGradient(x, y, g, colours, null, Shader.TileMode.CLAMP)
        parts = listOf(
            side(Box(p.l - g, p.t, p.l, p.b), p.l, 0f, p.l - g, 0f), side(Box(p.r, p.t, p.r + g, p.b), p.r, 0f, p.r + g, 0f),
            side(Box(p.l, p.t - g, p.r, p.t), 0f, p.t, 0f, p.t - g), side(Box(p.l, p.b, p.r, p.b + g), 0f, p.b, 0f, p.b + g),
            corner(Box(p.l - g, p.t - g, p.l, p.t), p.l, p.t), corner(Box(p.r, p.t - g, p.r + g, p.t), p.r, p.t),
            corner(Box(p.l - g, p.b, p.l, p.b + g), p.l, p.b), corner(Box(p.r, p.b, p.r + g, p.b + g), p.r, p.b))
    }

    override fun onDetachedFromWindow() {
        fade.stop()
        super.onDetachedFromWindow()
    }

    override fun onDraw(c: Canvas) {
        if (fade.tone == Tone.NONE || reach == 0f) return
        if (made != fade.tone) make()
        c.scale(width / SHEET_W, width / SHEET_W)
        val a = (255 * fade.strength()).toInt()   // one for all the parts
        for ((b, shader) in parts) {
            paint.shader = shader; paint.alpha = a
            c.drawRect(b.l, b.t, b.r, b.b, paint)
        }
        fade.drawn()
    }
}
