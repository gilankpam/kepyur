// The analog path in 16-bit floats (half.h) against the same in 32-bit ones, on the same samples: the combiner, and the
// front end with its decoder (mixer, halfband, filters, carrier follower, discriminator, comb, noise filter). Only an
// arm64 core with FP16 has the 16-bit code, so a PC runs this in an emulator: scripts/test-half.sh, which is ctest `half`.
#include "cases.h"
#include "combine.h"
#include "decoder_tests.h"
#include "half.h"
#include "live_snr.h"

#if !defined(__aarch64__)
#error "arm64 only: scripts/test-half.sh builds it"
#endif
#if defined(__ANDROID__)
// (a static program has no liblog)
extern "C" int __android_log_write(int, const char *, const char *text) { return std::fprintf(stderr, "%s\n", text); }
#endif

// A signal on its carrier at fs, `above` MHz over the stream's middle, in the ADC's integers: white noise
// cnr_db under it in the whole stream.
static std::vector<int16_t> adc(const Signal &s, double fs, double cnr_db, double above, unsigned seed, double turn) {
  const size_t times = static_cast<size_t>(fs / kFs);
  std::vector<int16_t> x(2 * s.d.size() * times);
  constexpr double kAmp = 300;
  Noise noise{0x2545f4914f6cdd1dull + seed};
  const double sd = kAmp * std::sqrt(0.5 / std::pow(10, cnr_db / 10));
  double ph = turn;
  for (size_t i = 0; i < x.size() / 2; i++) {
    ph = std::remainder(ph + 2 * M_PI * (s.d[i / times] + above) * 1e6 / fs, 2 * M_PI);
    const auto [r, q] = noise.normal2(sd);
    x[2 * i] = static_cast<int16_t>(std::lround(kAmp * std::cos(ph) + r + 5));  // (and a DC)
    x[2 * i + 1] = static_cast<int16_t>(std::lround(kAmp * std::sin(ph) + q - 3));
  }
  return x;
}

static Signal still_grey(double seconds) { return video(seconds, on_the_grid, nullptr); }

// Two antennas combined: from integers into 16-bit floats, with every fourth bank the 32-bit way (the radio may
// take turns), against 32-bit throughout. The live SNR reads the same in both.
static void the_combiner() {
  constexpr size_t kBank = 8192;
  const Signal grey = still_grey(0.02);
  const std::vector<int16_t> a = adc(grey, 40e6, 3, -6, 1, 0), b = adc(grey, 40e6, 0, -6, 2, 2.1);
  Combiner c16(0, false, 40e6, -6e6), c32(0, false, 40e6, -6e6);
  std::vector<cf> xa(kBank), xb(kBank);
  std::vector<int16_t> x[4];
  for (auto &v : x) v.resize(kBank);
  std::vector<uint16_t> r(kBank + 8), q(kBank + 8);
  double worst = 0, size = 0;
  size_t halves = 0;
  LiveSnr s16, s32;
  std::optional<float> db16, db32;
  for (size_t bank = 0; (bank + 1) * kBank <= a.size() / 2; bank++) {
    for (size_t i = 0; i < kBank; i++) {
      const size_t j = 2 * (bank * kBank + i);
      x[0][i] = a[j], x[1][i] = a[j + 1], x[2][i] = b[j], x[3][i] = b[j + 1];
      xa[i] = cf(a[j], a[j + 1]), xb[i] = cf(b[j], b[j + 1]);
    }
    if (bank % 4 == 3) {
      std::vector<cf> ya = xa;
      c16.process(ya.data(), xb.data(), kBank);
      c32.process(xa.data(), xb.data(), kBank);
      for (size_t i = 0; i < kBank; i++) worst = std::max<double>(worst, std::abs(ya[i] - xa[i]));
      if (const auto v = s16.block(kBank, 40e6, 0, [&](size_t i) { return ya[i]; })) db16 = v;
      if (const auto v = s32.block(kBank, 40e6, 0, [&](size_t i) { return xa[i]; })) db32 = v;
      continue;
    }
    CHECK(c16.halves(kBank));
    const int16_t *const p[4] = {x[0].data(), x[1].data(), x[2].data(), x[3].data()};
    c16.process(p, kBank, r.data(), q.data());
    c32.process(xa.data(), xb.data(), kBank);
    for (size_t i = 0; i < kBank; i++) {
      worst = std::max<double>(worst, std::abs(cf(half::to32(r[i]), half::to32(q[i])) - xa[i]));
      size = std::max<double>(size, std::abs(xa[i]));
    }
    if (const auto v = s16.block(kBank, 40e6, 0, [&](size_t i) { return cf(half::to32(r[i]), half::to32(q[i])); })) db16 = v;
    if (const auto v = s32.block(kBank, 40e6, 0, [&](size_t i) { return xa[i]; })) db32 = v;
    halves++;
  }
  CHECK(db16 && db32 && *db32 > 5 && std::fabs(*db16 - *db32) < 0.05);
  const bool ok = halves > 50 && size > 300 && worst < 2;
  CHECK(ok);
  if (shown(ok)) std::fprintf(stderr, "  combiner: %.2f ADC steps apart at most, of %.0f (%zu banks)\n", worst, size, halves);
}

// One stream through two front ends, each with its decoder: what demod() gives, and the pictures.
// most: the MHz rms they may be apart, a half more than they are. look: the picture's brightness, contrast and
// saturation. most_apart: how far apart the pictures may be, of 255 on the mean.
static void front_end(double fs, double cnr_db, bool boost, double most, const Signal &s = still_grey(0.2),
                      PictureOpts look = {}, double most_apart = 0.1) {
  const double above = fs >= 40e6 ? -6 : 1.5;
  const std::vector<int16_t> x = adc(s, fs, cnr_db, above, 3, 0);
  look.hold_torn = look.noise_filter = boost;
  look.notes = true;
  DecoderOpts o;
  o.follow_carrier = o.ridge = o.clicks = boost;
  o.channel_filter_in = true;  // (in from the start, not once the sync has shown its noise)
  std::vector<std::vector<uint8_t>> pics[2];
  const auto make = [&](bool half) {
    o.half_floats = half;
    return FrontEnd(fs, above * 1e6, [&pics, half](const Frame &f) {
      if (f.finished()) pics[half].emplace_back(f.data, f.data + static_cast<size_t>(f.width) * f.height * 4);
    }, o, look);
  };
  FrontEnd fe32 = make(false), fe16 = make(true);
  CHECK(fe16.takes_halves() == (fs >= 40e6) && !fe32.takes_halves());
  std::vector<cf> in;
  std::vector<float> d32, d16;
  std::vector<uint8_t> n32, n16;
  std::vector<uint16_t> r, q;
  double sum = 0;
  size_t n = 0, far = 0, read = 0, read_apart = 0;
  for (size_t at = 0; at < x.size() / 2; at += 8192) {
    const size_t m = std::min<size_t>(8192, x.size() / 2 - at);
    in.resize(m), r.assign(m + 8, 0), q.assign(m + 8, 0);
    for (size_t i = 0; i < m; i++) {
      in[i] = cf(x[2 * (at + i)], x[2 * (at + i) + 1]);
      r[i] = half::to16(in[i].real()), q[i] = half::to16(in[i].imag());
    }
    fe32.demod(in.data(), m, d32, &n32);
    if (fe16.takes_halves() && at / 8192 % 4 != 3) fe16.demod_halves(r.data(), q.data(), m, d16, &n16);  // (as the radio)
    else fe16.demod(in.data(), m, d16, &n16);
    CHECK(d16.size() == d32.size());
    // (the notes' reading of the carrier over the noise, whole dB)
    const std::vector<uint8_t> &o16 = fe16.readings().over, &o32 = fe32.readings().over;
    CHECK(o16.size() == o32.size() && o16.size() == (d16.size() + BlockReadings::kStep - 1) / BlockReadings::kStep);
    for (size_t i = 0; i < std::min(o16.size(), o32.size()); i++) read += o32[i] != RowNote::kUnknown, read_apart += std::abs(o16[i] - o32[i]) > 1;
    // (Counted by themselves, those far apart: the follower's filters are a dB apart each, and where one side reads 7.99
    // dB and the other 8.00 a chunk goes through neighbouring ones.)
    for (size_t i = 0; i < std::min(d16.size(), d32.size()); i++, n++) {
      const double e = std::fabs(d16[i] - d32[i]);
      if (e > 0.1) far++;
      else sum += e * e;
    }
    fe32.decode(d32, 0, n32.empty() ? nullptr : n32.data());
    fe16.decode(d16, 0, n16.empty() ? nullptr : n16.data());
  }
  CHECK(read > 1000 && read_apart * 500 < read);
  const double rms = std::sqrt(sum / static_cast<double>(n)), share = static_cast<double>(far) / static_cast<double>(n);
  double apart = 0;
  size_t bytes = 0;
  for (size_t k = 0; k < std::min(pics[0].size(), pics[1].size()); k++)
    for (size_t i = 0; i < pics[0][k].size(); i++, bytes++) apart += std::abs(pics[0][k][i] - pics[1][k][i]);
  apart /= static_cast<double>(std::max<size_t>(bytes, 1));
  const bool ok = rms < most && share < 3e-3 && pics[0].size() >= 4 && pics[0].size() == pics[1].size() && apart < most_apart;
  CHECK(ok);
  if (shown(ok))
    std::fprintf(stderr, "  %.0f MS/s, %.0f dB, boost %s: %.4f MHz rms apart, %.1f in a million over 0.1 MHz; pictures %zu "
                 "and %zu, %.3f of 255 apart; the follower reads %.1f dB\n", fs / 1e6, cnr_db, boost ? "on" : "off", rms,
                 1e6 * share, pics[0].size(), pics[1].size(), apart, fe16.stats().carrier_db);
}
static void at_40_strong() { front_end(40e6, 20, false, 0.0023); }
static void at_40_weak_with_the_boost() { front_end(40e6, 1, true, 0.005); }
static void at_20_strong() { front_end(20e6, 20, false, 0.0012); }
static void at_20_weak_with_the_boost() { front_end(20e6, 4, true, 0.0014); }
// ... and in colour, which is a noisy signal's, drawn in cells (colour_cells.h).
static void at_20_weak_in_colour() {
  for (const Tv *tv : kBothTv) front_end(20e6, 4, true, 0.0014, bar_video(*tv, 0.3), {}, 0.5);
}
// The picture adjusted: the same in both, in colour and without, and with all the colour there can be asked for (4 times
// what was sent) no 16-bit float overflows.
static void adjusted_colour() {
  const Signal s = bar_video(kNtscTv, 0.2);
  front_end(20e6, 20, false, 0.0012, s, {.brightness = 20, .contrast = 20, .saturation = 50});
  front_end(20e6, 20, false, 0.0012, s, {.contrast = 100, .saturation = 100}, 0.5);
}
static void adjusted_grey() { front_end(20e6, 20, false, 0.0012, still_grey(0.2), {.brightness = 20, .contrast = 20}); }

static const TestCase kCases[] = {
    KP_CASE(the_combiner),
    KP_CASE(at_40_strong),
    KP_CASE(at_40_weak_with_the_boost),
    KP_CASE(at_20_strong),
    KP_CASE(at_20_weak_with_the_boost),
    KP_CASE(at_20_weak_in_colour),
    KP_CASE(adjusted_colour),
    KP_CASE(adjusted_grey),
};

int main(int argc, char **argv) {
  CHECK(half::cpu_has_fp16());  // (without it both sides are 32-bit, and alike)
  run_cases(kCases, argc, argv);
  std::printf("%d checks, %d failed\n", g_checks, g_failed);
  return g_failed ? 1 : 0;
}
