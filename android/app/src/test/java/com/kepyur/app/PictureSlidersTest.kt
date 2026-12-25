package com.kepyur.app

import org.junit.Assert.*
import org.junit.Test

class PictureSlidersTest {
    @Test fun values_step_and_catch_at_zero() {
        assertEquals(listOf(0, 0, 5, 5, -5, 100, -100), listOf(0f, 3.9f, 4f, 7f, -5f, 140f, -140f).map(::lookAt))
        for (v in -100..100 step 5) assertEquals(v, lookAt(v.toFloat()))   // a touch alone changes nothing
    }
    @Test fun a_finger_that_only_rolls_changes_nothing() {
        val d = SliderDrag(0, 10, 700f)
        for (x in listOf(703f, 695f, 707f)) assertEquals(10, d.at(x, 8f))
    }
    @Test fun a_drag_counts_from_where_it_began_to_move() {
        val d = SliderDrag(0, 10, 700f)
        assertEquals(10, d.at(709f, 8f)); assertEquals(20, d.at(720f, 8f)); assertEquals(10, d.at(709f, 8f)); assertEquals(-100, d.at(500f, 8f))
    }
    @Test fun rows_are_clear_of_the_hud_and_the_pill() {
        for ((w, h) in listOf(880f to 400f, 800f to 360f)) for (pos in Pos.values()) for (wide in listOf(false, true)) {
            val f = phoneFit(w, h, wide); val l = hudLayout(pos, 2, false, wide, f); val at = "$w $pos $wide"
            for (i in 0..LOOK.size) {
                val row = Box(SLIDER_L, phoneRowY(pos, i) - SLIDER_H / 2, SLIDER_R, phoneRowY(pos, i) + SLIDER_H / 2)
                assertTrue(at, row.t >= f.visible.t && row.b <= f.visible.b)
                assertFalse(at, row.l < l.readout.r && l.readout.l < row.r && row.t < l.readout.b && l.readout.t < row.b)
                assertFalse(at, row.t < l.pillTop + l.pillH && l.pillTop < row.b)
            }
        }
    }
    @Test fun what_is_touched() {
        val y = { i: Int -> phoneRowY(Pos.LEFT, i) }
        assertEquals(Hit.Slider(0), hitAt(510f, y(0), Pos.LEFT)); assertEquals(Hit.Slider(2), hitAt(930f, y(2) + 20, Pos.LEFT))
        assertEquals(Hit.Ratio(false), hitAt(700f, y(3), Pos.LEFT)); assertEquals(Hit.Ratio(true), hitAt(860f, y(3), Pos.LEFT))
        assertEquals(Hit.Ratio(null), hitAt(530f, y(3), Pos.LEFT))   // its name: the picture stays as it is
        assertEquals(Hit.Away, hitAt(400f, y(0), Pos.LEFT)); assertEquals(Hit.Away, hitAt(720f, 400f, Pos.LEFT))
    }
}
