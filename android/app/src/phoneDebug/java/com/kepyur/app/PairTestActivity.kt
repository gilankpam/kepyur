package com.kepyur.app

import android.app.Activity
import android.net.Uri
import android.os.Bundle
import android.util.Log
import android.view.SurfaceHolder
import android.view.SurfaceView
import android.view.WindowManager

/** adb shell am start -n .../.PairTestActivity --es dir pal --ef speed 1: files/vids/DIR-original.mp4 and -enhanced.mp4 */
class PairTestActivity : Activity() {
    private var v: PairVideo? = null
    override fun onCreate(s: Bundle?) {
        super.onCreate(s)
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        val name = intent.getStringExtra("dir")!!
        val of = { x: String -> Uri.fromFile(filesDir.resolve("vids/$name-$x.mp4")) }
        val view = SurfaceView(this)
        setContentView(view)
        view.postDelayed({ v?.close(); v = null; finish() }, intent.getIntExtra("secs", 60) * 1000L)
        view.holder.addCallback(object : SurfaceHolder.Callback {
            override fun surfaceCreated(h: SurfaceHolder) {
                v = PairVideo(this@PairTestActivity, of("original"), of("enhanced"), 0, true, VideoEvents({ Log.i("pairtest", "ready") },
                    { Log.i("pairtest", "ended"); v?.close(); v = null; finish() }, { Log.i("pairtest", "failed: $it") })).also { it.speed(intent.getFloatExtra("speed", 1f)); it.show(h) }
            }
            override fun surfaceChanged(h: SurfaceHolder, f: Int, w: Int, ht: Int) {}
            override fun surfaceDestroyed(h: SurfaceHolder) { v?.close(); v = null }
        })
    }
}
