package com.kepyur.app

import android.content.Context
import android.graphics.Canvas
import android.graphics.Paint
import android.graphics.drawable.Drawable
import android.view.View

/** The strip by the Quest's picture (stripCentre) while a hand points there: the room's opacity, a handle to drag the
 *  picture by, Fixed / Follow, recentre. In the sheet's units; native/quest/strip_hands.cpp (zone_at) finds what is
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
    private val fill = Paint(Paint.ANTI_ALIAS_FLAG)
    private val ink = Paint(Paint.ANTI_ALIAS_FLAG).apply { typeface = Fonts.sans(ctx, 600); textSize = 18f; textAlign = Paint.Align.CENTER }

    fun show(shown: Boolean, zone: Int) {
        this.shown = shown; this.zone = zone
        invalidate()
    }

    fun set(mid: Float, follow: Boolean, pct: Int, room: Boolean) {
        if (mid == this.mid && follow == this.follow && pct == this.pct && room == this.room) return
        this.mid = mid; this.follow = follow; this.pct = pct; this.room = room
        invalidate()
    }

    override fun onDraw(c: Canvas) {
        if (!shown) return
        c.scale(width / SHEET_W, width / SHEET_W)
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
        if (held || zone > ZONE_HUD) return   // (the HUD held: its places' outlines are there)
        if (room) button(c, 608f, half, on = false, hot = zone == 2)
        button(c, 832f, if (follow) goggles else pin, on = false, hot = zone == 3)
        button(c, 880f, centre, on = false, hot = zone == 6)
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

    private fun bar(c: Canvas, l: Float, r: Float, half: Float, color: Int) {
        fill.color = color
        c.drawRoundRect(l, mid - half, r, mid + half, half, half, fill)
    }

    private fun button(c: Canvas, x: Float, icon: Drawable, on: Boolean, hot: Boolean) {
        fill.color = if (hot) K.TEXT else 0xE00F1316.toInt()
        c.drawCircle(x, mid, 20f, fill)
        icon.setTint(if (hot) K.SURFACE else if (on) K.ACCENT else K.TEXT)
        icon.setBounds((x - 13).toInt(), (mid - 13).toInt(), (x + 13).toInt(), (mid + 13).toInt())
        icon.draw(c)
    }
}
