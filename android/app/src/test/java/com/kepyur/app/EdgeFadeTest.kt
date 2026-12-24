package com.kepyur.app

import android.view.View
import org.junit.Assert.assertEquals
import org.junit.Test

class EdgeFadeTest {
    // a view that only keeps what is posted to it (android.jar's View does nothing in unit tests)
    private class Host : View(null) {
        val posted = mutableListOf<Runnable>()
        override fun postDelayed(r: Runnable, ms: Long): Boolean { posted.add(r); return true }
        override fun removeCallbacks(r: Runnable): Boolean { posted.removeAll { it === r }; return true }
    }
    private val host = Host()
    // (the system's animations are off in unit tests: every fade is instant)
    private val fade = EdgeFade(host, animated = { true })

    @Test fun a_pulse_waits_for_one_redraw_however_often_it_is_drawn() {
        fade.show(Tone.CRITICAL, true)
        repeat(5) { fade.drawn() }
        assertEquals(1, host.posted.size)
    }

    @Test fun a_weak_picture_pulses_until_it_has_faded() {   // it comes and goes: no steady light in between
        fade.show(Tone.CAUTION, true); fade.drawn()
        assertEquals(1, host.posted.size)
        fade.show(Tone.NONE, false); host.posted.clear(); fade.drawn()
        assertEquals(1, host.posted.size)
    }

    @Test fun a_steady_light_is_not_redrawn() {
        fade.show(Tone.ACCENT, false); fade.drawn()
        assertEquals(0, host.posted.size)
    }

    @Test fun a_warning_is_held_after_its_cause_is_gone() {
        fade.show(Tone.CRITICAL, true); fade.show(Tone.NONE, false)
        assertEquals(Tone.CRITICAL, fade.tone); assertEquals(0.8f, fade.strength(), 0.21f)   // 0.6-1: it pulses still
    }

    @Test fun cleared_it_is_gone_at_once() {
        fade.show(Tone.CRITICAL, true); fade.drawn(); fade.clear()
        assertEquals(Tone.NONE, fade.tone); assertEquals(0f, fade.strength(), 0f); assertEquals(0, host.posted.size)
    }

    @Test fun it_comes_back_after_being_cleared() {
        fade.show(Tone.CRITICAL, true); fade.clear(); fade.show(Tone.CAUTION, false)
        assertEquals(Tone.CAUTION, fade.tone); assertEquals(1f, fade.strength(), 0f)
    }
}
