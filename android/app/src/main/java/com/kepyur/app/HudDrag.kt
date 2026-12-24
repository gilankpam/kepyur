package com.kepyur.app

import android.view.MotionEvent
import kotlin.math.abs
import kotlin.math.hypot
import kotlin.math.max

enum class Touch { DOWN, MOVE, UP, CANCEL, NONE }

/** What an event ([id]: whose) means for the finger that came first ([first]): another's is NONE, the first one lifting
 *  is UP while others stay down. */
fun touchOf(actionMasked: Int, id: Int, first: Int): Touch = when (actionMasked) {
    MotionEvent.ACTION_DOWN -> Touch.DOWN
    MotionEvent.ACTION_MOVE -> Touch.MOVE
    MotionEvent.ACTION_UP, MotionEvent.ACTION_POINTER_UP -> if (id == first) Touch.UP else Touch.NONE
    MotionEvent.ACTION_CANCEL -> Touch.CANCEL
    else -> Touch.NONE
}

/** The side of the picture a point is toward: it stays [was] in the picture's middle and about the corners.
 *  native/quest/strip_hands.cpp has the same rule (side_at). */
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
