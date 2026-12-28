package com.kepyur.app

import android.content.Context
import android.graphics.Canvas
import android.graphics.Paint
import android.graphics.Typeface
import android.os.SystemClock
import android.text.TextPaint
import android.text.TextUtils
import android.view.View

/** What the Quest's HUD shows. [plate]: a dark ground under the texts (the room is behind them). [readout]: the
 *  setting's. [sys] and [stages]: the Stats; both empty, none. [hot]: a hand points at the readout; [from]: a hand
 *  or a finger holds it, taken from there, and [pos] is where it would drop it.
 *  [battery]: the device's, %. [aside]: hudLayout's. */
data class HudState(val v: VideoState, val pos: Pos, val plate: Boolean, val readout: Boolean,
                    val sys: List<Pair<String, String>>, val stages: List<Pair<String, String>>,
                    val hot: Boolean = false, val from: Pos? = null, val battery: Int? = null, val wide: Boolean = false,
                    val aside: Float = 0f)

private const val SLIDE_MS = 150f
private const val PLATE = 0xD6040608.toInt()   // Void at 84 %, as the phone's pill

/** Around the picture: the edge meters (antenna bars with the dB at their end, channel, fps, latency and the device's
 *  battery), the Stats beside it, and the status pill. The user's canvas "Kepyur Quest stats HUD", A.1. Each piece
 *  is drawn in the canvas's sizes, scaled into its box (Fit.hud). The web has a copy, web/app/src/stage/huddraw.js: a
 *  change goes in both. */
class Hud(ctx: Context) : View(ctx) {
    private var s: HudState? = null
    private var fit = Fit(1f)
    private var phone = false
    private val fill = Paint(Paint.ANTI_ALIAS_FLAG)
    private val ink = TextPaint(Paint.ANTI_ALIAS_FLAG)
    private val mono = Fonts.mono(ctx, 600)
    private val title = Fonts.sans(ctx, 600)
    private val detail = Fonts.sans(ctx, 500)

    /** Where the sheet lies on this view. [phone]: the texts, which may lie on the video, have a shadow, and the battery is
     *  in the screen's top right corner, not in the readout. */
    fun place(fit: Fit, phone: Boolean = false) {
        this.fit = fit; this.phone = phone
        invalidate()
    }

    /** null: nothing (the status card is up). */
    fun show(state: HudState?) {
        if (state == s) return
        val was = s?.from
        s = state
        if (state?.from != null && was == null) {
            val b = layout(state, state.from).readout
            x = (b.l + b.r) / 2; y = (b.t + b.b) / 2
            gripped = false
        }
        slideFrom = if (state?.from == null && was != null) SystemClock.uptimeMillis() else if (state == null || state.from != null) 0 else slideFrom
        invalidate()
    }

    // The middle of the HUD in the hand, which has it where it took it; let go, it slides from there to its place.
    private var x = 0f
    private var y = 0f
    private var gripX = 0f
    private var gripY = 0f
    private var gripped = false
    private var slideFrom = 0L   // uptime ms; 0: it does not

    /** The hand or finger that holds the HUD points here, in the sheet's units. */
    fun carry(toX: Float, toY: Float) {
        if (s?.from == null) return
        if (!gripped) { gripped = true; gripX = x - toX; gripY = y - toY }
        x = toX + gripX; y = toY + gripY
        invalidate()
    }

    private fun layout(s: HudState, pos: Pos) = hudLayout(pos, s.v.antennas.size, s.plate, s.wide, fit, s.aside)

    override fun onDraw(c: Canvas) {
        val s = s ?: return
        c.scale(fit.px, fit.px); c.translate(-fit.visible.l, -fit.visible.t)
        val l = layout(s, s.pos)
        if (s.from != null) {
            for (p in Pos.values()) if (p != s.pos) outline(c, layout(s, p).readout, 0x50EEF3F6)
        } else if (s.readout) {
            val left = if (slideFrom == 0L) 0f else 1 - (SystemClock.uptimeMillis() - slideFrom) / SLIDE_MS
            if (left > 0) {
                readoutAt(c, s, s.pos, left * left)
                postInvalidateOnAnimation()
            } else {
                slideFrom = 0
                readoutAt(c, s, s.pos, 0f)
                if (s.hot) outline(c, l.readout, 0xB0EEF3F6.toInt())
            }
        }
        if (s.sys.isNotEmpty()) {
            piece(c, l.stats, l) { stats(c, it, s) }
        }
        if (phone && s.readout && s.battery != null) {
            val b = batteryBox(fit)
            c.save()
            c.translate(b.r, b.t); c.scale(l.scale, l.scale)
            battery(c, s.battery, 0f, 16f, right = true)
            c.restore()
        }
        s.v.pill?.let { pill(c, l, it) }
        if (s.from != null) {
            outline(c, l.readout, K.ACCENT)
            val b = layout(s, s.from).readout
            c.saveLayerAlpha(x - b.w / 2 - 8, y - b.h / 2 - 8, x + b.w / 2 + 8, y + b.h / 2 + 8, 200)   // see-through
            readoutAt(c, s, s.from, 1f)
            c.restore()
        }
    }

    /** The readout as it is at [pos], [k] of the way from there to the hand. */
    private fun readoutAt(c: Canvas, s: HudState, pos: Pos, k: Float) {
        val l = layout(s, pos)
        val b = l.readout
        val battery = if (phone) null else s.battery
        c.save()
        c.translate(k * (x - (b.l + b.r) / 2), k * (y - (b.t + b.b) / 2))
        piece(c, b, l) { if (pos == Pos.LEFT || pos == Pos.RIGHT) meters(c, it, s.v, pos, battery) else lines(c, it, s.v, pos, battery) }
        c.restore()
    }

    private fun outline(c: Canvas, b: Box, color: Int) {
        fill.style = Paint.Style.STROKE; fill.strokeWidth = 2f
        box(c, b.l - 7, b.t - 7, b.r + 7, b.b + 7, color, 10f)
        fill.style = Paint.Style.FILL
    }

    /** The canvas scaled into [b], with the plate if there is one: [draw] gets what is inside it. */
    private inline fun piece(c: Canvas, b: Box, l: HudLayout, draw: (Box) -> Unit) {
        val w = b.w / l.scale; val h = b.h / l.scale; val pad = l.pad
        c.save()
        c.translate(b.l, b.t); c.scale(l.scale, l.scale)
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
        if (phone && face == mono) setShadowLayer(3f, 0f, 1.5f, K.VOID) else clearShadowLayer()   // (the pill has its own ground)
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

    /** An icon as full as the battery, and the figure: from [x], or up to it with [right]. */
    private fun battery(c: Canvas, pct: Int, x: Float, base: Float, right: Boolean) {
        val color = toneColor(batteryTone(pct))
        val text = "$pct%"
        val l = if (right) x - pen(24f, color).measureText(text) - 34 else x
        pen(24f, color); put(c, text, l + 34, base)
        val t = base - 16; val r = l + 24
        fill.style = Paint.Style.STROKE; fill.strokeWidth = 2f
        box(c, l + 1, t, r, t + 14, color, 3f)
        fill.style = Paint.Style.FILL
        box(c, r + 1.5f, t + 4, r + 4, t + 10, color, 1f)
        box(c, l + 3.5f, t + 2.5f, l + 3.5f + (r - l - 6) * pct / 100, t + 11.5f, color, 1f)
    }

    private fun chip(c: Canvas, a: AntennaRow, x: Float, y: Float) {
        val on = a.active && a.tone != Tone.CRITICAL   // (lost: neither receives)
        if (on) box(c, x, y, x + 24, y + 24, K.ACCENT, 4f)
        pen(18f, if (on) K.ON_ACCENT else toneColor(a.tone))
        put(c, a.letter, x + 12 - ink.measureText(a.letter) / 2, y + 18.75f)
    }

    /** Left and right: the bars standing beside the picture, the texts outside them, down at their foot. */
    private fun meters(c: Canvas, b: Box, v: VideoState, pos: Pos, battery: Int?) {
        val textW = 102f
        val right = pos == Pos.LEFT   // the texts end at the bars
        val x = if (right) b.l + textW else b.r - textW
        val mid = 28f
        val small = 20f
        battery?.let { battery(c, it, x, b.t + 21, right) }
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
            chip(c, a, cx - 12, b.b - 24)
        }
    }

    /** Above and under: a line of text, and the bars lying between it and the picture. */
    private fun lines(c: Canvas, b: Box, v: VideoState, pos: Pos, battery: Int?) {
        val gap = 14f
        val textT = if (pos == Pos.TOP) b.t else b.b - 38
        val barsT = if (pos == Pos.TOP) b.t + 38 + gap else b.t
        val base = textT + 38 * 7 / 8f
        val (big, under) = heading(v.channel)
        pen(38f, K.TEXT, true); val x = put(c, big, b.l, base) + 10
        pen(20f, K.TEXT2); put(c, under, x, base)
        // the battery at the far end, on its own; "100%" and the gap
        battery?.let { battery(c, it, b.r, base, true); box(c, b.r - 108, textT + 7, b.r - 106, textT + 35, K.LINE) }
        val r = if (battery != null) b.r - 122 else b.r
        figure(c, v.lat, 28f, 18f, 6f, toneColor(v.latTone), r, base, true)
        // the fps keep their place while the latency changes: "100 ms" and the gap
        figure(c, fps(v), 28f, 18f, 6f, toneColor(v.fpsTone), r - 102, base, true)

        v.antennas.forEachIndexed { i, a ->
            val y = barsT + i * 38; val cy = y + 18
            val color = toneColor(a.tone)
            chip(c, a, b.l, cy - 12)
            val l = b.l + 34; val r = b.r - 88; val w = r - l
            box(c, l, cy - 7, r, cy + 7, K.LINE, 3f)
            box(c, l, cy - 7, l + w * a.fraction, cy + 7, color, 3f)
            val size = if (a.text == "lost") 28f else 36f
            figure(c, a.text, size, 18f, 5f, color, b.r, y + 31.5f, true, tight = true)
        }
    }

    // ---- the Stats

    private fun stats(c: Canvas, b: Box, s: HudState) {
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

    // ---- the pill: filled when it warns

    private fun pill(c: Canvas, l: HudLayout, p: Pill) {
        val warns = p.tone == Tone.CRITICAL || p.tone == Tone.CAUTION
        val big = 24f
        val small = 19f
        val titleW = pen(big, 0, face = title).measureText(p.title)
        val words = TextUtils.ellipsize(p.detail, pen(small, 0, face = detail), l.picture.w / l.scale - titleW - 56, TextUtils.TruncateAt.END).toString()
        val wordsW = if (words.isEmpty()) 0f else 12 + ink.measureText(words)
        val w = 44 + titleW + wordsW
        val h = l.pillH / l.scale; val x = -w / 2; val r = h / 2
        c.save()
        c.translate(SHEET_W / 2, l.pillTop); c.scale(l.scale, l.scale)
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
