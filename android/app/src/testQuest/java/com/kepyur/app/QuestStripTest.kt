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
            val strip = Box(540f, y - 20, 948f, y + 20)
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

    @Test fun record_pill_is_beside_its_button() {   // wherever the strip is, and clear of all else
        val yn = listOf(false, true)
        val longest = endMessage(EndedBy.ERROR, "the video could not be finished", 0.0)   // of native/dvr's and Dvr's reasons
        val w = 22 + longest.length * 14 * 0.6f   // as RecordPill draws it (IBM Plex Mono: 0.6 of its size wide)
        for (pos in Pos.values()) for (plate in yn) for (wide in yn) for (pill in yn) {
            val l = hudLayout(pos, 2, plate, wide); val y = stripCentre(pos, pill)
            val rec = Box(REC_PILL_L, y - PILL_H / 2, REC_PILL_L + w, y + PILL_H / 2)
            val at = "$pos plate $plate wide $wide pill $pill"
            for (o in listOf(l.readout, l.picture, l.stats, Box(540f, y - 20, 948f, y + 20))) assertFalse("$at $o", over(rec, o))
            assertFalse(at, pill && over(rec, pillBox(l)))
            assertTrue(at, rec.t > 0 && rec.b < SHEET_H && rec.r < SHEET_W)
        }
    }

    @Test fun record_pill_only_when_it_has_something_to_say() {
        assertTrue(recPillShown(on = true, says = false, carded = false)); assertTrue(recPillShown(on = false, says = true, carded = false))
        assertFalse(recPillShown(on = false, says = false, carded = false)); assertFalse(recPillShown(on = true, says = false, carded = true))
    }

    @Test fun record_zone() {   // strip_hands.hpp's Zone
        assertEquals(29, ZONE_RECORD); assertNull(cornerAt(ZONE_RECORD)); assertNull(sideHeld(ZONE_RECORD)); assertNull(sliderHeld(ZONE_RECORD))
        assertEquals(listOf("Record", "Stop recording"), listOf(false, true).map(::recordLabel))
    }
}
