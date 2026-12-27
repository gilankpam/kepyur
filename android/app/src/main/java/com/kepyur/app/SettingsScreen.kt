package com.kepyur.app

import android.content.Context
import android.util.TypedValue
import android.view.Gravity
import android.view.View
import android.widget.ImageView
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.TextView

/** Full-screen sheet: Video, Link status, DVR (where it records: [free], the storage's bytes), About (the Stats are in its developer tools). Changes apply and save at once; [onChanged] gets the pref's key. */
class SettingsScreen(ctx: Context, private val prefs: Prefs, version: String, private val adapter: () -> String,
                     private val onChanged: (key: String) -> Unit, private val onUsbTest: () -> Unit,
                     private val onCopyLog: () -> Unit,
                     onBack: () -> Unit, quest: Boolean, private val statsOn: Boolean, private val onStats: (Boolean) -> Unit,
                     private val free: (() -> Long)? = null, private val onRecordings: (() -> Unit)? = null,
                     private val rateInUse: () -> Double = { 0.0 }) : LinearLayout(ctx) {
    private val d = { v: Float -> ctx.dpi(v) }
    private val adapterText = label(ctx, adapter(), 13f, 400, K.TEXT2)
    private val ready = LinearLayout(ctx).apply {
        gravity = Gravity.CENTER_VERTICAL; visibility = View.GONE
        addView(ImageView(ctx).apply { setImageDrawable(ctx.getDrawable(R.drawable.ic_check)!!.mutate().apply { setTint(K.ACCENT) }) }, LayoutParams(d(18f), d(18f)))
        addView(label(ctx, "Ready", 14f, 600, K.ACCENT), LayoutParams(-2, -2).apply { marginStart = d(6f) })
    }
    private val testText = label(ctx, "", 12f, 400, K.TEXT2, mono = true).apply { visibility = View.GONE; maxLines = 3 }
    private val rateText = label(ctx, "", 13f, 600, K.TEXT2).apply { visibility = View.GONE }  // Auto's rate now
    private val runTest = secondaryButton(ctx, "Run test") { onUsbTest() }
    private val scroll = ScrollView(ctx)
    private val nav = ArrayList<LinearLayout>()
    private val sections = ArrayList<View>()

    init {
        orientation = VERTICAL
        background = box(K.SURFACE, 0f, ctx)
        isClickable = true   // taps must not reach the video underneath
        val bar = LinearLayout(ctx).apply { gravity = Gravity.CENTER_VERTICAL; setPadding(d(8f), 0, d(16f), 0) }
        bar.addView(TextView(ctx).apply {
            text = "Back"; typeface = Fonts.sans(ctx, 500); textSize = 14f; setTextColor(K.TEXT2)
            gravity = Gravity.CENTER_VERTICAL; isClickable = true; isFocusable = true
            setCompoundDrawablesWithIntrinsicBounds(ctx.getDrawable(R.drawable.ic_back)!!.mutate().apply { setTint(K.TEXT2) }, null, null, null)
            setPadding(d(6f), 0, d(12f), 0)
            setOnClickListener { onBack() }
        }, LayoutParams(-2, d(48f)))
        bar.addView(label(ctx, "Settings", 18f, 600, K.TEXT), LayoutParams(-2, -2).apply { marginStart = d(12f) })
        addView(bar, LayoutParams(-1, d(60f)))
        addView(View(ctx).apply { setBackgroundColor(K.LINE) }, LayoutParams(-1, 1))

        val body = LinearLayout(ctx)
        val navCol = LinearLayout(ctx).apply { orientation = VERTICAL; setPadding(0, d(8f), 0, 0) }
        listOfNotNull("Video", "Link status", if (free != null) "DVR" else null, "About").forEachIndexed { i, t -> navCol.addView(navItem(i, t), LayoutParams(-1, d(48f))) }
        body.addView(navCol, LayoutParams(d(188f), -1))
        body.addView(View(ctx).apply { setBackgroundColor(K.LINE) }, LayoutParams(1, -1))
        body.addView(scroll, LayoutParams(0, -1, 1f))
        addView(body, LayoutParams(-1, 0, 1f))

        sections.add(video(quest)); sections.add(linkStatus(quest)); if (free != null) sections.add(dvr(quest, free)); sections.add(about(version))
        show(0)
    }

    private fun navItem(i: Int, t: String) = LinearLayout(context).apply {
        isClickable = true; isFocusable = true
        gravity = Gravity.CENTER_VERTICAL
        contentDescription = t
        addView(View(context), LayoutParams(d(3f), -1))
        addView(label(context, t, 15f, 500, K.TEXT2), LayoutParams(-2, -2).apply { marginStart = d(12f) })
        setOnClickListener { show(i) }
        nav.add(this)
    }

    private fun show(i: Int) {
        nav.forEachIndexed { n, v ->
            val on = n == i
            v.setBackgroundColor(if (on) 0xFF1A222A.toInt() else 0)
            v.getChildAt(0).setBackgroundColor(if (on) K.ACCENT else 0)
            (v.getChildAt(1) as TextView).apply { setTextColor(if (on) K.TEXT else K.TEXT2); typeface = Fonts.sans(context, if (on) 600 else 500) }
            v.isSelected = on
        }
        scroll.removeAllViews()
        scroll.addView(sections[i])
        scroll.scrollTo(0, 0)
    }

    /** Called with each status: the adapter line, the Ready mark, and the USB test's progress (null when none runs). */
    fun refresh(isReady: Boolean, test: String?) {
        if (adapterText.text != adapter()) adapterText.text = adapter()
        ready.visibility = if (isReady) View.VISIBLE else View.GONE
        testText.visibility = if (test != null) View.VISIBLE else View.GONE
        if (test != null && testText.text != test) testText.text = test
        runTest.isEnabled = isReady && test == null   // (it needs the radio)
        runTest.alpha = if (runTest.isEnabled) 1f else 0.5f
        val rate = analogRateLabel(prefs.analogRate, rateInUse())
        rateText.visibility = if (rate.isEmpty()) View.GONE else View.VISIBLE
        if (rateText.text != rate) rateText.text = rate
    }

    private fun page(title: String, sub: String?): LinearLayout = LinearLayout(context).apply {
        orientation = VERTICAL
        setPadding(d(24f), d(12f), d(24f), d(16f))
        addView(label(context, title, 20f, 600, K.TEXT))
        if (sub != null) addView(label(context, sub, 13f, 400, K.TEXT3).apply { maxLines = 2 }, LayoutParams(-2, -2).apply { topMargin = d(3f) })
    }

    private fun tag(text: String, icon: Int) = LinearLayout(context).apply {
        gravity = Gravity.CENTER_VERTICAL
        background = box(0, 6f, context, K.CAUTION)
        setPadding(d(7f), 0, d(7f), 0)
        addView(ImageView(context).apply { setImageDrawable(context.getDrawable(icon)!!.mutate().apply { setTint(K.CAUTION) }) }, LayoutParams(d(12f), d(12f)))
        addView(label(context, text, 11f, 600, K.CAUTION, mono = true), LayoutParams(-2, -2).apply { marginStart = d(4f) })
    }

    /** Title (+ tag), explanation, and a control on the right. [below] goes under the explanation. */
    private fun row(title: String, tagView: View?, desc: String, control: View?, below: View? = null) = LinearLayout(context).apply {
        gravity = Gravity.CENTER_VERTICAL
        setPadding(0, d(12f), 0, d(12f))
        val col = LinearLayout(context).apply {
            orientation = VERTICAL
            val head = LinearLayout(context).apply { gravity = Gravity.CENTER_VERTICAL }
            head.addView(label(context, title, 16f, 600, K.TEXT))
            if (tagView != null) head.addView(tagView, LayoutParams(-2, d(22f)).apply { marginStart = d(8f) })
            addView(head)
            addView(desc.let { if (it.isEmpty()) View(context) else TextView(context).apply {
                text = it; typeface = Fonts.sans(context, 400); setTextSize(TypedValue.COMPLEX_UNIT_SP, 13f); setTextColor(K.TEXT2)
                setLineSpacing(0f, 1.2f); setPadding(0, d(5f), 0, 0) } })
            if (below != null) addView(below, LayoutParams(-2, -2).apply { topMargin = d(4f) })
        }
        addView(col, LayoutParams(0, -2, 1f))
        if (control != null) addView(control, LayoutParams(-2, -2).apply { marginStart = d(16f) })
    }

    private fun line() = View(context).apply { setBackgroundColor(K.ROW_LINE) }
    private fun LinearLayout.rowLine(r: View) { addView(r, LayoutParams(-1, -2)); addView(line(), LayoutParams(-1, 1)) }

    private fun toggle(label: String, on: Boolean, key: String, set: (Boolean) -> Unit) =
        Toggle(context, label) { set(it); onChanged(key) }.also { it.checked = on }

    private fun video(quest: Boolean) = page("Video", "Settings that cost CPU or add latency say so.").apply {
        val cpu = { tag("More CPU", R.drawable.ic_chip) }
        // (the Quest: what it gains through the headset's compositor is not measured)
        val strips = toggle("Low latency", prefs.strips, "strips") { prefs.strips = it }
        val stripsRow = row("Low latency", cpu(), "Each part of the picture goes to the screen as soon as it is received, without waiting for the rest of the frame: " +
            (if (quest) "less delay." else "about 9 ms less delay.") + " A seam can show across fast motion. Uses more CPU. Unavailable while Stabilize is on.", strips)
        val syncStrips = {
            strips.checked = lowLatencyShown(prefs.strips, prefs.stabilize)
            strips.isEnabled = !prefs.stabilize; stripsRow.alpha = if (prefs.stabilize) 0.5f else 1f
        }
        syncStrips()
        rowLine(stripsRow)
        rowLine(row("Stabilize", cpu(), "Steadies a shaking picture from a wing or ground vehicle. The picture is zoomed in slightly. Turns Low latency off while on, and uses more CPU.",
            toggle("Stabilize", prefs.stabilize, "stabilize") { prefs.stabilize = it; syncStrips() }))
        rowLine(row("Weak signal boost", cpu(), "Keeps more of the picture on a weak signal: follows the signal under the noise, holds lines torn by interference, and smooths colour noise. At the very edge of range, and at 10 MS/s, the picture goes soft and without colour instead of to snow. Uses more CPU on a weak signal.",
            toggle("Weak signal boost", prefs.ridge, "ridge") { prefs.ridge = it }))
        val modes = listOf("combine", "best")
        val seg = Segmented(context, listOf("Combine", "Best"), modes.indexOf(prefs.diversity).coerceAtLeast(0), 42f) {
            prefs.diversity = modes[it]; onChanged("diversity")
        }
        rowLine(row("Diversity", cpu(), "Combine adds both antennas (A and B) together: the steadiest picture through fades, more CPU. Best receives on the better one alone: less CPU.", null)
            .apply { addView(seg, LayoutParams(d(200f), -2).apply { marginStart = d(16f) }) })
        val rates = listOf("10", "20", "40", "auto")
        val rateSeg = Segmented(context, listOf("10", "20", "40", "Auto"), rates.indexOf(prefs.analogRate), 42f) {
            prefs.analogRate = rates[it]; onChanged("analog_rate")
        }
        rowLine(row("Analog rate", cpu(), "Analog only. How much the adapter sends over USB, MS/s. 10 halves 20's load; 40 doubles it and keeps the adapter's blind spot out of the picture, with more CPU. Auto starts at 40 and steps down while the link drops data, until the adapter is plugged in again.",
            null, rateText).apply { addView(rateSeg, LayoutParams(d(240f), -2).apply { marginStart = d(16f) }) })
        addView(label(context, "If the readout shows dropped frames, turn these off first.", 13f, 400, K.TEXT3).apply { maxLines = 2 },
            LayoutParams(-2, -2).apply { topMargin = d(12f) })
    }

    private fun linkStatus(quest: Boolean) = page("Link status", "Channel · frequency, signal A and B, FPS and latency.").apply {
        rowLine(row("Show on video", null, if (quest) "Shown beside the picture at all times. To move it, point at it, pinch and drag." else "Shown on the video view at all times. To move it, drag it to another side of the picture.",
            toggle("Show link status on video", prefs.readout, "readout") { prefs.readout = it }))
    }

    private fun dvr(quest: Boolean, free: () -> Long) = page("DVR", "Records the picture you see. $REC_WHERE").apply {
        val room = TextView(context).apply {
            text = qualityText(prefs.dvrMbit, free(), prefs.autoEnhance); typeface = Fonts.sans(context, 400); textSize = 13f; setTextColor(K.TEXT2); setLineSpacing(0f, 1.2f)
        }
        val seg = Segmented(context, DVR_MBIT.map { "$it" }, DVR_MBIT.indexOf(prefs.dvrMbit), 42f) {
            prefs.dvrMbit = DVR_MBIT[it]; room.text = qualityText(prefs.dvrMbit, free(), prefs.autoEnhance); onChanged("dvr_mbit")
        }
        rowLine(row("Recording quality", null, "", null, room).apply { addView(seg, LayoutParams(d(200f), -2).apply { marginStart = d(16f) }) })
        if (!quest) rowLine(row("Auto enhance", null, "Makes a second, cleaner video of each recording: repairs new and older ones by itself while you are not watching.",
            toggle("Auto enhance", prefs.autoEnhance, "auto_enhance") { prefs.autoEnhance = it; room.text = qualityText(prefs.dvrMbit, free(), it) }))
        val original = Segmented(context, listOf("Delete when enhanced", "Always keep"), if (prefs.keepOriginal) 1 else 0, 42f) {
            prefs.keepOriginal = it == 1; onChanged("keep_original")
        }
        rowLine(row("Original", null, "Applies to recordings enhanced from now on. A deleted original can't be brought back.", null)
            .apply { addView(original, LayoutParams(d(300f), -2).apply { marginStart = d(16f) }) })
        onRecordings?.let { open -> rowLine(row("Recordings", null, "Play, enhance, compare and delete them.", secondaryButton(context, "Open") { open() })) }
    }

    private fun about(version: String) = page("About", null).apply {
        rowLine(row("Kepyur", null, "Version", label(context, version, 15f, 600, K.TEXT2, mono = true)))
        rowLine(row("Adapter", null, "", ready, adapterText))
        rowLine(row("Report a problem", null, "Copies the app's log. Paste it into your report.", secondaryButton(context, "Copy log") { onCopyLog() }))
        val devBody = LinearLayout(context).apply {
            orientation = VERTICAL; visibility = View.GONE
            background = box(0, 10f, context, K.BUTTON_LINE)
            setPadding(d(14f), 0, d(14f), 0)
            addView(row("USB test", tag("Stops video", R.drawable.ic_warning), "Measures adapter throughput for bug reports. For developers.",
                runTest.apply { minHeight = d(48f); minimumHeight = d(48f); setTextSize(TypedValue.COMPLEX_UNIT_SP, 14f) }, testText), LayoutParams(-1, -2))
            addView(row("Stats", null, "Radio and decoder figures beside the picture. Not saved.",
                Toggle(context, "Stats", onStats).also { it.checked = statsOn }), LayoutParams(-1, -2))
        }
        val chevron = ImageView(context).apply { setImageDrawable(context.getDrawable(R.drawable.ic_back)!!.mutate().apply { setTint(K.TEXT2) }); rotation = 180f }
        val dev = LinearLayout(context).apply {
            gravity = Gravity.CENTER_VERTICAL; isClickable = true; isFocusable = true
            contentDescription = "Developer tools, collapsed"
            addView(chevron, LayoutParams(d(18f), d(18f)))
            addView(label(context, "Developer tools", 14f, 600, K.TEXT2), LayoutParams(-2, -2).apply { marginStart = d(8f) })
            setOnClickListener {
                val open = devBody.visibility != View.VISIBLE
                devBody.visibility = if (open) View.VISIBLE else View.GONE
                chevron.rotation = if (open) -90f else 180f
                contentDescription = "Developer tools, " + if (open) "expanded" else "collapsed"
            }
        }
        addView(dev, LayoutParams(-1, d(52f)))
        addView(devBody, LayoutParams(-1, -2))
    }
}

/** Low latency's toggle: off while Stabilize is on (which turns strips off), the saved value otherwise */
internal fun lowLatencyShown(strips: Boolean, stabilize: Boolean) = strips && !stabilize
