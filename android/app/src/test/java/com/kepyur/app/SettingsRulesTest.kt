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
}
