package com.kepyur.app

import android.view.SurfaceHolder

/** What the player's controls work on. The main thread's. */
interface Video {
    val ready: Boolean
    val playing: Boolean
    val atMs: Int
    fun play()                              // at the end: from the start
    fun pause()
    fun seek(ms: Int, exact: Boolean)       // not exact: the key picture before it, which is there at once
    fun speed(x: Float)                     // of a paused one: from the next play() on
    fun show(on: SurfaceHolder?)            // null: the app is hidden: it pauses. The surface is free when this returns
    fun close()                             // the surface and the video chip are free when this returns
}

/** Said on the main thread. [ready]: each time its first picture is there. */
class VideoEvents(val ready: () -> Unit, val ended: () -> Unit, val failed: (String) -> Unit)
