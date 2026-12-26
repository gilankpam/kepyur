package com.kepyur.app

import android.app.job.JobParameters
import android.app.job.JobService

/** Goes on with enhancing when the app is not there: it was killed, or the phone was started again. Android gives it some
 *  minutes at a time. */
class EnhanceJob : JobService(), Enhancer.Host {
    private var now: JobParameters? = null
    override val isJob get() = true

    override fun onStartJob(p: JobParameters): Boolean {
        Native.log("enhancing: as a job")
        now = p
        if (Enhancer.run(this, this)) return true
        jobFinished(p, true)   // (the service does it; this is for when it is killed)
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
