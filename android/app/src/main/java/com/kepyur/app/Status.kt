package com.kepyur.app

import org.json.JSONObject

data class Pilot(val mhz: Double, val name: String, val std: String, val bars: Int, val ageS: Long,
                 val pic: Long = 0)  // its picture's number, for Native.snapshot; 0: none
data class Watch(val mhz: Double, val name: String, val locked: Boolean, val fps: Double, val bars: Int,
                 val antennas: Int, val latencyMs: Double, val dropped: Long, val usb: String,
                 val poor: Boolean = false,  // the decoder calls the picture hard to fly on (an older radio: never)
                 val std: String = "")      // "PAL", "NTSC"; else not known
data class RadioStatus(val mode: String, val freqHz: Double, val scanStep: Int, val scanSteps: Int, val watch: Watch?,
                       val antSnrDb: List<Double>, val snrDb: Double?, val pilots: List<Pilot>,
                       val dspLoad: Double, val dropped: Long, val decodeDropped: Long, val gainDb: Double,
                       val latency: Map<String, Double>, val chip: String, val usb3: Boolean,
                       val antActive: Int? = null,  // Diversity "Best": the antenna receiving now (0 = A); null otherwise
                       val rateAuto: Boolean = false, val watchMsps: Double = 0.0)  // the analog rate: Auto, and the watch's now

fun parseStatus(json: String): RadioStatus {
    val o = JSONObject(json)
    val w = o.optJSONObject("watch")?.let {
        Watch(it.optDouble("mhz", 0.0), it.optString("name"), it.optBoolean("locked"),
              it.optDouble("fps", 0.0), it.optInt("bars"), it.optInt("antennas", 1), it.optDouble("latency_ms", 0.0),
              it.optLong("dropped"), it.optString("usb", "ok"), it.optString("picture") == "poor",
              o.optJSONObject("video")?.optString("std") ?: "")
    }
    val ant = o.optJSONArray("ant_snr_db")?.let { a -> List(a.length()) { a.optDouble(it) } } ?: emptyList()
    val lat = o.optJSONObject("latency")?.let { l -> l.keys().asSequence().associateWith { l.optDouble(it) } } ?: emptyMap()
    val pilots = o.optJSONArray("pilots")?.let { a ->
        List(a.length()) {
            val p = a.getJSONObject(it)
            Pilot(p.optDouble("mhz", 0.0), p.optString("name"), p.optString("std"),
                  p.optInt("bars"), p.optLong("age_s"), p.optLong("pic"))
        }
    } ?: emptyList()
    return RadioStatus(o.optString("mode", "idle"), o.optDouble("freq_hz", 0.0), o.optInt("scan_step"), o.optInt("scan_steps"),
        w, ant, if (o.has("snr_db")) o.optDouble("snr_db") else null, pilots, o.optDouble("dsp_load", 0.0),
        o.optLong("dropped"), o.optLong("decode_dropped"), o.optDouble("gain_db", 0.0), lat, o.optString("chip"),
        o.optBoolean("usb3"), if (o.has("ant_active")) o.optInt("ant_active") else null,
        o.optBoolean("rate_auto"), o.optDouble("watch_msps", 0.0))
}
