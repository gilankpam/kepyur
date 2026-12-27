package com.kepyur.app

// The strip by the Quest's picture and what the hands point at, on HudLayout's sheet.

/** The side a hand holds the HUD over: strip_hands.hpp's Zone, from kHudLeft on. */
fun sideHeld(zone: Int): Pos? = Pos.values().getOrNull(zone - 8)
const val ZONE_HUD = 7   // a hand points at it
const val ZONE_PICTURE = 12   // the button that opens the sliders
const val ZONE_SLIDER = 13    // LOOK's first, pointed at
const val ZONE_RATIO = 19     // 4:3, pointed at; the next is 16:9

const val ZONE_RECORD = 29    // the record button

/** The slider a hand holds, LOOK's; null: none. */
fun sliderHeld(zone: Int): Int? = (zone - 16).takeIf { it in LOOK.indices }

/** A corner of the picture a hand points at, or holds to resize it: strip_hands.hpp's Zone, from kCorner on. */
data class Corner(val right: Boolean, val bottom: Boolean, val held: Boolean)
fun cornerAt(zone: Int): Corner? = (zone - 21).takeIf { it in 0..7 }?.let { Corner(it and 1 != 0, it and 2 != 0, it >= 4) }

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

/** The lower end of the record pill (RecordPill), over the picture's right end: above whatever can be there with the HUD at [pos], shown now
 *  or not, so that it does not jump. */
fun recPillBottom(pos: Pos, plate: Boolean): Float {
    val l = hudLayout(pos, 2, plate)
    return when (pos) { Pos.TOP -> l.readout.t; Pos.BOTTOM -> stripCentre(pos, true) - 20; else -> l.pillTop } - 8
}
/** Without a recording it is there only to say what became of one. */
fun recPillShown(on: Boolean, says: Boolean, carded: Boolean): Boolean = (on || says) && !carded

/** What the strip's record button says. */
fun recordLabel(on: Boolean): String = if (on) "Stop recording" else "Record"

/** What the strip's opacity button says. */
fun roomLabel(pct: Int): String = if (pct > 0) "Room opacity $pct % · lowers performance" else "Room opacity: off"
