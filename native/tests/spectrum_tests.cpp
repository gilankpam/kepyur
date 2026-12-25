// kp_spectrum_tests: the band picture (BandMap, find_carriers) from scan steps made here, on kepyur's scan grid
// (ctest: "spectrum"). Ported from fpvDROID's native/tests/spectrum_tests.cpp. Plain checks.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <random>
#include <vector>

#include "live_snr.h"
#include "spectrum.h"

using namespace kp;

static int g_checks = 0, g_failed = 0;
#define CHECK(c)                                                                  \
  do {                                                                            \
    g_checks++;                                                                   \
    if (!(c)) {                                                                   \
      g_failed++;                                                                 \
      std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #c);  \
    }                                                                             \
  } while (0)

// ---------------------------------------------------------------------------------------- the air
struct Tx {
  double mhz, width_mhz;
  float db;   // over the noise
  bool flat;  // digital (a flat top, steep sides); else an FM video hump
};

static constexpr double kFs = 40e6, kUse = 16.5e6;  // a step's sample rate and the span of it used (kepyur: kEdge, radio/watch_analog.cpp)

// One retune's spectrum as the radio takes it: 40 MS/s, 1024 bins (fftshifted, dB), centred on the hardware centre
// centre_hz, with a gain of its own (the chip's AGC), the chip's passband (its floor 3.5 dB down at +-16.5 MHz) and
// noise.
static std::vector<float> step_db(const std::vector<Tx> &air, double centre_hz, float gain, std::mt19937 &rng) {
  constexpr int kN = 1024;
  std::normal_distribution<float> noise(0, 1);
  std::vector<float> db(kN);
  for (int i = 0; i < kN; i++) {
    const double off = (i - kN / 2) * kFs / kN, f = (centre_hz + off) / 1e6;
    double p = 1.0;  // the noise, linear
    for (const auto &s : air) {
      const double x = (f - s.mhz) / (s.width_mhz / 2), lvl = std::pow(10.0, s.db / 10);
      p += s.flat ? (std::fabs(x) < 1 ? lvl : 0) : lvl * std::exp(-x * x * 1.6);
    }
    db[i] = static_cast<float>(10 * std::log10(p) + gain + bw40_passband_db(off) + 0.3 * noise(rng));
  }
  return db;
}

// kepyur's scan (radio.cpp): one grid, 20 MHz steps 5652..5932 (15 of them), each step's +-16.5 MHz into the map
static BandMap scanned(const std::vector<Tx> &air, int passes, unsigned seed = 3) {
  std::mt19937 rng(seed);
  std::uniform_real_distribution<float> gain(-6, 6);
  BandMap map(5300e6, 6000e6, 0.5e6);  // kepyur: the band picture grid
  int64_t t = 1000;
  for (int pass = 0; pass < passes; pass++) {
    for (int k = 0; k < 15; k++) {
      const double c = (5652 + 20 * k) * 1e6;
      const float g = gain(rng);
      const std::vector<float> db = step_db(air, c, g, rng);
      map.add(smooth_db(db, kFs / db.size()), kFs, c, kUse, t);
      t += 180;
    }
  }
  return map;
}

static std::vector<Carrier> carriers_of(const BandMap &map) {
  double first = 0;
  const auto db = map.get(5635e6, 5955e6, &first);
  return find_carriers(db, first, map.bin_hz());
}

// the carrier nearest mhz, or nullptr
static const Carrier *at(const std::vector<Carrier> &cs, double mhz) {
  const Carrier *best = nullptr;
  for (const auto &c : cs)
    if (std::fabs(c.mhz - mhz) < 3 && (!best || std::fabs(c.mhz - mhz) < std::fabs(best->mhz - mhz))) best = &c;
  return best;
}

// ---------------------------------------------------------------------------------------- the tests
// Nothing on the air: the picture is the floor, everywhere (every step's gain and the chip's passband taken out), and
// nothing is found. No dips at the steps' DC points, which the other grid's steps see 15 MHz off their centres, where
// the passband is 2.8 dB down: left in, they read 2-2.5 dB under the bins around them.
// kepyur: its steps cover 5635.5..5948.5 (upstream's sweep 5635..5955), so the bins checked are 5636..5948.
static void the_floor_is_flat_and_empty() {
  const BandMap map = scanned({}, 4);
  double first = 0;
  const auto db = map.get(5636e6, 5948e6, &first);
  int unseen = 0;
  float lo = 1e9f, hi = -1e9f;
  for (float v : db) {
    if (v == BandMap::kNone) { unseen++; continue; }
    lo = std::min(lo, v);
    hi = std::max(hi, v);
  }
  CHECK(unseen == 0);   // the DC points of one pass are seen by the next
  CHECK(lo > -1 && hi < 1.5f);
  float dip = 0;  // the deepest 1.5 MHz (3 bins) under the median of the 13.5 MHz (27 bins) around it
  for (size_t i = 12; unseen == 0 && i + 15 <= db.size(); i++) {
    std::vector<float> around(db.begin() + static_cast<long>(i) - 12, db.begin() + static_cast<long>(i) + 15);
    dip = std::min(dip, (db[i] + db[i + 1] + db[i + 2]) / 3 - median_of(around));
  }
  CHECK(dip > -0.6f);
  CHECK(carriers_of(map).empty());
}

// An analog transmitter and DJI's 20 MHz and 40 MHz channels: found where they are, as wide as they are.
static void signals_are_found_where_and_as_wide_as_they_are() {
  const auto cs = carriers_of(scanned({{5658.4, 12, 22, false}, {5735, 20, 25, true}, {5770, 40, 20, true}}, 4));
  CHECK(cs.size() == 3);
  const Carrier *analog = at(cs, 5658.4), *narrow = at(cs, 5735), *wide = at(cs, 5770);
  CHECK(analog && narrow && wide);
  if (narrow) CHECK(std::fabs(narrow->width_mhz - 20) < 2 && std::fabs(narrow->snr_db - 25) < 2);
  if (wide) CHECK(std::fabs(wide->width_mhz - 40) < 2 && std::fabs(wide->snr_db - 20) < 2);
  if (analog) CHECK(analog->width_mhz < 25);   // under the width that reads as one of DJI's wide modes
}

// A signal wider than a step's span (DJI O4 at 60 MHz, a weak 40 MHz one) leaves no noise in the steps inside it:
// their floor comes from the steps around them, and it is found whole, not as two edges.
static void a_signal_wider_than_a_step_is_found_whole() {
  auto cs = carriers_of(scanned({{5794.5, 60, 18, true}}, 4));
  CHECK(cs.size() == 1);
  if (!cs.empty()) CHECK(std::fabs(cs[0].mhz - 5794.5) < 1.5 && std::fabs(cs[0].width_mhz - 60) < 2);
  cs = carriers_of(scanned({{5878, 40, 12, true}}, 4));
  CHECK(cs.size() == 1);
  if (!cs.empty()) CHECK(std::fabs(cs[0].mhz - 5878) < 1.5 && std::fabs(cs[0].width_mhz - 40) < 2);
}

// Bins not seen again within the time asked are forgotten; a gap of up to 3 MHz between seen bins is bridged.
static void forget_and_bridge() {
  BandMap map(5600e6, 5700e6, 0.5e6);
  std::vector<float> db(1024, 0.f);  // flat: its own smoothing
  map.add(db, 40e6, 5650e6, 16.5e6, 1000);
  double first = 0;
  auto out = map.get(5640e6, 5660e6, &first);
  bool all = true;
  for (float v : out) all = all && v != BandMap::kNone;
  CHECK(all);  // the DC point (+-0.75 MHz) is left out of the step, and bridged
  map.forget(5600e6, 5700e6, 2000);
  out = map.get(5640e6, 5660e6, &first);
  bool none = true;
  for (float v : out) none = none && v == BandMap::kNone;
  CHECK(none);
}

// The live SNR against the reading of every FFT that fits its 12 ms, at the three rates, on an FM carrier that swings as
// a picture's does: the same to a dB, for an FFT every 205 us, never two readings' worth at once, twice a second.
static void the_live_snr_reads_the_same_for_less() {
  for (const double fs : {10e6, 20e6, 40e6}) {
    for (const double noise_db : {-20.0, 0.0}) {
      constexpr size_t kBank = 8192;
      const size_t n = static_cast<size_t>(0.012 * fs / kBank + 1) * kBank;
      std::mt19937 rng(5);
      std::normal_distribution<float> noise(0, static_cast<float>(std::pow(10, noise_db / 20) * std::sqrt(0.5)));
      std::vector<cf> x(n);
      double ph = 0;
      for (size_t i = 0; i < n; i++) {
        ph = std::remainder(ph + 2 * M_PI * (1.5e6 * std::sin(2 * M_PI * 15700 * static_cast<double>(i) / fs)) / fs, 2 * M_PI);
        x[i] = cf(static_cast<float>(std::cos(ph)) + noise(rng), static_cast<float>(std::sin(ph)) + noise(rng));
      }
      Psd all(1024);
      all.add(x.data(), n);
      const float want = carrier_snr(all.db(), fs, std::min(8e6, 0.4 * fs));
      LiveSnr live;
      size_t asked = 0, most = 0;
      std::optional<float> got;
      for (size_t at = 0; at < n; at += kBank) {
        CHECK(!got);
        const size_t before = asked;
        got = live.block(kBank, fs, 1000, [&](size_t i) { return asked++, x[at + i]; });
        most = std::max(most, asked - before);
      }
      CHECK(got && std::fabs(*got - want) < 1);
      if (got) std::printf("  %.0f MS/s: live SNR %.1f dB, of every FFT %.1f\n", fs / 1e6, *got, want);
      CHECK(asked / LiveSnr::kN <= 62 && most <= 1024 * static_cast<size_t>(40e6 / fs));
      const auto again = [&](int64_t t) {
        const size_t before = asked;
        live.block(kBank, fs, t, [&](size_t i) { return asked++, x[i]; });
        return asked > before;
      };
      CHECK(!again(1499) && again(1500));
      live.block(n, fs, 1500, [&](size_t i) { return x[i]; });  // (that one ended)
      CHECK(!again(1501));
      live.restart();
      CHECK(again(1501));
    }
  }
}

int main() {
  the_live_snr_reads_the_same_for_less();
  the_floor_is_flat_and_empty();
  signals_are_found_where_and_as_wide_as_they_are();
  a_signal_wider_than_a_step_is_found_whole();
  forget_and_bridge();
  std::printf("%d checks, %d failed\n", g_checks, g_failed);
  return g_failed ? 1 : 0;
}
