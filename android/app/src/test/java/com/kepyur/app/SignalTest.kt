package com.kepyur.app

import org.junit.Assert.*
import org.junit.Test

class SignalTest {
    private fun st(mode: String = "watch", locked: Boolean = true,
                   ant: List<Double> = listOf(24.0, 18.0), snr: Double? = null, fps: Double = 59.9, lat: Double = 38.0,
                   dropped: Long = 0, usb: String = "ok", step: Int = 0, steps: Int = 0,
                   pilots: List<Pilot> = emptyList(), active: Int? = null, poor: Boolean = false, std: String = "NTSC"): RadioStatus {
        val w = if (mode == "watch") Watch(5695.0, "R2", locked, fps, 4, ant.size.coerceAtLeast(1), lat, dropped, usb, poor, std) else null
        return RadioStatus(mode, 5695e6, step, steps, w, ant, snr, pilots, 0.4, 0, 0, 30.0, emptyMap(), "x", true,
                           antActive = active)
    }

    // Diversity "Best": the status names the receiving antenna
    @Test fun best_marks_the_receiving_row() {
        val v = SignalTracker().update(st(active = 1), 0, false)
        assertEquals(listOf(false, true), v.antennas.map { it.active })
        assertEquals(listOf("24 dB", "18 dB"), v.antennas.map { it.text })      // both readings are real
    }

    @Test fun no_active_no_mark() {
        assertTrue(SignalTracker().update(st(), 0, false).antennas.none { it.active })
        assertTrue(SignalTracker().update(st(ant = emptyList(), snr = 24.0), 0, false).antennas.none { it.active })
    }

    @Test fun good_signal_no_warnings() {
        val v = SignalTracker().update(st(), 0, false)
        assertEquals(Tone.NONE, v.edge); assertNull(v.pill); assertFalse(v.showStatic)
        assertEquals(listOf("A", "B"), v.antennas.map { it.letter })
        assertEquals(listOf("24 dB", "18 dB"), v.antennas.map { it.text })
        assertTrue(v.antennas.all { it.tone == Tone.TEXT })
        assertEquals(0.6f, v.antennas[0].fraction, 1e-6f); assertEquals(0.45f, v.antennas[1].fraction, 1e-6f)
        assertEquals("59.9", v.fps); assertEquals("38 ms", v.lat); assertEquals("R2 · 5695 MHz", v.channel)
        assertEquals(Tone.TEXT, v.fpsTone); assertEquals(Tone.TEXT, v.latTone); assertFalse(v.pulse)
    }

    @Test fun weak_antenna_clear_picture_no_edge() {
        // the edges go by the picture: weak antennas show in their rows alone
        val v = SignalTracker().update(st(ant = listOf(8.0, 9.0)), 0, false)
        assertEquals(Tone.NONE, v.edge)
        assertTrue(v.antennas.all { it.tone == Tone.CAUTION })
    }

    @Test fun poor_picture_amber_edge() {
        val v = SignalTracker().update(st(poor = true), 0, false)
        assertEquals(Tone.CAUTION, v.edge); assertTrue(v.pulse)
        assertTrue(v.antennas.all { it.tone == Tone.TEXT })
    }

    @Test fun poor_while_unlocked_is_not_amber() {
        val t = SignalTracker()
        t.tuned(0); t.update(st(), 500, false)
        assertEquals(Tone.CRITICAL, t.update(st(locked = false, poor = true), 3000, false).edge)
    }

    @Test fun poor_beats_back() {
        fun back(poor: Boolean): Tone {
            val t = SignalTracker()
            t.tuned(0); t.update(st(), 500, false); t.update(st(locked = false), 3000, false)
            return t.update(st(poor = poor), 4000, false).edge
        }
        assertEquals(Tone.CAUTION, back(true)); assertEquals(Tone.ACCENT, back(false))
    }

    @Test fun one_antenna_only_a_row() {
        val v = SignalTracker().update(st(ant = emptyList(), snr = 24.0), 0, false)
        assertEquals(listOf("A"), v.antennas.map { it.letter }); assertEquals("24 dB", v.antennas[0].text)
    }

    @Test fun latency_rising_after_baseline() {
        val t = SignalTracker()
        t.update(st(lat = 38.0), 0, false)
        val v = t.update(st(lat = 96.0), 500, false)
        assertEquals(Tone.CAUTION, v.latTone); assertEquals(Tone.CAUTION, v.edge)
    }

    @Test fun frames_dropping() {
        val t = SignalTracker()
        t.update(st(fps = 59.9), 0, false)
        val v = t.update(st(fps = 41.8), 500, false)
        assertEquals(Tone.CAUTION, v.fpsTone); assertEquals(Tone.CAUTION, v.edge)
    }

    @Test fun one_fps_reading_over_the_cameras_rate_is_no_measure() {
        // a stall, then the fields that waited: 58 in one second of a PAL camera's 50
        val t = SignalTracker()
        for (fps in listOf(50.0, 43.0, 58.0)) t.update(st(fps = fps, std = "PAL"), 0, false)
        val v = t.update(st(fps = 50.0, std = "PAL"), 500, false)
        assertEquals(Tone.TEXT, v.fpsTone); assertEquals(Tone.NONE, v.edge)
        assertEquals(Tone.CAUTION, t.update(st(fps = 44.0, std = "PAL"), 1000, false).edge)   // a real drop still shows
        // NTSC's 60 against a burst of 70
        val n = SignalTracker()
        n.update(st(fps = 70.0), 0, false)
        assertEquals(Tone.NONE, n.update(st(fps = 59.9), 500, false).edge)
    }

    @Test fun the_first_second_of_a_lock_is_no_drop() {
        val t = SignalTracker()
        for (fps in listOf(0.0, 7.0, 46.0, 50.0)) assertEquals(Tone.NONE, t.update(st(fps = fps, std = "PAL"), 0, false).edge)
    }

    @Test fun dropped_frame_alone_no_edge() {
        // watch.dropped growing turns the readout amber, not the edges
        val u = SignalTracker()
        u.update(st(dropped = 3), 0, false)
        val v = u.update(st(dropped = 5), 500, false)
        assertEquals(Tone.CAUTION, v.fpsTone); assertEquals(Tone.NONE, v.edge)
    }

    @Test fun usb_unstable_critical() {
        val v = SignalTracker().update(st(usb = "unstable"), 0, false)
        assertEquals(Tone.CRITICAL, v.edge); assertEquals(Tone.CAUTION, v.fpsTone)
        assertEquals(Pill("USB link unstable", "", Tone.CRITICAL), v.pill); assertTrue(v.pulse)
    }

    @Test fun fresh_tune_unlocked_never_lost() {
        val t = SignalTracker()
        t.tuned(0); t.update(st(), 500, false)   // the last channel had a picture
        t.tuned(10_000)
        for (ms in listOf(10_100L, 11_000L, 12_500L, 15_000L, 30_000L)) {
            val v = t.update(st(locked = false), ms, false)
            assertNotEquals("Signal lost", v.pill?.title); assertFalse(v.pulse)
        }
        assertEquals("Searching", t.update(st(locked = false), 31_000, false).pill?.title)
    }

    @Test fun numbers_ignore_the_device_locale() {
        val was = java.util.Locale.getDefault()
        java.util.Locale.setDefault(java.util.Locale.GERMANY)
        try {
            val v = SignalTracker().update(st(fps = 59.9), 0, false)
            assertEquals("59.9", v.fps)
        } finally { java.util.Locale.setDefault(was) }
    }

    @Test fun tuning_then_searching() {
        val t = SignalTracker()
        t.tuned(0)
        val u = t.update(st(locked = false), 1000, false)
        assertEquals(Pill("Tuning", "R2 · 5695 MHz", Tone.TEXT), u.pill)
        assertTrue(u.antennas.all { it.text == "—" && it.tone == Tone.MUTED })
        val v = t.update(st(locked = false, ant = listOf(3.0, Double.NaN)), 2500, false)
        assertEquals(Pill("Searching", "R2 · 5695 MHz", Tone.CAUTION), v.pill)
        assertEquals("—", v.fps); assertEquals(Tone.MUTED, v.fpsTone); assertEquals("—", v.lat); assertTrue(v.showStatic)
        assertEquals(AntennaRow("A", "3 dB", 0.075f, Tone.CAUTION), v.antennas[0])
        assertEquals(AntennaRow("B", "—", 0f, Tone.CAUTION), v.antennas[1])
        assertEquals(Tone.NONE, v.edge)
    }

    @Test fun lost_after_lock() {
        val t = SignalTracker()
        t.tuned(0)
        t.update(st(), 500, false)
        val v = t.update(st(locked = false), 3000, false)
        assertEquals(Pill("Signal lost", "picture returns by itself", Tone.CRITICAL), v.pill)
        assertEquals(Tone.CRITICAL, v.edge); assertTrue(v.pulse)
        assertFalse(v.showStatic)  // the last frame stays: where it went down
        assertTrue(v.antennas.all { it.text == "lost" && it.fraction == 0f && it.tone == Tone.CRITICAL })
        assertEquals("—", v.fps); assertEquals("—", v.lat)
    }

    @Test fun back_then_calm() {
        val t = SignalTracker()
        t.tuned(0)
        t.update(st(), 500, false)
        t.update(st(locked = false), 3000, false)
        val v = t.update(st(), 4000, false)
        assertEquals(Tone.ACCENT, v.edge); assertNull(v.pill); assertFalse(v.pulse)
        val w = t.update(st(), 5600, false)
        assertEquals(Tone.NONE, w.edge)
    }

    @Test fun unplugged_critical() {
        val t = SignalTracker()
        t.update(st(), 0, false)
        val v = t.update(st(), 500, true)
        assertEquals(Pill("Adapter unplugged", "", Tone.CRITICAL), v.pill)
        assertEquals(Tone.CRITICAL, v.edge); assertFalse(v.showStatic)
        assertTrue(v.antennas.all { it.text == "lost" }); assertTrue(v.pulse)
    }

    @Test fun static_only_before_a_picture() {
        val t = SignalTracker()
        t.tuned(0)
        assertTrue(t.update(st(locked = false), 3000, true).showStatic)   // unplugged before any picture
        t.update(st(), 3500, false)
        t.tuned(4000)                                                       // a new channel: static until it locks
        assertTrue(t.update(st(locked = false), 4500, false).showStatic)
    }

    @Test fun worst_wins() {
        val v = SignalTracker().update(st(ant = listOf(24.0, 9.0), usb = "unstable"), 0, false)
        assertEquals(Tone.CRITICAL, v.edge)
        // a weak antenna is no longer an edge: the "back" accent shows
        val t = SignalTracker()
        t.tuned(0); t.update(st(), 500, false); t.update(st(locked = false), 3000, false)
        val b = t.update(st(ant = listOf(24.0, 9.0)), 4000, false)
        assertEquals(Tone.ACCENT, b.edge)  // a weak antenna is no longer an edge
    }

    @Test fun scanning_pill() {
        val v = SignalTracker().update(st(mode = "scan", step = 14, steps = 40), 0, false)
        assertEquals(Pill("Scanning…", "step 14 of 40", Tone.TEXT), v.pill); assertTrue(v.showStatic)
    }

    @Test fun idle_without_pilots_says_no_signal() {
        assertEquals(Pill("No signal", "", Tone.TEXT), SignalTracker().update(st(mode = "idle"), 0, false).pill)
        val p = Pilot(5658.0, "R1", "PAL", 3, 2)
        assertNull(SignalTracker().update(st(mode = "idle", pilots = listOf(p)), 0, false).pill)
    }

    @Test fun antenna_floor_clamps() {
        val v = SignalTracker().update(st(ant = listOf(-30.0, 60.0)), 0, false)
        val a = v.antennas[0]
        assertEquals(0f, a.fraction, 0f); assertEquals(Tone.CAUTION, a.tone); assertEquals("-30 dB", a.text)
        assertEquals(1f, v.antennas[1].fraction, 0f)
    }

    @Test fun antenna_nan_is_empty() {
        val v = SignalTracker().update(st(ant = listOf(24.0, Double.NaN)), 0, false)
        val b = v.antennas[1]
        assertEquals(0f, b.fraction, 0f); assertEquals("—", b.text); assertEquals(Tone.CAUTION, b.tone)
        assertEquals(Tone.NONE, v.edge)
    }

    @Test fun idle_holds_the_panel_open() {
        assertEquals(Sheet.PANEL, sheetFor(AppState.RUNNING, "idle"))
        assertEquals(Sheet.NONE, sheetFor(AppState.RUNNING, "watch"))
        assertEquals(Sheet.NONE, sheetFor(AppState.RUNNING, "scan"))
    }

    @Test fun only_what_the_user_must_act_on_covers_the_video_view() {
        for (m in listOf("watch", "scan", "idle", "")) {
            for (st in listOf(AppState.NO_ADAPTER, AppState.PERMISSION, AppState.SWITCHING, AppState.OPENING)) assertEquals("$st", Sheet.NONE, sheetFor(st, m))
            for (st in listOf(AppState.ERROR, AppState.USB2)) assertEquals("$st", Sheet.STATUS_CARD, sheetFor(st, m))
        }
    }

    // the app's start: no status yet
    private val none = st(mode = "idle", ant = emptyList())

    @Test fun a_start_with_no_adapter_looks_like_an_unplugged_one() {
        val v = SignalTracker().update(none, 0, true, AppState.NO_ADAPTER)
        assertEquals(Pill("Adapter unplugged", "", Tone.CRITICAL), v.pill)
        assertEquals(Tone.CRITICAL, v.edge); assertTrue(v.pulse); assertTrue(v.showStatic)
        assertEquals(listOf("lost", "lost"), v.antennas.map { it.text })   // the adapter has two
    }

    @Test fun a_start_with_the_adapter_in_is_no_warning() {
        val t = SignalTracker(); t.update(none, 0, true, AppState.NO_ADAPTER)
        for (s in listOf(AppState.PERMISSION, AppState.SWITCHING, AppState.OPENING)) {
            val v = t.update(none, 100, true, s)
            assertEquals(Tone.NONE, v.edge); assertFalse(v.pulse); assertTrue(v.showStatic)
            assertEquals(listOf("—", "—"), v.antennas.map { it.text })
        }
    }

    @Test fun a_replug_says_the_radio_is_starting() {
        val t = SignalTracker()
        t.tuned(0); t.update(st(), 500, false)
        for (s in listOf(AppState.SWITCHING, AppState.OPENING)) {
            val v = t.update(st(), 1000, true, s)
            assertEquals(Pill("Starting the radio…", "", Tone.ACCENT), v.pill)
            assertEquals(Tone.CRITICAL, v.edge); assertFalse(v.showStatic)   // still an old picture
        }
        assertEquals("Allow the adapter", t.update(st(), 1500, true, AppState.PERMISSION).pill?.title)
    }

    @Test fun the_same_channel_after_a_replug_keeps_its_last_picture() {
        val t = SignalTracker()
        t.tuned(0); t.update(st(), 500, false); t.update(st(), 1000, true, AppState.OPENING)
        t.tuned(5000, resumed = true)
        val v = t.update(st(locked = false), 5100, false)
        assertFalse(v.showStatic); assertEquals("Tuning", v.pill?.title)
        assertEquals("Signal lost", t.update(st(locked = false), 7500, false).pill?.title)
        assertEquals(Tone.ACCENT, t.update(st(), 8000, false).edge)   // it is back
    }

    @Test fun a_replug_before_any_picture_is_static_still() {
        val t = SignalTracker()
        t.tuned(0); t.update(st(locked = false), 500, false); t.tuned(5000, resumed = true)
        assertTrue(t.update(st(locked = false), 5100, false).showStatic)
    }

    // a scan session holds the panel only when leaving would have nothing to go back to
    @Test fun panel_held_in_scan_session() {
        assertFalse(panelHeldFor(Sheet.PANEL, true, true))
        assertTrue(panelHeldFor(Sheet.PANEL, true, false))
        assertTrue(panelHeldFor(Sheet.NONE, true, false))
        assertTrue(panelHeldFor(Sheet.PANEL, false, true))
        assertFalse(panelHeldFor(Sheet.NONE, false, false))
    }

    @Test fun at_rest_nothing_warns() {
        val t = SignalTracker()
        t.tuned(0); t.update(st(), 500, false)
        val v = t.update(st(locked = false), 3000, false)
        assertEquals("Signal lost", v.pill?.title)
        atRest(v).run {
            assertEquals(Tone.NONE, edge); assertFalse(pulse); assertNull(pill); assertFalse(showStatic); assertTrue(antennas.isEmpty()); assertEquals(v.channel, channel)
        }
    }
}
