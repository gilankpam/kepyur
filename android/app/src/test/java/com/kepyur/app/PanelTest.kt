package com.kepyur.app

import org.junit.Assert.*
import org.junit.Test

class PanelTest {
    // Diversity's first read: v0.0.1 stored a switch ("antennas2"), on = combine, off = antenna A alone (now Best)
    @Test fun diversity_first_read() {
        assertEquals("combine", diversityFrom(null, null))
        assertEquals("combine", diversityFrom(null, true))
        assertEquals("best", diversityFrom(null, false))
        assertEquals("best", diversityFrom("best", true))
        assertEquals("combine", diversityFrom("combine", false))
        assertEquals("combine", diversityFrom("sideways", false))  // unknown: the default
    }

    private fun p(age: Long) = Pilot(5695.0, "R2", "NTSC", 3, age)

    @Test fun an_empty_list_says_which_band() {
        assertEquals("Still scanning. A channel shows up here as soon as a video transmitter powers on.", emptyText(true, false))
        assertEquals("Tap Scan to look again.", emptyText(false, false))
        for (scanning in listOf(true, false))
            assertEquals("Only the low band is scanned. Turn off Low band for the usual channels.", emptyText(scanning, true))
    }

    @Test fun a_picture_is_old_after_15_s() {
        assertFalse(isStale(p(3))); assertFalse(isStale(p(15)))
        assertTrue(isStale(p(16))); assertTrue(isStale(p(30)))
    }

    private fun w(mhz: Double) = Watch(mhz, "R4", true, 60.0, 3, 1, 20.0, 0, "ok")

    @Test fun panel_rows_watched_not_listed() {
        val rows = panelRows(emptyList(), w(5769.0))
        assertEquals(1, rows.size)
        assertEquals(Pilot(5769.0, "R4", "", 3, 0), rows[0])
    }

    @Test fun panel_rows_watched_listed_no_duplicate() {
        val ps = listOf(p(3), Pilot(5769.0, "R4", "PAL", 2, 1))
        assertSame(ps, panelRows(ps, w(5770.0)))
    }

    @Test fun panel_rows_nothing() {
        assertTrue(panelRows(emptyList(), null).isEmpty())
        assertEquals(listOf(p(3)), panelRows(listOf(p(3)), null))
    }

    @Test fun count_text() {
        assertEquals("3 on air", countText("scan", 3))
        assertEquals("0 on air", countText("scan", 0))
        assertEquals("", countText("watch", 5))
        assertEquals("paused", countText("idle", 0))
    }
}
