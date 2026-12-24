package com.kepyur.app

import org.junit.Assert.assertEquals
import org.junit.Test

class QuestViewTest {
    @Test fun spots_survive_saving() {
        val s = ScreenSpots(false, listOf(.1f, -.2f, 4.5f, 1f, .3f, 6f))
        assertEquals(s, decodeSpots(encodeSpots(s)))
    }

    @Test fun bad_spots_start_afresh() {
        for (s in listOf(null, "", "true", "true;1;2", "true;a;0;5;0;0;5", "true;NaN;0;5;0;0;5", "true;0;0;5;0;0;5;9", "x;0;0;5;0;0;5"))
            assertEquals(START_SPOTS, decodeSpots(s))
    }

    // the Passthrough opacity: 10-100 % in 5 % steps (0 would be black at passthrough's CPU cost)
    @Test fun passthrough_slider_ends() {
        assertEquals(18, PASSTHROUGH_STEPS)
        assertEquals(10, passthroughAt(0)); assertEquals(100, passthroughAt(PASSTHROUGH_STEPS)); assertEquals(60, passthroughAt(10))
    }

    @Test fun passthrough_position_clamps_and_snaps() {
        assertEquals(PASSTHROUGH_STEPS, passthroughStep(100)); assertEquals(0, passthroughStep(0))
        assertEquals(PASSTHROUGH_STEPS, passthroughStep(400)); assertEquals(10, passthroughStep(62))
    }

    @Test fun menu_closed_by_user_on_start_screen_stays_closed() = assertEquals(true, panelAfterMenuClosed(shown = true, held = true))
    @Test fun menu_closed_by_user_while_watching() = assertEquals(false, panelAfterMenuClosed(shown = true, held = false))
    // the app closed it (a pick, an unplug): panelHeld may still be the last render's, stale
    @Test fun menu_closed_by_app_ignores_stale_held() = assertEquals(false, panelAfterMenuClosed(shown = false, held = true))

    @Test fun fps_only_when_locked() {
        assertEquals(60, videoFps(parseStatus("""{"mode":"watch","watch":{"locked":true,"fps":59.94}}""")))
        assertEquals(0, videoFps(parseStatus("""{"mode":"watch","watch":{"locked":false,"fps":59.94}}""")))
        assertEquals(0, videoFps(parseStatus("""{"mode":"idle"}""")))
    }
}
