package com.kepyur.app

import android.view.MotionEvent
import kotlin.math.abs
import kotlin.math.hypot
import kotlin.math.max

enum class Touch { DOWN, MOVE, UP, CANCEL, NONE }

/** The finger that came first, which alone counts: another's events are NONE, and it lifting is UP while others stay
 *  down, with nothing more until the next touch (Android gives its id to a later finger). */
class FirstFinger {
    var id = -1   // -1: none
        private set

    /** [who]: whose event it is. */
    fun on(actionMasked: Int, who: Int): Touch {
        if (actionMasked == MotionEvent.ACTION_DOWN) { id = who; return Touch.DOWN }
        if (id < 0) return Touch.NONE
        return when (actionMasked) {
            MotionEvent.ACTION_MOVE -> Touch.MOVE
            MotionEvent.ACTION_UP, MotionEvent.ACTION_POINTER_UP -> if (who == id) { drop(); Touch.UP } else Touch.NONE
            MotionEvent.ACTION_CANCEL -> { drop(); Touch.CANCEL }
            else -> Touch.NONE
        }
    }

    /** The rest of its touch does nothing. */
    fun drop() { id = -1 }
}

/** The first finger's part of an event and where that is on the view; NONE: not its. */
fun FirstFinger.on(e: MotionEvent): Triple<Touch, Float, Float> {
    val touch = on(e.actionMasked, e.getPointerId(e.actionIndex))
    val i = if (touch == Touch.MOVE) e.findPointerIndex(id) else e.actionIndex   // (lifting or down, the event is its own)
    return if (touch == Touch.NONE || i < 0) Triple(Touch.NONE, 0f, 0f) else Triple(touch, e.getX(i), e.getY(i))
}

/** The side of the picture a point is toward: it stays [was] in the picture's middle and about the corners.
 *  native/quest/strip_hands.cpp has the same rule (side_at), and web/app/src/lib/huddrag.js this and HudDrag. */
fun sideAt(x: Float, y: Float, was: Pos, wide: Boolean): Pos {
    val p = pictureBox(wide)
    val u = (x - SHEET_W / 2) / (p.w / 2); val v = (y - SHEET_H / 2) / (p.h / 2)
    if (max(abs(u), abs(v)) < 0.35f) return was
    val beside = abs(u) > abs(v) * if (was == Pos.LEFT || was == Pos.RIGHT) 0.87f else 1.15f
    return if (beside) (if (u < 0) Pos.LEFT else Pos.RIGHT) else if (v < 0) Pos.TOP else Pos.BOTTOM
}

/** A finger on the phone's HUD, in the sheet's units: it holds the HUD once it has moved. */
class HudDrag {
    /** Held: the side it was taken from, and the one it would be dropped at. */
    var from: Pos? = null
        private set
    var to: Pos? = null
        private set
    private var on: Pos? = null   // the finger came down on the HUD, which is there
    private var x0 = 0f
    private var y0 = 0f

    /** [readout]: where the HUD is; null: it is not shown. */
    fun down(x: Float, y: Float, readout: Box?, pos: Pos) {
        cancel()
        val b = readout ?: return
        if (x > b.l - 8 && x < b.r + 8 && y > b.t - 8 && y < b.b + 8) { on = pos; x0 = x; y0 = y }
    }

    /** Whether the finger holds it. */
    fun move(x: Float, y: Float, slop: Float, wide: Boolean): Boolean {
        val pos = on ?: return false
        if (from == null) {
            if (hypot(x - x0, y - y0) <= slop) return false
            from = pos
        }
        to = sideAt(x, y, to ?: pos, wide)
        return true
    }

    /** The side it is dropped at; null: it was not held. */
    fun up(): Pos? = to.also { cancel() }

    fun cancel() { on = null; from = null; to = null }
}
