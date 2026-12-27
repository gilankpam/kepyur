package com.kepyur.app

import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.content.Intent
import android.content.pm.ServiceInfo
import android.os.Build
import android.os.Handler
import android.os.Looper
import android.os.PowerManager

/** Lets the Enhancer run while the app is not in front, and says so in a quiet notification. */
class EnhanceService : Service(), Enhancer.Host {
    private val ui = Handler(Looper.getMainLooper())
    private val awake by lazy {
        getSystemService(PowerManager::class.java).newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "kepyur:enhance").apply { setReferenceCounted(false) }
    }
    override val isJob get() = false
    private var last = 0   // the last start: one that is on its way keeps the service (else Android kills the app for it)

    override fun onBind(i: Intent?) = null

    override fun onStartCommand(i: Intent?, flags: Int, startId: Int): Int {
        last = startId
        getSystemService(NotificationManager::class.java)
            .createNotificationChannel(NotificationChannel(CHANNEL, "Enhancing recordings", NotificationManager.IMPORTANCE_LOW))
        try {
            startForeground(1, note(), if (Build.VERSION.SDK_INT >= 35) ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PROCESSING
                else ServiceInfo.FOREGROUND_SERVICE_TYPE_DATA_SYNC)
            Enhancer.serviceFails = false
            awake.acquire(600_000)
            Enhancer.run(this, this)
        } catch (e: Exception) { Native.log("enhancing: no service: $e"); Enhancer.serviceFails = true }   // (its time for today is used up: the job does it)
        if (!Enhancer.running) stopSelf(last)
        return START_NOT_STICKY
    }

    // (a piece takes seconds. While it waits for the phone to cool down, that may sleep)
    override fun changed() {
        if (Enhancer.waiting == null) awake.acquire(600_000) else awake.release()
        getSystemService(NotificationManager::class.java).notify(1, note())
    }

    override fun ended(left: Boolean) { ui.post { if (!Enhancer.running) stopSelf(last) } }

    /** Android's limit for a day: it wants the service gone within seconds. */
    override fun onTimeout(startId: Int, type: Int) { Native.log("enhancing: the service's time is up"); Enhancer.stop(); stopSelf(last) }

    override fun onDestroy() {
        Enhancer.stop()
        awake.release()
        super.onDestroy()
    }

    private fun note(): Notification {
        val p = Enhancer.progress
        return Notification.Builder(this, CHANNEL).setSmallIcon(R.drawable.ic_recordings)
            .setContentTitle(enhanceLine(Enhancer.waiting, p, Enhancer.queued).ifEmpty { "Enhancing recordings" })
            .setProgress(p?.pieces ?: 0, p?.done ?: 0, p == null || p.pieces == 0)
            .setContentIntent(PendingIntent.getActivity(this, 0,
                Intent(this, MainActivity::class.java).setAction(Intent.ACTION_MAIN).addCategory(Intent.CATEGORY_LAUNCHER), PendingIntent.FLAG_IMMUTABLE))
            .setOngoing(true).setOnlyAlertOnce(true).build()
    }

    private companion object { const val CHANNEL = "enhancing" }
}
