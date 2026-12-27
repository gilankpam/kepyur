package com.kepyur.app

import android.app.Presentation
import android.content.Context
import android.content.res.Configuration
import android.graphics.Color
import android.graphics.drawable.ColorDrawable
import android.hardware.display.DisplayManager
import android.hardware.display.VirtualDisplay
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.view.Gravity
import android.view.Surface
import android.view.View
import android.widget.FrameLayout
import kotlin.math.roundToInt

/**
 * Kepyur on the Quest: MainActivity's logic and views in an immersive scene (QuestXr). The picture is a
 * layer the radio draws into; static, the status card, the HUD and the glow around the picture, and the strip
 * (QuestBar), transparent, are a second layer over it, drawn by a Presentation on a VirtualDisplay whose surface is
 * that layer's. Its views take no input: the scene tells what the hands do to the strip (onXr*).
 */
class QuestActivity : MainActivity() {
    companion object {
        /** The running scene, for the menu window (main thread). */
        var live: QuestActivity? = null
    }

    private val main = Handler(Looper.getMainLooper())
    internal lateinit var basePanel: ChannelPanel   // the hidden one in the overlay; the window swaps in its own
    private var overlayRoot: FrameLayout? = null
    private var display: VirtualDisplay? = null
    private var presentation: Presentation? = null
    private var fps = -1

    private lateinit var backing: View   // black over the picture while the status card is up: no last frame around it
    private lateinit var bar: QuestBar
    private var zone = 0   // what a hand points at or holds (strip_hands.hpp's Zone)
    override val hudPos get() = sideHeld(zone) ?: super.hudPos   // (all around the picture is placed for it)
    override val hudFrom get() = if (sideHeld(zone) != null) super.hudPos else null
    override val hudHot get() = zone == ZONE_HUD
    override val plate get() = prefs.passthrough && QuestXr.passthroughAvailable()

    // The views are made at the overlay display's density: 1 dp is one of the HUD's units (HudLayout).
    override fun attachBaseContext(base: Context) {
        val c = Configuration(base.resources.configuration).apply { densityDpi = OVERLAY_DPI }
        super.attachBaseContext(base.createConfigurationContext(c))
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        live = this
        super.onCreate(savedInstanceState)
        basePanel = panel
        xrView()
        prefs.screenSpots.let { QuestXr.start(this, it.follow, it.at.toFloatArray()) }
    }

    override fun onDestroy() {
        Native.setSurface(null, false)   // before the layers go
        presentation?.dismiss(); presentation = null
        display?.release(); display = null
        QuestXr.stop()
        if (live === this) live = null
        super.onDestroy()
    }

    override fun makeVideo(): View = View(this)   // the picture is its own layer

    override fun showRoot(root: FrameLayout) {
        root.setBackgroundColor(Color.TRANSPARENT)
        overlayRoot = root   // shown once the scene gives its surface
        hud.place(SHEET_ON_OVERLAY)
        backing = View(this).apply { setBackgroundColor(Color.BLACK); visibility = View.GONE }
        val under = root.indexOfChild(card)
        root.addView(backing, under, FrameLayout.LayoutParams(0, 0, Gravity.CENTER))
        card.layoutParams = FrameLayout.LayoutParams(px(CARD_W), px(CARD_W * 3 / 4), Gravity.CENTER)
        bar = QuestBar(this)
        root.addView(bar, FrameLayout.LayoutParams(-1, -1))
        placePicture()
    }

    private fun px(units: Float) = (units * OVERLAY_W / SHEET_W).roundToInt()

    /** What lies on the picture or around it. */
    override fun placePicture() {
        val l = hudLayout(posOf(prefs.readoutPos), 0, false, prefs.wide)
        for (v in listOf(overlay, backing)) v.layoutParams = FrameLayout.LayoutParams(px(l.picture.w), px(l.picture.h), Gravity.CENTER)
        overlay.aspect = l.picture.w / l.picture.h
        card.scaleX = l.picture.h / (CARD_W * 3 / 4); card.scaleY = card.scaleX   // the picture's place, at 16:9 its middle; its words with it
        glow.place(SHEET_ON_OVERLAY, l.picture, GLOW_QUEST)
        strip()
    }

    private var stripY = 0f

    /** Beside the strip's record button, seen without the strip too. (With the menu open too.) */
    override fun showPill() { pill?.run {
        visibility = if (recPillShown(on, says, carded)) View.VISIBLE else View.GONE
        val left = px(REC_PILL_L); val top = px(stripY) - context.dpi(PILL_MIDDLE)
        val lp = layoutParams as FrameLayout.LayoutParams
        if (lp.marginStart != left || lp.topMargin != top) {
            lp.gravity = Gravity.TOP or Gravity.START; lp.marginStart = left; lp.marginEnd = 0; lp.topMargin = top; layoutParams = lp
        }
    } }

    private fun strip() {
        val v = lastHud?.first?.takeUnless { carded }
        val room = QuestXr.passthroughAvailable()
        val y = stripCentre(hudPos, v?.pill != null)
        stripY = y; showPill()
        val hud = if (v == null || !prefs.readout || panelShown) Box(0f, 0f, 0f, 0f)
            else hudLayout(posOf(prefs.readoutPos), v.antennas.size, plate, prefs.wide).readout
        val look = prefs.look
        val (b, c, s) = look
        QuestXr.setStrip(y, hud.l, hud.t, hud.r, hud.b, !carded, b, c, s, prefs.wide)
        bar.picture(!carded, look, prefs.wide)
        bar.record(dvr?.on == true)
        bar.set(y, prefs.screenSpots.follow, if (prefs.passthrough) prefs.passthroughPct else 0, room)
    }

    override fun showHud(v: VideoState, rs: RadioStatus) {
        super.showHud(v, rs)
        strip()
    }

    override fun cardUp(up: Boolean) {
        super.cardUp(up)
        backing.visibility = if (up) View.VISIBLE else View.GONE
        if (!up) {   // nothing to act on any more, in the window either
            lastCard = null
            if (QuestMenuActivity.shownPage == QuestMenuActivity.Page.CARD) QuestMenuActivity.close()
        }
        strip()
    }

    override fun layoutPanel() {}   // the picture never slides here

    override fun settingChanged(key: String) {
        super.settingChanged(key)
        if (key == "passthrough" || key == "passthrough_opacity") xrView()
        strip()
        drawHud()
    }

    override fun rendered(rs: RadioStatus) {
        val f = videoFps(rs)
        if (f != fps) { fps = f; QuestXr.followVideo(f) }
    }

    internal fun xrView() = QuestXr.setView(prefs.passthrough, prefs.passthroughPct / 100f)

    // ---- the menu window (QuestMenuActivity) in place of the phone's sheets

    internal var lastCard: CardSpec? = null
    private var inFront = false   // no window is opened while the scene is not in front

    // Back in front (the start, Home and back): the window that was wanted meanwhile.
    override fun onStart() {
        super.onStart()
        inFront = true
        if (panelShown) menu(QuestMenuActivity.Page.CHANNELS)
        else if (cardButtons()) menu(QuestMenuActivity.Page.CARD)
    }

    override fun onStop() {
        inFront = false
        QuestMenuActivity.close()   // no window left behind without the scene
        super.onStop()
    }

    private fun menu(p: QuestMenuActivity.Page) {
        if (inFront) QuestMenuActivity.open(this, p) else Native.log("quest: menu not opened, the scene is not in front")
    }

    override fun showPanel(show: Boolean) {
        panelShown = show
        if (!show) { if (panelMayClose(QuestMenuActivity.shownPage)) QuestMenuActivity.close() }
        // already on Channels (its Scan): the page stays as it is, not made again
        else if (QuestMenuActivity.shownPage != QuestMenuActivity.Page.CHANNELS && panelMayTake(QuestMenuActivity.shownPage))
            menu(QuestMenuActivity.Page.CHANNELS)
    }

    private fun cardButtons() = lastCard != null

    /** The window went (its ✕, Horizon's, a re-attach): closed on the start screen it stays closed until asked for.
     *  Closed in a scan session with no pick: back to the channel watched before, else idle (a pick has ended it). */
    internal fun menuClosed() {
        if (scanSession) leaveScan()
        panelShown = panelAfterMenuClosed(panelShown, panelHeld)
    }

    override fun openTune() { if (state == AppState.RUNNING) menu(QuestMenuActivity.Page.TUNE) }
    override fun openSettings() = menu(QuestMenuActivity.Page.SETTINGS)   // radio or not

    override fun closeTune() {
        super.closeTune()
        if (QuestMenuActivity.shownPage == QuestMenuActivity.Page.TUNE) QuestMenuActivity.page(QuestMenuActivity.Page.CHANNELS)
    }

    // A state change closes the phone's Settings; the window's stays open (it is left by its Back).
    override fun closeSettings() {}

    private var galleryFrom: QuestMenuActivity.Page? = null   // the page the recordings were opened from
    override val menusOpenRecordings get() = true
    override fun openGallery() { galleryFrom = QuestMenuActivity.shownPage; menu(QuestMenuActivity.Page.RECORDINGS) }
    override fun galleryBack() = QuestMenuActivity.page(pageAfterRecordings(galleryFrom, state == AppState.RUNNING))
    override fun askNext() {}   // the phone's questions: no notifications here, and no battery saver known to stop it
    override fun closeGallery() {}   // as Settings

    override fun settingsBack() {
        pageAfterSettings(state == AppState.RUNNING, cardButtons())?.let { QuestMenuActivity.page(it) } ?: QuestMenuActivity.close()
    }

    // The scene shows the card without its buttons and opens the window with them.
    override fun showCard(c: CardSpec) {
        card.show(c.icon, c.tone, c.title, c.body, c.detail, emptyList())
        lastCard = c
        menu(QuestMenuActivity.Page.CARD)
    }

    // ---- from the scene's thread (native/quest/quest_jni.cpp): Unit, as JNI looks them up with ()V

    fun onXrSurfaces(picture: Surface, overlay: Surface) {
        main.post {
            if (isDestroyed) return@post
            val vd = getSystemService(DisplayManager::class.java)
                .createVirtualDisplay("kepyur-overlay", OVERLAY_W, OVERLAY_H, OVERLAY_DPI, overlay, 0)
            display = vd
            presentation = Presentation(this, vd.display).apply {
                window?.setBackgroundDrawable(ColorDrawable(Color.TRANSPARENT))
                setContentView(overlayRoot!!)
                show()
            }
            Native.setSurface(picture, false)   // an XR layer: the CPU copy
            Native.setLayerStrips(true)         // of each strip as it comes (Settings' Low latency)
            strip()   // passthrough is known now
            Native.log("quest: scene up, overlay ${OVERLAY_W}x$OVERLAY_H at $OVERLAY_DPI dpi")
        }
    }

    fun onXrSpots(follow: Boolean, spots: FloatArray) {
        main.post { prefs.screenSpots = ScreenSpots(follow, spots.toList()); strip() }
    }
    fun onXrLook(which: Int, to: Int) { main.post { prefs.setLook(which, to); look(); strip() } }
    fun onXrRecord() { main.post { dvr?.tap(); showPill(); strip() } }
    fun onXrRatio(wide: Boolean) { main.post { prefs.wide = wide; placePicture(); drawHud() } }
    fun onXrStrip(shown: Boolean, zone: Int, sliders: Boolean) {
        main.post { this.zone = zone; bar.show(shown, zone, sliders); strip(); drawHud() }
    }
    fun onXrCarry(x: Float, y: Float) { main.post { hud.carry(x, y) } }
    fun onXrHud(side: Int) {   // before the zone goes back (quest_jni.cpp): the HUD does not flash at its old side
        main.post { prefs.readoutPos = Pos.values()[side].pref; settingChanged("readout_pos") }
    }
    fun onXrOpacity(pct: Int) {   // under the least there is: no room at all
        main.post {
            val on = pct >= PASSTHROUGH_MIN
            if (on) { prefs.passthroughPct = pct; settingChanged("passthrough_opacity") }
            if (on != prefs.passthrough) { prefs.passthrough = on; settingChanged("passthrough") }
        }
    }

    fun onXrMenu() {
        main.post {
            Native.log("quest: menu asked")
            menu(pageOnMenuAsk(state == AppState.RUNNING, cardButtons()))
        }
    }

    fun onXrEnded() {
        main.post { if (!isFinishing) finish() }
    }
}

private const val OVERLAY_W = 1920
private const val OVERLAY_H = 1440
private const val OVERLAY_DPI = 213
private val SHEET_ON_OVERLAY = Fit(OVERLAY_W / SHEET_W)

private const val CARD_W = 620f   // what the status card is laid out in (its words are 540 wide), then scaled to the picture
