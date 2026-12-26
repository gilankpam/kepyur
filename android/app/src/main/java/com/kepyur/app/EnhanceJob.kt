package com.kepyur.app

import android.app.job.JobParameters
import android.app.job.JobService

/** Goes on with enhancing when nothing of the app runs: it was killed, the phone was started again, or what it waited for is
 *  over. It starts the service; only where Android refuses that it works itself, some minutes at a time. */
class EnhanceJob : JobService(), Enhancer.Host {
    private var now: JobParameters? = null
    override val isJob get() = true

    override fun onStartJob(p: JobParameters): Boolean {
        Native.log("enhancing: as a job")
        now = p
        Enhancer.wake(this, this) { again -> jobFinished(p, again) }
        return true
    }

    override fun changed() {}
    override fun ended(left: Boolean) { now?.let { jobFinished(it, left) } }

    override fun onStopJob(p: JobParameters): Boolean {
        now = null
        Enhancer.stop()
        return true
    }
}
