#pragma once
// The Quest's screen has one size, kScreenDeg wide at kScreenM (at 4:3; a 16:9 picture is as high); the strip moves it nearer or farther, and so it looks
// between kWidest and kNarrowest. The overlay is a sheet of 1440 x 1080 units around it, 879 of them from the eye at
// kScreenM: the HUD keeps its place by the picture (QuestHudLayout.kt has the same numbers).
#include <cmath>

namespace quest {

constexpr float kScreenDeg = 34, kScreenM = 5, kWidest = 60, kNarrowest = 25;

struct Quads { float pic_w, pic_h, ov_w, ov_h; };   // metres

// size_deg: how wide the 4:3 picture is. wide: 16:9, as high as that and so wider.
inline Quads quads(float size_deg, float distance_m, bool wide = false) {
    const float w = 2 * distance_m * std::tan(size_deg * 3.14159265f / 360), h = w * 3 / 4;
    return {wide ? h * 16 / 9 : w, h, distance_m * 1440 / 879, distance_m * 1080 / 879};
}

// How far the screen is when it looks `deg` wide.
inline float distance_for(float deg) {
    return quads(kScreenDeg, kScreenM).pic_w / 2 / std::tan(deg * 3.14159265f / 360);
}

}  // namespace quest
