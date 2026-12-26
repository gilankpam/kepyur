package com.kepyur.app

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test
import java.time.LocalDateTime
import java.time.ZoneId

class GalleryRulesTest {
    private fun at(m: Int, d: Int, h: Int, min: Int = 0, y: Int = 2026) = LocalDateTime.of(y, m, d, h, min).atZone(ZoneId.systemDefault()).toInstant().toEpochMilli()
    private val now = LocalDateTime.of(2026, 12, 26, 18, 0)
    private val r = Recording("20261226-132007", "content://media/external/video/media/12", "Kepyur 2026-12-26 13.20.07 R1.mp4",
        at(12, 26, 13, 20), "R1", 5658.0, true, 8, 245.0, 216_000_000, true)
    private val e = Enhanced("content://media/external/video/media/13", "Kepyur 2026-12-26 13.20.07 R1 enhanced.mp4", 100_000_000)
    private val both = r.copy(enhanced = e)
    private val raw = Entry(r, true)

    @Test fun `a badge only where there is something to say`() {
        assertEquals(Mark.NONE, markOf(raw, auto = false, p = null)); assertEquals(Mark.WAITING, markOf(raw, auto = true, p = null))
        assertEquals(Mark.WAITING, markOf(Entry(r.copy(asked = 5), true), false, null)); assertEquals(Mark.ENHANCING, markOf(raw, true, Progress(r.id, 3, 7, 60)))
        assertEquals(Mark.WAITING, markOf(raw, true, Progress("another", 3, 7, 60)))
        assertEquals(Mark.ENHANCED, markOf(Entry(both, true), true, null)); assertEquals(Mark.FAILED, markOf(Entry(r.copy(leave = "failed"), true), true, null))
        for (why in listOf("stopped", "deleted")) assertEquals(Mark.NONE, markOf(Entry(r.copy(leave = why), true), true, null))
        assertEquals(Mark.NONE, markOf(Entry(r, notes = false), true, null))
    }

    @Test fun `stopped a moment ago it is not enhancing any more`() =   // (the piece in hand has not ended yet)
        assertEquals(Mark.NONE, markOf(Entry(r.copy(leave = "stopped"), true), true, Progress(r.id, 3, 7, 60)))

    @Test fun `the badge's words`() {
        assertEquals(listOf("", "ENHANCED", "ENHANCING 42%", "WAITING", "NOT ENHANCED"), Mark.entries.map { badge(it, Progress(r.id, 3, 7, 60)) })
        assertEquals("ENHANCING 0%", badge(Mark.ENHANCING, null)); assertEquals("ENHANCING 99%", badge(Mark.ENHANCING, Progress(r.id, 7, 7, 0)))
    }

    @Test fun `the menu of each`() {
        fun menu(e: Entry, m: Mark, recording: Boolean = false) = menuOf(e, m, recording).joinToString { (a, on) -> if (on) a.name else a.name.lowercase() }
        assertEquals("ENHANCE, compare, SHARE, DELETE", menu(raw, Mark.NONE)); assertEquals("ENHANCE, compare, SHARE, DELETE", menu(raw, Mark.WAITING))
        assertEquals("enhance, compare, SHARE, DELETE", menu(Entry(r, false), Mark.NONE)); assertEquals("ENHANCE, compare, SHARE, DELETE", menu(Entry(r.copy(leave = "failed"), true), Mark.FAILED))
        assertEquals("STOP, compare, SHARE, DELETE", menu(raw, Mark.ENHANCING)); assertEquals("STOP, compare, SHARE, DELETE", menu(Entry(r.copy(asked = 5), true), Mark.WAITING))
        assertEquals("COMPARE, SHARE, DELETE", menu(Entry(both, true), Mark.ENHANCED)); assertEquals("compare, SHARE, DELETE", menu(Entry(both, true), Mark.ENHANCED, recording = true))
        assertEquals("compare, SHARE, DELETE", menu(Entry(both.copy(original = false), false), Mark.ENHANCED))
    }

    @Test fun `by day, four in a row`() {
        fun on(m: Int, d: Int, h: Int, y: Int = 2026) = Entry(r.copy(startedMs = at(m, d, h, 0, y)), true)
        val all = (0..4).map { on(12, 26, 12 - it) } + on(12, 25, 23) + on(12, 12, 9) + on(12, 31, 9, 2025)
        assertEquals(listOf("TODAY", 4, 1, "YESTERDAY", 1, "12 DEC", 1, "31 DEC 2025", 1), galleryRows(all, now).map { if (it is Row.Day) it.name else (it as Row.Tiles).of.size })
        assertEquals(all, galleryRows(all, now).filterIsInstance<Row.Tiles>().flatMap { it.of })
        assertTrue(galleryRows(emptyList(), now).isEmpty())
    }

    @Test fun `the line under a title`() {
        for (m in listOf(Mark.NONE, Mark.ENHANCED, Mark.ENHANCING)) assertEquals("13:20", tileLine(raw, m, Wait.HOT))
        assertEquals("13:20 · could not enhance", tileLine(raw, Mark.FAILED, null))
        assertEquals(listOf("its turn", "for charger", "for the recording", "for live to end", "to cool down"),
            listOf(null, Wait.BATTERY, Wait.RECORDING, Wait.WATCHING, Wait.HOT).map { tileLine(raw, Mark.WAITING, it).removePrefix("13:20 · waits ") })
        assertEquals("13:20 · not enough space", tileLine(raw, Mark.WAITING, Wait.SPACE)); assertEquals("13:20 · tries again later", tileLine(raw, Mark.WAITING, Wait.LATER))
    }

    @Test fun `what a delete says`() {
        assertEquals("Delete this recording?", deleteTitle(listOf(r))); assertEquals("Delete 2 recordings?", deleteTitle(listOf(r, both)))
        assertEquals("Removes the video (216 MB) from the phone. This can't be undone.", deleteText(listOf(r)))
        assertEquals("Removes the video (100 MB) from the phone. This can't be undone.", deleteText(listOf(both.copy(original = false))))
        assertEquals("Removes both videos, the original and the enhanced one (316 MB), from the phone. This can't be undone.", deleteText(listOf(both)))
        assertEquals("Removes 3 videos (532 MB) from the phone, originals and enhanced versions. This can't be undone.", deleteText(listOf(r, both)))
        assertEquals("Removes 2 videos (432 MB) from the phone. This can't be undone.", deleteText(listOf(r, r)))
        assertEquals("1 recording could not be deleted", notDeletedText(1)); assertEquals("2 recordings could not be deleted", notDeletedText(2))
    }

    @Test fun `times as a player shows them`() = assertEquals(listOf("0:54", "4:05", "1:02:14"), listOf(54L, 245L, 3734L).map(::playTime))

    @Test fun `compare needs both videos, and a recording goes first`() {
        assertTrue(canCompare(both, false)); assertFalse(canCompare(both, true)); assertFalse(canCompare(r, false)); assertFalse(canCompare(both.copy(original = false), false))
    }

    @Test fun `what is selected and gone does not count`() =
        assertEquals(setOf("a"), stillThere(setOf("a", "b"), listOf(Entry(r.copy(id = "a"), true), Entry(r.copy(id = "c"), true))))

    @Test fun `the line under the player's title`() {
        fun on(m: Int, d: Int) = r.copy(startedMs = at(m, d, 13, 51))
        assertEquals(listOf("Today, 13:51 · 4:05", "Yesterday, 13:51 · 4:05", "12 Dec, 13:51 · 4:05"), listOf(on(12, 26), on(12, 25), on(12, 12)).map { playerLine(it, now, false) })
        val x = on(12, 26)
        assertEquals("Today, 13:51 · 4:05 · original deleted", playerLine(x.copy(enhanced = e, original = false), now, false))
        assertEquals("Today, 13:51 · 4:05 · recording now", playerLine(x.copy(enhanced = e), now, true)); assertEquals("Today, 13:51 · 4:05", playerLine(x, now, true))
    }

    @Test fun `what stands in Enhance's place`() {
        val asked = Entry(r.copy(asked = 5), true)
        assertEquals("", workLine(raw, Mark.NONE, null, null)); assertEquals("", workLine(raw, Mark.WAITING, null, Wait.BATTERY))   // (waits by Auto enhance: a tap starts it now)
        assertEquals("Enhancing 42% · about 3 min", workLine(raw, Mark.ENHANCING, Progress(r.id, 3, 7, 900, own = 180), null))
        assertEquals("Enhancing 0%", workLine(raw, Mark.ENHANCING, Progress(r.id, 0, 7, -1), null))
        assertEquals("Waits to cool down", workLine(asked, Mark.WAITING, null, Wait.HOT)); assertEquals("Waits its turn", workLine(asked, Mark.WAITING, null, null))
        assertEquals("", workLine(Entry(both, true), Mark.ENHANCED, null, null))
    }

    @Test fun `5 seconds stop at both ends`() = assertEquals(listOf(0, 7000, 9500), listOf(jump(3000, -5000, 9500), jump(2000, 5000, 9500), jump(8000, 5000, 9500)))

    @Test fun `enhancing waits while two videos are compared, or the live picture is in front`() {
        assertTrue(watches(hidden = false, gallery = true, comparing = true, live = false)); assertTrue(watches(false, false, false, live = true))
        assertFalse(watches(false, gallery = true, comparing = false, live = true)); assertFalse(watches(false, false, false, live = false))
        assertFalse(watches(hidden = true, gallery = true, comparing = true, live = true))   // (its decoders are given back then)
    }

    @Test fun `the labels keep clear of Done`() {   // (picture, screen, Done and its margin, in px)
        assertEquals(15, labelMargin(694, 844, 66, 12)); assertEquals(12, labelMargin(520, 844, 66, 12)); assertEquals(90, labelMargin(844, 844, 66, 12)); assertEquals(52, labelMargin(768, 844, 66, 12))
    }

    @Test fun `one that was begun and has to wait says so, and why`() {
        val asked = Entry(r.copy(asked = 5), true); val p = Progress(r.id, 3, 7, 900, own = 180)
        val m = markOf(asked, false, p, Wait.HOT)
        assertEquals(Mark.WAITING, m); assertEquals("Waits to cool down", workLine(asked, m, p, Wait.HOT)); assertEquals("13:20 · waits to cool down", tileLine(asked, m, Wait.HOT))
        assertEquals(Mark.ENHANCING, markOf(asked, false, p, null))
    }
}
