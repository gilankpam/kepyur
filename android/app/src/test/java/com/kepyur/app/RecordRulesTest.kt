package com.kepyur.app

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertSame
import org.junit.Assert.assertTrue
import org.junit.Test
import java.time.LocalDateTime

class RecordRulesTest {
    @Test fun `a time as the pill shows it`() {
        assertEquals("00:00", recTime(0))
        assertEquals("02:14", recTime(134))
        assertEquals("59:59", recTime(3599))
        assertEquals("1:02:14", recTime(3734))
    }

    @Test fun `room is counted with the enhanced video and 500 MB kept free`() {
        assertEquals(0, minutesLeft(500_000_000, 8, true))
        assertEquals(0, minutesLeft(100, 8, true))
        assertEquals(311, minutesLeft(41_000_000_000, 8, true))
        assertEquals(578, minutesLeft(41_000_000_000, 8, false))   // (none is made: the video and its notes alone)
    }

    @Test fun `a file is named after its time and channel`() {
        val at = LocalDateTime.of(2026, 12, 26, 16, 42, 7)
        assertEquals("Kepyur 2026-12-26 16.42.07 R1.mp4", fileName(at, "R1"))
        assertEquals("R1", recChannel("R1", 5658.0))
        assertEquals("5658", recChannel("", 5658.0))
        assertEquals("Kepyur 2026-12-26 16.42.07 A_B.mp4", fileName(at, "A/B"))
    }

    private val r = Recording("20261226-164207", "content://media/external/video/media/12", "Kepyur 2026-12-26 16.42.07 R1.mp4",
        1_798_278_127_000, "R1", 5658.0, true, 8, 134.5, 216_000_000, true)

    @Test fun `a recording is read back as it was`() {
        assertEquals(r, decodeRecording(encodeRecording(r)))
        assertEquals(r.copy(done = false, seconds = 0.0), decodeRecording(encodeRecording(r.copy(done = false, seconds = 0.0))))
    }

    @Test fun `what cannot be read is no recording`() {
        assertNull(decodeRecording("{"))
        assertNull(decodeRecording(""))
        assertNull(decodeRecording("{\"id\":\"x\"}"))
    }

    @Test fun `the pill`() {
        assertEquals(PillState.ON, pillState(on = true, picture = true))
        assertEquals(PillState.ON, pillState(on = true, picture = false))   // (a fade: it goes on, and a tap still ends it)
        assertEquals(PillState.OFF, pillState(on = false, picture = true))
        assertEquals(PillState.NO_PICTURE, pillState(on = false, picture = false))
        assertEquals("Stop recording, 2 minutes 14", recSpoken(true, 134))
        assertEquals("Stop recording, 1 hour 2 minutes 14", recSpoken(true, 3734))
        assertEquals("Stop recording, 9 seconds", recSpoken(true, 9))
        assertEquals("Record", recSpoken(false, 0))
    }

    private val hz = 5658e6

    @Test fun `it goes on by itself after a replug on the same channel, within a minute`() {
        assertTrue(restarts(EndedBy.ADAPTER, 1000, hz, 60_000, hz, true))
        assertFalse(restarts(EndedBy.ADAPTER, 1000, hz, 62_000, hz, true))
        assertFalse(restarts(EndedBy.ADAPTER, 1000, hz, 60_000, 5695e6, true))
        assertFalse(restarts(EndedBy.ADAPTER, 1000, hz, 60_000, null, false))
        assertFalse(restarts(EndedBy.ADAPTER, 1000, hz, 60_000, hz, false))   // (no picture yet)
    }

    @Test fun `and after PAL became NTSC`() {
        assertTrue(restarts(EndedBy.FORMAT, 1000, hz, 1500, hz, true))
        for (by in EndedBy.values()) if (by != EndedBy.ADAPTER && by != EndedBy.FORMAT) assertFalse(restarts(by, 1000, hz, 1500, hz, true))
    }

    @Test fun `what is said of an end`() {
        assertEquals("Saved", endMessage(EndedBy.USER, "", 12.0))
        assertEquals("Nothing recorded", endMessage(EndedBy.USER, "", 0.4))
        assertEquals("Storage is full: saved", endMessage(EndedBy.FULL, "full", 12.0))
        assertEquals("Storage is full: saved at the next start", endMessage(EndedBy.FULL, "full", -1.0))
        assertEquals("Storage is full", endMessage(EndedBy.FULL, "full", 0.0))
        assertEquals("Saved, but: the video encoder failed", endMessage(EndedBy.ERROR, "the video encoder failed", 12.0))
        assertEquals("Not recorded: the video encoder did not start", endMessage(EndedBy.ERROR, "the video encoder did not start", 0.0))
        assertEquals(EndedBy.FULL, endedBy("full")); assertEquals(EndedBy.FORMAT, endedBy("format")); assertEquals(EndedBy.ERROR, endedBy("x"))
    }

    @Test fun `an entry's line`() {
        val now = LocalDateTime.of(2026, 12, 26, 18, 0)
        fun at(m: Int, d: Int, h: Int, min: Int, y: Int = 2026) =
            LocalDateTime.of(y, m, d, h, min).atZone(java.time.ZoneId.systemDefault()).toInstant().toEpochMilli()
        assertEquals("Today 16:51, 216 MB", entryLine(r.copy(startedMs = at(12, 26, 16, 51), bytes = 216_400_000), now))
        assertEquals("Yesterday 17:03, 125 MB", entryLine(r.copy(startedMs = at(12, 25, 17, 3), bytes = 125_000_000), now))
        assertEquals("12 Dec 09:10, 1.2 GB", entryLine(r.copy(startedMs = at(12, 12, 9, 10), bytes = 1_240_000_000), now))
        assertEquals("31 Dec 2025 09:10, 1 MB", entryLine(r.copy(startedMs = at(12, 31, 9, 10, 2025), bytes = 300_000), now))
    }

    @Test fun `and its title`() {
        assertEquals("R1, 5658 MHz", entryTitle(r))
        assertEquals("5658 MHz", entryTitle(r.copy(channel = "5658")))
    }

    @Test fun `the gallery's head`() {
        assertEquals("", galleryHead(emptyList()))
        assertEquals("1 recording, 216 MB", galleryHead(listOf(r)))
        assertEquals("3 recordings, 3.1 GB", galleryHead(listOf(r.copy(bytes = 1_000_000_000), r.copy(bytes = 1_000_000_000), r.copy(bytes = 1_100_000_000))))
    }

    @Test fun `what a quality means for the storage`() {
        assertEquals("Mbit/s, from the next recording. At 8, about 60 MB a minute. 41.0 GB free: room for about 5 hours.", qualityText(8, 41_000_000_000, true))
        assertEquals("Mbit/s, from the next recording. At 16, about 120 MB a minute. 10.0 GB free: room for about 38 minutes.", qualityText(16, 10_000_000_000, true))
        assertEquals("Mbit/s, from the next recording. At 5, about 40 MB a minute. 450 MB free: no room to record.", qualityText(5, 450_000_000, true))
    }

    // a flow with a recording that ended by [by] at 1000 ms
    @Test fun `the live decoder rests where nobody sees it, but for a recording`() {
        for (hidden in listOf(false, true)) for (gallery in listOf(false, true)) for (recording in listOf(false, true))
            assertEquals("$hidden $gallery $recording", (hidden || gallery) && !recording, rests(hidden, gallery, recording))
    }

    @Test fun `a recording that may go on by itself counts as one`() {
        val f = RecordFlow()
        assertFalse(f.busy(0))
        f.start(hz); assertTrue(f.busy(0))
        f.stop(EndedBy.ADAPTER, 1000); assertTrue(f.busy(60_000)); assertFalse(f.busy(61_001))
        f.start(hz); f.stop(EndedBy.USER, 1000); assertFalse(f.busy(1001))
    }

    private fun ended(by: EndedBy) = RecordFlow().apply { start(hz); assertNotNull(stop(by, 1000)) }

    @Test fun `an adapter pulled out and back in, as the app goes through it`() {
        val f = ended(EndedBy.ADAPTER)
        assertFalse(f.again(2000, null, false))      // (no radio)
        assertFalse(f.tuned(hz - 0.4))               // the last channel again, as it was stored: whole Hz
        assertFalse(f.again(5000, hz, false))        // no picture yet
        assertTrue(f.again(6000, hz, true))
        f.start(hz)
        assertFalse(f.again(6250, hz, true))         // once
    }

    @Test fun `not on another channel, nor after the app was hidden, a scan or a tap`() {
        val f = ended(EndedBy.ADAPTER)
        assertFalse(f.tuned(5695e6)); assertFalse(f.tuned(hz))
        assertFalse(f.again(6000, hz, true))
        for (by in listOf(EndedBy.HIDDEN, EndedBy.SCAN, EndedBy.USER)) {
            val g = ended(EndedBy.ADAPTER)
            assertNull(g.stop(by, 2000))
            assertFalse("$by", g.again(6000, hz, true))
        }
        val h = ended(EndedBy.FORMAT)                // (and the adapter gone right after PAL became NTSC)
        assertNull(h.stop(EndedBy.ADAPTER, 1100))
        assertTrue(h.again(6000, hz, true))
    }

    @Test fun `tuning ends one on another channel only`() {
        val f = RecordFlow(); val n = f.start(hz)
        assertFalse(f.tuned(hz)); assertFalse(f.tuned(hz + 0.5)); assertTrue(f.tuned(5659e6))
        assertSame(n, f.now)
        f.failed(RecordFlow.Now(hz)); assertSame(n, f.now)   // (another's failure)
        f.failed(n); assertNull(f.now); assertFalse(f.again(1500, hz, true))
    }
}
