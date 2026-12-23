#pragma once
// The Quest's two head-locked layers from Settings › Quest view: the picture (4:3) is size_deg wide at
// distance_m; the overlay is a sheet of 1440 x 1080 units, 879 of them from the eye, so it covers the same
// view whatever the picture's size, and the HUD keeps its own around it (QuestHudLayout.kt has the same numbers).
#include <cmath>

namespace quest {

struct Quads { float pic_w, pic_h, ov_w, ov_h; };   // metres

inline Quads quads(float size_deg, float distance_m) {
    const float w = 2 * distance_m * std::tan(size_deg * 3.14159265f / 360);
    return {w, w * 3 / 4, distance_m * 1440 / 879, distance_m * 1080 / 879};
}

}  // namespace quest
