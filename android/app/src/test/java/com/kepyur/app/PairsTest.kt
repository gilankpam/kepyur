package com.kepyur.app

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.fail
import org.junit.Test

class PairsTest {
    @Test fun `only pictures of the same time are shown together`() {
        assertEquals(PairStep.SHOW, pairStep(40_000, 40_000))
        assertEquals(PairStep.DROP_A, pairStep(20_000, 40_000)); assertEquals(PairStep.DROP_B, pairStep(40_000, 20_000))
        for ((a, b) in listOf(null to 40_000L, 40_000L to null, null to null)) assertEquals(PairStep.WAIT, pairStep(a, b))
    }

    @Test fun `it ends with the first that ends`() {
        assertEquals(PairStep.END, pairStep(NO_MORE, 40_000)); assertEquals(PairStep.END, pairStep(40_000, NO_MORE))
        assertEquals(PairStep.END, pairStep(NO_MORE, null))
    }

    @Test fun `after a seek what lies before it is left out, on both sides`() {
        assertEquals(PairStep.DROP_A, pairStep(20_000, 60_000, from = 60_000)); assertEquals(PairStep.DROP_B, pairStep(60_000, 20_000, from = 60_000))
        assertEquals(PairStep.DROP_A, pairStep(20_000, 20_000, from = 60_000)); assertEquals(PairStep.SHOW, pairStep(60_000, 60_000, from = 60_000))
    }

    @Test fun `two videos with key pictures at other places and one missing picture`() {
        val a = ArrayDeque(listOf(0L, 20, 40, 60, 80, NO_MORE)); val b = ArrayDeque(listOf(20L, 40, 80, NO_MORE)); val seen = ArrayList<Long>()
        while (true) when (pairStep(a.first(), b.first())) {
            PairStep.SHOW -> { seen += a.removeFirst(); b.removeFirst() }
            PairStep.DROP_A -> a.removeFirst()
            PairStep.DROP_B -> b.removeFirst()
            PairStep.END -> break
            PairStep.WAIT -> fail()
        }
        assertEquals(listOf(20L, 40L, 80L), seen)
    }

    @Test fun `the clock keeps its place over a pause and another speed`() {
        val c = PlayClock(); c.start(1_000_000, 0); assertEquals(1_500_000, c.at(500_000_000))
        c.speed(0.25f, 500_000_000); assertEquals(1_750_000, c.at(1_500_000_000))
        c.stop(1_500_000_000); assertEquals(1_750_000, c.at(9_000_000_000)); assertFalse(c.runs)
        c.speed(1f, 9_000_000_000); assertFalse(c.runs); assertEquals(1_750_000, c.at(9_500_000_000))
    }

    @Test fun `a late pair is left out, but never so many that the picture stands still`() {
        val p = Pace()
        assertEquals(Due.EARLY, p.of(40_000, 39_000)); assertEquals(Due.NOW, p.of(40_000, 40_000)); assertEquals(Due.NOW, p.of(40_000, 60_000))
        assertEquals(List(10) { Due.LATE } + Due.NOW, List(11) { p.of(40_000L + it, 900_000) })
        assertEquals(10, p.leftOut); assertEquals(3, p.shown)
    }

    @Test fun `a place in ms leads back to the same picture`() {   // (an exact seek takes the last picture not after it)
        for (n in 0..4000L) for (us in listOf(n * 1_001_000_000 / 60_000, n * 20_000)) {
            assertEquals(us, listOf(us - 16_683, us, us + 16_683).last { it <= placeUs((us / 1000).toInt()) })
        }
    }

    @Test fun `a decoder that has given nothing yet is not flushed, it would lose what its start told it`() {
        assertEquals(Anew.NOTHING, anew(fed = false, gave = false)); assertEquals(Anew.START, anew(fed = true, gave = false))
        assertEquals(Anew.FLUSH, anew(fed = true, gave = true)); assertEquals(Anew.NOTHING, anew(fed = false, gave = true))
    }
}
