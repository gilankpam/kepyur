package com.kepyur.app

import org.junit.Assert.*
import org.junit.Test

class QuestHudLayoutTest {
    @Test fun strip_is_close_and_clear_of_what_shows() {
        val yn = listOf(false, true)
        for (pos in Pos.values()) for (deg in listOf(30, 34, 40, 60)) for (plate in yn) for (pill in yn) {
            val at = "$pos $deg plate $plate pill $pill"
            val l = hudLayout(pos, deg, 2, plate)
            val y = stripCentre(pos, deg, pill)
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

    @Test fun picture_sizes() {
        val p = pictureBox(40); assertEquals(640f, p.w, 1f); assertEquals(480f, p.h, 1f); assertEquals(400f, p.l, 1f); assertEquals(300f, p.t, 1f)
        assertEquals(1015f, pictureBox(60).w, 1f)
        val wide = pictureBox(40, true); assertEquals(853f, wide.w, 1f); assertEquals(480f, wide.h, 1f)
    }
    @Test fun sliders_are_on_the_picture() {   // even on the narrow one, clear of each other
        val p = pictureBox(PICTURE_DEG)
        for (pos in Pos.values()) for (pill in listOf(false, true)) {
            val rows = (0..LOOK.size).map { sliderY(stripCentre(pos, PICTURE_DEG, pill), it) }
            assertTrue("$pos", rows.first() - SLIDER_H / 2 >= p.t && rows.last() + SLIDER_H / 2 <= p.b && SLIDER_L >= p.l && SLIDER_R <= p.r)
            assertTrue("$pos", rows.zipWithNext().all { (a, b) -> b - a >= SLIDER_H })
        }
        assertEquals(listOf(null, 0, 1, 2, null), listOf(15, 16, 17, 18, 19).map(::sliderHeld))   // strip_hands.hpp's Zone
    }
    @Test fun everything_fits_and_nothing_overlaps() {
        for (deg in 30..60) for (pos in Pos.values()) for (bars in 0..2) for (plate in listOf(false, true)) for (pill in listOf(false, true)) for (wide in listOf(false, true)) {
            if (wide && deg > PICTURE_DEG) continue
            val l = hudLayout(pos, deg, bars, plate, wide); val at = "$pos $deg bars $bars plate $plate pill $pill wide $wide"
            val pieces = listOf(l.readout, l.stats) + if (pill) listOf(pillBox(l)) else emptyList()
            for (b in pieces) {
                assertTrue(at, b.l >= 0 && b.t >= 0 && b.r <= SHEET_W && b.b <= SHEET_H)
                assertFalse(at, over(b, l.picture))
            }
            for (i in pieces.indices) for (j in 0 until i) assertFalse(at, over(pieces[i], pieces[j]))
        }
    }
    @Test fun stats_are_beside_the_picture() {   // over and under it is the strip's place
        for (pos in Pos.values()) for (plate in listOf(false, true)) {
            val l = hudLayout(pos, PICTURE_DEG, 2, plate)
            if (pos == Pos.RIGHT) assertTrue("$pos", l.stats.r < l.picture.l) else assertTrue("$pos", l.stats.l > l.picture.r)
        }
    }
    @Test fun hud_is_held_over_a_side() {   // strip_hands.hpp's Zone
        assertEquals(Pos.values().toList(), (8..11).map(::sideHeld))
        assertEquals("left right top bottom", Pos.values().joinToString(" ") { it.pref })
        for (z in listOf(0, 1, 7, 12)) assertNull("$z", sideHeld(z))
    }
    @Test fun left_readout_at_40() {   // half the board's size, at the middle of the picture's side
        val r = hudLayout(Pos.LEFT, 40, 2, false).readout
        assertEquals(374f, r.r, 1f); assertEquals(111f, r.w, 0.1f); assertEquals(420f, r.t, 1f); assertEquals(240f, r.h, 1f)
    }
    @Test fun top_readout_at_40() {
        val r = hudLayout(Pos.TOP, 40, 2, false).readout
        assertEquals(560f, r.l, 1f); assertEquals(320f, r.w, 1f); assertEquals(274f, r.b, 1f); assertEquals(63f, r.h, 0.1f)
    }
    @Test fun one_antenna_is_narrower() = assertEquals(28f,
        hudLayout(Pos.LEFT, 40, 2, false).readout.w - hudLayout(Pos.LEFT, 40, 1, false).readout.w, 0.1f)
    @Test fun pill_goes_under_only_for_top() {
        for (p in Pos.values()) { val l = hudLayout(p, 40, 2, false); assertEquals(p == Pos.TOP, l.pillTop > l.picture.b) }
    }
    @Test fun headings() {
        assertEquals("R7" to "5880 MHz", heading("R7 · 5880 MHz")); assertEquals("5880" to "MHz", heading("5880 MHz")); assertEquals("" to "", heading(""))
    }
    @Test fun battery_warns_when_low() {
        assertEquals(listOf(Tone.TEXT, Tone.TEXT, Tone.CAUTION, Tone.CAUTION, Tone.CRITICAL, Tone.CRITICAL),
            listOf(100, 21, 20, 11, 10, 0).map(::batteryTone))
    }
    @Test fun values() {
        assertEquals("31" to "dB", valueUnit("31 dB")); assertEquals("lost" to "", valueUnit("lost")); assertEquals("—" to "", valueUnit("—"))
    }
    @Test fun stats_without_total() {
        val s = parseStatus("""{"mode":"watch","latency":{"usb_q":1.2,"demod":4,"total":38}}""")
        assertEquals(listOf("usb_q" to "1 ms", "demod" to "4 ms"), stageStats(s))
        assertEquals(listOf("CPU", "DROP", "GAIN"), sysStats(s).map { it.first })
    }
    @Test fun stats_before_any_latency() = assertEquals(emptyList<Pair<String, String>>(), stageStats(parseStatus("""{"mode":"idle"}""")))
}
