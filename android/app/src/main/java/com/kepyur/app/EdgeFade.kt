package com.kepyur.app

import android.animation.ValueAnimator
import android.os.SystemClock
import android.view.View
import kotlin.math.PI
import kotlin.math.sin

/** How the picture's warning comes and goes, for the view that draws it ([host], redrawn as it changes): in at once,
 *  held 2 s after its cause is gone, then faded. A warning pulses until it is gone, "picture back" does not. */
class EdgeFade(private val host: View, private val animated: () -> Boolean = ValueAnimator::areAnimatorsEnabled) {
    var tone = Tone.NONE          // what is drawn; stays through the 2 s hold and the fade
        private set
    private var alpha = 0f
    private var clearing = false
    private var target = 0f
    private var anim: ValueAnimator? = null
    private val hold = Runnable { fadeTo(0f, 600) }
    private val again = Runnable { host.invalidate() }
    private var pulse = false

    private fun fadeTo(to: Float, ms: Long) {
        anim?.cancel(); target = to
        if (dur(ms) == 0L) return reach(to)
        anim = ValueAnimator.ofFloat(alpha, to).apply {
            duration = dur(ms)
            addUpdateListener { reach(it.animatedValue as Float) }
            start()
        }
    }

    private fun reach(a: Float) {
        alpha = a
        if (alpha == 0f && target == 0f) { tone = Tone.NONE; clearing = false }
        host.invalidate()
    }

    fun show(t: Tone, pulse: Boolean) {
        if (t != Tone.NONE) {
            this.pulse = pulse
            host.removeCallbacks(hold); clearing = false
            tone = t
            if (target != 1f) fadeTo(1f, 150)
        } else if (tone != Tone.NONE && !clearing) {
            clearing = true
            if (tone == Tone.ACCENT) hold.run() else host.postDelayed(hold, 2000)   // "picture back" is 1.5 s already
        }
        host.invalidate()
    }

    /** No pulse when the user turned animations off. */
    private val pulsing get() = pulse && animated()

    /** The end of the host's onDraw. A pulse draws again in 40 ms: ~25 fps, a 1 Hz pulse needs no more, and it is a
     *  full-screen redraw. One redraw waits at a time: each draw for another reason would else start its own chain. */
    fun drawn() {
        host.removeCallbacks(again)
        if (pulsing) host.postDelayed(again, 40)
    }

    /** Gone at once, with no hold or fade. */
    fun clear() {
        stop()
        target = 0f
        reach(0f)
    }

    /** 0-1, with the pulse in it: 60-100 % at 1 Hz. */
    fun strength(): Float =
        alpha * if (pulsing) 0.8f + 0.2f * sin((SystemClock.uptimeMillis() % 1000) / 1000f * 2 * PI.toFloat()) else 1f

    /** The host left its window. */
    fun stop() { anim?.cancel(); host.removeCallbacks(hold); host.removeCallbacks(again) }
}
