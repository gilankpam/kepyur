package com.kepyur.app

import com.kepyur.app.QuestMenuActivity.Page
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test

class QuestMenuRulesTest {
    // the pinch or ≡: Settings is reachable with no radio (the view's distance and size before the adapter is in)
    @Test fun ask_while_running_opens_channels() = assertEquals(Page.CHANNELS, pageOnMenuAsk(running = true, cardButtons = false))
    @Test fun ask_with_a_card_that_needs_a_button_opens_it() = assertEquals(Page.CARD, pageOnMenuAsk(running = false, cardButtons = true))
    @Test fun ask_with_no_radio_opens_settings() = assertEquals(Page.SETTINGS, pageOnMenuAsk(running = false, cardButtons = false))

    @Test fun back_from_settings_while_running_is_channels() = assertEquals(Page.CHANNELS, pageAfterSettings(running = true, cardButtons = false))
    @Test fun back_from_settings_to_the_card() = assertEquals(Page.CARD, pageAfterSettings(running = false, cardButtons = true))
    @Test fun back_from_settings_with_nothing_else_closes() = assertNull(pageAfterSettings(running = false, cardButtons = false))

    // the start screen wanted by a status: never pulls the user out of Settings or Tune
    @Test fun panel_takes_an_empty_or_card_window() {
        assertEquals(true, panelMayTake(null))
        assertEquals(true, panelMayTake(Page.CARD))
        assertEquals(true, panelMayTake(Page.CHANNELS))
        assertEquals(false, panelMayTake(Page.SETTINGS))
        assertEquals(false, panelMayTake(Page.TUNE))
    }

    @Test fun recordings_go_back_to_where_they_were_opened() {
        assertEquals(Page.CHANNELS, pageAfterRecordings(Page.CHANNELS, running = true))
        assertEquals(Page.SETTINGS, pageAfterRecordings(Page.SETTINGS, running = true))
        assertEquals(Page.SETTINGS, pageAfterRecordings(Page.CHANNELS, running = false))   // the adapter went meanwhile
        assertEquals(Page.SETTINGS, pageAfterRecordings(null, running = false))
    }

    @Test fun recordings_stay_open_when_the_radio_goes_or_wants_its_list() {
        assertEquals(false, panelMayTake(Page.RECORDINGS)); assertEquals(false, panelMayClose(Page.RECORDINGS))
        for (p in listOf(null, Page.CHANNELS, Page.TUNE, Page.SETTINGS, Page.CARD)) assertEquals("$p", true, panelMayClose(p))   // as before
    }
}
