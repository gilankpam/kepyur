package com.kepyur.app

import org.junit.Assert.*
import org.junit.Test

class StatusTest {
    @Test fun parse_watching_analog_two_antennas() {
        val s = parseStatus("""{"mode":"watch","freq_hz":5695000000,"antennas":2,"dsp_load":0.4,"gain_db":30,"chip":"x","usb3":true,
          "watch":{"mhz":5695,"name":"R2","locked":true,"fps":59.9,"bars":4,"antennas":2,"latency_ms":38,"dropped":0,"usb":"ok"},
          "ant_snr_db":[24,18],"snr_db":21,"latency":{"usb_q":1.5,"total":38},
          "pilots":[{"mhz":5658,"name":"R1","std":"PAL","bars":3,"snr":12,"age_s":2}]}""")
        val w = s.watch!!
        assertEquals(5695.0, w.mhz, 0.0); assertEquals("R2", w.name)
        assertTrue(w.locked); assertEquals(59.9, w.fps, 0.0); assertEquals(4, w.bars); assertEquals(2, w.antennas)
        assertEquals(38.0, w.latencyMs, 0.0); assertEquals(0L, w.dropped); assertEquals("ok", w.usb)
        assertEquals(listOf(24.0, 18.0), s.antSnrDb); assertEquals(21.0, s.snrDb!!, 0.0)
        assertEquals(38.0, s.latency["total"]!!, 0.0); assertTrue(s.usb3)
        assertEquals(1, s.pilots.size); assertEquals(5658.0, s.pilots[0].mhz, 0.0); assertEquals(2L, s.pilots[0].ageS)
    }

    @Test fun parse_rate_in_use() {  // the analog rate: Auto or not, and the rate the watch is at
        val s = parseStatus("""{"mode":"watch","watch_msps":20,"rate_auto":true,"pilots":[]}""")
        assertTrue(s.rateAuto); assertEquals(20.0, s.watchMsps, 0.0)
        val old = parseStatus("""{"mode":"idle","pilots":[]}""")
        assertFalse(old.rateAuto); assertEquals(0.0, old.watchMsps, 0.0)
    }

    @Test fun a_pilots_picture_number() {   // none yet, or a radio that takes none: 0
        val s = parseStatus("""{"mode":"scan","pilots":[{"mhz":5658,"pic":7},{"mhz":5800}]}""")
        assertEquals(listOf(7L, 0L), s.pilots.map { it.pic })
    }

    @Test fun picture_poor_parsed() {
        assertTrue(parseStatus("""{"mode":"watch","watch":{"locked":true,"picture":"poor"},"pilots":[]}""").watch!!.poor)
    }

    @Test fun picture_missing_reads_ok() {
        assertFalse(parseStatus("""{"mode":"watch","watch":{"locked":true},"pilots":[]}""").watch!!.poor)
    }

    @Test fun video_standard_parsed() {
        assertEquals("PAL", parseStatus("""{"mode":"watch","watch":{"locked":true},"video":{"std":"PAL"},"pilots":[]}""").watch!!.std)
        assertEquals("", parseStatus("""{"mode":"watch","watch":{"locked":true},"pilots":[]}""").watch!!.std)
    }

    @Test fun parse_ant_active() {  // Diversity "Best": the antenna receiving now
        assertEquals(1, parseStatus("""{"mode":"watch","ant_snr_db":[24,17],"ant_active":1}""").antActive)
        assertEquals(0, parseStatus("""{"mode":"watch","ant_snr_db":[24,17],"ant_active":0}""").antActive)
        assertNull(parseStatus("""{"mode":"watch","ant_snr_db":[24,17]}""").antActive)
    }

    @Test fun parse_idle_without_optional_keys() {
        val s = parseStatus("""{"mode":"idle","pilots":[]}""")
        assertNull(s.watch); assertTrue(s.antSnrDb.isEmpty()); assertNull(s.snrDb)
        assertEquals(0, s.scanSteps)
    }
}
