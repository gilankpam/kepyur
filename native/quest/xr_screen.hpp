// From kestrel-gnd (platform/quest), by its author; licensed GPL-2.0 here as part of Kepyur.
#pragma once
// The Quest's screen: OpenXR, two quads that go with the head (VIEW space), as goggles show a picture, or hang in
// the room (LOCAL space).
// Under, the picture: an Android-surface swapchain the radio's Renderer draws into
// (Native.setSurface). Over it, the overlay: another, which a VirtualDisplay showing the phone's
// own views draws into (QuestActivity). The compositor reads both itself: no frame of ours copies.
//
// One thread makes it and calls frame(); set_view, follow_video and take_menu from any thread.
#include <jni.h>

#include <memory>

#include "quest/placement.hpp"
#include "quest/strip_hands.hpp"

namespace quest {

class XrScreen {
  public:
    XrScreen();
    ~XrScreen();   // on the thread that made it, attached to the JVM
    // OpenXR for the activity: false (logged) if it, or a surface swapchain, cannot be had.
    bool init(JavaVM* vm, jobject activity);
    // The two layers' Surfaces (global refs; the picture's 1920 x 1080, the overlay's 1920 x 1440), made by init.
    jobject picture_surface() const;
    jobject overlay_surface() const;
    // One frame: the runtime's events, then the layers. False once the session is over (the user
    // quit the app) or failed. Sleeps 10 ms while the session is not running (Home, headset off).
    bool frame();
    // Passthrough around the picture or black, how strongly it shows (0-1, over black); from the next frame.
    void set_view(bool passthrough, float opacity);
    // Where the screen was left. Before the first frame.
    void set_spots(Spots s);
    // Where it has been left since: true once for each time. frame()'s thread.
    bool take_spots(Spots& out);
    // What the hands go by, its room and opacity left out (set_view has them). Any thread.
    void set_strip(const StripIn& in);
    // The menu window is open: the hands are Horizon's, neither drawn nor followed here. Any thread.
    void set_menu_open(bool open);
    // The strip, for the overlay to draw: whether it shows, and what is pointed at. frame()'s thread, as the next.
    StripOut strip() const;
    // The room's opacity a hand has set, %, once each (0: off); -1: none.
    int take_opacity();
    // The side a hand has dropped the HUD at (StripOut::hud), once each; -1: none.
    int take_hud();
    // The slider a hand has moved (StripOut::look) and its value, once each.
    bool take_look(int& which, int& to);
    // The ratio a hand has picked, once each: 1 is 16:9; -1: none.
    int take_wide();
    // A pinch took the record button, once each.
    bool take_record();
    // The camera's rate (pictures a second, 0: not known): the headset's refresh follows it.
    void follow_video(int fps);
    // From a picture posted to its layer until the panel lights it (ms, from one headset's measurement; 0 before
    // the first frame): the latency's "screen" stage.
    float screen_ms() const;
    // The left hand pinched with its palm toward the eyes, or the left controller's menu button:
    // true once per gesture or press.
    bool take_menu();
    // Whether the headset has passthrough; fixed once init has returned.
    bool passthrough_available() const;

  private:
    struct Impl;
    std::unique_ptr<Impl> d_;
};

}  // namespace quest
