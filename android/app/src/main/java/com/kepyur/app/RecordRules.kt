package com.kepyur.app

import org.json.JSONObject
import java.time.LocalDateTime
import java.time.format.DateTimeFormatter
import java.util.Locale

/** One recording, as its meta.json has it. [done]: its video is whole (false while it is made, or when the app was killed). */
data class Recording(val id: String, val uri: String, val name: String, val startedMs: Long, val channel: String,
                     val mhz: Double, val wide: Boolean, val mbit: Int, val seconds: Double, val bytes: Long, val done: Boolean)

/** "02:14", from an hour on "1:02:14" */
fun recTime(seconds: Long): String {
    val ms = "%02d:%02d".format(Locale.US, seconds / 60 % 60, seconds % 60)
    return if (seconds >= 3600) "${seconds / 3600}:$ms" else ms
}

const val KEEP_FREE = 500_000_000L   // bytes; the recorder ends by itself there (RecordOpts::least_free)

/** Minutes of recording there is room for: a minute's video, its notes (10 MB) and its enhanced version (45 MB). */
fun minutesLeft(freeBytes: Long, mbit: Int): Int =
    ((freeBytes - KEEP_FREE).coerceAtLeast(0) / (mbit * 7_500_000L + 55_000_000L)).toInt()

/** What stands for the channel: its name, else its frequency. */
fun recChannel(name: String, mhz: Double): String = name.ifEmpty { "%.0f".format(Locale.US, mhz) }

fun fileName(at: LocalDateTime, channel: String): String =
    "Kepyur ${at.format(DateTimeFormatter.ofPattern("yyyy-MM-dd HH.mm.ss", Locale.US))} ${channel.replace(Regex("[^A-Za-z0-9 ._-]"), "_")}.mp4"

fun encodeRecording(r: Recording): String = JSONObject()
    .put("id", r.id).put("uri", r.uri).put("name", r.name).put("startedMs", r.startedMs).put("channel", r.channel)
    .put("mhz", r.mhz).put("wide", r.wide).put("mbit", r.mbit).put("seconds", r.seconds).put("bytes", r.bytes).put("done", r.done)
    .toString()

/** null: not readable */
fun decodeRecording(json: String): Recording? = try {
    JSONObject(json).run {
        Recording(getString("id"), getString("uri"), getString("name"), getLong("startedMs"), getString("channel"),
            getDouble("mhz"), getBoolean("wide"), getInt("mbit"), getDouble("seconds"), getLong("bytes"), getBoolean("done"))
    }
} catch (e: org.json.JSONException) { null }
