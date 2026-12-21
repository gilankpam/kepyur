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

/** Whether the bin at mhz holds this pass's data (drawn bright) with the sweep at at: a pass runs the main band up from
 *  its axis edge, then the low band up to 5630; at <= 0 means no sweep. */
fun isLive(mhz: Double, at: Double): Boolean {
    val main = spectrumAxis(false).start
    return at <= 0.0 || if (at < 5640.0) mhz <= at || mhz >= main else mhz in main..at
}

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

/** The chart's top, dB over the floor: the highest bin on the axis rounded up to the next 15 dB, never under 45 (a weak
 *  band keeps the fixed scale, its noise not blown up). */
fun spectrumTop(s: Spectrum?, axis: ClosedFloatingPointRange<Double>): Float {
    var pk = 0f
    if (s != null) for (i in s.db.indices) if (s.mhzAt(i) in axis && s.db[i] > pk) pk = s.db[i]   // NaN compares false
    return maxOf(45f, kotlin.math.ceil(pk / 15f) * 15f)
}
