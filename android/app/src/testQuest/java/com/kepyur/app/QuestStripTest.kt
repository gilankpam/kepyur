package com.kepyur.app

import org.junit.Assert.*
import org.junit.Test

class QuestStripTest {
    @Test fun strip_is_close_and_clear_of_what_shows() {
        val yn = listOf(false, true)
        for (pos in Pos.values()) for (plate in yn) for (pill in yn) {
            val at = "$pos plate $plate pill $pill"
            val l = hudLayout(pos, 2, plate)
            val y = stripCentre(pos, pill)
            val strip = Box(540f, y - 20, 900f, y + 20)
            assertFalse(at, over(strip, l.readout) || over(strip, l.picture))
            assertFalse(at, pill && over(strip, pillBox(l)) || over(strip, l.stats))
            assertTrue(at, strip.t > 0 && strip.b < SHEET_H)
            assertEquals(at, pos == Pos.BOTTOM, y < l.picture.t)
            if (!pill) assertEquals(at, 14f, if (pos == Pos.BOTTOM) l.picture.t - strip.b else strip.t - l.picture.b, 0.01f)
        }
    }

    @Test fun room_label() {
        assertEquals("Room opacity 40 % · lowers performance", roomLabel(40)); assertEquals("Room opacity: off", roomLabel(0))
    }

    private fun over(a: Box, b: Box) = a.l < b.r && b.l < a.r && a.t < b.b && b.t < a.b
    private fun pillBox(l: HudLayout) = Box(l.picture.l, l.pillTop, l.picture.r, l.pillTop + l.pillH)

    @Test fun sliders_are_on_the_picture() {   // even on the narrow one, clear of each other
        val p = pictureBox()
        for (pos in Pos.values()) for (pill in listOf(false, true)) {
            val rows = (0..LOOK.size).map { sliderY(stripCentre(pos, pill), it) }
            assertTrue("$pos", rows.first() - SLIDER_H / 2 >= p.t && rows.last() + SLIDER_H / 2 <= p.b && SLIDER_L >= p.l && SLIDER_R <= p.r)
            assertTrue("$pos", rows.zipWithNext().all { (a, b) -> b - a >= SLIDER_H })
        }
        assertEquals(listOf(null, 0, 1, 2, null), listOf(15, 16, 17, 18, 19).map(::sliderHeld))   // strip_hands.hpp's Zone
    }
    @Test fun hud_is_held_over_a_side() {   // strip_hands.hpp's Zone
        assertEquals(Pos.values().toList(), (8..11).map(::sideHeld))
        assertEquals("left right top bottom", Pos.values().joinToString(" ") { it.pref })
        for (z in listOf(0, 1, 7, 12)) assertNull("$z", sideHeld(z))
    }

    @Test fun corners() {   // strip_hands.hpp's Zone
        assertEquals(Corner(right = false, bottom = false, held = false), cornerAt(21))
        assertEquals(Corner(right = true, bottom = false, held = false), cornerAt(22))
        assertEquals(Corner(right = false, bottom = true, held = false), cornerAt(23))
        assertEquals(Corner(right = true, bottom = true, held = true), cornerAt(28))
        for (z in listOf(0, 7, 12, 20, 29)) assertNull("$z", cornerAt(z))
        for (z in 21..28) { assertNull(sideHeld(z)); assertNull(sliderHeld(z)) }
    }
}
