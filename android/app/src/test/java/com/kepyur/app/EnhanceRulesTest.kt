package com.kepyur.app

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import java.time.LocalDateTime

class EnhanceRulesTest {
    private val r = Recording("20261226-164207", "content://media/external/video/media/12", "Kepyur 2026-12-26 16.42.07 R1.mp4",
        1_798_278_127_000, "R1", 5658.0, true, 8, 134.5, 216_000_000, true)
    private val e = Enhanced("content://media/external/video/media/13", "Kepyur 2026-12-26 16.42.07 R1 enhanced.mp4", 100_000_000)

    @Test fun `a recording of an older version is raw and has its original`() {
        val old = """{"id":"a","uri":"u","name":"n","startedMs":1,"channel":"R1","mhz":5658,"wide":false,"mbit":8,"seconds":9,"bytes":5,"done":true}"""
        val x = decodeRecording(old)!!
        assertNull(x.enhanced); assertEquals(true, x.original); assertEquals("", x.leave)
    }

    @Test fun `and the new words are read back`() {
        for (x in listOf(r.copy(enhanced = e), r.copy(enhanced = e, original = false), r.copy(leave = "failed")))
            assertEquals(x, decodeRecording(encodeRecording(x)))
    }

    private val go = World(recording = false, watching = false, battery = 80, charging = false, thermal = 0, freeBytes = 50_000_000_000)
    private val need = needBytes(134.5, 8)

    @Test fun `each reason to wait`() {
        assertNull(waitsFor(go, need, false))
        assertEquals(Wait.RECORDING, waitsFor(go.copy(recording = true), need, false))
        assertEquals(Wait.WATCHING, waitsFor(go.copy(watching = true), need, false))
        assertEquals(Wait.BATTERY, waitsFor(go.copy(battery = 19), need, false))
        assertNull(waitsFor(go.copy(battery = 20), need, false))
        assertNull(waitsFor(go.copy(battery = 5, charging = true), need, false))
        assertEquals(Wait.SPACE, waitsFor(go.copy(freeBytes = need - 1), need, false))
        assertNull(waitsFor(go.copy(freeBytes = need), need, false))
        assertEquals(661_400_000, need)   // (8 Mbit/s and a fifth, and what is always kept free)
    }

    @Test fun `as many bits as the recording has, but not under 8`() = assertEquals(listOf(8, 8, 16), listOf(5, 8, 16).map(::enhancedMbit))

    @Test fun `hot from moderate on, and again only when it is cool`() {
        assertNull(waitsFor(go.copy(thermal = 1), need, false))
        assertEquals(Wait.HOT, waitsFor(go.copy(thermal = 2), need, false))
        assertEquals(Wait.HOT, waitsFor(go.copy(thermal = 1), need, true))
        assertNull(waitsFor(go, need, true))
    }

    @Test fun `the reason that is said is the first`() {
        var w = World(recording = true, watching = true, battery = 1, charging = false, thermal = 5, freeBytes = 0)
        assertEquals(Wait.RECORDING, waitsFor(w, need, true)); w = w.copy(recording = false)
        assertEquals(Wait.WATCHING, waitsFor(w, need, true)); w = w.copy(watching = false)
        assertEquals(Wait.BATTERY, waitsFor(w, need, true)); w = w.copy(battery = 50)
        assertEquals(Wait.HOT, waitsFor(w, need, true)); w = w.copy(thermal = 0)
        assertEquals(Wait.SPACE, waitsFor(w, need, true))
    }

    @Test fun `the oldest that has something to be made of`() {
        val all = listOf(r.copy(id = "new", startedMs = 9), r.copy(id = "old", startedMs = 5), r.copy(id = "older, done", startedMs = 4, enhanced = e),
            r.copy(id = "failed", startedMs = 3, leave = "failed"), r.copy(id = "deleted", startedMs = 3, leave = "deleted"),
            r.copy(id = "not whole", startedMs = 2, done = false), r.copy(id = "no notes", startedMs = 1))
        val notes = { x: Recording -> x.id != "no notes" }
        assertEquals(listOf("old", "new"), toEnhance(all, true, notes).map { it.id })
        assertEquals(emptyList<Recording>(), toEnhance(all.drop(2), true, notes))
    }

    @Test fun `the label`() {
        assertEquals("Raw", entryLabel(r, null))
        assertEquals("Raw", entryLabel(r, Progress("another", 3, 7, 60)))
        assertEquals("Enhancing 42 %", entryLabel(r, Progress(r.id, 3, 7, 60)))
        assertEquals("Enhancing 99 %", entryLabel(r, Progress(r.id, 7, 7, 0)))
        assertEquals("Enhanced", entryLabel(r.copy(enhanced = e), null))
        assertEquals("Could not be enhanced", entryLabel(r.copy(leave = "failed"), null))
        assertEquals("Raw", entryLabel(r.copy(leave = "deleted"), null))
    }

    @Test fun `the gallery's line`() {
        assertEquals("", enhanceLine(null, null, 0))
        assertEquals("", enhanceLine(Wait.BATTERY, null, 0))
        assertEquals("Enhancing 3 recordings, about 4 minutes left", enhanceLine(null, Progress("a", 1, 9, 230), 3))
        assertEquals("Enhancing, about a minute left", enhanceLine(null, Progress("a", 1, 9, 20), 1))
        assertEquals("Enhancing", enhanceLine(null, Progress("a", 0, 9, -1), 1))
        assertEquals("Waits until the recording ends", enhanceLine(Wait.RECORDING, null, 1))
        assertEquals("Waits until you stop watching", enhanceLine(Wait.WATCHING, null, 1))
        assertEquals("Waits for the charger: battery low", enhanceLine(Wait.BATTERY, Progress("a", 1, 9, 230), 1))
        assertEquals("Waits for the phone to cool down", enhanceLine(Wait.HOT, null, 1))
        assertEquals("Not enough space to enhance", enhanceLine(Wait.SPACE, null, 1))
        assertEquals("Will try again later", enhanceLine(Wait.LATER, null, 1))
    }

    @Test fun `what is left is said of all that wait`() {
        // 100 s made in 60 s; 80 s of this one are left, and another of 120 s
        assertEquals(120, secondsLeft(60.0, 100.0, 200.0))
        assertEquals(-1, secondsLeft(0.0, 0.0, 200.0))
    }

    @Test fun `both videos count`() {
        val now = LocalDateTime.of(2030, 1, 1, 0, 0)
        assertEquals("316 MB", entryLine(r.copy(enhanced = e), now).substringAfter(", "))
        assertEquals("100 MB", entryLine(r.copy(enhanced = e, original = false), now).substringAfter(", "))
        assertEquals("2 recordings, 316 MB", galleryHead(listOf(r, r.copy(enhanced = e, original = false))))
    }

    @Test fun `a video deleted in another app`() {
        val both = r.copy(enhanced = e)
        assertEquals(both, seen(both, true, true))
        assertEquals(both.copy(original = false), seen(both, false, true))
        assertEquals(r.copy(leave = "deleted"), seen(both, true, false))
        assertNull(seen(both, false, false))
        assertEquals(r, seen(r, true, true)); assertNull(seen(r, false, true))
        assertNull(seen(both.copy(original = false), true, false))
    }

    @Test fun `what the player offers`() {
        assertEquals(listOf(Version("Original", r.uri)), versions(r))
        assertEquals(listOf(Version("Original", r.uri), Version("Enhanced", e.uri)), versions(r.copy(enhanced = e)))
        assertEquals(listOf(Version("Enhanced", e.uri)), versions(r.copy(enhanced = e, original = false)))
        assertEquals("The video is removed from the phone too.", deleteText(r))
        assertEquals("Both videos, the original and the enhanced one, are removed from the phone too.", deleteText(r.copy(enhanced = e)))
    }

    @Test fun `asked for, it is made with Auto enhance off, and before the others`() {
        val a = r.copy(id = "a", startedMs = 1); val b = r.copy(id = "b", startedMs = 2)
        val c = r.copy(id = "c", startedMs = 3, asked = 20); val d = r.copy(id = "d", startedMs = 4, asked = 10)
        val all = listOf(a, b, c, d)
        assertEquals(listOf("d", "c"), toEnhance(all, auto = false) { true }.map { it.id })
        assertEquals(listOf("d", "c", "a", "b"), toEnhance(all, auto = true) { true }.map { it.id })
    }

    @Test fun `what ended it once does not count when it is asked for`() {
        for (why in listOf("failed", "deleted", "stopped")) {
            assertFalse(wanted(r.copy(leave = why), notes = true, auto = true))
            assertTrue(wanted(r.copy(leave = why, asked = 5), notes = true, auto = false))
        }
    }

    @Test fun `nothing can be made without notes or original, or twice`() {
        assertTrue(canEnhance(r, true)); assertFalse(canEnhance(r, false)); assertFalse(canEnhance(r.copy(enhanced = e), true))
        assertFalse(canEnhance(r.copy(original = false, enhanced = e), true)); assertFalse(canEnhance(r.copy(done = false), true))
        assertFalse(wanted(r.copy(asked = 5), notes = false, auto = true))
    }

    @Test fun `asked for, it does not wait for the battery, but for all else`() {
        assertNull(waitsFor(go.copy(battery = 5), need, false, asked = true)); assertEquals(Wait.BATTERY, waitsFor(go.copy(battery = 5), need, false, asked = false))
        assertEquals(Wait.HOT, waitsFor(go.copy(thermal = 2), need, false, asked = true)); assertEquals(Wait.SPACE, waitsFor(go.copy(freeBytes = 1), need, false, asked = true))
        assertEquals(Wait.WATCHING, waitsFor(go.copy(watching = true), need, false, asked = true)); assertEquals(Wait.RECORDING, waitsFor(go.copy(recording = true), need, false, asked = true))
    }

    @Test fun `the mark is read back, and is not there in an old one`() {
        assertEquals(r.copy(asked = 7, leave = "stopped"), decodeRecording(encodeRecording(r.copy(asked = 7, leave = "stopped"))))
        assertEquals(0L, decodeRecording(encodeRecording(r).replace(Regex(",?\"asked\":\\d+"), ""))!!.asked)
    }

    @Test fun `only a crash of its own counts against a piece`() {
        // ApplicationExitInfo: 1 exited, 2 signalled, 3 low memory, 4 crash, 5 native crash, 6 not responding, 7 did not start, 10 by the user, 13 other
        assertEquals(listOf(4, 5, 6, 7), (0..16).filter(::ownFault))
    }

    @Test fun `turned on, it asks for the notification and then for the background, each once`() {
        assertEquals(Ask.NOTIFICATION, asks(true, notes = Asked(false, false), background = Asked(false, false)))
        assertEquals(Ask.BACKGROUND, asks(true, notes = Asked(true, false), background = Asked(false, false)))   // (a no to the one is none to the other)
        assertEquals(Ask.BACKGROUND, asks(true, notes = Asked(false, true), background = Asked(false, false)))
        assertEquals(Ask.NOTIFICATION, asks(true, notes = Asked(false, false), background = Asked(true, true)))
        for (a in listOf(Asked(true, false), Asked(false, true), Asked(true, true))) for (b in listOf(Asked(true, false), Asked(false, true))) assertNull(asks(true, a, b))
        assertNull(asks(false, Asked(false, false), Asked(false, false)))
    }

    @Test fun `after trouble it waits longer each time, then it is given up`() {
        assertEquals(listOf(60, 1800, null), (1..3).map(::pauseAfter))
        assertEquals(Tries(1, 61_000), Tries().next(1000)); assertEquals(Tries(2, 1_801_000), Tries(1, 1000).next(1000)); assertNull(Tries(2, 0).next(1000))
        assertEquals(false, Tries(1, 61_000).due(60_999)); assertEquals(true, Tries(1, 61_000).due(61_000)); assertEquals(true, Tries().due(0))
        assertEquals(true, Tries(1, 10_000_000).due(1000))   // (the phone's clock was put back)
        assertEquals(Tries(2, 1_801_000), decodeTries(encodeTries(Tries(2, 1_801_000))))
        for (bad in listOf("", "x", "1", "1 x")) assertEquals(Tries(), decodeTries(bad))
    }

    @Test fun `the job wakes the service, and works itself only when that is refused`() {
        var asked = 0
        val yes = { asked++; true }; val no = { asked++; false }
        assertEquals(Wake.AGAIN, wake(left = true, running = false, waiting = null, service = yes))   // (again: for when the service is killed)
        assertEquals(Wake.WORK, wake(true, false, null, no)); assertEquals(2, asked)
        assertEquals(Wake.DONE, wake(false, false, null, yes))
        assertEquals(Wake.AGAIN, wake(true, true, null, yes))
        for (w in listOf(Wait.HOT, Wait.BATTERY, Wait.SPACE, Wait.LATER, Wait.WATCHING, Wait.RECORDING)) assertEquals(Wake.AGAIN, wake(true, false, w, yes))
        assertEquals(2, asked)   // (no notification for a moment, to say that it waits)
    }

    @Test fun `the enhanced video's name`() = assertEquals("Kepyur 2026-12-26 16.42.07 R1 enhanced.mp4", enhancedName(r.name))
}
