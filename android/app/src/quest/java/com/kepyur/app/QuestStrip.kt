package com.kepyur.app

// The strip by the Quest's picture and what the hands point at, on HudLayout's sheet.

/** The side a hand holds the HUD over: strip_hands.hpp's Zone, from kHudLeft on. */
fun sideHeld(zone: Int): Pos? = Pos.values().getOrNull(zone - 8)
const val ZONE_HUD = 7   // a hand points at it
const val ZONE_PICTURE = 12   // the button that opens the sliders
const val ZONE_SLIDER = 13    // LOOK's first, pointed at
const val ZONE_RATIO = 19     // 4:3, pointed at; the next is 16:9

/** The slider a hand holds, LOOK's; null: none. */
fun sliderHeld(zone: Int): Int? = (zone - 16).takeIf { it in LOOK.indices }

/** The middle of a slider's row on the picture, by the side the strip ([strip]: its middle) is on; after LOOK's comes the
 *  ratio's. strip_hands.cpp (slider_y) finds what is pointed at by the same numbers. */
fun sliderY(strip: Float, i: Int): Float = (if (strip > SHEET_H / 2) 536f else 382f) + 54 * i

/** The middle of the strip (QuestBar): close under the picture, or over it when the readout is under; beyond the status
 *  pill while it shows on that side. */
fun stripCentre(pos: Pos, pill: Boolean): Float {
    val l = hudLayout(pos, 0, false)
    return if (pos == Pos.BOTTOM) if (pill) l.pillTop - 26 else l.picture.t - 34
        else if (pos == Pos.TOP && pill) l.pillTop + l.pillH + 26 else l.picture.b + 34
}

/** What the strip's opacity button says. */
fun roomLabel(pct: Int): String = if (pct > 0) "Room opacity $pct % · lowers performance" else "Room opacity: off"
