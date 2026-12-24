package com.kepyur.app

import android.app.Activity

/** The Quest's OpenXR scene (native/quest/quest_jni.cpp). Its thread calls QuestActivity's onXr* methods. */
object QuestXr {
    /** Starts the scene's thread, its screen where it was left (ScreenSpots); false if one runs already. */
    @JvmStatic external fun start(activity: Activity, follow: Boolean, spots: FloatArray): Boolean
    /** Ends the session and joins the thread. */
    @JvmStatic external fun stop()
    /** [opacity]: how strongly the passthrough room shows, 0-1 */
    @JvmStatic external fun setView(passthrough: Boolean, opacity: Float)
    /** [y]: the strip's middle (stripCentre); then the HUD's box, all 0 while it does not show; [video]: not the status card;
     *  then the sliders (LOOK), and whether the picture is 16:9 */
    @JvmStatic external fun setStrip(y: Float, l: Float, t: Float, r: Float, b: Float, video: Boolean,
                                   brightness: Int, contrast: Int, saturation: Int, wide: Boolean)
    /** While the menu window is open the hands are Horizon's: the scene neither draws nor follows them. */
    @JvmStatic external fun setMenuOpen(open: Boolean)
    /** The camera's rate (0: not known): the headset's refresh follows it. */
    @JvmStatic external fun followVideo(fps: Int)
    /** Known once the scene is made (onXrSurfaces). */
    @JvmStatic external fun passthroughAvailable(): Boolean
}
