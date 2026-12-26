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
        var world = World(true, false, false, 80, false, 0, 50_000_000_000)
        val done = HashMap<String, Int>()   // pieces on the disk
        val log = ArrayList<String>()
        var hand: String? = null
        var onPiece: () -> String? = { null }   // what comes of a piece instead of its being made
        var whole = true; var opens = ""
        var clock = 0.0
        override fun seconds() = clock
        override fun world() = world
        override fun queue() = toEnhance(list) { true }
        override fun open(r: Recording): String { if (opens.isEmpty()) { assertNull(hand); hand = r.id; log += "open ${r.id}" }; return opens }
        override fun piece(): Piece {
            clock += 5
            val id = hand!!; val n = done[id] ?: 0
            onPiece()?.let { return if (it == "stopped") Piece("stopped", n, 3, 0.0, "") else Piece("failed", n, 3, 0.0, it) }
            done[id] = n + 1
            log += "$id ${n + 1}"
            return Piece(if (n + 1 == 3) "done" else "more", n + 1, 3, 30.0, "")
        }
        override fun close() { if (hand != null) log += "close"; hand = null }
        override fun finish(r: Recording, seconds: Double): Boolean {
            if (whole) set(r.copy(enhanced = Enhanced("e", "e", 1)))
            return whole
        }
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
        val p = Phone(rec("a", 1)).apply { whole = false }
        assertEquals(Next.End, EnhanceLoop(p).all())
        assertEquals("failed", p.list[0].leave)
    }

    @Test fun `one that does not open is tried again, then left`() {
        val p = Phone(rec("a", 1)).apply { opens = "no decoder" }; val l = EnhanceLoop(p)
        assertEquals(Next.Go, l.step()); assertEquals("", p.list[0].leave)
        assertEquals(Next.Go, l.step()); assertEquals("", p.list[0].leave)
        assertEquals(Next.Go, l.step()); assertEquals("failed", p.list[0].leave)
        assertEquals(Next.End, l.step())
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
        l.step(); p.world = p.world.copy(auto = false)
        assertEquals(Next.End, l.step())
        assertEquals(listOf("open a", "a 1", "close", "drop a", "drop b"), p.log)
        assertNull(l.progress); assertEquals(listOf("", ""), p.list.map { it.leave })
    }

    @Test fun `deleted while it is in hand`() {
        val p = Phone(rec("a", 1), rec("b", 2)); val l = EnhanceLoop(p)
        l.step(); p.list.removeAt(0)
        assertEquals(Next.End, l.all())
        assertEquals(listOf("open a", "a 1", "close", "open b", "b 1", "b 2", "b 3", "close"), p.log)
    }

    @Test fun `it says how long, once it knows`() {
        val p = Phone(rec("a", 1), rec("b", 2)); val l = EnhanceLoop(p)
        assertNull(l.progress)
        l.step()
        assertEquals(Progress("a", 1, 3, 25), l.progress)   // (5 s for a third of 30 s; 50 s of video are left)
    }

    @Test fun `hot once, it waits until it is cool`() {
        val p = Phone(rec("a", 1)); val l = EnhanceLoop(p)
        p.world = p.world.copy(thermal = 2); assertEquals(Next.Waits(Wait.HOT), l.step())
        p.world = p.world.copy(thermal = 1); assertEquals(Next.Waits(Wait.HOT), l.step())
        p.world = p.world.copy(thermal = 0); assertEquals(Next.Go, l.step())
        p.world = p.world.copy(thermal = 1); assertEquals(Next.Go, l.step())
    }
}
