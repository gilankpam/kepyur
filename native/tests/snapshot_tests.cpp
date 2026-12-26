// kp_snapshot_tests: the picture a scan step keeps of the video it finds (check_video, snapshot.h), from FM signals
// made here (ctest: "snapshot").
#include <algorithm>
#include <cmath>

#include "decoder_tests.h"
#include "snapshot.h"
#include "spectrum.h"

// a 4 x 2 picture to 2 x 1: each half its own mean, and opaque though the decoder's fourth byte is 0
static void shrinks_by_the_mean() {
  const std::vector<uint8_t> px{0, 0, 0, 0, 100, 0, 0, 0, 10, 20, 30, 0, 10, 20, 30, 0,
                                0, 0, 0, 0, 100, 0, 0, 0, 10, 20, 30, 0, 10, 20, 30, 0};
  CHECK((shrink_rgba(px.data(), 4, 2, 2, 1) == std::vector<uint8_t>{50, 0, 0, 255, 10, 20, 30, 255}));
}

// the discriminator's output (MHz at 20 MS/s) back into the FM signal it came from
static std::vector<cf> on_the_air(const Signal &s) {
  std::vector<cf> x(s.d.size());
  double ph = 0;
  for (size_t i = 0; i < x.size(); i++) {
    ph = std::remainder(ph + 2 * M_PI * s.d[i] / 20.0, 2 * M_PI);
    x[i] = cf(static_cast<float>(1000 * std::cos(ph)), static_cast<float>(1000 * std::sin(ph)));
  }
  return x;
}

static cf noise(Noise &n) {
  const auto [i, q] = n.normal2(1000);
  return cf(static_cast<float>(i), static_cast<float>(q));
}

static void a_scan_step_has_a_picture() {
  for (const Tv *tv : kBothTv) {
    const auto x = on_the_air(bar_video(*tv, 0.12));
    const VideoCheck v = check_video(x.data(), x.size(), kFs, 0);
    CHECK(v.video);
    CHECK(v.picture.size() == static_cast<size_t>(kSnapWidth) * kSnapHeight * 4);
    if (v.picture.empty()) continue;
    int lo = 255, hi = 0;  // the bars, along the middle row
    for (int px = 0; px < kSnapWidth; px++) {
      const int g = v.picture[4 * (kSnapHeight / 2 * kSnapWidth + px) + 1];
      lo = std::min(lo, g), hi = std::max(hi, g);
    }
    CHECK(hi - lo > 80);
  }
}

// good at 90 ms, noise after it: still video, as when the check stopped there
static void a_bad_end_does_not_lose_the_channel() {
  auto x = on_the_air(bar_video(kNtscTv, 0.18));
  Noise n{1};
  for (size_t i = static_cast<size_t>(0.09 * kFs); i < x.size(); i++) x[i] = noise(n);
  CHECK(check_video(x.data(), x.size(), kFs, 0).video);
}

static void no_video_no_picture() {
  std::vector<cf> x(static_cast<size_t>(0.12 * kFs));
  Noise n{1};
  for (cf &c : x) c = noise(n);
  const VideoCheck v = check_video(x.data(), x.size(), kFs, 0);
  CHECK(!v.video);
  CHECK(v.picture.empty());
}

int main() {
  shrinks_by_the_mean();
  a_scan_step_has_a_picture();
  a_bad_end_does_not_lose_the_channel();
  no_video_no_picture();
  std::printf("%d checks, %d failed\n", g_checks, g_failed);
  return g_failed ? 1 : 0;
}
