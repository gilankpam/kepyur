#pragma once
// When to ask Horizon to hide its boundary (XR_META_boundary_visibility): while the room shows, so the user can walk
// about in it. Pure logic, no OpenXR (native/tests/quest_boundary_test.cpp).

namespace quest {

struct BoundaryAsk {
    bool hidden = false;   // as Horizon last said
    // What to ask for now: 1 to hide it, 0 to show it, -1 nothing. `now` in seconds. A new wish goes out at once; one
    // refused (no frame with the room in it has been shown yet) or not answered goes again after a while.
    int next(bool room, double now) {
        if (room == hidden || (room == asked_ && now < again_)) return -1;
        asked_ = room;
        again_ = now + 0.25;
        return room;
    }

  private:
    bool asked_ = false;
    double again_ = 0;
};

}  // namespace quest
