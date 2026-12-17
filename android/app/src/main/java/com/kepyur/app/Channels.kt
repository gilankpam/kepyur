package com.kepyur.app

import org.json.JSONArray
import kotlin.math.abs
import kotlin.math.roundToLong

data class Channel(val name: String, val mhz: Int)

fun parseChannels(json: String): List<Channel> =
    JSONArray(json).let { a -> List(a.length()) { Channel(a.getJSONObject(it).optString("name"), a.getJSONObject(it).optInt("mhz")) } }

fun nearestChannel(list: List<Channel>, mhz: Double): Channel? =
    list.minByOrNull { abs(it.mhz - mhz) }?.takeIf { abs(it.mhz - mhz) <= 4 }

fun channelLabel(name: String, mhz: Double): String =
    (if (name.isBlank()) "" else "$name · ") + "${mhz.roundToLong()} MHz"

data class Tuned(val hz: Double)

fun pushRecent(list: List<Tuned>, t: Tuned): List<Tuned> =
    (listOf(t) + list.filterNot { abs(it.hz - t.hz) <= 1e6 }).take(3)

fun encodeRecent(list: List<Tuned>) = list.joinToString(",") { "${it.hz.roundToLong()}" }

// (an older version wrote "hz:kind", kind its video system: the frequency is what is kept, each once)
fun decodeRecent(s: String): List<Tuned> = s.split(",").mapNotNull { e ->
    e.substringBefore(":").toDoubleOrNull()?.takeIf { e.substringAfter(":", "0").toIntOrNull() != null }?.let { Tuned(it) }
}.distinct()

// Rows of the channel table in the order pilots read them; other bands (L) have no row.
fun bandGrid(channels: List<Channel>): List<Pair<Char, List<Channel>>> =
    "RFEBA".mapNotNull { b ->
        channels.filter { it.name.firstOrNull() == b }.sortedBy { it.name.drop(1).toIntOrNull() ?: 0 }
            .takeIf { it.isNotEmpty() }?.let { b to it }
    }
