// kepyur: a small picture of a channel, for the scan's list.
#pragma once

#include <cstdint>
#include <vector>

namespace kp {

// 4:3, as the camera's picture is.
constexpr int kSnapWidth = 240, kSnapHeight = 180;

// The RGBA picture src (w x h) at dw x dh, no larger than it: each pixel the mean of those it covers, and opaque
// (a decoder's Frame leaves the fourth byte 0).
std::vector<uint8_t> shrink_rgba(const uint8_t *src, int w, int h, int dw, int dh);

}  // namespace kp
