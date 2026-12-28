package com.kepyur.app

import android.annotation.SuppressLint
import android.content.Context
import android.graphics.Canvas
import android.graphics.Paint
import android.view.MotionEvent
import android.view.View
import android.view.ViewConfiguration
import kotlin.math.abs
import kotlin.math.roundToInt

/** Draws the sliders over the picture (LOOK's) and the ratio's row, each by its middle [y], in the sheet's units.
 *  The web has a copy, web/app/src/stage/Sliders.svelte and lib/sliders.js: a change goes in both. */
class SliderRows(ctx: Context) {
    private val fill = Paint(Paint.ANTI_ALIAS_FLAG)
    private val ink = Paint(Paint.ANTI_ALIAS_FLAG).apply { typeface = Fonts.sans(ctx, 600); textSize = 18f; textAlign = Paint.Align.CENTER }

    private fun words(v: Int) = if (v > 0) "+$v" else if (v < 0) "\u2212${-v}" else "0"

    private fun row(c: Canvas, y: Float, name: String, color: Int) {
        fill.color = color
        c.drawRoundRect(SLIDER_L, y - SLIDER_H / 2, SLIDER_R, y + SLIDER_H / 2, SLIDER_H / 2, SLIDER_H / 2, fill)
        ink.color = K.TEXT
        ink.textAlign = Paint.Align.LEFT
        c.drawText(name, SLIDER_L + 22, y + 6, ink)
        ink.textAlign = Paint.Align.CENTER
    }

    fun slider(c: Canvas, i: Int, y: Float, v: Int, hot: Boolean) {
        row(c, y, LOOK[i], if (hot) 0xE8262F37.toInt() else 0xC00F1316.toInt())
        c.drawText(words(v), 902f, y + 6, ink)
        val x = 750 + v * SLIDER_STEP   // (strip_hands.cpp puts the line's end there)
        fill.color = 0x60EEF3F6
        c.drawRoundRect(640f, y - 3, 860f, y + 3, 3f, 3f, fill)
        c.drawRect(749f, y - 8, 751f, y + 8, fill)
        fill.color = K.ACCENT
        c.drawRect(minOf(750f, x), y - 3, maxOf(750f, x), y + 3, fill)
        fill.color = if (hot) K.TEXT else 0xFFC8D0D6.toInt()
        c.drawCircle(x, y, if (hot) 11f else 9f, fill)
    }

    /** [hot]: the one pointed at, 0: 4:3, 1: 16:9. */
    fun ratio(c: Canvas, y: Float, wide: Boolean, hot: Int? = null) {
        row(c, y, "Ratio", 0xC00F1316.toInt())
        for (i in 0..1) {
            val l = 640f + i * 146; val on = wide == (i == 1)
            fill.color = if (on) K.ACCENT else if (hot == i) 0xFF3A4650.toInt() else 0x40EEF3F6
            c.drawRoundRect(l, y - 17, l + 138, y + 17, 17f, 17f, fill)
            ink.color = if (on) K.ON_ACCENT else K.TEXT
            c.drawText(if (i == 0) "4:3" else "16:9", l + 69, y + 6, ink)
        }
    }
}

private const val SLIDER_STEP = 1.1f   // units along the line for 1 of the value

/** A slider's value: in steps of 5, and it catches at 0. strip_hands.cpp has the same rule (slider_at). */
fun lookAt(v: Float): Int = if (abs(v) < 4) 0 else (v.coerceIn(-100f, 100f) / 5).roundToInt() * 5

/** A finger on a slider at [x0], whose value was [from]: it counts from where it began to move, so a touch alone, or one
 *  that rolls a little, changes nothing. */
class SliderDrag(val i: Int, private val from: Int, private val x0: Float) {
    private var start = Float.NaN   // NaN: not moved yet

    fun at(x: Float, slop: Float): Int {
        if (start.isNaN()) { if (abs(x - x0) <= slop) return from; start = x }
        return lookAt(from + (x - start) / SLIDER_STEP)
    }
}

/** The middle of a row on the phone, the ratio's after LOOK's: clear of the HUD and of the pill opposite it. */
fun phoneRowY(pos: Pos, i: Int): Float = when (pos) { Pos.TOP -> 482f; Pos.BOTTOM -> 435f; else -> 536f } + 54 * i

sealed interface Hit {
    data class Slider(val i: Int) : Hit
    data class Ratio(val wide: Boolean?) : Hit   // null: its name, which changes nothing
    object Away : Hit
}

/** What a finger is on, in the sheet's units. */
fun hitAt(x: Float, y: Float, pos: Pos): Hit {
    val i = (0..LOOK.size).firstOrNull { abs(y - phoneRowY(pos, it)) < 27 }
    if (i == null || x < SLIDER_L || x > SLIDER_R) return Hit.Away
    return if (i < LOOK.size) Hit.Slider(i) else Hit.Ratio(if (x < 630) null else x > 782)
}

/** The phone's sliders over the live video: a drag sideways anywhere on a row moves its value from where it was, and it
 *  alone shows meanwhile. [onAway]: a tap beside them. It takes every touch while it is up. */
class PictureSliders(ctx: Context, private val onLook: (i: Int, v: Int) -> Unit, private val onWide: (Boolean) -> Unit,
                     private val onAway: () -> Unit) : View(ctx) {
    private val rows = SliderRows(ctx)
    private var fit = Fit(1f)
    private var pos = Pos.LEFT
    private var look = LOOK.map { 0 }
    private var wide = false
    private val finger = FirstFinger()
    private val slop = ViewConfiguration.get(ctx).scaledTouchSlop
    private var hit: Hit = Hit.Away   // where it came down
    private var held: SliderDrag? = null

    val open get() = visibility == VISIBLE

    init { visibility = GONE }

    fun place(fit: Fit) { this.fit = fit; invalidate() }

    /** [pos]: the HUD's. */
    fun show(pos: Pos, look: List<Int>, wide: Boolean) {
        this.pos = pos; this.look = look; this.wide = wide
        visibility = VISIBLE
        invalidate()
    }

    fun hide() { finger.drop(); held = null; visibility = GONE }

    @SuppressLint("ClickableViewAccessibility")
    override fun onTouchEvent(e: MotionEvent): Boolean {
        val (touch, px, py) = finger.on(e)
        val x = fit.visible.l + px / fit.px; val y = fit.visible.t + py / fit.px
        when (touch) {
            Touch.DOWN -> {
                hit = hitAt(x, y, pos)
                held = (hit as? Hit.Slider)?.let { SliderDrag(it.i, look[it.i], x) }
            }
            Touch.MOVE -> {
                val d = held ?: return true
                val v = d.at(x, slop / fit.px)
                if (v == look[d.i]) return true   // nothing to draw
                look = look.toMutableList().also { it[d.i] = v }
                onLook(d.i, v)
            }
            Touch.UP -> {
                val to = hit
                if (held == null && hitAt(x, y, pos) == to) when (to) {
                    is Hit.Ratio -> to.wide?.let { wide = it; onWide(it) }
                    Hit.Away -> onAway()
                    is Hit.Slider -> {}
                }
                held = null
            }
            Touch.CANCEL -> held = null
            Touch.NONE -> return true
        }
        invalidate()
        return true
    }

    override fun onDraw(c: Canvas) {
        c.scale(fit.px, fit.px); c.translate(-fit.visible.l, -fit.visible.t)
        held?.i?.let { return rows.slider(c, it, phoneRowY(pos, it), look[it], hot = true) }
        for (i in LOOK.indices) rows.slider(c, i, phoneRowY(pos, i), look[i], hot = false)
        rows.ratio(c, phoneRowY(pos, LOOK.size), wide)
    }
}
