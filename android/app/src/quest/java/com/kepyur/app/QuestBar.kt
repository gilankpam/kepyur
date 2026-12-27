package com.kepyur.app

import android.content.Context
import android.graphics.Canvas
import android.graphics.Paint
import android.graphics.Path
import android.graphics.drawable.Drawable
import android.view.View

/** The strip by the Quest's picture (stripCentre) while a hand points there: the record button, the sliders' button, the room's opacity, a handle to drag the
 *  picture by, Fixed / Follow, recentre. And the sliders over the picture while they are open, and an arc about the corner a hand resizes it by. In the sheet's units; native/quest/strip_hands.cpp (zone_at) finds what is
 *  pointed at by the same numbers. */
class QuestBar(ctx: Context) : View(ctx) {
    private var shown = false
    private var zone = 0   // strip_hands.hpp's Zone
    private var mid = 0f
    private var follow = true
    private var pct = 0        // the room's opacity; 0: off
    private var room = false   // the headset has passthrough
    private fun icon(id: Int) = context.getDrawable(id)!!.mutate()
    private val goggles = icon(R.drawable.ic_goggles)
    private val pin = icon(R.drawable.ic_pin)
    private val centre = icon(R.drawable.ic_recentre)
    private val half = icon(R.drawable.ic_opacity)
    private val tune = icon(R.drawable.ic_sliders)
    private var sliders = false          // open over the picture
    private var video = false            // there is a picture to set
    private var recording = false
    private var look = LOOK.map { 0 }
    private var wide = false
    private val rows = SliderRows(ctx)
    private val fill = Paint(Paint.ANTI_ALIAS_FLAG)
    private val line = Paint(Paint.ANTI_ALIAS_FLAG).apply { style = Paint.Style.STROKE; strokeWidth = 6f; strokeCap = Paint.Cap.ROUND }
    private val corner = Path().apply { moveTo(13f, -27f); lineTo(13f, -13f); arcTo(-39f, -39f, 13f, 13f, 0f, 90f, false); lineTo(-27f, 13f) }
    private val ink = Paint(Paint.ANTI_ALIAS_FLAG).apply { typeface = Fonts.sans(ctx, 600); textSize = 18f; textAlign = Paint.Align.CENTER }

    fun show(shown: Boolean, zone: Int, sliders: Boolean) {
        this.shown = shown; this.zone = zone; this.sliders = sliders
        invalidate()
    }

    fun set(mid: Float, follow: Boolean, pct: Int, room: Boolean) {
        if (mid == this.mid && follow == this.follow && pct == this.pct && room == this.room) return
        this.mid = mid; this.follow = follow; this.pct = pct; this.room = room
        invalidate()
    }

    /** [video]: a picture, not the status card. [look]: LOOK's values. [wide]: 16:9. */
    fun picture(video: Boolean, look: List<Int>, wide: Boolean) {
        if (video == this.video && look == this.look && wide == this.wide) return
        this.video = video; this.look = look; this.wide = wide
        invalidate()
    }

    fun record(on: Boolean) { if (on != recording) { recording = on; invalidate() } }

    override fun onDraw(c: Canvas) {
        c.scale(width / SHEET_W, width / SHEET_W)
        sliderHeld(zone)?.let { return rows.slider(c, it, sliderY(mid, it), look[it], hot = true) }   // it alone
        if (sliders) {   // with no hand up too
            for (i in LOOK.indices) rows.slider(c, i, sliderY(mid, i), look[i], zone == ZONE_SLIDER + i)
            rows.ratio(c, sliderY(mid, LOOK.size), wide, zone - ZONE_RATIO)
        }
        if (!shown) return
        cornerAt(zone)?.let { arc(c, it); if (it.held) return }   // held: it alone
        val held = zone == 4
        if (zone == 5) {   // the opacity being set: its level in the handle's place
            bar(c, 645f, 795f, 4f, 0x60EEF3F6)
            if (pct > 0) bar(c, 645f, 645f + 1.5f * pct, 4f, K.ACCENT)
            button(c, 608f, half, on = true, hot = false)
            ink.color = K.TEXT
            c.drawText(if (pct > 0) "$pct %" else "Off", 832f, mid + 6, ink)
            return
        }
        val hot = held || zone == 1
        bar(c, 645f, 795f, if (hot) 6f else 4f, if (held) K.ACCENT else if (hot) K.TEXT else 0xB0EEF3F6.toInt())
        if (held || sideHeld(zone) != null) return   // (the HUD held: its places' outlines are there)
        if (room) button(c, 608f, half, on = false, hot = zone == 2)
        button(c, 832f, if (follow) goggles else pin, on = false, hot = zone == 3)
        button(c, 880f, centre, on = false, hot = zone == 6)
        if (video) recordButton(c, hot = zone == ZONE_RECORD)
        if (zone == ZONE_RECORD) label(c, 512f, recordLabel(recording))
        if (video) button(c, 560f, tune, on = sliders, hot = zone == ZONE_PICTURE)
        if (zone == ZONE_PICTURE) label(c, 560f, "Picture")
        if (zone == 2) label(c, 608f, roomLabel(pct))
        if (zone == 3) label(c, 832f, if (follow) "Keep in place" else "Follow my head")
        if (zone == 6) label(c, 880f, "Recenter")
    }

    /** What the button at [x] does, on the strip's side away from the picture. */
    private fun label(c: Canvas, x: Float, text: String) {
        val at = if (mid < SHEET_H / 2) mid - 40 else mid + 40
        val half = ink.measureText(text) / 2 + 12
        fill.color = 0xE00F1316.toInt()
        c.drawRoundRect(x - half, at - 15, x + half, at + 15, 15f, 15f, fill)
        ink.color = K.TEXT
        c.drawText(text, x, at + 6, ink)
    }

    /** About a corner of the picture, 13 outside it: the HUD begins at 26. */
    private fun arc(c: Canvas, at: Corner) {
        val p = pictureBox(wide)
        line.color = if (at.held) K.ACCENT else K.TEXT
        c.save()
        c.translate(if (at.right) p.r else p.l, if (at.bottom) p.b else p.t)
        c.scale(if (at.right) 1f else -1f, if (at.bottom) 1f else -1f)   // drawn as the bottom right one
        c.drawPath(corner, line)
        c.restore()
    }

    private fun bar(c: Canvas, l: Float, r: Float, half: Float, color: Int) {
        fill.color = color
        c.drawRoundRect(l, mid - half, r, mid + half, half, half, fill)
    }

    /** A red dot; while it records a square on red. */
    private fun recordButton(c: Canvas, hot: Boolean) {
        fill.color = if (hot) K.TEXT else if (recording) REC_FILL else 0xE00F1316.toInt()
        c.drawCircle(512f, mid, 20f, fill)
        fill.color = if (recording && !hot) K.WHITE else REC
        if (recording) c.drawRoundRect(505f, mid - 7, 519f, mid + 7, 3f, 3f, fill) else c.drawCircle(512f, mid, 8f, fill)
    }

    private fun button(c: Canvas, x: Float, icon: Drawable, on: Boolean, hot: Boolean) {
        fill.color = if (hot) K.TEXT else 0xE00F1316.toInt()
        c.drawCircle(x, mid, 20f, fill)
        icon.setTint(if (hot) K.SURFACE else if (on) K.ACCENT else K.TEXT)
        icon.setBounds((x - 13).toInt(), (mid - 13).toInt(), (x + 13).toInt(), (mid + 13).toInt())
        icon.draw(c)
    }
}
