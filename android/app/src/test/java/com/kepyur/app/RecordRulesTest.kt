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
}
