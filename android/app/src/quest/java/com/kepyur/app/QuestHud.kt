package com.kepyur.app

import android.content.Context
import android.graphics.Canvas
import android.graphics.Paint
import android.graphics.Typeface
import android.text.TextPaint
import android.text.TextUtils
import android.view.View

/** What the Quest's HUD shows. [plate]: a dark ground under the texts (the room is behind them). [readout]: the
 *  setting's. [sys] and [stages]: the Stats; both empty, none. */
data class HudState(val v: VideoState, val pos: Pos, val deg: Int, val plate: Boolean, val readout: Boolean,
                    val sys: List<Pair<String, String>>, val stages: List<Pair<String, String>>)

private const val PLATE = 0xD6040608.toInt()   // Void at 84 %, as the phone's pill

/** Around the Quest's picture: the edge meters (antenna bars with the dB at their end, channel, fps and latency), the
 *  Stats on the opposite side, and the status pill. The user's canvas "Kepyur Quest stats HUD", A.1. Each piece
 *  is drawn in the canvas's sizes, scaled into its box (HUD_SCALE). */
class QuestHud(ctx: Context) : View(ctx) {
    private var s: HudState? = null
    private val fill = Paint(Paint.ANTI_ALIAS_FLAG)
    private val ink = TextPaint(Paint.ANTI_ALIAS_FLAG)
    private val mono = Fonts.mono(ctx, 600)
    private val title = Fonts.sans(ctx, 600)
    private val detail = Fonts.sans(ctx, 500)

    /** null: nothing (the status card is up). */
    fun show(state: HudState?) {
        if (state == s) return
        s = state
        invalidate()
    }

    override fun onDraw(c: Canvas) {
        val s = s ?: return
        c.scale(width / SHEET_W, width / SHEET_W)
        val beside = s.pos == Pos.LEFT || s.pos == Pos.RIGHT
        val l = hudLayout(s.pos, s.deg, s.v.antennas.size, s.plate, s.v.pill != null)
        if (s.readout) {
            piece(c, l.readout, l.pad) { if (beside) meters(c, it, s) else lines(c, it, s) }
        }
        if (s.sys.isNotEmpty()) {
            piece(c, l.stats, l.pad) { if (beside) statsColumn(c, it, s) else statsRows(c, it, s, narrow = l.picture.w < 520) }
        }
        s.v.pill?.let { pill(c, l, it) }
    }

    /** The canvas scaled into [b], with the plate if there is one: [draw] gets what is inside it. */
    private inline fun piece(c: Canvas, b: Box, pad: Float, draw: (Box) -> Unit) {
        val w = b.w / HUD_SCALE; val h = b.h / HUD_SCALE
        c.save()
        c.translate(b.l, b.t); c.scale(HUD_SCALE, HUD_SCALE)
        if (pad > 0) box(c, 0f, 0f, w, h, PLATE, 12f)
        draw(Box(pad, pad, w - pad, h - pad))
        c.restore()
    }

    private fun box(c: Canvas, l: Float, t: Float, r: Float, b: Float, color: Int, radius: Float = 0f) {
        fill.color = color
        c.drawRoundRect(l, t, r, b, radius, radius, fill)
    }

    // ---- text: a line of [size] units is [size] high, its baseline 7/8 down (Plex Mono in a line of its own height)

    private fun pen(size: Float, color: Int, tight: Boolean = false, face: Typeface = mono) = ink.apply {
        typeface = face; textSize = size; this.color = color
        letterSpacing = if (tight) -1 / size else 0f   // a unit less between big figures
    }

    /** Draws [t] with the pen from [x], or up to it with [right]; returns the other end. */
    private fun put(c: Canvas, t: String, x: Float, base: Float, right: Boolean = false): Float {
        val w = ink.measureText(t)
        c.drawText(t, if (right) x - w else x, base, ink)
        return if (right) x - w else x + w
    }

    /** A figure and its smaller unit on one baseline, from [x] or up to it. */
    private fun figure(c: Canvas, text: String, size: Float, unitSize: Float, gap: Float, color: Int, x: Float, base: Float,
                       right: Boolean, tight: Boolean = false) {
        val (value, unit) = valueUnit(text)
        if (right) {
            pen(unitSize, color)
            val vx = if (unit.isEmpty()) x else put(c, unit, x, base, true) - gap
            pen(size, color, tight); put(c, value, vx, base, true)
        } else {
            pen(size, color, tight)
            val ux = put(c, value, x, base) + gap
            pen(unitSize, color); put(c, unit, ux, base)
        }
    }

    private fun fps(v: VideoState) = if (v.fps == "—") v.fps else "${v.fps} fps"

    // ---- the readout

    private fun chip(c: Canvas, a: AntennaRow, x: Float, y: Float) {
        val on = a.active && a.tone != Tone.CRITICAL   // (lost: neither receives)
        if (on) box(c, x, y, x + 24, y + 24, K.ACCENT, 4f)
        pen(18f, if (on) K.ON_ACCENT else toneColor(a.tone))
        put(c, a.letter, x + 12 - ink.measureText(a.letter) / 2, y + 18.75f)
    }

    /** Left and right: the bars standing beside the picture, the texts outside them, down at their foot. */
    private fun meters(c: Canvas, b: Box, s: HudState) {
        val v = s.v
        val textW = 102f
        val right = s.pos == Pos.LEFT   // the texts end at the bars
        val x = if (right) b.l + textW else b.r - textW
        val mid = 28f
        val small = 20f
        var y = b.b - 2                 // each line's foot, going up
        figure(c, v.lat, mid, 16f, 6f, toneColor(v.latTone), x, y - mid / 8, right)
        y -= mid + 14
        figure(c, fps(v), mid, 16f, 6f, toneColor(v.fpsTone), x, y - mid / 8, right)
        y -= mid + 30
        val (big, under) = heading(v.channel)
        pen(small, K.TEXT2); put(c, under, x, y - small / 8, right)
        y -= small + 8
        val head = if (big.firstOrNull()?.isDigit() != true) 48f else 40f   // no name: a longer word
        pen(head, K.TEXT, true); put(c, big, x, y - head / 8, right)

        val colW = 50f
        val gap = 6f
        val n = v.antennas.size
        val x0 = if (right) b.r - n * colW - (n - 1) * gap else b.l
        v.antennas.forEachIndexed { i, a ->
            val cx = x0 + i * (colW + gap) + colW / 2
            val color = toneColor(a.tone)
            val (value, unit) = valueUnit(a.text)
            val size = if (value == "lost") 17f else 38f
            pen(size, color, true); put(c, value, cx - ink.measureText(value) / 2, b.t + 56 - (if (unit.isEmpty()) 3f else 19f) - size / 8)
            pen(16f, color); put(c, unit, cx - ink.measureText(unit) / 2, b.t + 54)
            val top = b.t + 64; val foot = b.b - 32; val h = foot - top
            box(c, cx - 7, top, cx + 7, foot, K.LINE, 3f)
            box(c, cx - 7, foot - h * a.fraction, cx + 7, foot, color, 3f)
            val my = foot - h * WEAK_DB_ANALOG / BAR_FULL_DB
            box(c, cx - 15, my - 4, cx + 15, my, K.VOID)
            box(c, cx - 15, my - 3, cx + 15, my - 1, K.CAUTION)
            chip(c, a, cx - 12, b.b - 24)
        }
    }

    /** Above and under: a line of text, and the bars lying between it and the picture. */
    private fun lines(c: Canvas, b: Box, s: HudState) {
        val v = s.v
        val gap = 14f
        val textT = if (s.pos == Pos.TOP) b.t else b.b - 38
        val barsT = if (s.pos == Pos.TOP) b.t + 38 + gap else b.t
        val base = textT + 38 * 7 / 8f
        val (big, under) = heading(v.channel)
        pen(38f, K.TEXT, true); val x = put(c, big, b.l, base) + 10
        pen(20f, K.TEXT2); put(c, under, x, base)
        figure(c, v.lat, 28f, 18f, 6f, toneColor(v.latTone), b.r, base, true)
        // the fps keep their place while the latency changes: "100 ms" and the gap
        figure(c, fps(v), 28f, 18f, 6f, toneColor(v.fpsTone), b.r - 102, base, true)

        v.antennas.forEachIndexed { i, a ->
            val y = barsT + i * 38; val cy = y + 18
            val color = toneColor(a.tone)
            chip(c, a, b.l, cy - 12)
            val l = b.l + 34; val r = b.r - 88; val w = r - l
            box(c, l, cy - 7, r, cy + 7, K.LINE, 3f)
            box(c, l, cy - 7, l + w * a.fraction, cy + 7, color, 3f)
            val mx = l + w * WEAK_DB_ANALOG / BAR_FULL_DB
            box(c, mx, cy - 13, mx + 4, cy + 13, K.VOID)
            box(c, mx + 1, cy - 13, mx + 3, cy + 13, K.CAUTION)
            val size = if (a.text == "lost") 28f else 36f
            figure(c, a.text, size, 18f, 5f, color, b.r, y + 31.5f, true, tight = true)
        }
    }

    // ---- the Stats

    private fun statsColumn(c: Canvas, b: Box, s: HudState) {
        var y = b.t
        fun row(kv: Pair<String, String>) {
            pen(18f, K.TEXT3); put(c, kv.first, b.l, y + 15.75f)
            pen(18f, K.TEXT); put(c, kv.second, b.r, y + 15.75f, true)
            y += 29
        }
        s.sys.forEach(::row)
        if (s.stages.isEmpty()) return
        box(c, b.l, y + 6, b.r, y + 8, K.LINE)
        y += 25
        s.stages.forEach(::row)
    }

    private fun statsRows(c: Canvas, b: Box, s: HudState, narrow: Boolean) {
        var x = b.l
        for ((k, v) in s.sys) {
            pen(18f, K.TEXT3); x = put(c, k, x, b.t + 15.75f) + 10
            pen(18f, K.TEXT); x = put(c, v, x, b.t + 15.75f) + 36
        }
        if (s.stages.isEmpty()) return
        val nameSize = if (narrow) 14f else 16f
        val valueSize = if (narrow) 16f else 18f
        val widths = s.stages.map { (k, v) -> maxOf(pen(nameSize, K.TEXT3).measureText(k), pen(valueSize, K.TEXT).measureText(v)) }
        val gap = if (widths.size > 1) (b.w - widths.sum()) / (widths.size - 1) else 0f
        x = b.l
        s.stages.forEachIndexed { i, (k, v) ->
            pen(nameSize, K.TEXT3); put(c, k, x, b.t + 36 + nameSize * 7 / 8)
            pen(valueSize, K.TEXT); put(c, v, x, b.t + 43 + nameSize + valueSize * 7 / 8)
            x += widths[i] + gap
        }
    }

    // ---- the pill: filled when it warns

    private fun pill(c: Canvas, l: HudLayout, p: Pill) {
        val warns = p.tone == Tone.CRITICAL || p.tone == Tone.CAUTION
        val big = 24f
        val small = 19f
        val titleW = pen(big, 0, face = title).measureText(p.title)
        val words = TextUtils.ellipsize(p.detail, pen(small, 0, face = detail), l.picture.w / HUD_SCALE - titleW - 56, TextUtils.TruncateAt.END).toString()
        val wordsW = if (words.isEmpty()) 0f else 12 + ink.measureText(words)
        val w = 44 + titleW + wordsW
        val h = l.pillH / HUD_SCALE; val x = -w / 2; val r = h / 2
        c.save()
        c.translate(SHEET_W / 2, l.pillTop); c.scale(HUD_SCALE, HUD_SCALE)
        box(c, x, 0f, x + w, h, if (warns) toneColor(p.tone) else PLATE, r)
        if (!warns) {
            fill.style = Paint.Style.STROKE; fill.strokeWidth = 1.5f
            box(c, x, 0f, x + w, h, K.LINE, r)
            fill.style = Paint.Style.FILL
        }
        val cy = r
        pen(big, if (warns) K.ON_LIGHT else toneColor(p.tone), face = title); put(c, p.title, x + 22, cy + big * 0.35f)
        pen(small, if (warns) K.ON_LIGHT else K.TEXT2, face = detail); put(c, words, x + 34 + titleW, cy + small * 0.35f)
        c.restore()
    }
}
