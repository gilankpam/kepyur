package com.kepyur.app

import java.io.File
import java.nio.file.Files
import org.junit.Assert.*
import org.junit.Test

class ReportTest {
    private fun l(t: String, s: String = "x") = "$t.000 I $s"

    @Test fun keeps_last_ten_minutes() {
        val out = cutLog(listOf(l("10:00:00", "old"), l("10:05:00", "edge"), l("10:15:00", "new")))
        assertEquals(listOf(l("10:05:00", "edge"), l("10:15:00", "new")), out)   // exactly 600 s old is kept
    }

    @Test fun midnight_wrap_counts_as_recent() {
        assertEquals(3, cutLog(listOf(l("23:58:00"), l("23:59:59"), l("00:03:00"))).size)
    }

    @Test fun clock_stepping_back_keeps_earlier_lines() {
        // network time set the clock back 3 s; an hour back at the end of daylight saving likewise
        assertEquals(3, cutLog(listOf(l("10:00:05", "fault"), l("10:00:06"), l("10:00:03"))).size)
        assertEquals(2, cutLog(listOf(l("02:30:00", "fault"), l("01:31:00"))).size)
    }

    @Test fun previous_run_within_window_is_kept() {
        val out = cutLog(listOf(l("14:00:00", "fault"), l("14:01:00", "kepyur native ready, 2026-12-18"), l("14:02:00")))
        assertEquals(3, out.size)
    }

    @Test fun line_without_time_rides_with_its_neighbour() {
        assertEquals(listOf(l("10:15:00"), "  continued"), cutLog(listOf(l("09:00:00"), l("10:15:00"), "  continued")))
    }

    @Test fun size_cap_keeps_newest() {
        val lines = (0 until 100).map { l("10:00:00", "n$it".padEnd(100, '.')) }
        val out = cutLog(lines, maxBytes = 1_000)
        assertTrue(out.sumOf { it.toByteArray().size + 1 } <= 1_000)
        assertEquals(lines.last(), out.last())
    }

    @Test fun missing_files_give_no_lines() {
        val dir = Files.createTempDirectory("rep").toFile()
        assertEquals(emptyList<String>(), logTail(dir))
    }

    @Test fun rotated_file_is_read_in_front() {
        val dir = Files.createTempDirectory("rep").toFile()
        File(dir, "kepyur.log.1").writeText(l("10:10:00", "before rotate") + "\n")
        File(dir, "kepyur.log").writeText(l("10:11:00", "kepyur native ready, 2026-12-18") + "\n")
        assertEquals(listOf(l("10:10:00", "before rotate"), l("10:11:00", "kepyur native ready, 2026-12-18")), logTail(dir))
    }

    @Test fun tail_drops_partial_first_line() {
        val f = File.createTempFile("rep", ".log")
        f.writeText("aaaaaaaaaa\nbb\ncc\n")
        assertEquals(listOf("bb", "cc"), readTail(f, maxBytes = 8))
    }

    @Test fun report_is_one_code_block() {
        assertEquals("```\nKepyur 0.1.0 · Pixel\na\nb\n```", reportText("Kepyur 0.1.0 · Pixel", listOf("a", "b")))
    }
}
