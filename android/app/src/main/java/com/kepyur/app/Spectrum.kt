package com.kepyur.app

import org.json.JSONObject
import kotlin.math.abs
import kotlin.math.roundToLong

/** The band picture from Native.spectrum; NaN where the scan has not seen a bin. */
class Spectrum(val firstMhz: Double, val binMhz: Double, val atMhz: Double, val db: FloatArray) {
    fun mhzAt(i: Int) = firstMhz + i * binMhz
}

fun parseSpectrum(json: String): Spectrum? = try {
    val o = JSONObject(json)
    val a = o.optJSONArray("db")
    if (a == null) null
    else Spectrum(o.optDouble("first_mhz"), o.optDouble("bin_mhz"), o.optDouble("at_mhz"),
        FloatArray(a.length()) { if (a.isNull(it)) Float.NaN else a.optDouble(it).toFloat() })
} catch (e: org.json.JSONException) { null }

fun spectrumAxis(lowBand: Boolean): ClosedFloatingPointRange<Double> =
    if (lowBand) 5340.0..5955.0 else 5630.0..5955.0

fun maxHold(hold: FloatArray?, db: FloatArray): FloatArray =
    if (hold == null || hold.size != db.size) db.copyOf()
    else FloatArray(db.size) { i -> val h = hold[i]; val d = db[i]; if (h.isNaN() || d > h) d else h }

data class PeakLabel(val pilot: Pilot, val mhz: Double, val db: Float, val text: String)

fun peakLabels(pilots: List<Pilot>, s: Spectrum, axis: ClosedFloatingPointRange<Double>, channels: List<Channel>): List<PeakLabel> =
    pilots.mapNotNull { p ->
        if (p.mhz !in axis) return@mapNotNull null
        val best = s.db.indices.filter { !s.db[it].isNaN() && abs(s.mhzAt(it) - p.mhz) <= 4.0 }
            .maxByOrNull { s.db[it] } ?: return@mapNotNull null
        val name = p.name.ifBlank { nearestChannel(channels, p.mhz)?.name.orEmpty() }   // as the list row names it
        PeakLabel(p, s.mhzAt(best), s.db[best], (if (name.isEmpty()) "" else "$name ") + p.mhz.roundToLong())
    }

fun axisChannels(lowBand: Boolean, channels: List<Channel>): List<Channel> =
    (if (lowBand) channels.filter { it.name.startsWith("L") } else emptyList()) + channels.filter { it.name.startsWith("R") }
