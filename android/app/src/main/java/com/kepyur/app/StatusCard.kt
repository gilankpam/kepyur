package com.kepyur.app

import android.content.Context
import android.graphics.Canvas
import android.graphics.Paint
import android.util.TypedValue
import android.view.Gravity
import android.view.View
import android.widget.Button
import android.widget.FrameLayout
import android.widget.ImageView
import android.widget.LinearLayout
import android.widget.TextView

/** What the user has to act on (an error, USB 2): a 64 dp disc, title, words, detail, buttons. */
class StatusCard(ctx: Context) : FrameLayout(ctx) {
    // a tone-coloured outline
    private class Disc(ctx: Context) : View(ctx) {
        var color = K.TEXT
            set(v) { field = v; invalidate() }
        private val p = Paint(Paint.ANTI_ALIAS_FLAG).apply { style = Paint.Style.STROKE; strokeWidth = ctx.dp(1.5f) }

        override fun onDraw(c: Canvas) {
            p.color = color
            val h = p.strokeWidth / 2
            c.drawOval(h, h, width - h, height - h, p)
        }
    }

    private val disc = Disc(ctx)
    private val glyph = ImageView(ctx)
    private val title = TextView(ctx)
    private val body = TextView(ctx)
    private val detail = TextView(ctx)
    private val row = LinearLayout(ctx)

    init {
        setBackgroundColor(K.CARD_GROUND)
        isClickable = true   // eats touches so the video underneath is not poked
        addView(TextView(ctx).apply {
            text = "Kepyur"; typeface = Fonts.sans(ctx, 600); setTextSize(TypedValue.COMPLEX_UNIT_SP, 14f)
            setTextColor(K.TEXT3); letterSpacing = 0.02f
        }, LayoutParams(-2, -2, Gravity.TOP or Gravity.START).apply { leftMargin = ctx.dpi(20f); topMargin = ctx.dpi(16f) })

        val col = LinearLayout(ctx).apply { orientation = LinearLayout.VERTICAL; gravity = Gravity.CENTER_HORIZONTAL }
        val icon = FrameLayout(ctx).apply {
            addView(disc, LayoutParams(-1, -1))
            addView(glyph, LayoutParams(ctx.dpi(28f), ctx.dpi(28f), Gravity.CENTER))
            importantForAccessibility = IMPORTANT_FOR_ACCESSIBILITY_NO
        }
        col.addView(icon, LinearLayout.LayoutParams(ctx.dpi(64f), ctx.dpi(64f)))
        title.apply { typeface = Fonts.sans(ctx, 600); setTextSize(TypedValue.COMPLEX_UNIT_SP, 22f); setTextColor(K.TEXT); gravity = Gravity.CENTER }
        col.addView(title, LinearLayout.LayoutParams(-1, -2).apply { topMargin = ctx.dpi(16f) })
        body.apply {
            typeface = Fonts.sans(ctx, 400); setTextSize(TypedValue.COMPLEX_UNIT_SP, 15f); setTextColor(K.TEXT2)
            gravity = Gravity.CENTER; setLineSpacing(0f, 1.2f)
        }
        col.addView(body, LinearLayout.LayoutParams(-1, -2).apply { topMargin = ctx.dpi(12f) })
        detail.apply {
            typeface = Fonts.mono(ctx, 400); setTextSize(TypedValue.COMPLEX_UNIT_SP, 12f); setTextColor(K.TEXT3)
            gravity = Gravity.CENTER; setTextIsSelectable(false)
        }
        col.addView(detail, LinearLayout.LayoutParams(-1, -2).apply { topMargin = ctx.dpi(12f) })
        row.orientation = LinearLayout.HORIZONTAL
        col.addView(row, LinearLayout.LayoutParams(-2, -2).apply { topMargin = ctx.dpi(20f) })
        addView(col, LayoutParams(ctx.dpi(540f), -2, Gravity.CENTER))
    }

    fun show(icon: Int, tone: Tone, title: String, body: String, detail: String?, buttons: List<Button>) {
        val c = toneColor(tone)
        disc.color = c
        glyph.setImageResource(icon); glyph.setColorFilter(c)
        this.title.text = title
        this.body.text = body
        this.detail.text = detail ?: ""
        this.detail.visibility = if (detail.isNullOrEmpty()) GONE else VISIBLE
        row.removeAllViews()
        buttons.forEachIndexed { i, b ->
            row.addView(b, LinearLayout.LayoutParams(-2, context.dpi(52f)).apply { if (i > 0) leftMargin = context.dpi(10f) })
        }
        row.visibility = if (buttons.isEmpty()) GONE else VISIBLE
    }
}
