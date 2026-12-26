package com.kepyur.app

import android.content.Context
import android.graphics.SurfaceTexture
import android.media.MediaCodec
import android.media.MediaExtractor
import android.media.MediaFormat
import android.net.Uri
import android.opengl.EGL14
import android.opengl.EGLConfig
import android.opengl.EGLContext
import android.opengl.EGLDisplay
import android.opengl.EGLSurface
import android.opengl.GLES11Ext
import android.opengl.GLES20
import android.os.Handler
import android.os.HandlerThread
import android.os.Looper
import android.view.Surface
import android.view.SurfaceHolder
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.util.concurrent.CountDownLatch
import java.util.concurrent.atomic.AtomicReference

/** A recording's two videos on one surface: the original left of [line], the enhanced one right of it. Both are decoded here and
 *  drawn together, always the same picture of both (Pairs.kt). One thread does it all; a second only hears that pictures came. */
class PairVideo(ctx: Context, private val original: Uri, private val enhanced: Uri, startMs: Int, play: Boolean, private val on: VideoEvents) : Video {
    private val app = ctx.applicationContext
    private val dp = ctx.dp(1f)
    private val main = Handler(Looper.getMainLooper())
    private val thread = HandlerThread("compare").apply { start() }
    private val ears = HandlerThread("compare-pictures").apply { start() }
    private val work = Handler(thread.looper)

    @Volatile override var ready = false; private set
    @Volatile override var playing = play; private set
    @Volatile override var atMs = startMs; private set
    @Volatile private var speed = 1f
    @Volatile private var closed = false
    @Volatile var line = 0.5f; set(v) { field = v.coerceIn(0f, 1f); work.removeCallbacks(redraw); work.post(redraw) }
    @Volatile private var ended = false
    @Volatile private var wanted: Surface? = null   // null: nothing may be open (an open() may still be on its way)

    private class Seek(val us: Long, val exact: Boolean)
    private val seek = AtomicReference<Seek?>()   // (a newer one takes the place of one that waits)

    override fun play() { if (ended) seek(0, true); playing = true; wake() }
    override fun pause() { playing = false; wake() }
    override fun speed(x: Float) { speed = x; wake() }
    override fun seek(ms: Int, exact: Boolean) { atMs = ms; ended = false; seek.set(Seek(placeUs(ms), exact)); wake() }
    private fun wake() { work.removeCallbacks(step); work.post(step) }

    override fun show(on: SurfaceHolder?) {
        if (on == null) { wanted = null; playing = false; ready = false; now { shut() } }
        else { seek.compareAndSet(null, Seek(placeUs(atMs), true)); val s = on.surface; wanted = s; work.post { openBy = System.nanoTime() + 3_000_000_000; open(s) } }
    }

    override fun close() {
        closed = true; wanted = null; playing = false; ready = false
        now { shut(); Native.log("compare: ${pace.shown} pairs, ${pace.leftOut} left out, longest stall ${stallNs / 1_000_000} ms") }
        thread.quitSafely(); ears.quitSafely()
    }

    private fun now(f: () -> Unit) { val done = CountDownLatch(1); work.postAtFrontOfQueue { try { f() } finally { done.countDown() } }; done.await() }
    private fun say(f: () -> Unit) { main.post { if (!closed) f() } }

    // ------------------------------------------------------------------------------------------ the thread's own
    private var gl: Gl? = null
    private var a: Lane? = null; private var b: Lane? = null
    private var openBy = 0L                 // so long it is tried: the enhancer lets the video chip go only after its piece has stopped
    private var from = 0L                   // earlier pictures are not wanted
    private var fresh = true                // the next pair is shown whatever the clock says
    private var shownUs = -1L; private var shownNs = 0L
    private var lastUs = 0L                 // the original's last picture
    private var heardNs = 0L                // when a decoder last gave a picture
    private var applied = 1f
    private var stallNs = 0L
    private val clock = PlayClock(); private val pace = Pace()

    private fun open(s: Surface) {
        shut()
        if (wanted !== s) return
        try {
            val g = Gl(s, dp); gl = g
            a = Lane(original, g.textures[0]); lastUs = a!!.last()
            b = Lane(enhanced, g.textures[1])
            shownUs = -1; heardNs = System.nanoTime()
            step.run()
        } catch (e: Exception) {
            shut()
            if (System.nanoTime() < openBy) work.postDelayed({ open(s) }, OPENING, 200) else fail("$e")
        }
    }

    private fun shut() {
        work.removeCallbacksAndMessages(OPENING); work.removeCallbacks(step); work.removeCallbacks(redraw)
        clock.stop(System.nanoTime())
        a?.close(); b?.close(); a = null; b = null
        gl?.close(); gl = null
    }

    private fun fail(why: String) { shut(); ready = false; say { on.failed(why) } }

    private val redraw = Runnable { if (shownUs >= 0) gl?.draw(line) }

    private val step: Runnable = object : Runnable {
        override fun run() {
            val a = a ?: return; val b = b ?: return
            try { val wait = once(a, b); if (wait >= 0) { work.removeCallbacks(this); work.postDelayed(this, wait) } }
            catch (e: Exception) { fail("$e") }
        }
    }

    /** One thing. In how many ms the next; -1: when something is asked for. */
    private fun once(a: Lane, b: Lane): Long {
        var now = System.nanoTime()
        seek.getAndSet(null)?.let { s ->
            from = a.seek(s.us.coerceIn(0, lastUs), s.exact); b.seek(from, false)
            fresh = true; heardNs = now
        }
        if (speed != applied) { applied = speed; clock.speed(applied, now) }
        if (!fresh) {
            if (playing && !clock.runs) { clock.start(shownUs, now); shownNs = now }
            if (!playing) { clock.stop(now); return -1 }
        }
        a.feed(); b.feed()
        when (pairStep(a.head(), b.head(), from)) {
            PairStep.WAIT -> {
                if (a.got or b.got) heardNs = now
                if (now - heardNs > 3_000_000_000) throw IllegalStateException("a decoder gives no pictures")   // (as source_ndk.cpp)
                return 0
            }
            PairStep.DROP_A -> { a.drop(); return 0 }
            PairStep.DROP_B -> { b.drop(); return 0 }
            PairStep.END -> {
                if (fresh) throw IllegalStateException("no two pictures of the same time")
                clock.stop(now); playing = false; ended = true; say(on.ended)
                return -1
            }
            PairStep.SHOW -> {}
        }
        heardNs = now
        val us = a.head()!!
        if (!fresh) when (pace.of(us, clock.at(now))) {
            Due.EARLY -> return ((us - clock.at(now)) / 1000 / applied).toLong().coerceAtLeast(1)
            Due.LATE -> { a.drop(); b.drop(); return 0 }
            Due.NOW -> {}
        }
        a.show(); b.show(); a.take(); b.take()
        gl!!.draw(line)
        now = System.nanoTime()
        if (!fresh) stallNs = maxOf(stallNs, now - shownNs - ((us - shownUs) * 1000 / applied).toLong())
        if (fresh || clock.at(now) - us > 100_000) { clock.stop(now); if (playing) clock.start(us, now) }   // (too slow: it goes on from here)
        shownUs = us; shownNs = now
        if (seek.get() == null) atMs = (us / 1000).toInt()
        if (fresh) { fresh = false; if (!ready) { ready = true; say(on.ready) } }
        return 0
    }

    /** One video: its decoder draws into a texture. */
    private inner class Lane(uri: Uri, texture: Int) {
        private val from = MediaExtractor()
        private var codec: MediaCodec? = null
        private val to = SurfaceTexture(texture)
        private val surface = Surface(to)
        private val info = MediaCodec.BufferInfo()
        private val came = Object(); private var pictures = 0
        private var index = -1; private var us = 0L
        private var fed = false; private var over = false   // the file's end is in, and out
        private var some = false; private var gave = false  // see anew()
        private val format: MediaFormat
        var got = false; private set

        init {
            try {
                from.setDataSource(app, uri, null)
                val track = (0 until from.trackCount).first { from.getTrackFormat(it).getString(MediaFormat.KEY_MIME)!!.startsWith("video/") }
                from.selectTrack(track)
                format = from.getTrackFormat(track)
                to.setOnFrameAvailableListener({ synchronized(came) { pictures++; came.notifyAll() } }, Handler(ears.looper))
                codec = MediaCodec.createDecoderByType(format.getString(MediaFormat.KEY_MIME)!!)   // (kept first: close() has to give it back if it does not start)
                start()
            } catch (e: Exception) { close(); throw e }
        }

        private fun start() = codec!!.let { it.configure(format, surface, null, 0); it.start() }

        fun close() {
            codec?.let { c -> runCatching { c.stop() }; c.release() }; codec = null
            from.release(); surface.release(); to.release()
        }

        /** The time of its last picture. */
        fun last(): Long {
            from.seekTo(Long.MAX_VALUE / 2, MediaExtractor.SEEK_TO_PREVIOUS_SYNC)
            return walk(Long.MAX_VALUE)
        }
        private fun walk(until: Long): Long {   // (no pictures out of order in ours)
            var t = 0L
            while (from.sampleTime in 0..until) { t = from.sampleTime; if (!from.advance()) break }
            return t
        }

        /** To the key picture before [at]. The time of the first picture wanted: that one, or the last not after [at]. */
        fun seek(at: Long, exact: Boolean): Long {
            from.seekTo(at, MediaExtractor.SEEK_TO_PREVIOUS_SYNC)
            val key = from.sampleTime.coerceAtLeast(0)
            val first = if (exact) walk(at).also { from.seekTo(key, MediaExtractor.SEEK_TO_PREVIOUS_SYNC) } else key
            when (anew(some, gave)) { Anew.NOTHING -> {}; Anew.FLUSH -> codec!!.flush(); Anew.START -> { codec!!.stop(); start() } }
            index = -1; fed = false; over = false; some = false
            return first
        }

        fun feed() {
            val c = codec!!
            while (!fed) {
                val i = c.dequeueInputBuffer(0)
                if (i < 0) return
                some = true
                val n = from.readSampleData(c.getInputBuffer(i)!!, 0)
                if (n < 0) { c.queueInputBuffer(i, 0, 0, 0, MediaCodec.BUFFER_FLAG_END_OF_STREAM); fed = true }
                else { c.queueInputBuffer(i, 0, n, from.sampleTime, 0); from.advance() }
            }
        }

        /** The next decoded picture's time, after a short wait. */
        fun head(): Long? {
            got = false
            if (index >= 0) return us
            if (over) return NO_MORE
            val i = codec!!.dequeueOutputBuffer(info, 3000)
            if (i == MediaCodec.INFO_OUTPUT_FORMAT_CHANGED) gave = true
            if (i < 0) return null
            got = true; gave = true
            if (info.flags and MediaCodec.BUFFER_FLAG_END_OF_STREAM != 0) over = true
            if (info.size == 0) { codec!!.releaseOutputBuffer(i, false); return if (over) NO_MORE else null }
            index = i; us = info.presentationTimeUs
            return us
        }

        fun drop() { codec!!.releaseOutputBuffer(index, false); index = -1 }
        fun show() { synchronized(came) { pictures = 0 }; codec!!.releaseOutputBuffer(index, true); index = -1 }
        fun take() {
            val until = System.nanoTime() + 500_000_000
            synchronized(came) {
                while (pictures == 0) {
                    val left = (until - System.nanoTime()) / 1_000_000
                    if (left <= 0) throw IllegalStateException("a picture did not come")
                    came.wait(left)
                }
            }
            to.updateTexImage(); to.getTransformMatrix(gl!!.turns[if (this === a) 0 else 1])
        }
    }

    private companion object { val OPENING = Any() }
}

/** The drawing: two textures of decoders, cut at a line. */
private class Gl(s: Surface, private val dp: Float) {
    val textures = IntArray(2)
    val turns = Array(2) { FloatArray(16) }
    private val display: EGLDisplay = EGL14.eglGetDisplay(EGL14.EGL_DEFAULT_DISPLAY)
    private var context: EGLContext = EGL14.EGL_NO_CONTEXT
    private var surface: EGLSurface = EGL14.EGL_NO_SURFACE
    private var program = 0

    init {
        try {
            val v = IntArray(2); EGL14.eglInitialize(display, v, 0, v, 1)
            val found = arrayOfNulls<EGLConfig>(1); val n = IntArray(1)
            EGL14.eglChooseConfig(display, intArrayOf(EGL14.EGL_RENDERABLE_TYPE, EGL14.EGL_OPENGL_ES2_BIT, EGL14.EGL_SURFACE_TYPE, EGL14.EGL_WINDOW_BIT,
                EGL14.EGL_RED_SIZE, 8, EGL14.EGL_GREEN_SIZE, 8, EGL14.EGL_BLUE_SIZE, 8, EGL14.EGL_NONE), 0, found, 0, 1, n, 0)
            context = EGL14.eglCreateContext(display, found[0], EGL14.EGL_NO_CONTEXT, intArrayOf(EGL14.EGL_CONTEXT_CLIENT_VERSION, 2, EGL14.EGL_NONE), 0)
            surface = EGL14.eglCreateWindowSurface(display, found[0], s, intArrayOf(EGL14.EGL_NONE), 0)
            check(EGL14.eglMakeCurrent(display, surface, surface, context)) { "no place to draw: ${EGL14.eglGetError()}" }
            program = GLES20.glCreateProgram()
            for ((kind, text) in listOf(GLES20.GL_VERTEX_SHADER to VERTEX, GLES20.GL_FRAGMENT_SHADER to FRAGMENT)) {
                val o = GLES20.glCreateShader(kind); GLES20.glShaderSource(o, text); GLES20.glCompileShader(o); GLES20.glAttachShader(program, o)
            }
            GLES20.glBindAttribLocation(program, 0, "at"); GLES20.glLinkProgram(program)
            val ok = IntArray(1); GLES20.glGetProgramiv(program, GLES20.GL_LINK_STATUS, ok, 0)
            check(ok[0] == 1) { "no shader: ${GLES20.glGetProgramInfoLog(program)}" }
            GLES20.glUseProgram(program)
            GLES20.glGenTextures(2, textures, 0)
            for (t in textures) {
                GLES20.glBindTexture(GLES11Ext.GL_TEXTURE_EXTERNAL_OES, t)
                for (p in listOf(GLES20.GL_TEXTURE_MIN_FILTER, GLES20.GL_TEXTURE_MAG_FILTER)) GLES20.glTexParameteri(GLES11Ext.GL_TEXTURE_EXTERNAL_OES, p, GLES20.GL_LINEAR)
                for (p in listOf(GLES20.GL_TEXTURE_WRAP_S, GLES20.GL_TEXTURE_WRAP_T)) GLES20.glTexParameteri(GLES11Ext.GL_TEXTURE_EXTERNAL_OES, p, GLES20.GL_CLAMP_TO_EDGE)
            }
            GLES20.glEnableVertexAttribArray(0)
            GLES20.glVertexAttribPointer(0, 2, GLES20.GL_FLOAT, false, 0, CORNERS)
            GLES20.glEnable(GLES20.GL_SCISSOR_TEST)
        } catch (e: Exception) { close(); throw e }
    }

    fun draw(line: Float) {
        val size = IntArray(2)
        EGL14.eglQuerySurface(display, surface, EGL14.EGL_WIDTH, size, 0); EGL14.eglQuerySurface(display, surface, EGL14.EGL_HEIGHT, size, 1)
        val (w, h) = size; val x = (line * w).toInt()
        GLES20.glViewport(0, 0, w, h)
        for (i in 0..1) {
            GLES20.glScissor(if (i == 0) 0 else x, 0, if (i == 0) x else w - x, h)
            GLES20.glBindTexture(GLES11Ext.GL_TEXTURE_EXTERNAL_OES, textures[i])
            GLES20.glUniformMatrix4fv(GLES20.glGetUniformLocation(program, "turn"), 1, false, turns[i], 0)
            GLES20.glDrawArrays(GLES20.GL_TRIANGLE_STRIP, 0, 4)
        }
        if (x in 1 until w) {   // (drawn here and not as a view: so it moves in the same frame as the pictures)
            val half = dp.toInt().coerceAtLeast(1)
            band(x - half - 1, 2 * half + 2, h, 0f); band(x - half, 2 * half, h, 1f)
        }
        EGL14.eglSwapBuffers(display, surface)
    }
    private fun band(x: Int, w: Int, h: Int, grey: Float) {
        GLES20.glScissor(x.coerceAtLeast(0), 0, w, h); GLES20.glClearColor(grey, grey, grey, 1f); GLES20.glClear(GLES20.GL_COLOR_BUFFER_BIT)
    }

    fun close() {
        EGL14.eglMakeCurrent(display, EGL14.EGL_NO_SURFACE, EGL14.EGL_NO_SURFACE, EGL14.EGL_NO_CONTEXT)
        if (surface != EGL14.EGL_NO_SURFACE) EGL14.eglDestroySurface(display, surface)
        if (context != EGL14.EGL_NO_CONTEXT) EGL14.eglDestroyContext(display, context)
        EGL14.eglReleaseThread()
    }

    private companion object {
        const val VERTEX = "attribute vec2 at; uniform mat4 turn; varying vec2 v; void main() { gl_Position = vec4(at * 2.0 - 1.0, 0, 1); v = (turn * vec4(at, 0, 1)).xy; }"
        const val FRAGMENT = "#extension GL_OES_EGL_image_external : require\nprecision mediump float; uniform samplerExternalOES picture; varying vec2 v; void main() { gl_FragColor = texture2D(picture, v); }"
        val CORNERS = ByteBuffer.allocateDirect(32).order(ByteOrder.nativeOrder()).asFloatBuffer().apply { put(floatArrayOf(0f, 0f, 1f, 0f, 0f, 1f, 1f, 1f)); position(0) }!!
    }
}
