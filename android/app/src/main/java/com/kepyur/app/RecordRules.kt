package com.kepyur.app

import org.json.JSONObject
import java.time.Instant
import java.time.LocalDateTime
import java.time.ZoneId
import java.time.format.DateTimeFormatter
import java.util.Locale

/** One recording, as its meta.json has it. [done]: its video is whole (false while it is made, or when the app was killed).
 *  [original]: the video as it was recorded is there. [leave]: why it is not to be enhanced (again) by itself:
 *  "failed", "stopped" by the user, or "deleted" by them in another app; else "". [asked]: when the user asked for it (ms), 0:
 *  they did not. */
data class Recording(val id: String, val uri: String, val name: String, val startedMs: Long, val channel: String,
                     val mhz: Double, val wide: Boolean, val mbit: Int, val seconds: Double, val bytes: Long, val done: Boolean,
                     val enhanced: Enhanced? = null, val original: Boolean = true, val leave: String = "", val asked: Long = 0) {
    /** All its videos together. */
    val allBytes get() = (if (original) bytes else 0) + (enhanced?.bytes ?: 0)
}

/** "02:14", from an hour on "1:02:14" */
fun recTime(seconds: Long): String {
    val ms = "%02d:%02d".format(Locale.US, seconds / 60 % 60, seconds % 60)
    return if (seconds >= 3600) "${seconds / 3600}:$ms" else ms
}

const val KEEP_FREE = 500_000_000L   // bytes; the recorder ends by itself there (RecordOpts::least_free)

/** Minutes of recording there is room for: a minute's video, its notes (10 MB) and, if one is made, its enhanced version. */
fun minutesLeft(freeBytes: Long, mbit: Int, enhance: Boolean): Int =
    ((freeBytes - KEEP_FREE).coerceAtLeast(0) / ((mbit + if (enhance) enhancedMbit(mbit) else 0) * 7_500_000L + 10_000_000L)).toInt()

/** What stands for the channel: its name, else its frequency. */
fun recChannel(name: String, mhz: Double): String = name.ifEmpty { "%.0f".format(Locale.US, mhz) }

fun fileName(at: LocalDateTime, channel: String): String =
    "Kepyur ${at.format(DateTimeFormatter.ofPattern("yyyy-MM-dd HH.mm.ss", Locale.US))} ${channel.replace(Regex("[^A-Za-z0-9 ._-]"), "_")}.mp4"

fun encodeRecording(r: Recording): String = JSONObject()
    .put("id", r.id).put("uri", r.uri).put("name", r.name).put("startedMs", r.startedMs).put("channel", r.channel)
    .put("mhz", r.mhz).put("wide", r.wide).put("mbit", r.mbit).put("seconds", r.seconds).put("bytes", r.bytes).put("done", r.done)
    .put("original", r.original).put("leave", r.leave).put("asked", r.asked)
    .put("enhanced", r.enhanced?.let { JSONObject().put("uri", it.uri).put("name", it.name).put("bytes", it.bytes) })   // (null: left out)
    .toString()

/** null: not readable */
fun decodeRecording(json: String): Recording? = try {
    JSONObject(json).run {
        Recording(getString("id"), getString("uri"), getString("name"), getLong("startedMs"), getString("channel"),
            getDouble("mhz"), getBoolean("wide"), getInt("mbit"), getDouble("seconds"), getLong("bytes"), getBoolean("done"),
            optJSONObject("enhanced")?.run { Enhanced(getString("uri"), getString("name"), getLong("bytes")) },
            optBoolean("original", true), optString("leave", ""), optLong("asked", 0))
    }
} catch (e: org.json.JSONException) { null }

enum class PillState { OFF, NO_PICTURE, ON }
fun pillState(on: Boolean, picture: Boolean): PillState = if (on) PillState.ON else if (picture) PillState.OFF else PillState.NO_PICTURE

/** The pill, for TalkBack. */
fun recSpoken(on: Boolean, seconds: Long): String {
    if (!on) return "Record"
    fun of(n: Long, what: String) = "$n $what" + if (n == 1L) "" else "s"
    val h = seconds / 3600; val m = seconds / 60 % 60; val s = seconds % 60
    return "Stop recording, " + listOfNotNull(if (h > 0) of(h, "hour") else null, if (m > 0) of(m, "minute") else null,
        if (h + m > 0) "$s" else of(s, "second")).joinToString(" ")
}

/** Why a recording ended. */
enum class EndedBy { USER, CHANNEL, SCAN, ADAPTER, HIDDEN, FORMAT, FULL, ERROR }
/** From the recorder's own word for it (Native.dvrStatus, "end"). */
fun endedBy(end: String): EndedBy = when (end) { "format" -> EndedBy.FORMAT; "full" -> EndedBy.FULL; else -> EndedBy.ERROR }

/** Starts it again by itself? The flight goes on: the adapter dropped out and is back on the same channel, or the camera
 *  went from PAL to NTSC. [hz]: what is watched now; [picture]: and there is one. */
fun restarts(by: EndedBy, endedMs: Long, endedHz: Double, nowMs: Long, hz: Double?, picture: Boolean): Boolean =
    goesOn(by, endedMs, nowMs) && picture && hz != null && sameChannel(hz, endedHz)
fun goesOn(by: EndedBy, endedMs: Long, nowMs: Long) = (by == EndedBy.ADAPTER || by == EndedBy.FORMAT) && nowMs - endedMs <= 60_000

/** Is the live picture not decoded for now (Native.setRest)? [recording]: one is made, or may go on by itself. */
fun rests(hidden: Boolean, gallery: Boolean, recording: Boolean) = (hidden || gallery) && !recording

/** What the pill says of an end. [seconds]: Native.dvrStop's. */
fun endMessage(by: EndedBy, end: String, seconds: Double): String = when {
    by == EndedBy.FULL -> if (seconds < 0) "Storage is full: saved at the next start" else if (seconds < 1) "Storage is full" else "Storage is full: saved"
    by == EndedBy.ERROR -> if (seconds >= 0 && seconds < 1) "Not recorded: $end" else "Saved, but: $end"
    seconds >= 0 && seconds < 1 -> "Nothing recorded"
    else -> "Saved"
}

fun sizeText(bytes: Long): String =
    if (bytes >= 1_000_000_000) "%.1f GB".format(Locale.US, bytes / 1e9) else "${((bytes + 500_000) / 1_000_000).coerceAtLeast(1)} MB"

/** In the gallery, under its title: "Today 16:51, 216 MB" */
fun entryLine(r: Recording, now: LocalDateTime): String {
    val at = LocalDateTime.ofInstant(Instant.ofEpochMilli(r.startedMs), ZoneId.systemDefault())
    val day = when {
        at.toLocalDate() == now.toLocalDate() -> "'Today'"
        at.toLocalDate() == now.toLocalDate().minusDays(1) -> "'Yesterday'"
        at.year == now.year -> "d MMM"
        else -> "d MMM yyyy"
    }
    return at.format(DateTimeFormatter.ofPattern("$day HH:mm", Locale.US)) + ", " + sizeText(r.allBytes)
}

fun entryTitle(r: Recording): String {
    val mhz = "%.0f".format(Locale.US, r.mhz)
    return if (r.channel == mhz) "$mhz MHz" else "${r.channel}, $mhz MHz"
}

fun galleryHead(all: List<Recording>): String =
    if (all.isEmpty()) "" else "${all.size} recording${if (all.size == 1) "" else "s"}, ${sizeText(all.sumOf { it.allBytes })}"

/** Under Recording quality. The minutes count what will be made of the video too (minutesLeft). */
fun qualityText(mbit: Int, freeBytes: Long, enhance: Boolean): String {
    val left = minutesLeft(freeBytes, mbit, enhance)
    val room = when { left == 0 -> "no room to record"; left < 120 -> "room for about $left minute${if (left == 1) "" else "s"}"; else -> "room for about ${(left + 30) / 60} hours" }
    return "Mbit/s, from the next recording. At $mbit, about ${(mbit * 75 + 50) / 100 * 10} MB a minute. ${sizeText(freeBytes)} free: $room."
}
