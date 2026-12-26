package com.kepyur.app

import java.time.Instant
import java.time.LocalDate
import java.time.LocalDateTime
import java.time.ZoneId
import java.time.format.DateTimeFormatter
import java.util.Locale

/** A recording in the gallery. [notes]: the decoder's notes are there, which enhancing needs. */
data class Entry(val r: Recording, val notes: Boolean)

/** What its badge says; NONE: a raw one that is left as it is. */
enum class Mark { NONE, ENHANCED, ENHANCING, WAITING, FAILED }
/** [waiting]: why nothing is enhanced now (then the one that was begun waits too). */
fun markOf(e: Entry, auto: Boolean, p: Progress?, waiting: Wait? = null): Mark = when {
    e.r.enhanced != null -> Mark.ENHANCED
    wanted(e.r, e.notes, auto) -> if (p?.id == e.r.id && waiting == null) Mark.ENHANCING else Mark.WAITING
    e.r.leave == "failed" -> Mark.FAILED
    else -> Mark.NONE
}
fun percent(p: Progress?): Int = if (p == null || p.pieces == 0) 0 else (p.done * 100 / p.pieces).coerceAtMost(99)
fun badge(m: Mark, p: Progress?): String = when (m) {
    Mark.NONE -> ""
    Mark.ENHANCED -> "ENHANCED"
    Mark.ENHANCING -> "ENHANCING ${percent(p)}%"
    Mark.WAITING -> "WAITING"
    Mark.FAILED -> "NOT ENHANCED"
}

enum class Act { ENHANCE, STOP, COMPARE, SHARE, DELETE }
/** What can be done with it; false: shown greyed. [recording]: one is being made. */
fun menuOf(e: Entry, mark: Mark, recording: Boolean): List<Pair<Act, Boolean>> = listOfNotNull(
    when {
        mark == Mark.ENHANCED -> null
        mark == Mark.ENHANCING || e.r.asked > 0 -> Act.STOP to true
        else -> Act.ENHANCE to canEnhance(e.r, e.notes)
    },
    Act.COMPARE to canCompare(e.r, recording), Act.SHARE to true, Act.DELETE to true)
/** Not while one is recorded: the video chip would have an encoder and three decoders at once. */
fun canCompare(r: Recording, recording: Boolean) = versions(r).size == 2 && !recording

private fun startOf(r: Recording) = LocalDateTime.ofInstant(Instant.ofEpochMilli(r.startedMs), ZoneId.systemDefault())
private fun LocalDateTime.say(pattern: String) = format(DateTimeFormatter.ofPattern(pattern, Locale.US))
private fun dayName(day: LocalDate, today: LocalDate): String = when (day) {
    today -> "Today"
    today.minusDays(1) -> "Yesterday"
    else -> day.format(DateTimeFormatter.ofPattern(if (day.year == today.year) "d MMM" else "d MMM yyyy", Locale.US))
}

sealed interface Row {
    data class Day(val name: String) : Row
    data class Tiles(val of: List<Entry>) : Row
}
const val IN_A_ROW = 4
/** The gallery's rows, in the order of [all]. */
fun galleryRows(all: List<Entry>, now: LocalDateTime): List<Row> =
    all.groupBy { startOf(it.r).toLocalDate() }.flatMap { (day, of) -> listOf(Row.Day(dayName(day, now.toLocalDate()).uppercase(Locale.US))) + of.chunked(IN_A_ROW).map(Row::Tiles) }

/** Under a tile's title: when, and what is with it. [waiting]: why nothing is enhanced now. */
fun tileLine(e: Entry, mark: Mark, waiting: Wait?): String = startOf(e.r).say("HH:mm") + when (mark) {
    Mark.FAILED -> " · could not enhance"
    Mark.WAITING -> " · " + waitText(waiting)
    else -> ""
}
fun waitText(w: Wait?) = when (w) {
    null -> "waits its turn"
    Wait.BATTERY -> "waits for charger"
    Wait.RECORDING -> "waits for the recording"
    Wait.WATCHING -> "waits for live to end"
    Wait.HOT -> "waits to cool down"
    Wait.SPACE -> "not enough space"
    Wait.LATER -> "tries again later"
}

/** "4:05", from an hour on "1:02:14" */
fun playTime(seconds: Long): String =
    if (seconds >= 3600) "%d:%02d:%02d".format(Locale.US, seconds / 3600, seconds / 60 % 60, seconds % 60) else "%d:%02d".format(Locale.US, seconds / 60, seconds % 60)

/** Under the player's title. [recording]: one is being made. */
fun playerLine(r: Recording, now: LocalDateTime, recording: Boolean): String {
    val at = startOf(r)
    return "${dayName(at.toLocalDate(), now.toLocalDate())}, ${at.say("HH:mm")} · ${playTime(r.seconds.toLong())}" + when {
        !r.original -> " · original deleted"
        recording && versions(r).size == 2 -> " · recording now"   // (so Compare is greyed)
        else -> ""
    }
}
/** What stands in the place of the player's Enhance; "": that button, or nothing. */
fun workLine(e: Entry, mark: Mark, p: Progress?, waiting: Wait?): String = when {
    mark == Mark.ENHANCING -> "Enhancing ${percent(p)}%" + about(p?.own ?: -1)
    mark == Mark.WAITING && e.r.asked > 0 -> waitText(waiting).replaceFirstChar { it.uppercase() }
    else -> ""
}
/** Does enhancing wait (Enhancer.watching)? [comparing]: two videos have the decoders; [live]: there is a picture or one is looked for. */
fun watches(hidden: Boolean, gallery: Boolean, comparing: Boolean, live: Boolean) = !hidden && (comparing || !gallery && live)
/** How far in from the picture's edges Compare's labels are: [gap], or more, where the picture goes under Done in the screen's corner. */
fun labelMargin(picture: Int, screen: Int, done: Int, gap: Int) = maxOf(gap, done + 2 * gap - (screen - picture) / 2)
fun jump(atMs: Int, byMs: Int, totalMs: Int): Int = (atMs + byMs).coerceIn(0, totalMs)
val SPEEDS = listOf(1f to "1×", 0.5f to "½×", 0.25f to "¼×")

fun deleteTitle(all: List<Recording>): String = if (all.size == 1) "Delete this recording?" else "Delete ${all.size} recordings?"
fun deleteText(all: List<Recording>): String {
    val videos = all.sumOf { versions(it).size }; val size = sizeText(all.sumOf { it.allBytes })
    return when {
        videos == 1 -> "Removes the video ($size) from the phone."
        all.size == 1 -> "Removes both videos, the original and the enhanced one ($size), from the phone."
        else -> "Removes $videos videos ($size) from the phone${if (videos > all.size) ", originals and enhanced versions" else ""}."
    } + " This can't be undone."
}
fun notDeletedText(n: Int): String = "$n recording${if (n == 1) "" else "s"} could not be deleted"

/** Of what is selected, what is there still. */
fun stillThere(selected: Set<String>, all: List<Entry>): Set<String> = all.map { it.r.id }.filterTo(HashSet()) { it in selected }
