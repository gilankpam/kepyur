package com.kepyur.app

import android.view.MotionEvent
import org.junit.Assert.*
import org.junit.Test

class HudDragTest {
    private val box = Box(292f, 420f, 425f, 660f)
    private fun held() = HudDrag().apply { down(350f, 500f, box, Pos.LEFT); assertTrue(move(1100f, 540f, 8f, false)) }

    @Test fun a_drag_changes_the_side() {
        val d = held()
        assertEquals(Pos.LEFT, d.from); assertEquals(Pos.RIGHT, d.to); assertEquals(Pos.RIGHT, d.up())
        assertNull(d.from); assertNull(d.to)
    }
    @Test fun a_tap_is_not_a_drag() {
        val d = HudDrag(); d.down(350f, 500f, box, Pos.LEFT)
        assertFalse(d.move(354f, 503f, 8f, false)); assertNull(d.up())
    }
    @Test fun a_drag_back_near_the_start_is_still_one() {
        val d = held(); assertTrue(d.move(351f, 500f, 8f, false)); assertEquals(Pos.LEFT, d.up())
    }
    @Test fun beside_the_hud_is_not_on_it() {
        val d = HudDrag(); d.down(600f, 500f, box, Pos.LEFT)
        assertFalse(d.move(1100f, 540f, 8f, false)); assertNull(d.up())
    }
    @Test fun a_hidden_hud_is_not_grabbed() {
        val d = HudDrag(); d.down(350f, 500f, null, Pos.LEFT); assertFalse(d.move(1100f, 540f, 8f, false))
    }
    @Test fun cancelled_it_is_dropped_nowhere() {
        val d = held(); d.cancel()
        assertNull(d.from); assertNull(d.up()); assertFalse(d.move(720f, 340f, 8f, false))
    }
    @Test fun sides() {
        assertEquals(Pos.TOP, sideAt(720f, 350f, Pos.LEFT, false)); assertEquals(Pos.BOTTOM, sideAt(720f, 730f, Pos.LEFT, false))
        assertEquals(Pos.LEFT, sideAt(300f, 540f, Pos.TOP, false)); assertEquals(Pos.RIGHT, sideAt(1100f, 540f, Pos.TOP, true))
        for (p in Pos.values()) assertEquals(p, sideAt(730f, 545f, p, false))
    }
    @Test fun only_the_first_finger_counts() {
        val f = FirstFinger()
        assertEquals(Touch.DOWN, f.on(MotionEvent.ACTION_DOWN, 0)); assertEquals(Touch.MOVE, f.on(MotionEvent.ACTION_MOVE, 0))
        assertEquals(Touch.NONE, f.on(MotionEvent.ACTION_POINTER_DOWN, 1)); assertEquals(Touch.NONE, f.on(MotionEvent.ACTION_POINTER_UP, 1))
        assertEquals(Touch.UP, f.on(MotionEvent.ACTION_UP, 0))
    }
    @Test fun the_first_finger_lifting_ends_it() {
        val f = FirstFinger(); f.on(MotionEvent.ACTION_DOWN, 0); f.on(MotionEvent.ACTION_POINTER_DOWN, 1)
        assertEquals(Touch.UP, f.on(MotionEvent.ACTION_POINTER_UP, 0))
        assertEquals(Touch.NONE, f.on(MotionEvent.ACTION_MOVE, 1)); assertEquals(Touch.NONE, f.on(MotionEvent.ACTION_UP, 1))
    }
    @Test fun a_later_finger_given_the_firsts_id_does_nothing() {   // Android reuses the ids
        val f = FirstFinger(); f.on(MotionEvent.ACTION_DOWN, 0); f.on(MotionEvent.ACTION_POINTER_DOWN, 1)
        f.on(MotionEvent.ACTION_POINTER_UP, 0); f.on(MotionEvent.ACTION_POINTER_DOWN, 0)
        assertEquals(Touch.NONE, f.on(MotionEvent.ACTION_MOVE, 0)); assertEquals(Touch.NONE, f.on(MotionEvent.ACTION_POINTER_UP, 0))
    }
    @Test fun dropped_the_rest_of_the_touch_does_nothing() {
        val f = FirstFinger(); f.on(MotionEvent.ACTION_DOWN, 0); f.drop()
        assertEquals(Touch.NONE, f.on(MotionEvent.ACTION_MOVE, 0)); assertEquals(Touch.NONE, f.on(MotionEvent.ACTION_UP, 0))
        assertEquals(Touch.DOWN, f.on(MotionEvent.ACTION_DOWN, 0))
    }
}
