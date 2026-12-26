package com.kepyur.app

import android.content.ContentValues
import android.content.Context
import android.graphics.Bitmap
import android.media.MediaMetadataRetriever
import android.net.Uri
import android.os.Environment
import android.os.ParcelFileDescriptor
import android.os.StatFs
import android.provider.MediaStore
import java.io.File
import java.time.LocalDateTime
import java.time.format.DateTimeFormatter
import java.util.Locale

/** Kepyur's own recordings. The videos are in Movies/Kepyur, where the phone's gallery shows them; what only Kepyur needs
 *  (meta.json, the decoder's notes, a still) is in filesDir/dvr/ID/. All of it blocks: call it on the worker. */
class Recordings(private val ctx: Context) {
    private val root = File(ctx.filesDir, "dvr")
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
            // (pending: other apps do not see it until it is whole)
            uri = ctx.contentResolver.insert(videos, ContentValues().apply {
                put(MediaStore.Video.Media.DISPLAY_NAME, name)
                put(MediaStore.Video.Media.MIME_TYPE, "video/mp4")
                put(MediaStore.Video.Media.RELATIVE_PATH, Environment.DIRECTORY_MOVIES + "/Kepyur")
                put(MediaStore.Video.Media.DATE_TAKEN, System.currentTimeMillis())
                put(MediaStore.Video.Media.IS_PENDING, 1)
            }) ?: throw java.io.IOException("no place for a video")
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

    /** It is over. seconds as Native.dvrStop says: under 1 s it is removed; -1: left for finishKilled(). */
    fun end(r: Recording, seconds: Double) {
        if (seconds < 0) return
        if (seconds < 1) return delete(r)
        val uri = Uri.parse(r.uri)
        try {
            val bytes = ctx.contentResolver.openFileDescriptor(uri, "r")!!.use { it.statSize }
            ctx.contentResolver.update(uri, ContentValues().apply {
                put(MediaStore.Video.Media.IS_PENDING, 0)
                put(MediaStore.Video.Media.DURATION, (seconds * 1000).toLong())
            }, null, null)
            write(r.copy(seconds = seconds, bytes = bytes, done = true))
            File(dir(r), "index").delete()
            makeStill(r, seconds)
        } catch (e: Exception) { Native.log("recording: could not end ${r.name}: $e") }   // (as it was: finishKilled() has it again)
    }

    /** Those the app was killed over, but [except] (the one being made): made whole. One it cannot read stays as it is. */
    fun finishKilled(except: String? = null) {
        for (r in read()) {
            if (r.done || r.id == except) continue
            try {
                ctx.contentResolver.openFileDescriptor(Uri.parse(r.uri), "rw")?.use { end(r, Native.dvrFinish(it.fd, dir(r).path)) }
            } catch (e: Exception) { Native.log("recording: could not finish ${r.name}: $e") }
        }
    }

    /** Newest first. One whose video was deleted (in another app) goes. */
    fun all(): List<Recording> = read().filter { it.done }.filter { r ->
        val there = try {
            ctx.contentResolver.query(Uri.parse(r.uri), arrayOf(MediaStore.Video.Media._ID), null, null, null)?.use { it.count > 0 }
        } catch (e: Exception) { null }
        if (there == false) dir(r).deleteRecursively()
        there != false   // (null: it could not be asked)
    }.sortedByDescending { it.startedMs }

    fun still(r: Recording): File? = File(dir(r), "still.jpg").takeIf { it.exists() }

    fun delete(r: Recording) {
        try { ctx.contentResolver.delete(Uri.parse(r.uri), null, null) } catch (e: Exception) { Native.log("recording: could not delete ${r.name}: $e"); return }
        dir(r).deleteRecursively()
    }

    fun freeBytes(): Long = StatFs(Environment.getExternalStorageDirectory().path).availableBytes

    private fun read(): List<Recording> = root.listFiles().orEmpty().mapNotNull { d ->
        runCatching { File(d, "meta.json").readText() }.getOrNull()?.let(::decodeRecording)?.takeIf { it.id == d.name }
    }

    private fun write(r: Recording) {   // (whole or not at all)
        val to = File(dir(r), "meta.json"); val tmp = File(dir(r), "meta.tmp")
        tmp.writeText(encodeRecording(r))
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
