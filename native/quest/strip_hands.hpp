#pragma once
// What the hands do to the strip by the Quest's picture: a raised hand pointing at the picture shows it, a pinch on it
// drags the picture, records, fades the room, pins it or brings it back in front, and one on the picture's corner resizes it. A pinch on the video opens the sliders over it. A pinch on the HUD takes it to another side.
// Pure logic, no OpenXR (native/tests/quest_strip_test.cpp). Metres, in the room (y up); the sheet's units.
#include <cstdint>

#include "quest/placement.hpp"

namespace quest {

// Where on the strip: opacity, the handle, Fixed / Follow, recentre (QuestBar.kt has the same numbers). Or on the HUD,
// or holding it over the side of the picture it would be dropped at (HudLayout.kt's Pos, in this order).
enum Zone { kNowhere = 0, kHandle = 1, kOpacity = 2, kFollow = 3, kDragging = 4, kDimming = 5, kRecentre = 6,
            kHud = 7, kHudLeft = 8, kHudRight = 9, kHudTop = 10, kHudBottom = 11,
            // the button that opens the sliders; the three of them (kSlider to kSlider3) pointed at, or one held (kSliding +
            // 0..2); the ratio under them, 4:3 or 16:9
            kPicture = 12, kSlider = 13, kSlider2 = 14, kSlider3 = 15, kSliding = 16, kNarrow = 19, kWide = 20,
            // a corner of the picture pointed at (kCorner to kCorner4), or held (kSizing + 0..3): + 1 the right one, + 2 the bottom one
            kCorner = 21, kCorner2 = 22, kCorner3 = 23, kCorner4 = 24, kSizing = 25,
            // the record button
            kRecord = 29 };
inline bool on_slider(Zone z) { return z >= kSlider && z < kSlider + 3; }
inline bool sliding(Zone z) { return z >= kSliding && z < kSliding + 3; }
inline bool on_corner(Zone z) { return z >= kCorner && z < kCorner + 4; }
inline bool hud_held(Zone z) { return z >= kHudLeft && z <= kHudBottom; }

struct HandIn {
    pointer::GestureHand hand;
    bool ray = false;   // the runtime gives one, from `from` along `dir`
    V3 from, dir;
};
// A hand as it is to be drawn.
struct Pointing {
    bool up = false, line = false, dot = false;   // dot: the line ends on the screen
    V3 from, to;
    Q screen;                                     // how the dot lies
};
struct HudBox { float l = 0, t = 0, r = 0, b = 0; };   // the sheet's units; empty: there is none
struct StripIn {
    float y;         // the strip's middle, the sheet's units
    bool room;       // the headset has passthrough
    float opacity;   // how strongly it shows now, 0: off
    HudBox hud = {};   // where the HUD is, not where it is being taken
    bool video = true;   // there is a picture to set, not the status card
    int look[3] = {};    // the sliders now: brightness, contrast, saturation, -100 to 100
    bool wide = false;   // the picture is 16:9
};
struct StripOut {
    bool shown = false;
    Zone zone = kNowhere;
    bool moved = false;   // the picture was left somewhere or in a size, or its mode changed: to be saved
    int opacity = -1;     // the room's, %, in steps of 5, when a held pinch comes to a new one
    bool sliders = false;   // the sliders are open: until a pinch closes them
    int look = -1, look_to = 0;   // the slider a held pinch has moved, and its new value
    int wide = -1;          // the ratio picked, when it is another: 1 is 16:9
    bool record = false;    // a pinch took the record button
    int hud = -1;         // the HUD was dropped at this side: Pos's number
    float x = 0, y = 0;   // where the hand has the HUD, while it holds it: the line's end, the sheet's units
};

class StripHands {
  public:
    // Each frame. hands[0] is the left, [1] the right. No `head`: its place is not known, and no hand counts. t: ns.
    StripOut update(const HandIn hands[2], const Pose* head, Hang& hang, const StripIn& in, int64_t t);
    // The room moved under the hands: a drag ends where it is.
    void drop();
    bool holding() const { return held_by_ >= 0; }
    const Pointing& pointing(int i) const { return pointing_[i]; }

  private:
    struct Hand {
        bool pinched = true, seen_open = false;   // back already pinched (the menu's own pinch) it takes nothing
        Zone last = kNowhere;                     // what it last pointed at, and when
        int64_t last_t = 0;
    } hand_[2];
    Pointing pointing_[2];

    int held_by_ = -1;   // the hand that holds something
    Zone took_ = kHandle, side_ = kHudTop;   // what: kHandle, kOpacity, kHud, a slider or a corner; and the side the HUD is held over
    bool left_ = false;   // left_: a drag or a resize ended since the last update's answer
    V3 palm_;            // the holding hand's, smoothed
    Drag drag_;
    Resize resize_;
    float dim_yaw_ = 0, dim_from_ = 0;
    int dim_at_ = 0;
    bool sliders_ = false;   // open

    bool dotted_ = false;   // dot_ is from the last frame
    float dot_x_ = 0, dot_y_ = 0;
    int64_t t_ = 0, shown_until_ = 0;
};

}  // namespace quest
