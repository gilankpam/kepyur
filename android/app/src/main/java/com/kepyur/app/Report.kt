package com.kepyur.app

import java.io.File
import java.io.RandomAccessFile

// "Report a problem": the end of kepyur.log, to paste into an issue (fits GitHub's ~65 KB issue body)
const val REPORT_WINDOW_S = 600
const val REPORT_MAX_BYTES = 60_000

private val TIME = Regex("""^(\d\d):(\d\d):(\d\d)""")

/** The newest lines within [windowS] of the last one and [maxBytes] in all, oldest first. Lines carry the time of day only. */
fun cutLog(lines: List<String>, windowS: Int = REPORT_WINDOW_S, maxBytes: Int = REPORT_MAX_BYTES): List<String> {
    val out = ArrayList<String>()
    var age = 0
    var newer = -1
    var bytes = 0
    for (i in lines.indices.reversed()) {
        TIME.find(lines[i])?.let { m ->
            val (h, mi, s) = m.destructured
            val t = h.toInt() * 3600 + mi.toInt() * 60 + s.toInt()
            // shortcut: an earlier run that ended a day or more before the next counts as recent (its "native ready, <date>" line shows it), read the date lines if that confuses reports
            // the clock set back (network time, daylight saving's end: up to 2 h) is no gap; further back is midnight
            if (newer >= 0) {
                val d = newer - t
                age += if (d > -7200) maxOf(d, 0) else d + 86400
            }
            newer = t
        }
        if (age > windowS) break
        bytes += lines[i].toByteArray().size + 1
        if (bytes > maxBytes) break
        out.add(lines[i])
    }
    return out.asReversed()
}

/** The file's last [maxBytes], whole lines only; none if it is missing. */
fun readTail(f: File, maxBytes: Int = REPORT_MAX_BYTES): List<String> {
    if (!f.isFile) return emptyList()
    val bytes = RandomAccessFile(f, "r").use { r ->
        val start = maxOf(0L, r.length() - maxBytes)
        r.seek(start)
        ByteArray((r.length() - start).toInt()).also { r.readFully(it) } to (start > 0)
    }
    val lines = String(bytes.first, Charsets.UTF_8).split('\n').toMutableList()
    if (bytes.second) lines.removeAt(0)   // cut mid-line
    if (lines.lastOrNull() == "") lines.removeAt(lines.size - 1)
    return lines
}

/** The recent log, the rotated file's end in front (the app rotates at start, kepyur_jni.cpp). */
fun logTail(dir: File): List<String> = cutLog(readTail(File(dir, "kepyur.log.1")) + readTail(File(dir, "kepyur.log")))

/** One code block, so GitHub and chat apps show it as one. */
fun reportText(header: String, lines: List<String>): String = (listOf("```", header) + lines + "```").joinToString("\n")
