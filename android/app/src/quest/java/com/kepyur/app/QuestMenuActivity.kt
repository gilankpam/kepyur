package com.kepyur.app

import android.app.Activity
import android.content.Intent
import android.os.Bundle
import android.os.SystemClock
import android.view.View
import android.widget.FrameLayout
import android.widget.LinearLayout

/**
 * The Quest's menu: a 2D window Horizon shows over the running scene and works with its own pointer
 * (ray and pinch, scrolling, moving, resizing). It holds the phone's own panels, one page at a time, made
 * by the running QuestActivity and swapped into its `panel` + `spectrum` / `tune` / `settings`, so MainActivity's logic
 * renders into them. From kestrel-quest's SettingsActivity: it is opened and closed by QuestActivity, and
 * finishes itself when it is not wanted (closed while starting, or brought back by Horizon without the scene).
 * Everything static here is touched on the main thread only.
 */
class QuestMenuActivity : Activity() {
    enum class Page { CHANNELS, TUNE, SETTINGS, CARD, RECORDINGS }

    companion object {
        private var wanted: Page? = null
        private var startingUntil = 0L   // uptime ms: a start is on its way (Horizon takes ~250 ms)
        private var shown: QuestMenuActivity? = null
        private val live get() = shown?.takeUnless { it.isFinishing }

        val shownPage: Page? get() = live?.page

        /** Shows [p], starting the window if it is not up. Never closes it. */
        fun open(from: QuestActivity, p: Page) {
            wanted = p
            live?.let { it.show(p); return }
            if (SystemClock.uptimeMillis() < startingUntil) return
            startingUntil = SystemClock.uptimeMillis() + 2000
            from.startActivity(Intent(from, QuestMenuActivity::class.java).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK))
        }

        /** Also while it is still starting: it finishes itself when it arrives. */
        fun close() {
            wanted = null
            shown?.finish()
        }

        /** Switches page if the window is up. */
        fun page(p: Page) { live?.let { wanted = p; it.show(p) } }
    }

    private lateinit var frame: FrameLayout
    private var page: Page? = null
    private var view: View? = null

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        startingUntil = 0
        val p = wanted
        if (p == null || QuestActivity.live == null) {
            Native.log("quest: menu not wanted")
            finish()
            return
        }
        shown = this
        frame = FrameLayout(this).apply { setBackgroundColor(K.SURFACE) }
        setContentView(frame)
        show(p)
    }

    override fun onStart() { super.onStart(); QuestXr.setMenuOpen(true) }
    override fun onStop() {
        if (shown === this) QuestXr.setMenuOpen(false)   // not when a newer window has taken over
        // Out of sight (another app over it) the recordings go: the live picture rests while they are there. Now, onDestroy can come late.
        if (page == Page.RECORDINGS) { QuestActivity.live?.let(::leave); finish() }
        super.onStop()
    }

    override fun onDestroy() {
        // Also if a newer window has taken over: a gallery left behind would keep the picture at rest. (Not seen: Horizon destroys the old one first.)
        QuestActivity.live?.let(::leave)
        if (shown === this) {
            shown = null
            if (SystemClock.uptimeMillis() >= startingUntil) wanted = null   // else it is the next window's, on its way
            QuestActivity.live?.menuClosed()
        }
        super.onDestroy()
    }

    @Deprecated("Deprecated in Java")
    override fun onBackPressed() {
        val q = QuestActivity.live
        when {
            q?.recordingsBack() == true -> {}
            q != null && page == Page.RECORDINGS -> q.galleryBack()
            else -> @Suppress("DEPRECATION") super.onBackPressed()
        }
    }

    private fun show(p: Page) {
        val q = QuestActivity.live ?: return finish()
        leave(q)
        page = p
        val v: View = when (p) {
            Page.CHANNELS -> LinearLayout(this).also { l ->   // the phone's scan screen: the spectrum beside the list
                l.addView(q.newSpectrum(this).also { q.spectrum = it }, LinearLayout.LayoutParams(0, -1, 1f))
                l.addView(q.newPanel(this).also { q.panel = it }, LinearLayout.LayoutParams(dpi(326f), -1))
            }
            Page.TUNE -> q.newTune(this).also { q.tune = it }
            Page.SETTINGS -> q.newSettings(this, quest = true)
                .also { q.settings = it; it.refresh(q.state == AppState.RUNNING, null) }
            Page.RECORDINGS -> q.newGallery(this, q.dvr ?: return finish())
            Page.CARD -> StatusCard(this).also { c ->
                // and Settings, which the Quest needs with no radio (the link status, Copy log)
                val settings = secondaryButton(this, "Settings", R.drawable.ic_gear) { wanted = Page.SETTINGS; show(Page.SETTINGS) }
                q.lastCard?.let { c.show(it.icon, it.tone, it.title, it.body, it.detail, it.buttons.map { b -> b(this) } + settings) }
            }
        }
        frame.removeAllViews()
        frame.addView(v, FrameLayout.LayoutParams(-1, -1))
        view = v
    }

    // What this window lent the scene goes back.
    private fun leave(q: QuestActivity) {
        val v = view ?: return
        if (q.panel.parent === v) q.panel = q.basePanel
        if (q.spectrum.parent === v) q.spectrum = q.baseSpectrum
        if (q.tune === v) q.tune = null
        if (q.settings === v) q.settings = null
        if (q.gallery === v) q.dropGallery()   // (and the player over it: the video chip is free)
        view = null
    }
}
