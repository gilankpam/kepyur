package com.kepyur.app

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class EnhanceLoopTest {
    private fun rec(id: String, at: Long) = Recording(id, "u/$id", "$id.mp4", at, "R1", 5658.0, true, 8, 30.0, 1000, true)

    /** A phone with recordings of three pieces each. */
    private class Phone(vararg r: Recording) : EnhanceWork {
        val list = r.toMutableList()
        var world = World(false, false, 80, false, 0, 50_000_000_000)
        var auto = true
        var onFinish: Phone.() -> Unit = {}   // meanwhile
        val done = HashMap<String, Int>()   // pieces on the disk
        val log = ArrayList<String>()
        var hand: String? = null
        var onPiece: () -> String? = { null }   // what comes of a piece instead of its being made
        var check = Check.LIKE; var opens = ""
        val tries = HashMap<String, Int>(); val due = HashMap<String, Double>()
        var clock = 0.0
        override fun seconds() = clock
        override fun world() = world
        override fun queue() = toEnhance(list, auto) { true }
        override fun open(r: Recording): String { if (opens.isEmpty()) { assertNull(hand); hand = r.id; log += "open ${r.id}" }; return opens }
        override fun piece(): Piece {
            clock += 5
            val id = hand!!; val n = done[id] ?: 0
            onPiece()?.let { return when {
                it == "stopped" -> Piece("stopped", n, 3, 0.0, "")
                it.startsWith("again: ") -> Piece("more", n, 3, 0.0, it)
                else -> Piece("failed", n, 3, 0.0, it)
            } }
            if (n == 3) return Piece("done", 3, 3, 30.0, "")   // (made before, and not checked)
            done[id] = n + 1
            log += "$id ${n + 1}"
            return Piece(if (n + 1 == 3) "done" else "more", n + 1, 3, 30.0, "")
        }
        override fun close() { if (hand != null) log += "close"; hand = null }
        override fun finish(r: Recording, seconds: Double): Check {
            onFinish()
            if (check == Check.LIKE) set(r.copy(enhanced = Enhanced("e", "e", 1)))
            return check
        }
        override fun ready(r: Recording) = clock >= (due[r.id] ?: 0.0)
        override fun trouble(r: Recording): Boolean {
            val n = (tries[r.id] ?: 0) + 1; tries[r.id] = n
            due[r.id] = clock + (pauseAfter(n) ?: return false)
            return true
        }
        override fun fine(r: Recording) { tries.remove(r.id); due.remove(r.id) }
        override fun leave(r: Recording, why: String) = set(r.copy(leave = why))
        override fun drop(r: Recording) { done.remove(r.id); log += "drop ${r.id}" }
        private fun set(r: Recording) { list[list.indexOfFirst { it.id == r.id }] = r }
    }

    private fun EnhanceLoop.all(): Next { var n = step(); repeat(50) { if (n == Next.Go) n = step() }; return n }

    @Test fun `all of them, the oldest first, and then it ends`() {
        val p = Phone(rec("b", 2), rec("a", 1)); val l = EnhanceLoop(p)
        assertEquals(Next.End, l.all())
        assertEquals(listOf("open a", "a 1", "a 2", "a 3", "close", "open b", "b 1", "b 2", "b 3", "close"), p.log)
        assertTrue(p.list.all { it.enhanced != null }); assertNull(l.progress)
    }

    @Test fun `watching begins within a piece, and later it goes on with the same one`() {
        val p = Phone(rec("a", 1), rec("b", 2)); val l = EnhanceLoop(p)
        assertEquals(Next.Go, l.step())
        p.onPiece = { p.world = p.world.copy(watching = true); "stopped" }
        assertEquals(Next.Go, l.step())
        assertEquals(Next.Waits(Wait.WATCHING), l.step())
        assertNull(p.hand)   // (its video chip and its memory are free for the live picture)
        assertEquals(33, l.progress!!.let { it.done * 100 / it.pieces })
        p.world = p.world.copy(watching = false); p.onPiece = { null }
        assertEquals(Next.End, l.all())
        assertEquals(listOf("open a", "a 1", "close", "open a", "a 2", "a 3", "close", "open b", "b 1", "b 2", "b 3", "close"), p.log)
    }

    @Test fun `one that fails is left, and it is the next one's turn`() {
        val p = Phone(rec("a", 1), rec("b", 2)); val l = EnhanceLoop(p)
        p.onPiece = { if (p.hand == "a") "it was tried 3 times" else null }
        assertEquals(Next.End, l.all())
        assertEquals("failed", p.list[0].leave); assertTrue(p.list[1].enhanced != null)
    }

    @Test fun `one that is not what it should be is left`() {
        val p = Phone(rec("a", 1)).apply { check = Check.DIFFERENT }
        assertEquals(Next.End, EnhanceLoop(p).all())
        assertEquals("failed", p.list[0].leave)
    }

    /** Three times, a minute and then half an hour apart, and only then it is left. */
    private fun givesUpSlowly(p: Phone) {
        for (pause in listOf(60, 1800)) {
            assertEquals(Next.Waits(Wait.LATER), EnhanceLoop(p).all()); assertNull(p.hand)
            p.clock += pause - 1; assertEquals(Next.Waits(Wait.LATER), EnhanceLoop(p).all()); assertEquals("", p.list[0].leave)
            p.clock += 1
        }
        assertEquals(Next.End, EnhanceLoop(p).all()); assertEquals("failed", p.list[0].leave)
    }

    @Test fun `one that does not open is tried again later, then left`() = givesUpSlowly(Phone(rec("a", 1)).apply { opens = "no decoder" })
    @Test fun `one that cannot be read back is tried again later, then left`() = givesUpSlowly(Phone(rec("a", 1)).apply { check = Check.UNREADABLE })

    @Test fun `after an error it is opened anew, later, and goes on where it was`() {
        val p = Phone(rec("a", 1)); val l = EnhanceLoop(p)
        l.step(); p.onPiece = { "again: the video decoder broke" }
        assertEquals(Next.Waits(Wait.LATER), l.all()); assertNull(p.hand)
        p.onPiece = { null }; p.clock += 60
        assertEquals(Next.End, l.all())
        assertEquals(listOf("open a", "a 1", "close", "open a", "a 2", "a 3", "close"), p.log)
        assertTrue(p.tries.isEmpty())
    }

    @Test fun `the others do not wait for one in trouble`() {
        val p = Phone(rec("a", 1), rec("b", 2)); val l = EnhanceLoop(p)
        p.onPiece = { if (p.hand == "a") "again: the video decoder broke" else null }
        assertEquals(Next.Waits(Wait.LATER), l.all())
        assertNull(p.list[0].enhanced); assertTrue(p.list[1].enhanced != null)
    }

    @Test fun `watching stops the last look at it, and that is no trouble`() {
        val p = Phone(rec("a", 1)).apply { check = Check.STOPPED }; val l = EnhanceLoop(p)
        l.step(); l.step(); assertEquals(Next.Go, l.step())
        assertTrue(p.tries.isEmpty()); assertEquals("", p.list[0].leave)
        p.check = Check.LIKE
        assertEquals(Next.End, l.all()); assertTrue(p.list[0].enhanced != null)
    }

    @Test fun `closed under it, the next one is opened anew`() {   // (the one before it, just done, was deleted)
        val p = Phone(rec("a", 1), rec("b", 2)); val l = EnhanceLoop(p)
        repeat(4) { l.step() }
        assertEquals("b", p.hand)
        var closed = true; p.onPiece = { if (closed) "stopped" else null }
        l.step(); assertNull(p.hand); closed = false
        assertEquals(Next.End, l.all())
        assertTrue(p.list.all { it.enhanced != null })
    }

    @Test fun `no room, before it and in the middle`() {
        val p = Phone(rec("a", 1)).apply { onPiece = { "full" } }; val l = EnhanceLoop(p)
        assertEquals(Next.Waits(Wait.SPACE), l.step()); assertNull(p.hand); assertEquals("", p.list[0].leave)
        p.onPiece = { null }; p.world = p.world.copy(freeBytes = 1000)
        assertEquals(Next.Waits(Wait.SPACE), l.step())
    }

    @Test fun `what is made already needs no room any more`() {
        val p = Phone(rec("a", 1)); val l = EnhanceLoop(p)
        l.step(); l.step()
        p.world = p.world.copy(freeBytes = needBytes(30.0, 8) - 20_000_000)
        assertEquals(Next.Go, l.step())
    }

    @Test fun `turned off in the middle it stays raw, and what was made goes`() {
        val p = Phone(rec("a", 1), rec("b", 2)); val l = EnhanceLoop(p)
        l.step(); p.auto = false
        assertEquals(Next.End, l.step())
        assertEquals(listOf("open a", "a 1", "close", "drop a"), p.log)
        assertNull(l.progress); assertEquals(listOf("", ""), p.list.map { it.leave })
    }

    @Test fun `deleted while it is in hand`() {
        val p = Phone(rec("a", 1), rec("b", 2)); val l = EnhanceLoop(p)
        l.step(); p.list.removeAt(0)
        assertEquals(Next.End, l.all())
        assertEquals(listOf("open a", "a 1", "close", "drop a", "open b", "b 1", "b 2", "b 3", "close"), p.log)   // (nothing is left to drop)
    }

    @Test fun `it says how long, once it knows`() {
        val p = Phone(rec("a", 1), rec("b", 2)); val l = EnhanceLoop(p)
        assertNull(l.progress)
        l.step()
        assertEquals(Progress("a", 1, 3, 25, own = 10), l.progress)   // (5 s for a third of 30 s; 50 s of video are left, 20 of them its own)
    }

    @Test fun `it says which one it begins, before the first piece is made`() {
        val p = Phone(rec("a", 1), rec("b", 2)); val seen = ArrayList<Pair<Progress?, Int>>()
        p.done["b"] = 2   // (begun before the app was started anew)
        lateinit var l: EnhanceLoop
        l = EnhanceLoop(p) { assertTrue(p.log.last().startsWith("open")); seen += l.progress to l.queued }
        l.all()
        assertEquals(listOf(Progress("a", 0, 0, -1) to 2, Progress("b", 0, 0, -1) to 1), seen)
    }

    @Test fun `what was made before does not count as made now`() {
        val p = Phone(rec("a", 1)); p.done["a"] = 1; val l = EnhanceLoop(p)
        l.step()
        assertEquals(Progress("a", 2, 3, 5, own = 5), l.progress)   // (5 s for a third)
    }

    @Test fun `nor after a first piece that was stopped`() {
        val p = Phone(rec("a", 1)); p.done["a"] = 1; val l = EnhanceLoop(p)
        p.onPiece = { "stopped" }; l.step(); p.onPiece = { null }; l.step()
        assertEquals(Progress("a", 2, 3, 5, own = 5), l.progress)
    }

    @Test fun `one asked for goes first, and the other goes on where it was`() {
        val p = Phone(rec("a", 1), rec("b", 2)); val l = EnhanceLoop(p)
        l.step(); p.list[1] = p.list[1].copy(asked = 9)
        assertEquals(Next.End, l.all())
        assertEquals(listOf("open a", "a 1", "close", "open b", "b 1", "b 2", "b 3", "close", "open a", "a 2", "a 3", "close"), p.log)
    }

    @Test fun `one asked for that has to wait after an error stops nobody`() {
        val p = Phone(rec("a", 1), rec("b", 2).copy(asked = 9)).apply { due["b"] = 1000.0 }
        assertEquals(Next.Waits(Wait.LATER), EnhanceLoop(p).all())
        assertTrue(p.list[0].enhanced != null)
    }

    @Test fun `the one in hand is asked for and goes on, now on a low battery too`() {
        val p = Phone(rec("a", 1)); val l = EnhanceLoop(p)
        l.step(); p.world = p.world.copy(battery = 5); p.list[0] = p.list[0].copy(asked = 9)
        assertEquals(Next.End, l.all()); assertEquals(listOf("open a", "a 1", "a 2", "a 3", "close"), p.log)
    }

    @Test fun `stopped in the middle, what was made goes and the next one's turn comes`() {
        val p = Phone(rec("a", 1), rec("b", 2)); val l = EnhanceLoop(p)
        l.step(); p.list[0] = p.list[0].copy(leave = "stopped")
        assertEquals(Next.End, l.all()); assertEquals(listOf("open a", "a 1", "close", "drop a", "open b", "b 1", "b 2", "b 3", "close"), p.log)
    }

    @Test fun `stopped while it is looked over, it stays raw and that is no trouble`() {
        val p = Phone(rec("a", 1).copy(asked = 9)).apply { auto = false; check = Check.UNREADABLE; onFinish = { list[0] = list[0].copy(asked = 0, leave = "stopped") } }
        assertEquals(Next.End, EnhanceLoop(p).all())
        assertNull(p.list[0].enhanced); assertTrue(p.tries.isEmpty()); assertEquals("stopped", p.list[0].leave)
    }

    @Test fun `hot once, it waits until it is cool`() {
        val p = Phone(rec("a", 1)); val l = EnhanceLoop(p)
        p.world = p.world.copy(thermal = 2); assertEquals(Next.Waits(Wait.HOT), l.step())
        p.world = p.world.copy(thermal = 1); assertEquals(Next.Waits(Wait.HOT), l.step())
        p.world = p.world.copy(thermal = 0); assertEquals(Next.Go, l.step())
        p.world = p.world.copy(thermal = 1); assertEquals(Next.Go, l.step())
    }
}
