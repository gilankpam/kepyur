package com.kepyur.app

import android.content.Context
import android.util.TypedValue
import android.view.Gravity
import android.view.View
import android.widget.ImageView
import android.widget.LinearLayout
import android.widget.TextView

const val CONTROLS_W = 150f   // dp

/** Channels / HUD / Recordings (where there are any: [onRecordings]) / Settings / Picture, shown by a tap on the picture: fade in, stay 4 s (restarted by reveal), fade out;
 *  a second tap fades them out at once. */
class Controls(ctx: Context, private val onChannels: () -> Unit, private val onHud: () -> Unit,
               private val onRecordings: (() -> Unit)?, private val onSettings: () -> Unit, private val onPicture: () -> Unit, private val onShown: () -> Unit) : LinearLayout(ctx) {
    private val channel = TextView(ctx).apply {
        typeface = Fonts.mono(ctx, 600); setTextSize(TypedValue.COMPLEX_UNIT_DIP, 12f); setTextColor(K.TEXT); maxLines = 1
    }
    var up = false   // shown and not fading out; onShown: it changed
        private set(v) { if (v != field) { field = v; onShown() } }
    private val away = Runnable { up = false; animate().alpha(0f).setDuration(dur(300)).withEndAction { visibility = GONE }.start() }

    private lateinit var hudIcon: ImageView
    private val channels: View

    private fun tinted(icon: Int) = context.getDrawable(icon)!!.mutate().apply { setTint(K.TEXT) }

    private fun item(icon: Int, heightDp: Float, desc: String, click: () -> Unit, label: () -> View) = LinearLayout(context).apply {
        gravity = Gravity.CENTER_VERTICAL
        background = box(K.RAISED, 12f, context, K.BUTTON_LINE)
        setPadding(context.dpi(12f), 0, context.dpi(12f), 0)
        contentDescription = desc
        isClickable = true
        setOnClickListener { reveal(); click() }
        addView(ImageView(context).apply { setImageDrawable(tinted(icon)) },
            LayoutParams(context.dpi(20f), context.dpi(20f)).apply { marginEnd = context.dpi(8f) })
        addView(label())
    }.also { addView(it, LayoutParams(context.dpi(CONTROLS_W), context.dpi(heightDp)).apply { if (childCount > 0) topMargin = context.dpi(8f) }) }

    private fun word(t: String) = TextView(context).apply {
        text = t; typeface = Fonts.sans(context, 600); setTextSize(TypedValue.COMPLEX_UNIT_DIP, 15f); setTextColor(K.TEXT)
    }

    init {
        orientation = VERTICAL
        visibility = GONE; alpha = 0f
        channels = item(R.drawable.ic_grid, 60f, "Channels", onChannels) {
            LinearLayout(context).apply {
                orientation = VERTICAL
                addView(TextView(context).apply {
                    text = "Channels"; typeface = Fonts.sans(context, 500); setTextSize(TypedValue.COMPLEX_UNIT_DIP, 12f); setTextColor(K.TEXT3)
                })
                addView(channel)
            }
        }
        hudIcon = item(R.drawable.ic_eye, 52f, "HUD, on", onHud) { word("HUD") }.getChildAt(0) as ImageView
        if (onRecordings != null) item(R.drawable.ic_recordings, 52f, "Recordings", onRecordings) { word("Recordings") }
        item(R.drawable.ic_gear, 52f, "Settings", onSettings) { word("Settings") }
        item(R.drawable.ic_sliders, 52f, "Picture", onPicture) { word("Picture") }
    }

    /** The channels need the adapter; the rest does not. */
    fun setRadio(on: Boolean) { channels.isEnabled = on; channels.alpha = if (on) 1f else 0.5f }

    /** Eye when the HUD is showing, crossed out when not. */
    fun setHud(on: Boolean) {
        hudIcon.setImageDrawable(tinted(if (on) R.drawable.ic_eye else R.drawable.ic_eye_off))
        (hudIcon.parent as View).contentDescription = if (on) "HUD, on" else "HUD, off"
    }

    fun setChannel(name: String) { if (channel.text != name) channel.text = name }

    /** A tap on the picture: up if they are not, away at once if they are. */
    fun toggle() { if (up) { removeCallbacks(away); away.run() } else reveal() }

    fun reveal() {
        removeCallbacks(away)
        animate().cancel()
        up = true
        if (visibility != VISIBLE) { alpha = 0f; visibility = VISIBLE }
        animate().alpha(1f).setDuration(dur(150)).start()
        postDelayed(away, 4000)
    }

    /** Gone at once (the channel panel is opening). */
    fun hide() { removeCallbacks(away); animate().cancel(); up = false; alpha = 0f; visibility = GONE }
}
