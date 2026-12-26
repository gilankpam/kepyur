package com.kepyur.app

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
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
        assertEquals(0, minutesLeft(500_000_000, 8))
        assertEquals(0, minutesLeft(100, 8))
        assertEquals(352, minutesLeft(41_000_000_000, 8))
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
}
