// Signals on their carrier in noise, and what the decoder notes of them (field_notes.h): for the tests of the notes and
// of what is made with them (field_notes_tests.cpp, lost_fields_tests.cpp).
#pragma once
#include <functional>

#ifdef KP_LAYERED  // the same tests of fpvDROID's decoder with ours on top (layered/front_end.h)
#include "../../third_party/fpvDROID/native/tests/decoder_tests.h"
#include "../layered/front_end.h"
using kepyur::BlockReadings, kepyur::RowNote;
#else
#include "decoder_tests.h"
#include "field_notes.h"
#endif

namespace {

constexpr double kAbove = 1.5;  // MHz: the carrier over the stream's middle

struct Mode {
  const char *name;
  bool boost;
  double fs;
};
constexpr Mode kModes[] = {{"10 MS/s", false, 10e6}, {"10 MS/s, boost", true, 10e6}, {"20 MS/s", false, 20e6},
                           {"20 MS/s, boost", true, 20e6}, {"40 MS/s", false, 40e6}, {"40 MS/s, boost", true, 40e6}};

#ifdef KP_LAYERED
struct Opts {};
Opts opts(const Mode &) { return {}; }
#else
DecoderOpts opts(const Mode &m) {  // (as Radio::watch_analog makes them)
  DecoderOpts o;
  o.ridge = m.boost, o.follow_carrier = m.boost && m.fs >= 20e6, o.clicks = m.boost;
  return o;
}
#endif

// The signal on its carrier at m.fs, `db(t)` over the white noise in 10 MHz, t in seconds; at 10 MS/s through a 10 MHz
// channel. (the levels: sync tip at -2 MHz, white near +4)
std::vector<cf> on_air(const Signal &s, double fs, const std::function<double(double)> &db) {
  const double made = std::max(fs, kFs);
  std::vector<cf> x(static_cast<size_t>(static_cast<double>(s.d.size()) * made / kFs));
  Noise noise{0x2545f4914f6cdd1dull};
  double ph = 0;
  for (size_t i = 0; i < x.size(); i++) {
    const double t = static_cast<double>(i) / made;
    ph = std::remainder(ph + 2 * M_PI * (s.d[static_cast<size_t>(t * kFs)] + kAbove) * 1e6 / made, 2 * M_PI);
    const double d = db(t);
    const auto [nr, ni] = noise.normal2(d > 90 ? 0 : std::sqrt(0.5 * made / 10e6 / std::pow(10, d / 10)));
    x[i] = cf(static_cast<float>(std::cos(ph) + nr), static_cast<float>(std::sin(ph) + ni));
  }
  if (fs >= kFs) return x;
  constexpr int kHalf = 47;
  float h[2 * kHalf + 1];
  for (int k = -kHalf; k <= kHalf; k++) {
    const double w = 0.42 + 0.5 * std::cos(M_PI * k / (kHalf + 1)) + 0.08 * std::cos(2 * M_PI * k / (kHalf + 1)), a = 2 * M_PI * 4.6e6 / kFs;
    h[k + kHalf] = static_cast<float>(w * (k ? std::sin(a * k) / (M_PI * k) : a / M_PI));
  }
  std::vector<cf> y;
  for (size_t i = kHalf; i + kHalf < x.size(); i += 2) {
    cf a = 0;
    for (int k = -kHalf; k <= kHalf; k++) a += h[k + kHalf] * x[i + k];
    y.push_back(a);
  }
  return y;
}

struct Seen {
  std::vector<std::vector<uint8_t>> pics;
  std::vector<int> parity;
  std::vector<double> at;  // s
  std::vector<std::vector<RowNote>> notes;  // of each finished field; empty: none came with it
  bool mends = false;
};

#ifdef KP_LAYERED
Seen watch(const std::vector<cf> &x, const Mode &m, Opts, PictureOpts p, size_t holes = 0) {
  Seen seen;
  kepyur::Layered *dec = nullptr;
  kepyur::Layered fe(m.fs, kAbove * 1e6, [&](const Frame &f) {
    if (!f.finished()) return;
    seen.pics.emplace_back(f.data, f.data + static_cast<size_t>(f.width) * f.height * 4);
    seen.notes.emplace_back();
    const kepyur::FieldNotes *n = dec->notes();
    if (!n) return;
    CHECK(n->count == f.height / 2);
    seen.notes.back().assign(n->rows, n->rows + n->count);
    seen.parity.push_back(n->parity), seen.at.push_back(n->at_s);
    seen.mends = n->mends;
  }, m.boost, p);
  dec = &fe;
  kepyur::Layered::Block b;
  int blocks = 0;
  for (size_t at = 0; at + 4096 <= x.size(); at += 4096) {
    StreamCut cut;
    if (holes && ++blocks % 10 == 0 && (at += holes) + 4096 <= x.size()) cut.lost = static_cast<uint64_t>(static_cast<double>(holes) * kFs / m.fs);
    if (at + 4096 > x.size()) break;
    fe.demod(x.data() + at, 4096, b, cut);
    fe.decode(b);
  }
  return seen;
}
#else
// holes: after every 10th block so many samples are left out, and the decoder is told.
Seen watch(const std::vector<cf> &x, const Mode &m, DecoderOpts o, PictureOpts p, size_t holes = 0) {
  Seen seen;
  FrontEnd fe(m.fs, kAbove * 1e6, [&](const Frame &f) {
    if (!f.finished()) return;
    seen.pics.emplace_back(f.data, f.data + static_cast<size_t>(f.width) * f.height * 4);
    seen.notes.emplace_back();
    if (!f.notes) return;
    CHECK(f.notes->count == f.height / 2);
    seen.notes.back().assign(f.notes->rows, f.notes->rows + f.notes->count);
    seen.parity.push_back(f.notes->parity), seen.at.push_back(f.notes->at_s);
    seen.mends = f.notes->mends;
  }, o, p);
  std::vector<float> d;
  std::vector<uint8_t> noisy;
  int blocks = 0;
  for (size_t at = 0; at + 4096 <= x.size(); at += 4096) {
    if (holes && ++blocks % 10 == 0 && (at += holes) + 4096 <= x.size()) fe.missing(static_cast<double>(holes) / m.fs);
    if (at + 4096 > x.size()) break;
    fe.demod(x.data() + at, 4096, d, &noisy);
    fe.cut_at(fe.cuts());
    fe.read(fe.readings());
    fe.decode(d, 0, noisy.empty() ? nullptr : noisy.data(), fe.hole());
  }
  return seen;
}
#endif

PictureOpts picture(const Mode &m, bool notes, bool strips = false) {
  PictureOpts p;
  p.hold_torn = p.noise_filter = m.boost, p.strips = strips;
#ifdef KP_LAYERED
  p.comb = true, p.facts = notes;
#else
  p.notes = notes;
#endif
  return p;
}

Signal bars(double seconds) {
  return colour_video(kPalTv, seconds, [](double us) {
    const int bar = static_cast<int>((us - 10.5) / 10.4);
    return Yuv{0.6 + 0.6 * bar, bar % 2 ? 0.5 : -0.4, bar % 3 ? -0.5 : 0.3};
  });
}

}  // namespace
