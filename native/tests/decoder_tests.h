// What the tests share: plain checks, as in radio_tests.cpp, noise, and a test signal made here, as the decoder gets it.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <utility>
#include <vector>

#include "video.h"

using namespace kp;

inline int g_checks = 0, g_failed = 0;
#define CHECK(c)                                                                  \
  do {                                                                            \
    g_checks++;                                                                   \
    if (!(c)) {                                                                   \
      g_failed++;                                                                 \
      std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #c);  \
    }                                                                             \
  } while (0)

// A case's numbers are printed when it failed, or for all cases with KP_TEST_VERBOSE set.
inline bool shown(bool ok) { return !ok || std::getenv("KP_TEST_VERBOSE"); }

// Noise that is the same from run to run: numbers spread evenly over [0, 1) (xorshift), and pairs of normal ones
// with the standard deviation sd (Box-Muller).
struct Noise {
  uint64_t x;
  double uniform() {
    x ^= x << 13;
    x ^= x >> 7;
    x ^= x << 17;
    return static_cast<double>(x >> 11) * (1.0 / 9007199254740992.0);
  }
  std::pair<double, double> normal2(double sd) {
    const double r = sd * std::sqrt(-2 * std::log(1 - uniform())), ph = 2 * M_PI * uniform();
    return {r * std::cos(ph), r * std::sin(ph)};
  }
};

// ---------------------------------------------------------------------------------------- the signal
// A grey picture as the decoder gets it: discriminator output in MHz at 20 MS/s, sync at the low end. Interlaced,
// with the vertical interval's equalising and broad pulses; no colour, no noise. NTSC, unless PAL is asked for (Tv).
constexpr double kFs = 20e6, kUs = kFs * 1e-6, kT = 63.5556 * kUs;  // samples
constexpr float kTip = -2.f, kBlank = 0.f, kGrey = 1.5f;
constexpr int kHalfLinesPerField = 525;

// A standard as the signals here are made to it (microseconds: after the hsync's edge).
struct Tv {
  const VideoStd &std;    // the decoder's name for it, and its picture window
  double line_us;
  int per_field;          // half lines in a field (odd: interlaced, each field half a line off the one before)
  int eq, broad;          // the vertical interval's half lines: equalising pulses, broad ones, equalising ones again
  double pic0, pic1;      // the picture on a line
  double sub_hz;          // colour: the subcarrier ...
  double burst0, burst1;  // ... its burst on the back porch ...
  bool v_switch;          // ... and PAL's way with it: V the other way round on every second line, and the burst 45
                          // degrees either side of the reference to say which
  // ... with so many half lines in a field (an even number: fields that are all alike)
  constexpr Tv fields_of(int half_lines) const {
    Tv t = *this;
    t.per_field = half_lines;
    return t;
  }
  // How many fields so many seconds of it hold.
  constexpr double fields(double seconds) const { return seconds * 1e6 / (line_us * per_field / 2); }
};
inline constexpr Tv kNtscTv{kNtsc, 63.5556, kHalfLinesPerField, 6, 6, 9.4, 62.0, 3.579545e6, 5.3, 7.8, false};
inline constexpr Tv kPalTv{kPal, 64.0, 625, 5, 5, 10.5, 62.5, 4433618.75, 5.6, 7.85, true};
inline constexpr const Tv *kBothTv[] = {&kNtscTv, &kPalTv};
struct Signal {
  std::vector<float> d;
  // [from, to) in samples, as far as it lies inside the signal
  void put(double from, double to, float level) {
    const int64_t a = std::max<int64_t>(0, std::llround(from));
    const int64_t b = std::min<int64_t>(static_cast<int64_t>(d.size()), std::llround(to));
    for (int64_t i = a; i < b; i++) d[i] = level;
  }
};

// seconds of it. late(line): how many samples after its place on the grid that line (counted from the start)
// begins, for a transmitter whose line timing steps. damage(signal, line, start): called for every picture line
// once the signal is complete, with the sample its hsync begins at.
inline Signal video(double seconds, const std::function<double(int64_t)> &late,
                    const std::function<void(Signal &, int64_t, double)> &damage, const Tv &tv = kNtscTv) {
  const double T = tv.line_us * kUs;  // samples
  Signal s;
  s.d.assign(static_cast<size_t>(seconds * kFs), kBlank);
  const int64_t half_lines = static_cast<int64_t>(s.d.size() / (T / 2)) + 2;
  const auto at = [&](int64_t g) { return g * (T / 2) + late(g / 2); };
  const auto vertical = [&](int64_t g) { return g % tv.per_field < 2 * tv.eq + tv.broad; };
  for (int64_t g = 0; g < half_lines; g += 2)  // the picture of every line
    s.put(at(g) + tv.pic0 * kUs, at(g) + tv.pic1 * kUs, kGrey);
  for (int64_t g = 0; g < half_lines; g++) {  // the pulses
    const double t = at(g);
    if (vertical(g)) {
      const int in = static_cast<int>(g % tv.per_field);
      s.put(t, t + T / 2, kBlank);
      s.put(t, t + (in >= tv.eq && in < tv.eq + tv.broad ? T / 2 - 4.7 * kUs : 2.3 * kUs), kTip);
    } else if (g % 2 == 0) {
      s.put(t, t + 4.7 * kUs, kTip);
    }
  }
  if (damage)
    for (int64_t g = 0; g < half_lines; g += 2)
      if (!vertical(g) && !vertical(g + 1) && !vertical(g - 1)) damage(s, g / 2, at(g));
  return s;
}

inline double on_the_grid(int64_t) { return 0; }

// A picture that differs from line to line, across each line, and from one field to the next (diagonal stripes
// moving down), so that a line out of place or a frame's line from the wrong field shows.
inline Signal moving_stripes(double seconds, const Tv &tv = kNtscTv) {
  return video(seconds, on_the_grid, [&](Signal &s, int64_t line, double start) {
    for (double us = tv.pic0; us < tv.pic1; us += 0.05) {
      const double ph = us * 0.9 + static_cast<double>(line) * 0.71;
      s.put(start + us * kUs, start + (us + 0.05) * kUs, static_cast<float>(0.3 + 4.0 * (0.5 + 0.5 * std::sin(ph))));
    }
  }, tv);
}

// The clean signal in colour, every line alike: a burst on the back porch, and across the picture what paint(us)
// gives for the place us microseconds after the hsync's edge: brightness (MHz), and U and V on the subcarrier (MHz
// each way), against the burst. NTSC's subcarrier makes 227.5 cycles a line, PAL's 283.75, with V the other way
// round on every second line and the burst 45 degrees either side of the reference to say which. burst_share: the
// burst's size, of a whole one's.
struct Yuv {
  double y, u, v;
};
inline Signal colour_video(const Tv &tv, double seconds, const std::function<Yuv(double)> &paint,
                           double burst_share = 1) {
  const double sub = 2 * M_PI * tv.sub_hz / kFs;  // the subcarrier, rad a sample
  const double burst = burst_share * 0.5 * (kBlank - kTip);  // (a whole one: half the sync depth each way)
  return video(seconds, on_the_grid, [&](Signal &s, int64_t line, double start) {
    const auto at = [&](double us) {
      return std::min(static_cast<int64_t>(s.d.size()), static_cast<int64_t>(std::llround(start + us * kUs)));
    };
    const double sw = tv.v_switch && line % 2 ? -1 : 1;  // V's sign on this line
    const double swing = tv.v_switch ? sw * M_PI / 4 : 0;
    for (int64_t i = at(tv.burst0); i < at(tv.burst1); i++)
      s.d[i] += static_cast<float>(burst * std::cos(sub * i - swing));
    for (int64_t i = at(tv.pic0); i < at(tv.pic1); i++) {
      const Yuv c = paint((static_cast<double>(i) - start) / kUs);
      s.d[i] = static_cast<float>(c.y - c.u * std::cos(sub * i) + sw * c.v * std::sin(sub * i));
    }
  }, tv);
}

// Five bars of flat colour, the last one white, on every line.
inline constexpr Yuv kBars[] = {{3.0, 0.5, 0}, {2.0, 0, 0.5}, {2.5, -0.4, -0.4}, {1.0, 0.3, -0.3}, {3.5, 0, 0}};
inline constexpr double kBarUs = 10, kBar0 = 10;  // each this wide, the first from here, microseconds after the hsync's edge
// ... so many seconds of them in a standard, with the burst and the colours at a share of their size (the same
// colours: colour is drawn against the burst)
inline Signal bar_video(const Tv &tv, double seconds, double share = 1) {
  return colour_video(tv, seconds, [share](double us) {
    const int bar = static_cast<int>((us - kBar0) / kBarUs);
    if (us < kBar0 || bar >= 5) return Yuv{0.4, 0, 0};
    return Yuv{kBars[bar].y, share * kBars[bar].u, share * kBars[bar].v};
  }, share);
}
