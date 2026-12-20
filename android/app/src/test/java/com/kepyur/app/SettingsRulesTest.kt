package com.kepyur.app

import org.junit.Assert.assertEquals
import org.junit.Test

class SettingsRulesTest {
    // Stabilize turns strips off: Low latency then shows off (and is greyed), its saved value back once Stabilize is off
    @Test fun low_latency_shows_off_while_stabilize_is_on() {
        assertEquals(false, lowLatencyShown(strips = true, stabilize = true))
        assertEquals(false, lowLatencyShown(strips = false, stabilize = true))
        assertEquals(true, lowLatencyShown(strips = true, stabilize = false))
        assertEquals(false, lowLatencyShown(strips = false, stabilize = false))
    }

    // Analog rate: what was stored wins; before it was ever stored, the old "Analog at 40 MS/s" on means Auto, off 20
    @Test fun analog_rate_from_old_switch() {
        assertEquals("20", analogRateFrom(null, null))
        assertEquals("20", analogRateFrom(null, false))
        assertEquals("auto", analogRateFrom(null, true))
        assertEquals("10", analogRateFrom("10", true))
        assertEquals("20", analogRateFrom("bogus", null))
    }

    @Test fun rate_sel_of_each_choice() {
        assertEquals(listOf(3, 2, 1, -1), listOf("10", "20", "40", "auto").map { rateSel(it) })
    }

    @Test fun auto_shows_the_rate_in_use() {
        assertEquals("Auto (20 MS/s)", analogRateLabel("auto", 20.0))
        assertEquals("", analogRateLabel("auto", 0.0))
        assertEquals("", analogRateLabel("40", 40.0))
    }
}
