package com.kepyur.app

import android.content.ContentValues
import android.content.Context
import android.graphics.Bitmap
import android.media.MediaExtractor
import android.media.MediaMetadataRetriever
import android.net.Uri
import android.os.Build
import android.os.Environment
import android.os.ParcelFileDescriptor
import android.os.StatFs
import android.provider.MediaStore
import java.io.File
import java.time.LocalDateTime
import java.time.format.DateTimeFormatter
import java.util.Locale

/** Kepyur's own recordings. The videos are in DCIM/Kepyur, where the phone's gallery shows them; what only Kepyur needs
 *  (meta.json, the decoder's notes, a still) is in no_backup/dvr/ID/: Android backs up
 *  25 MB of an app or nothing, and the notes of a few flights are more. All of it blocks: call it on Dvr.files. */
class Recordings(private val ctx: Context) {
    private val root = File(ctx.noBackupFilesDir, "dvr").also {
        // shortcut: builds before the first release had them in filesDir; goes once those are updated
        if (!it.exists()) File(ctx.filesDir, "dvr").renameTo(it)
    }
    private val videos get() = MediaStore.Video.Media.getContentUri(MediaStore.VOLUME_EXTERNAL_PRIMARY)

    fun dir(r: Recording) = File(root, r.id)

    /** A new one, and its video's file, open (the caller's to close). null: there is no room or no storage. */
    fun begin(channel: String, mhz: Double, wide: Boolean, mbit: Int): Pair<Recording, ParcelFileDescriptor>? {
        val now = LocalDateTime.now()
        val id = generateSequence(1) { it + 1 }
            .map { now.format(DateTimeFormatter.ofPattern("yyyyMMdd-HHmmss", Locale.US)) + if (it > 1) "-$it" else "" }
            .first { !File(root, it).exists() }
        val name = fileName(now, channel)
        var uri: Uri? = null
        try {
            val dir = File(root, id)
            if (!dir.mkdirs()) return null
            uri = newVideo(name, System.currentTimeMillis())
            val r = Recording(id, uri.toString(), name, System.currentTimeMillis(), channel, mhz, wide, mbit, 0.0, 0, false)
            write(r)
            return r to (ctx.contentResolver.openFileDescriptor(uri, "rw") ?: throw java.io.IOException("no file for a video"))
        } catch (e: Exception) {   // (the provider throws what it likes: IllegalState, Security, IO ...)
            Native.log("recording: could not begin: $e")
            uri?.let { u -> runCatching { ctx.contentResolver.delete(u, null, null) } }
            File(root, id).deleteRecursively()
            return null
        }
    }

    /** Pending: other apps do not see it until it is whole. */
    private fun newVideo(name: String, takenMs: Long): Uri = ctx.contentResolver.insert(videos, ContentValues().apply {
        put(MediaStore.Video.Media.DISPLAY_NAME, name)
        put(MediaStore.Video.Media.MIME_TYPE, "video/mp4")
        put(MediaStore.Video.Media.RELATIVE_PATH, Environment.DIRECTORY_DCIM + "/Kepyur")
        put(MediaStore.Video.Media.DATE_TAKEN, takenMs)
        put(MediaStore.Video.Media.IS_PENDING, 1)
    }) ?: throw java.io.IOException("no place for a video")

    /** Whole: for all to see. Its size. */
    private fun publish(uri: Uri, seconds: Double): Long {
        val bytes = ctx.contentResolver.openFileDescriptor(uri, "r")!!.use { it.statSize }
        ctx.contentResolver.update(uri, ContentValues().apply {
            put(MediaStore.Video.Media.IS_PENDING, 0)
            put(MediaStore.Video.Media.DURATION, (seconds * 1000).toLong())
        }, null, null)
        return bytes
    }

    /** It is over. seconds as Native.dvrStop says: under 1 s it is removed; -1: left for finishKilled(). */
    fun end(r: Recording, seconds: Double) {
        if (seconds < 0) return
        if (seconds < 1) { delete(r); return }
        val uri = Uri.parse(r.uri)
        try {
            val bytes = publish(uri, seconds)
            write(r.copy(seconds = seconds, bytes = bytes, done = true))
            File(dir(r), "index").delete()
            makeStill(r, seconds)
        } catch (e: Exception) { Native.log("recording: could not end ${r.name}: $e") }   // (as it was: finishKilled() has it again)
    }

    /** Those the app was killed over: made whole. One it cannot read stays as it is. */
    fun finishKilled() {
        for (r in read()) {
            if (r.done) continue
            try {
                ctx.contentResolver.openFileDescriptor(Uri.parse(r.uri), "rw")?.use { end(r, Native.dvrFinish(it.fd, dir(r).path)) }
            } catch (e: Exception) { Native.log("recording: could not finish ${r.name}: $e") }
        }
    }

    /** Newest first. One whose videos were deleted (in another app) goes; while they are in the trash it is only not listed. */
    fun all(): List<Recording> = read().filter { it.done }.mapNotNull { r ->
        val o = placeOf(r.uri); val e = r.enhanced?.let { placeOf(it.uri) }
        val now = seen(r, o != Place.GONE, e != Place.GONE)
        if (now == null) { dropEnhanced(r); dir(r).deleteRecursively() }   // (what was begun of it is known by its folder alone)
        else if (now != r) try { write(now) } catch (e: Exception) { Native.log("recording: $e") }
        now?.let { seen(it, o == Place.THERE, e == Place.THERE) }
    }.sortedByDescending { it.startedMs }

    // (asked for by its own address Android gives one in the trash too: that has to be looked at)
    private enum class Place { THERE, TRASH, GONE }
    private fun placeOf(uri: String): Place = try {   // (there, too, when it could not be asked)
        val trash = Build.VERSION.SDK_INT >= 30
        ctx.contentResolver.query(Uri.parse(uri), arrayOf(if (trash) MediaStore.Video.Media.IS_TRASHED else MediaStore.Video.Media._ID), null, null, null)
            ?.use { if (!it.moveToFirst()) Place.GONE else if (trash && it.getInt(0) == 1) Place.TRASH else Place.THERE } ?: Place.THERE
    } catch (e: Exception) { Place.THERE }

    /** As all() has it. */
    fun find(id: String): Recording? = runCatching { File(File(root, id), "meta.json").readText() }.getOrNull()?.let(::decodeRecording)
        ?.let { r -> seen(r, placeOf(r.uri) == Place.THERE, r.enhanced == null || placeOf(r.enhanced.uri) == Place.THERE) }
    fun hasNotes(r: Recording) = File(dir(r), "notes").length() > 0
    fun open(r: Recording): ParcelFileDescriptor? = runCatching { ctx.contentResolver.openFileDescriptor(Uri.parse(r.uri), "r") }.getOrNull()

    /** The enhanced version's file, open: the one that was begun, or a new one. null: not now, or there is no place for it. It
     *  is known by enhanced.uri beside the notes until it is whole. */
    fun beginEnhanced(r: Recording): ParcelFileDescriptor? {
        val note = File(dir(r), "enhanced.uri")
        // (Android removes what was pending for a week)
        runCatching { note.readText() }.getOrNull()?.let { u ->
            try { return ctx.contentResolver.openFileDescriptor(Uri.parse(u), "rw") }
            catch (e: Exception) { val stays = placeOf(u) != Place.GONE; Native.log("enhancing: ${if (stays) "not now" else "begun anew"}: $e"); if (stays) return null }
        }
        dropMade(r)
        var uri: Uri? = null
        return try {
            uri = newVideo(enhancedName(r.name), r.startedMs)
            note.writeText(uri.toString())
            ctx.contentResolver.openFileDescriptor(uri, "rw")
        } catch (e: Exception) {
            Native.log("enhancing: no file: $e")
            uri?.let { u -> runCatching { ctx.contentResolver.delete(u, null, null) } }
            note.delete()
            null
        }
    }

    /** Is the enhanced version what it should be: as many pictures as the recording, at the same times, and there to be
     *  seen? Reads all of both; [stop] is asked all the while. */
    fun isLike(r: Recording, stop: () -> Boolean): Check = try {
        val uri = Uri.parse(File(dir(r), "enhanced.uri").readText())
        val was = times(Uri.parse(r.uri), stop); val now = times(uri, stop)
        when {
            stop() -> Check.STOPPED
            was.isEmpty() || now.isEmpty() -> throw java.io.IOException("no pictures")
            !was.contentEquals(now) -> Check.DIFFERENT.also { Native.log("enhancing: ${r.name}: ${now.size} pictures for ${was.size}") }
            !shows(uri, 0) || !shows(uri, now.last()) -> throw java.io.IOException("its pictures can't be read")
            else -> Check.LIKE
        }
    } catch (e: Exception) { Native.log("enhancing: ${r.name}: $e"); Check.UNREADABLE }

    /** It is whole, and isLike(). It is shown, then written down, and only then the original goes, if it is to. */
    fun endEnhanced(r: Recording, seconds: Double, deleteOriginal: Boolean): Boolean {
        try {
            val uri = Uri.parse(File(dir(r), "enhanced.uri").readText())
            val now = find(r.id) ?: return false   // (what the user asked for meanwhile is in it)
            val bytes = publish(uri, seconds)
            val e = now.copy(enhanced = Enhanced(uri.toString(), bytes), leave = "", asked = 0)
            write(e)
            clearWork(r); fine(r)
            if (deleteOriginal) {
                ctx.contentResolver.delete(Uri.parse(r.uri), null, null)
                write(e.copy(original = false))
                File(dir(r), "notes").delete()
            }
            return true
        } catch (e: Exception) { Native.log("enhancing: ${r.name}: $e") }
        return find(r.id)?.enhanced != null   // (all but the original's end)
    }

    /** What was made of it so far, and that it had trouble. */
    fun dropEnhanced(r: Recording) { dropMade(r); fine(r) }
    private fun dropMade(r: Recording) {
        runCatching { File(dir(r), "enhanced.uri").readText() }.getOrNull()?.let { u -> runCatching { ctx.contentResolver.delete(Uri.parse(u), null, null) } }
        clearWork(r)
    }
    private fun clearWork(r: Recording) { for (f in listOf("enhanced.state", "enhanced.index", "enhanced.uri")) File(dir(r), f).delete() }

    fun tries(r: Recording): Tries = runCatching { triesFile(r).readText() }.getOrNull()?.let(::decodeTries) ?: Tries()
    /** One more try that came to nothing. false: it was the last. */
    fun trouble(r: Recording): Boolean {
        val t = tries(r).next(System.currentTimeMillis()) ?: return false
        try { triesFile(r).writeText(encodeTries(t)) } catch (e: Exception) { Native.log("enhancing: $e") }
        return true
    }
    fun fine(r: Recording) { triesFile(r).delete() }
    private fun triesFile(r: Recording) = File(dir(r), "enhanced.tries")

    fun leave(r: Recording, why: String) { dropEnhanced(r); mark(r.id) { it.copy(leave = why, asked = 0) } }
    /** The user wants it: whatever ended it before does not count. */
    fun ask(id: String, nowMs: Long) = mark(id) { fine(it); it.copy(asked = nowMs, leave = "") }
    /** And now they do not. */
    fun stopped(id: String) = mark(id) { it.copy(asked = 0, leave = "stopped") }
    private fun mark(id: String, how: (Recording) -> Recording) {
        try { find(id)?.let { if (it.enhanced == null) write(how(it)) } } catch (e: Exception) { Native.log("enhancing: $e") }
    }
    /** Something was made of it, or tried. */
    fun begun(r: Recording) = File(dir(r), "enhanced.uri").exists() || triesFile(r).exists()

    /** When each picture is shown, in microseconds. */
    private fun times(uri: Uri, stop: () -> Boolean): LongArray {
        val x = MediaExtractor()
        try {
            x.setDataSource(ctx, uri, null)
            x.selectTrack(0)
            return generateSequence { x.sampleTime.takeIf { it >= 0 && !stop() }?.also { x.advance() } }.toList().toLongArray()
        } finally { x.release() }
    }

    private fun shows(uri: Uri, us: Long): Boolean {
        val m = MediaMetadataRetriever()
        try { m.setDataSource(ctx, uri); return m.getScaledFrameAtTime(us, MediaMetadataRetriever.OPTION_CLOSEST, 64, 48) != null } finally { m.release() }
    }

    fun still(r: Recording): File? = File(dir(r), "still.jpg").takeIf { it.exists() }

    /** false: Android did not let it go; it stays as it is. */
    fun delete(old: Recording): Boolean {
        val r = find(old.id) ?: old   // (it may have been enhanced since)
        try {
            for (u in listOfNotNull(if (r.original) r.uri else null, r.enhanced?.uri)) ctx.contentResolver.delete(Uri.parse(u), null, null)
        } catch (e: Exception) { Native.log("recording: could not delete ${r.name}: $e"); return false }
        dropEnhanced(r)
        dir(r).deleteRecursively()
        return true
    }

    fun freeBytes(): Long = StatFs(Environment.getExternalStorageDirectory().path).availableBytes

    private fun read(): List<Recording> = root.listFiles().orEmpty().mapNotNull { d ->
        runCatching { File(d, "meta.json").readText() }.getOrNull()?.let(::decodeRecording)?.takeIf { it.id == d.name }
    }

    private fun write(r: Recording) {   // (whole or not at all)
        val to = File(dir(r), "meta.json"); val tmp = File(dir(r), "meta.tmp")
        tmp.outputStream().use { it.write(encodeRecording(r).toByteArray()); it.fd.sync() }   // (else a power cut can leave an empty one)
        if (!tmp.renameTo(to)) throw java.io.IOException("could not write ${to.path}")
    }

    /** From a third of the way in: the first pictures are often of the bench. */
    private fun makeStill(r: Recording, seconds: Double) {
        val m = MediaMetadataRetriever()
        try {
            m.setDataSource(ctx, Uri.parse(r.uri))
            val w = if (r.wide) 640 else 480
            val b = m.getScaledFrameAtTime((seconds * 1e6 / 3).toLong(), MediaMetadataRetriever.OPTION_CLOSEST_SYNC, w, 360) ?: return
            File(dir(r), "still.jpg").outputStream().use { Bitmap.createScaledBitmap(b, w, 360, true).compress(Bitmap.CompressFormat.JPEG, 85, it) }
        } catch (e: Exception) { Native.log("recording: no still of ${r.name}: $e")
        } finally { m.release() }
    }
}
