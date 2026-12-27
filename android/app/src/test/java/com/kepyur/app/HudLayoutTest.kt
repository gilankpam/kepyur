package com.kepyur.app

import org.junit.Assert.*
import org.junit.Test

class HudLayoutTest {
    private fun over(a: Box, b: Box) = a.l < b.r && b.l < a.r && a.t < b.b && b.t < a.b
    private fun pillBox(l: HudLayout) = Box(l.picture.l, l.pillTop, l.picture.r, l.pillTop + l.pillH)

    @Test fun picture_sizes() {
        val p = pictureBox(); assertEquals(537f, p.w, 1f); assertEquals(403f, p.h, 1f); assertEquals(451f, p.l, 1f); assertEquals(338f, p.t, 1f)
        val wide = pictureBox(true); assertEquals(717f, wide.w, 1f); assertEquals(403f, wide.h, 1f)
    }
    @Test fun everything_fits_and_nothing_overlaps() {
        for (pos in Pos.values()) for (bars in 0..2) for (plate in listOf(false, true)) for (pill in listOf(false, true)) for (wide in listOf(false, true)) {
            val l = hudLayout(pos, bars, plate, wide); val at = "$pos bars $bars plate $plate pill $pill wide $wide"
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
            val l = hudLayout(pos, 2, plate)
            if (pos == Pos.RIGHT) assertTrue("$pos", l.stats.r < l.picture.l) else assertTrue("$pos", l.stats.l > l.picture.r)
        }
    }
    @Test fun left_readout() {   // half the board's size, at the middle of the picture's side
        val r = hudLayout(Pos.LEFT, 2, false).readout
        assertEquals(425f, r.r, 1f); assertEquals(111f, r.w, 0.1f); assertEquals(439f, r.t, 1f); assertEquals(202f, r.h, 1f)
    }
    @Test fun top_readout() {
        val r = hudLayout(Pos.TOP, 2, false).readout
        assertEquals(586f, r.l, 1f); assertEquals(269f, r.w, 1f); assertEquals(312f, r.b, 1f); assertEquals(63f, r.h, 0.1f)
    }
    @Test fun one_antenna_is_narrower() = assertEquals(28f,
        hudLayout(Pos.LEFT, 2, false).readout.w - hudLayout(Pos.LEFT, 1, false).readout.w, 0.1f)
    @Test fun pill_goes_under_only_for_top() {
        for (p in Pos.values()) { val l = hudLayout(p, 2, false); assertEquals(p == Pos.TOP, l.pillTop > l.picture.b) }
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

    // ---- on a phone's screen

    private val screens = listOf(880f to 400f, 800f to 360f, 640f to 360f, 1280f to 800f, 640f to 480f)

    @Test fun phone_picture_is_the_sheets() {   // 880 x 400: 4:3 fills the height
        val f = phoneFit(880f, 400f, false); val p = pictureBox()
        assertEquals(400f, p.h * f.px, 0.5f); assertEquals(p.t, f.visible.t, 0.5f); assertEquals(p.b, f.visible.b, 0.5f)
        assertEquals(880f, f.visible.w * f.px, 0.5f); assertEquals(0.6f, f.hud, 0f)
        assertEquals(360f, pictureBox(true).h * phoneFit(640f, 480f, true).px, 0.5f)   // 16:9 on 4:3: as wide as fits
    }
    @Test fun phone_pieces_stay_on_the_screen() {
        for ((w, h) in screens) for (pos in Pos.values()) for (bars in 0..2) for (wide in listOf(false, true)) {
            val f = phoneFit(w, h, wide); val l = hudLayout(pos, bars, false, wide, f); val v = f.visible; val at = "$w x $h $pos $bars $wide"
            for (b in listOf(l.readout, l.stats)) assertTrue(at, b.l >= v.l + 5.9f && b.r <= v.r - 5.9f && b.t >= v.t + 5.9f && b.b <= v.b - 5.9f)
            assertTrue(at, l.pillTop >= v.t + 5.9f && l.pillTop + l.pillH <= v.b - 5.9f)
            assertFalse(at, over(l.readout, l.stats))
        }
    }
    @Test fun outlines_are_whole_on_a_phone() {   // drawn 7 outside a place, 2 wide
        for ((w, h) in screens) for (pos in Pos.values()) for (wide in listOf(false, true)) {
            val f = phoneFit(w, h, wide); val b = hudLayout(pos, 2, false, wide, f).readout; val v = f.visible
            assertTrue("$w x $h $pos $wide", b.l - 8 >= v.l && b.t - 8 >= v.t && b.r + 8 <= v.r && b.b + 8 <= v.b)
        }
    }
    @Test fun phone_left_is_in_the_black_bar() =
        assertTrue(phoneFit(880f, 400f, false).let { hudLayout(Pos.LEFT, 2, false, fit = it).readout.r < pictureBox().l })
    @Test fun a_picture_in_picture_windows_pill_can_be_read_and_is_in_it() {   // 240 x 180 dp, 320 x 180 dp
        for ((w, h, wide) in listOf(Triple(240f, 180f, false), Triple(320f, 180f, true))) {
            val f = phoneFit(w, h, wide, PIP_HUD); val l = hudLayout(Pos.LEFT, 0, false, wide, f)
            assertTrue(l.pillTop >= f.visible.t && l.pillTop + l.pillH <= f.visible.b)
            assertTrue(24 * l.scale * f.px >= 12f)   // its words, dp
        }
    }
    @Test fun a_tiny_window_does_not_crash() { for (pos in Pos.values()) hudLayout(pos, 2, false, true, phoneFit(90f, 300f, true)) }
    @Test fun a_box_larger_than_the_screen_is_at_its_corner() =
        assertEquals(Box(9f, 9f, 309f, 309f), Box(50f, 50f, 350f, 350f).within(Box(0f, 0f, 100f, 100f)))
    @Test fun stats_make_room_for_the_buttons() {
        val f = phoneFit(880f, 400f, false)
        assertTrue(hudLayout(Pos.LEFT, 2, false, fit = f, aside = 165f).stats.r <= f.visible.r - 165f)
        assertTrue(hudLayout(Pos.RIGHT, 2, false, fit = f, aside = 165f).stats.l >= f.visible.l + 165f)
    }
    @Test fun the_phones_glow_is_at_the_screens_edges() {
        for ((w, h) in screens) for (wide in listOf(false, true)) {
            val v = phoneFit(w, h, wide).visible; val (l, r, t, b) = glowSides(v, GLOW_PHONE)
            assertEquals(Box(v.l, v.t, v.l + 110, v.b), l); assertEquals(Box(v.r - 110, v.t, v.r, v.b), r)
            assertEquals(Box(v.l, v.t, v.r, v.t + 56), t); assertEquals(Box(v.l, v.b - 56, v.r, v.b), b)
        }
    }
    @Test fun the_quests_glow_is_around_the_picture() {
        val p = pictureBox(); val sides = glowSides(p, GLOW_QUEST)
        assertEquals(Box(p.l - 190, p.t, p.l, p.b), sides[0]); assertEquals(Box(p.l, p.b, p.r, p.b + 190), sides[3])
        for (b in sides) assertFalse(over(b, p))
        for (wide in listOf(false, true)) for (b in glowSides(pictureBox(wide), GLOW_QUEST))   // not cut off at the sheet's edge
            assertTrue(b.l >= 0 && b.t >= 0 && b.r <= SHEET_W && b.b <= SHEET_H)
    }
    @Test fun the_record_button_is_level_with_the_battery_and_clear_of_it() {   // (px; the first is a vivo V2413)
        for ((w, h, dp) in listOf(Triple(2800f, 1260f, 3f), Triple(1688f, 780f, 2f), Triple(1280f, 720f, 2f), Triple(2340f, 1080f, 2.625f), Triple(2560f, 1600f, 2f)))
            for (wide in listOf(false, true)) {
                val f = phoneFit(w, h, wide); val b = batteryBox(f); val (end, top) = pillAt(f, dp); val at = "$w x $h $dp $wide"
                assertEquals(at, ((b.t + b.b) / 2 - f.visible.t) * f.px, top + PILL_MIDDLE * dp, 1f)
                assertEquals(at, 6 * dp, (b.l - f.visible.l) * f.px - (w - end), 1f)
                assertTrue(at, top + (PILL_MIDDLE - PILL_H / 2) * dp >= 0)
            }
    }
}
