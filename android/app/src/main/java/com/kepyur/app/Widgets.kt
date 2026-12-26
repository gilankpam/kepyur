package com.kepyur.app

import android.app.Dialog
import android.content.ActivityNotFoundException
import android.content.ClipData
import android.content.Context
import android.content.Intent
import android.graphics.Canvas
import android.graphics.Paint
import android.graphics.RectF
import android.graphics.drawable.ColorDrawable
import android.graphics.drawable.GradientDrawable
import android.net.Uri
import android.util.TypedValue
import android.text.TextUtils
import android.view.Gravity
import android.view.View
import android.view.ViewGroup
import android.view.Window
import android.view.accessibility.AccessibilityEvent
import android.view.accessibility.AccessibilityNodeInfo
import android.widget.Button
import android.widget.ImageButton
import android.widget.ImageView
import android.widget.LinearLayout
import android.widget.TextView

fun box(color: Int, radius: Float, ctx: Context, line: Int = 0, lineDp: Float = 1f) = GradientDrawable().apply {
    setColor(color); cornerRadius = ctx.dp(radius)
    if (line != 0) setStroke(ctx.dp(lineDp).toInt().coerceAtLeast(1), line)
}

private fun button(ctx: Context, text: String, icon: Int?, fill: Int, fg: Int, line: Int, onClick: () -> Unit) =
    Button(ctx).apply {
        this.text = text
        isAllCaps = false
        stateListAnimator = null
        typeface = Fonts.sans(ctx, 600)
        setTextSize(TypedValue.COMPLEX_UNIT_SP, 15f)
        setTextColor(fg)
        background = box(fill, 12f, ctx, line)
        minHeight = ctx.dpi(52f); minimumHeight = ctx.dpi(52f); minWidth = 0; minimumWidth = 0
        setPadding(ctx.dpi(20f), 0, ctx.dpi(20f), 0)
        if (icon != null) {
            val d = ctx.getDrawable(icon)!!.mutate().apply { setTint(fg); setBounds(0, 0, ctx.dpi(18f), ctx.dpi(18f)) }
            setCompoundDrawables(d, null, null, null)
            compoundDrawablePadding = ctx.dpi(8f)
        }
        setOnClickListener { onClick() }
    }

fun primaryButton(ctx: Context, text: String, icon: Int? = null, onClick: () -> Unit): Button =
    button(ctx, text, icon, K.TEXT, K.ON_LIGHT, K.TEXT, onClick)

fun secondaryButton(ctx: Context, text: String, icon: Int? = null, onClick: () -> Unit): Button =
    button(ctx, text, icon, K.RAISED, K.TEXT, K.BUTTON_LINE, onClick)

/** A button of the recordings' screens, 44 dp high; without words 44 x 44, and then [desc] says what it does. */
fun barButton(ctx: Context, text: String, icon: Int?, desc: String? = null, fg: Int = K.TEXT, line: Int = K.BUTTON_LINE, fill: Int = 0, onClick: () -> Unit): View {
    val pic = icon?.let { ctx.getDrawable(it)!!.mutate().apply { setTint(fg); setBounds(0, 0, ctx.dpi(20f), ctx.dpi(20f)) } }
    val v = if (text.isEmpty()) ImageButton(ctx).apply { setImageDrawable(pic); scaleType = ImageView.ScaleType.CENTER; setPadding(0, 0, 0, 0); minimumWidth = ctx.dpi(44f) }
        else Button(ctx).apply {
            this.text = text; isAllCaps = false; stateListAnimator = null; typeface = Fonts.sans(ctx, 500); textSize = 14f; setTextColor(fg)
            minWidth = 0; minimumWidth = 0; minHeight = 0; setPadding(ctx.dpi(14f), 0, ctx.dpi(14f), 0)
            setCompoundDrawables(pic, null, null, null); compoundDrawablePadding = ctx.dpi(8f)
        }
    return v.apply { background = box(fill, 10f, ctx, line); minimumHeight = ctx.dpi(44f); contentDescription = desc; setOnClickListener { onClick() } }
}
/** What does not fit ends in "…". */
fun TextView.cut() = apply { ellipsize = TextUtils.TruncateAt.END }
/** Greyed, or not. */
fun View.usable(yes: Boolean) { isEnabled = yes; alpha = if (yes) 1f else 0.4f }

fun chip(ctx: Context, text: String = "", fg: Int = K.TEXT) = label(ctx, text, 11f, 600, fg, mono = true).apply {
    gravity = Gravity.CENTER_VERTICAL; background = box(K.OVER_PICTURE, 6f, ctx); setPadding(ctx.dpi(8f), 0, ctx.dpi(8f), 0); minHeight = ctx.dpi(22f)
}
fun TextView.show(m: Mark, p: Progress?) {
    val t = badge(m, p)
    visibility = if (t.isEmpty()) View.GONE else View.VISIBLE
    if (text.toString() == t) return
    text = t
    setTextColor(when (m) { Mark.ENHANCED -> K.ACCENT; Mark.FAILED -> K.CAUTION; Mark.WAITING -> K.TEXT2; else -> K.TEXT })
    background = if (m == Mark.ENHANCED) box(K.ACCENT_GROUND, 6f, context, K.ACCENT_LINE) else box(K.OVER_PICTURE, 6f, context, if (m == Mark.FAILED) 0x66FFB547 else K.OVER_LINE)
}

/** How much is done, 0..1. */
class PartBar(ctx: Context) : View(ctx) {
    var part = 0f; set(v) { if (v != field) { field = v; invalidate() } }
    private val p = Paint(Paint.ANTI_ALIAS_FLAG)
    override fun onDraw(c: Canvas) {
        p.color = 0x2EFFFFFF; c.drawRect(0f, 0f, width.toFloat(), height.toFloat(), p)
        p.color = K.ACCENT; c.drawRect(0f, 0f, width * part, height.toFloat(), p)
    }
}

fun confirmDelete(ctx: Context, all: List<Recording>, onDelete: () -> Unit) {
    if (all.isEmpty()) return
    val d = Dialog(ctx)
    val body = LinearLayout(ctx).apply {
        orientation = LinearLayout.VERTICAL; background = box(K.RAISED, 16f, ctx, K.BUTTON_LINE)
        setPadding(ctx.dpi(22f), ctx.dpi(22f), ctx.dpi(22f), ctx.dpi(18f))
        addView(label(ctx, deleteTitle(all), 18f, 600, K.TEXT))
        addView(label(ctx, deleteText(all), 14f, 400, K.TEXT2).apply { maxLines = 6; setLineSpacing(0f, 1.2f) }, LinearLayout.LayoutParams(-1, -2).apply { topMargin = ctx.dpi(10f) })
        addView(LinearLayout(ctx).apply {
            gravity = Gravity.END
            addView(barButton(ctx, "Cancel", null) { d.dismiss() })
            addView(barButton(ctx, "Delete", R.drawable.ic_delete, fg = K.ON_CRITICAL, line = K.CRITICAL, fill = K.CRITICAL) { d.dismiss(); onDelete() }, LinearLayout.LayoutParams(-2, -2).apply { marginStart = ctx.dpi(8f) })
        }, LinearLayout.LayoutParams(-1, -2).apply { topMargin = ctx.dpi(18f) })
    }
    d.requestWindowFeature(Window.FEATURE_NO_TITLE)
    d.setContentView(body, ViewGroup.LayoutParams(ctx.dpi(400f), -2))
    d.window!!.setBackgroundDrawable(ColorDrawable(0))
    d.show()
    d.window!!.setLayout(ctx.dpi(400f), -2)
}

/** The enhanced video of each, else the original. */
fun shareVideos(ctx: Context, all: List<Recording>) {
    val uris = ArrayList(all.map { Uri.parse(versions(it).last().uri) })
    if (uris.isEmpty()) return
    val i = (if (uris.size == 1) Intent(Intent.ACTION_SEND).putExtra(Intent.EXTRA_STREAM, uris[0]) else Intent(Intent.ACTION_SEND_MULTIPLE).putParcelableArrayListExtra(Intent.EXTRA_STREAM, uris))
        .setType("video/mp4").addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
    i.clipData = ClipData.newRawUri("Kepyur", uris[0]).apply { for (u in uris.drop(1)) addItem(ClipData.Item(u)) }   // (the grant goes by this)
    try { ctx.startActivity(Intent.createChooser(i, null)) } catch (e: ActivityNotFoundException) { Native.log("recording: nothing to share to") }
}

/** The way out of a sheet, at the left of its bar. */
fun backButton(ctx: Context, text: String, onBack: () -> Unit) = TextView(ctx).apply {
    this.text = text; typeface = Fonts.sans(ctx, 500); textSize = 14f; setTextColor(K.TEXT2)
    gravity = Gravity.CENTER_VERTICAL; isClickable = true; isFocusable = true
    setCompoundDrawablesWithIntrinsicBounds(ctx.getDrawable(R.drawable.ic_back)!!.mutate().apply { setTint(K.TEXT2) }, null, null, null)
    setPadding(ctx.dpi(6f), 0, ctx.dpi(12f), 0)
    setOnClickListener { onBack() }
}

/** Radio-group semantics: the group says so, each segment is a radio button that is checked or not. */
class Segmented(ctx: Context, options: List<String>, selected: Int, private val height: Float,
                private val onSelect: (Int) -> Unit) : LinearLayout(ctx) {
    private val segs = ArrayList<TextView>()
    var selected = selected
        set(v) { field = v; paint() }

    init {
        orientation = HORIZONTAL
        background = box(K.RAISED, 10f, ctx, K.LINE)
        val pad = ctx.dpi(3f)
        setPadding(pad, pad, pad, pad)
        options.forEachIndexed { i, o ->
            val t = object : TextView(ctx) {
                override fun onInitializeAccessibilityNodeInfo(info: AccessibilityNodeInfo) {
                    super.onInitializeAccessibilityNodeInfo(info)
                    info.className = "android.widget.RadioButton"
                    info.isCheckable = true; info.isChecked = i == this@Segmented.selected
                }
            }.apply {
                text = o; gravity = Gravity.CENTER
                typeface = Fonts.sans(ctx, 600)
                setTextSize(TypedValue.COMPLEX_UNIT_SP, 13f)
                isClickable = true; isFocusable = true
                setOnClickListener { this@Segmented.selected = i; onSelect(i) }
            }
            segs.add(t)
            addView(t, LayoutParams(0, ctx.dpi(height.coerceAtLeast(48f)), 1f).apply { if (i > 0) leftMargin = pad })
        }
        paint()
    }

    override fun getAccessibilityClassName(): CharSequence = "android.widget.RadioGroup"

    private fun paint() {
        segs.forEachIndexed { i, t ->
            val on = i == selected
            t.background = box(if (on) K.TEXT else 0, 7f, context)
            t.setTextColor(if (on) K.ON_LIGHT else K.TEXT2)
            t.sendAccessibilityEvent(AccessibilityEvent.TYPE_VIEW_SELECTED)
        }
    }
}

/** 60x48 target around a 52x30 track, announced as a switch. */
class Toggle(ctx: Context, private val label: String, private val onChange: (Boolean) -> Unit) : View(ctx) {
    var checked = false
        set(v) { field = v; invalidate() }
    private val p = Paint(Paint.ANTI_ALIAS_FLAG)

    init {
        isClickable = true; isFocusable = true
        contentDescription = label
        setOnClickListener { checked = !checked; onChange(checked) }
    }

    override fun onMeasure(w: Int, h: Int) = setMeasuredDimension(context.dpi(60f), context.dpi(48f))

    override fun onDraw(c: Canvas) {
        val tw = context.dp(52f); val th = context.dp(30f)
        val l = (width - tw) / 2; val t = (height - th) / 2
        val r = RectF(l, t, l + tw, t + th)
        p.style = Paint.Style.FILL; p.color = if (checked) K.ACCENT else K.RAISED
        c.drawRoundRect(r, th / 2, th / 2, p)
        if (!checked) {
            p.style = Paint.Style.STROKE; p.strokeWidth = context.dp(1f); p.color = K.BUTTON_LINE
            r.inset(p.strokeWidth / 2, p.strokeWidth / 2)
            c.drawRoundRect(r, th / 2, th / 2, p)
        }
        val kr = context.dp(12f); val pad = context.dp(3f)
        p.style = Paint.Style.FILL; p.color = if (checked) K.ON_ACCENT else K.TEXT3
        c.drawCircle(if (checked) l + tw - pad - kr else l + pad + kr, height / 2f, kr, p)
    }

    override fun getAccessibilityClassName(): CharSequence = "android.widget.Switch"

    override fun onInitializeAccessibilityNodeInfo(info: AccessibilityNodeInfo) {
        super.onInitializeAccessibilityNodeInfo(info)
        info.isCheckable = true; info.isChecked = checked
    }
}

class SignalBars(ctx: Context) : View(ctx) {
    var level = 0
        set(v) { field = v.coerceIn(0, 4); contentDescription = words[field] + ", $field of 4 bars"; invalidate() }
    private val p = Paint(Paint.ANTI_ALIAS_FLAG)
    private val hs = floatArrayOf(8f, 12f, 16f, 20f)
    private val words = listOf("No signal", "Weak signal", "Fair signal", "Good signal", "Strong signal")

    init { importantForAccessibility = IMPORTANT_FOR_ACCESSIBILITY_YES; contentDescription = words[0] + ", 0 of 4 bars" }

    override fun onMeasure(w: Int, h: Int) = setMeasuredDimension(context.dpi(5f * 4 + 3f * 3), context.dpi(20f))

    override fun onDraw(c: Canvas) {
        val on = if (level >= 3) K.TEXT else if (level == 2) K.CAUTION else K.CRITICAL
        for (i in 0..3) {
            p.color = if (i < level) on else K.BAR_OFF
            val l = context.dp(i * 8f)
            c.drawRoundRect(l, height - context.dp(hs[i]), l + context.dp(5f), height.toFloat(), context.dp(1.5f), context.dp(1.5f), p)
        }
    }
}

/** std: "NTSC" / "PAL", or "Analog" when not known. */
fun sourceBadge(ctx: Context, std: String): TextView = TextView(ctx).apply {
    text = std
    typeface = Fonts.mono(ctx, 600)
    setTextSize(TypedValue.COMPLEX_UNIT_SP, 11f)
    letterSpacing = 0.02f
    gravity = Gravity.CENTER
    setTextColor(K.TEXT)
    setPadding(ctx.dpi(5f), 0, ctx.dpi(5f), 0)
    minHeight = ctx.dpi(19f); minimumHeight = ctx.dpi(19f)
    background = box(0, 5f, ctx, K.BADGE_LINE, 1.5f)
}
