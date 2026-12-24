#pragma once
// The Quest's screen has one size, kScreenDeg wide at kScreenM; the strip moves it nearer or farther, and so it looks
// between kWidest and kNarrowest. The overlay is a sheet of 1440 x 1080 units around it, 879 of them from the eye at
// kScreenM: the HUD keeps its place by the picture (QuestHudLayout.kt has the same numbers).
#include <cmath>

namespace quest {

constexpr float kScreenDeg = 34, kScreenM = 5, kWidest = 60, kNarrowest = 25;

struct Quads { float pic_w, pic_h, ov_w, ov_h; };   // metres

inline Quads quads(float size_deg, float distance_m) {
    const float w = 2 * distance_m * std::tan(size_deg * 3.14159265f / 360);
    return {w, w * 3 / 4, distance_m * 1440 / 879, distance_m * 1080 / 879};
}

// How far the screen is when it looks `deg` wide.
inline float distance_for(float deg) {
    return quads(kScreenDeg, kScreenM).pic_w / 2 / std::tan(deg * 3.14159265f / 360);
}

}  // namespace quest
