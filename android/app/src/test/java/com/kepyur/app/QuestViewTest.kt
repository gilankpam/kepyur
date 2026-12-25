package com.kepyur.app

import org.junit.Assert.assertEquals
import org.junit.Test

class QuestViewTest {
    @Test fun spots_survive_saving() {
        val s = ScreenSpots(false, listOf(.1f, -.2f, 4.5f, .5f))
        assertEquals(s, decodeSpots(encodeSpots(s)))
    }

    @Test fun spots_from_when_each_mode_had_one() {
        assertEquals(ScreenSpots(false, listOf(1f, .3f, 6f, 1f)), decodeSpots("false;0.1;-0.2;4.5;1.0;0.3;6.0"))   // and no size
        assertEquals(ScreenSpots(true, listOf(.1f, -.2f, 4.5f, 1f)), decodeSpots("true;0.1;-0.2;4.5;1.0;0.3;6.0"))
        assertEquals(ScreenSpots(false, listOf(1f, .3f, 6f, 1.5f)), decodeSpots("false;0.1;-0.2;4.5;0.5;1.0;0.3;6.0;1.5"))
        assertEquals(ScreenSpots(true, listOf(.1f, -.2f, 4.5f, .5f)), decodeSpots("true;0.1;-0.2;4.5;0.5;1.0;0.3;6.0;1.5"))
    }

    @Test fun bad_spots_start_afresh() {
        for (s in listOf(null, "", "true", "true;1;2", "true;1;2;5;NaN", "true;a;0;5;0;0;5", "true;NaN;0;5;0;0;5", "true;0;0;5;0;0;5;9", "true;0;0;5;1;0;0;5;NaN", "x;0;0;5;0;0;5"))
            assertEquals(START_SPOTS, decodeSpots(s))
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
