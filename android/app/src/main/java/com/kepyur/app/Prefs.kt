package com.kepyur.app

import android.content.Context

/** Diversity as stored (anything unknown: combine), or before it was ever stored what v0.0.1's switch
 *  ("antennas2") meant: on = combine, off (then antenna A alone) = best. */
fun diversityFrom(stored: String?, antennas2: Boolean?): String = when {
    stored == "best" || (stored == null && antennas2 == false) -> "best"
    else -> "combine"
}

/** The analog rate as stored ("10" | "20" | "40" | "auto"; anything unknown: 20), or before it was ever stored what
 *  the "Analog at 40 MS/s" switch ("rate40") meant: on = Auto (40, down by itself when the link cannot keep up, as the
 *  switch did), off = 20. */
fun analogRateFrom(stored: String?, rate40: Boolean?): String = when {
    stored == "10" || stored == "20" || stored == "40" || stored == "auto" -> stored
    stored == null && rate40 == true -> "auto"
    else -> "20"
}

/** The radio's watch rate (Native.setWatchRate) for an analog rate: rate_sel 3 / 2 / 1, Auto -1. */
fun rateSel(analogRate: String): Int = when (analogRate) { "10" -> 3; "40" -> 1; "auto" -> -1; else -> 2 }

/** Under the setting in Auto: the rate it is at now ("" when not Auto or not watching). */
fun analogRateLabel(analogRate: String, inUseMsps: Double): String =
    if (analogRate == "auto" && inUseMsps > 0) "Auto (%.0f MS/s)".format(java.util.Locale.US, inUseMsps) else ""

val DVR_MBIT = listOf(5, 8, 16)

class Prefs(ctx: Context) {
    private val p = ctx.getSharedPreferences("settings", Context.MODE_PRIVATE)

    /** Low latency: the picture in strips as it is decoded, where the phone draws straight to the screen */
    var strips: Boolean
        get() = p.getBoolean("strips", true)
        set(v) = p.edit().putBoolean("strips", v).apply()
    /** Stabilize: a shaking picture (wing, ground vehicle) steadied; whole fields, so no strips while it is on */
    var stabilize: Boolean
        get() = p.getBoolean("stabilize", false)
        set(v) = p.edit().putBoolean("stabilize", v).apply()
    /** Weak signal boost: more of a picture kept on a weak signal (Radio::set_ridge says how) */
    var ridge: Boolean
        get() = p.getBoolean("ridge", false)
        set(v) = p.edit().putBoolean("ridge", v).apply()
    /** "10" | "20" | "40" | "auto": the analog watch's rate, MS/s (Auto: 40, down while the link drops data) */
    var analogRate: String
        get() = analogRateFrom(p.getString("analog_rate", null), if (p.contains("rate40")) p.getBoolean("rate40", false) else null)
        set(v) = p.edit().putString("analog_rate", v).apply()
    /** "combine" | "best": what a watch does with the adapter's two antennas */
    var diversity: String
        get() = diversityFrom(p.getString("diversity", null), if (p.contains("antennas2")) p.getBoolean("antennas2", true) else null)
        set(v) = p.edit().putString("diversity", v).apply()
    /** The scan goes over the low band (L, 5340..5640 MHz) instead of the main one */
    var lowBand: Boolean
        get() = p.getBoolean("low_band", false)
        set(v) = p.edit().putBoolean("low_band", v).apply()
    var readout: Boolean
        get() = p.getBoolean("readout", true)
        set(v) = p.edit().putBoolean("readout", v).apply()
    /** "left" | "right" | "top" | "bottom" */
    var readoutPos: String
        get() = p.getString("readout_pos", "left") ?: "left"
        set(v) = p.edit().putString("readout_pos", v).apply()

    /** The picture's look: each of LOOK, -100 to 100 */
    val look: List<Int> get() = LOOK.map { p.getInt(it.lowercase(), 0) }
    fun setLook(i: Int, v: Int) = p.edit().putInt(LOOK[i].lowercase(), v).apply()
    /** The picture is shown 16:9 (a camera set to that squeezes it into the same lines), not 4:3 */
    var wide: Boolean
        get() = p.getBoolean("wide", false)
        set(v) = p.edit().putBoolean("wide", v).apply()

    /** Recording quality, Mbit/s: one of DVR_MBIT */
    var dvrMbit: Int
        get() = p.getInt("dvr_mbit", 8).let { if (it in DVR_MBIT) it else 8 }
        set(v) = p.edit().putInt("dvr_mbit", v).apply()

    /** Recordings are enhanced by themselves, while nobody watches */
    var autoEnhance: Boolean
        get() = p.getBoolean("auto_enhance", false)
        set(v) = p.edit().putBoolean("auto_enhance", v).apply()
    /** Android's question whether Kepyur may show notifications was put */
    var askedNotes: Boolean
        get() = p.getBoolean("asked_notes", false)
        set(v) = p.edit().putBoolean("asked_notes", v).apply()
    /** Android's question whether Kepyur may run in the background was shown */
    var askedBackground: Boolean
        get() = p.getBoolean("asked_background", false)
        set(v) = p.edit().putBoolean("asked_background", v).apply()
    /** The recording as it was stays when its enhanced version is ready */
    var keepOriginal: Boolean
        get() = p.getBoolean("keep_original", true)
        set(v) = p.edit().putBoolean("keep_original", v).apply()

    // the quest build only
    /** The room shows around the picture (an older "passthrough" is left unread: only a hand can turn it off now) */
    var passthrough: Boolean
        get() = p.getBoolean("room", false)
        set(v) = p.edit().putBoolean("room", v).apply()
    /** How strongly the room shows, % */
    var passthroughPct: Int
        get() = p.getInt("passthrough_pct", 100).coerceIn(PASSTHROUGH_MIN, 100)
        set(v) = p.edit().putInt("passthrough_pct", v).apply()
    /** Where the Quest's screen was left (older "picture_deg" and "distance_cm" are left unread) */
    var screenSpots: ScreenSpots
        get() = decodeSpots(p.getString("screen_spots", null))
        set(v) = p.edit().putString("screen_spots", encodeSpots(v)).apply()

    val last: Tuned?
        get() = if (p.contains("last_hz")) Tuned(p.getLong("last_hz", 0).toDouble()) else null   // (an older "last_kind" is left unread)
    val recent: List<Tuned> get() = decodeRecent(p.getString("recent", "") ?: "")

    fun remember(t: Tuned) {
        p.edit().putString("recent", encodeRecent(pushRecent(recent, t)))
            .putLong("last_hz", t.hz.toLong()).apply()
    }
}
