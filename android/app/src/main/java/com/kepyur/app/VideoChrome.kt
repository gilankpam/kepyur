package com.kepyur.app

import android.content.Context
import android.graphics.drawable.GradientDrawable
import android.util.TypedValue
import android.view.Gravity
import android.view.View
import android.widget.FrameLayout
import android.widget.LinearLayout
import android.widget.TextView

/** Over the picture: the status pill (top centre) (KVideo). */
class VideoChrome(ctx: Context) : FrameLayout(ctx) {
    private val dot = View(ctx)
    private val title = TextView(ctx).apply { typeface = Fonts.sans(ctx, 600); setTextSize(TypedValue.COMPLEX_UNIT_DIP, 12f) }
    private val detail = TextView(ctx).apply {
        typeface = Fonts.mono(ctx, 500); setTextSize(TypedValue.COMPLEX_UNIT_DIP, 11f); setTextColor(K.TEXT2)
        maxLines = 1; ellipsize = android.text.TextUtils.TruncateAt.END
    }
    private val pill = LinearLayout(ctx).apply {
        orientation = LinearLayout.HORIZONTAL; gravity = Gravity.CENTER_VERTICAL
        background = box(0xD6040608.toInt(), 999f, ctx, K.LINE)   // Void at 84 %
        setPadding(ctx.dpi(11f), ctx.dpi(4f), ctx.dpi(11f), ctx.dpi(5f))
        visibility = GONE
        addView(dot, LinearLayout.LayoutParams(ctx.dpi(7f), ctx.dpi(7f)).apply { marginEnd = ctx.dpi(7f) })
        addView(title)
        addView(detail, LinearLayout.LayoutParams(-2, -2).apply { marginStart = ctx.dpi(7f) })
    }
    private var pillNow: Pill? = null

    init {
        dot.background = GradientDrawable().apply { shape = GradientDrawable.OVAL; setColor(K.TEXT) }
        addView(pill, LayoutParams(-2, -2, Gravity.TOP or Gravity.CENTER_HORIZONTAL).apply { topMargin = ctx.dpi(8f) })
    }

    // the pill's max width is 70 % of the picture
    override fun onMeasure(w: Int, h: Int) {
        detail.maxWidth = (MeasureSpec.getSize(w) * 0.7f).toInt() - context.dpi(60f)
        super.onMeasure(w, h)
    }

    // the readout's top line sits over the picture's top edge: the pill moves below it
    fun lineAbove(on: Boolean) {
        (pill.layoutParams as LayoutParams).topMargin = context.dpi(8f) + if (on) context.dpi(28f) else 0
        pill.requestLayout()
    }

    fun show(pill: Pill?) {
        if (pill != pillNow) {
            pillNow = pill
            this.pill.visibility = if (pill == null) GONE else VISIBLE
            if (pill != null) {
                title.text = pill.title; title.setTextColor(toneColor(pill.tone))
                (dot.background as GradientDrawable).setColor(toneColor(pill.tone))
                detail.text = pill.detail; detail.visibility = if (pill.detail.isEmpty()) GONE else VISIBLE
            }
        }
    }
}
