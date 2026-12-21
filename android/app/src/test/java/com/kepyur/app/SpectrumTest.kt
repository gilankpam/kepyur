package com.kepyur.app

import org.junit.Assert.*
import org.junit.Test

class SpectrumTest {
    private val raceband = listOf(5658, 5695, 5732, 5769, 5806, 5843, 5880, 5917).mapIndexed { i, m -> Channel("R${i + 1}", m) }
    private val low = (1..8).map { Channel("L$it", 5300 + it * 20) }
    private fun pilot(mhz: Double) = Pilot(mhz, "R1", "PAL", 3, 0)

    @Test fun parse_spectrum() {
        val s = parseSpectrum("""{"first_mhz":5630.0,"bin_mhz":0.5,"at_mhz":5652.0,"db":[1.5,null]}""")!!
        assertEquals(2, s.db.size)
        assertEquals(1.5f, s.db[0], 0f)
        assertTrue(s.db[1].isNaN())
        assertEquals(5630.5, s.mhzAt(1), 0.0)
        assertEquals(5652.0, s.atMhz, 0.0)
    }

    @Test fun parse_all_null() {
        val s = parseSpectrum("""{"first_mhz":5630.0,"bin_mhz":0.5,"at_mhz":0,"db":[null,null,null]}""")!!
        assertTrue(s.db.all { it.isNaN() })
    }

    @Test fun parse_bad_json() {
        assertNull(parseSpectrum("{}"))
        assertNull(parseSpectrum("x"))
    }

    @Test fun live_part_of_the_pass() {
        assertTrue(isLive(5500.0, 0.0))                         // no sweep: all live
        assertTrue(isLive(5635.0, 5700.0)); assertFalse(isLive(5750.0, 5700.0))
        assertFalse(isLive(5500.0, 5700.0))                     // low band, sweep in the main band: last pass's
        assertTrue(isLive(5400.0, 5450.0)); assertFalse(isLive(5500.0, 5450.0))
        assertTrue(isLive(5800.0, 5450.0))                      // sweep in the low band: the main band is done
        assertTrue(isLive(5620.0, 5630.0)); assertTrue(isLive(5900.0, 5630.0))
    }

    @Test fun axis_ranges() {
        assertEquals(5630.0..5955.0, spectrumAxis(false))
        assertEquals(5340.0..5955.0, spectrumAxis(true))
    }


    @Test fun labels_at_highest_bin_near_pilot() {
        val db = FloatArray(40) { 1f }.also { it[(5659.0 - 5650.0).times(2).toInt()] = 20f }
        val l = peakLabels(listOf(pilot(5658.0)), Spectrum(5650.0, 0.5, 0.0, db), spectrumAxis(false), raceband)
        assertEquals(1, l.size)
        assertEquals(5659.0, l[0].mhz, 0.0)
        assertEquals(20f, l[0].db, 0f)
        assertEquals("R1 5658", l[0].text)
    }

    @Test fun labels_named_as_the_list_row() {
        val db = FloatArray(40) { 1f }.also { it[10] = 20f }
        val s = Spectrum(5800.0, 0.5, 0.0, db)
        val named = Pilot(5805.0, "A4", "PAL", 3, 0)
        assertEquals("A4 5805", peakLabels(listOf(named), s, spectrumAxis(false), raceband)[0].text)
        val blank = Pilot(5806.0, "", "PAL", 3, 0)
        assertEquals("R5 5806", peakLabels(listOf(blank), s, spectrumAxis(false), raceband)[0].text)
    }

    @Test fun labels_skip_out_of_axis_and_unseen() {
        val s = Spectrum(5630.0, 0.5, 0.0, FloatArray(100) { Float.NaN })
        assertTrue(peakLabels(listOf(pilot(5436.0)), s, spectrumAxis(false), raceband + low).isEmpty())
        assertTrue(peakLabels(listOf(pilot(5700.0)), s, spectrumAxis(false), raceband).isEmpty())
    }

    @Test fun axis_channels_low_band() {
        val all = raceband + low
        assertEquals(16, axisChannels(true, all).size)
        assertEquals("L1", axisChannels(true, all).first().name)
        assertEquals(8, axisChannels(false, all).size)
    }

    @Test fun top_follows_the_peak_in_15_db_steps_never_under_45() {
        fun top(vararg db: Float) = spectrumTop(Spectrum(5630.0, 1.0, 0.0, db), spectrumAxis(false))
        assertEquals(45f, top(), 0f)                            // nothing seen
        assertEquals(45f, top(10f, Float.NaN, 30f), 0f)          // weak: the fixed 45 dB, noise not blown up
        assertEquals(60f, top(10f, 46f), 0f)
        assertEquals(60f, top(60f), 0f)
        assertEquals(75f, top(61f), 0f)
        assertEquals(45f, spectrumTop(Spectrum(5000.0, 1.0, 0.0, floatArrayOf(80f)), spectrumAxis(false)), 0f)   // off the axis: not drawn, not counted
    }
}
