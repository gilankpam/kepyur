// See front_end.h.
#define kp kepyur  // ours
#include "../dsp/carrier_reading.h"
#include "../dsp/clicks.h"
#include "../dsp/field_notes.h"
#include "../dsp/seam.h"
#include "../dsp/stuck_lock.h"
#include "../dsp/video.h"  // Look
#undef kp

#include "front_end.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstring>

#include "channel_filter.h"  // fpvDROID's
#include "log.h"

namespace kepyur {
namespace {
constexpr int kHb = 23;  // the halfband's taps (dsp/demod.cpp's), which is zero at its odd places but the middle's 0.5
struct HalfBand {
  float h[kHb];
  HalfBand() {
    for (int i = 0; i < kHb; i++) {
      const int k = i - kHb / 2;
      const double w = 0.5 - 0.5 * std::cos(2 * M_PI * (i + 0.5) / kHb);
      h[i] = k == 0 ? 0.5f : static_cast<float>(std::sin(M_PI * k / 2) / (M_PI * k) * w);
    }
  }
};
const HalfBand kHalfBand;
constexpr size_t kMark = kp::Demodulated::kMark;
static_assert(Clicks::kDelay % kMark == 0);
}  // namespace

// dsp/demod.cpp's bring_up(): zeros between the samples, through the halfband at twice its taps, turned so that it lies
// round the middle of what the stream stands for.
struct Layered::BringUp {
  static constexpr int D = kHb / 2;
  Seam seam;
  std::vector<float> r = std::vector<float>(D), q = r, mr, mq;  // the input with what came before it; the samples between
  std::vector<cf> up;
  BringUp(double fs, double shift) : seam(fs, shift) {}
  // True: the cut moved through the signal, and what was made of the stream before is wrong.
  bool run(const cf *x, size_t n) {
    const bool tore = seam.look(x, n) && seam.tore();
    r.resize(D + n), q.resize(D + n), mr.resize(n), mq.resize(n), up.resize(2 * n);
    for (size_t i = 0; i < n; i++) r[D + i] = x[i].real(), q[D + i] = x[i].imag();
    const float *__restrict ur = r.data() + D, *__restrict uq = q.data() + D;
    float *__restrict ar = mr.data(), *__restrict aq = mq.data();
    float h[D / 2 + 1], g[D / 2 + 1];  // (its taps are the same from both ends, turned one way and the other)
    for (int t = 0; t <= D / 2; t++) {
      const double a = 2 * M_PI * seam.centre() / 20 * (D - 2 * t);
      h[t] = static_cast<float>(2 * kHalfBand.h[2 * t] * std::cos(a)), g[t] = static_cast<float>(2 * kHalfBand.h[2 * t] * std::sin(a));
    }
    for (size_t m = 0; m < n; m++) {
      float a = 0, b = 0;
      for (int t = 0; t <= D / 2; t++) {
        a += h[t] * (ur[m - t] + ur[m - (D - t)]) + g[t] * (uq[m - t] - uq[m - (D - t)]);
        b += h[t] * (uq[m - t] + uq[m - (D - t)]) - g[t] * (ur[m - t] - ur[m - (D - t)]);
      }
      ar[m] = a, aq[m] = b;
    }
    for (size_t m = 0; m < n; m++) up[2 * m] = cf(ar[m], aq[m]), up[2 * m + 1] = cf(ur[m - kHb / 4], uq[m - kHb / 4]);
    std::copy(r.end() - D, r.end(), r.begin()), std::copy(q.end() - D, q.end(), q.begin());
    return tore;
  }
};

struct Layered::Parts {
  Clicks clicks{kp::kDecoderFs};
  StuckLock stuck{kp::kDecoderFs};
  kp::FrontEnd plain;  // (only its demod() is used)
  kp::Demodulated out;
  Parts(double fs, double shift, double clock) : plain(fs, shift, {}, {.clock_hz = clock, .channel_filter = false}) {}
};

struct Layered::Noting {
  static constexpr size_t kStep = BlockReadings::kStep;
  static_assert(kStep == kMark && EvenFir::kTaps == kp::kFirTaps);
  // demod()'s side: the carrier over the noise from the powers of three steps (dsp/carrier_reading.h), late by the third
  CarrierReading reading{kp::kDecoderFs};
  kp::Demodulated::Power last[2];
  std::deque<uint8_t> late_over;
  // decode()'s side: a field's worth of it and more, by sample, and where the clicks taken out begin; both by the module's
  // own count of samples (n: those it has)
  static constexpr size_t kMask = (size_t{1} << 19) - 1;
  std::vector<uint8_t> over = std::vector<uint8_t>(kMask + 1, RowNote::kUnknown);
  std::deque<uint64_t> clicks;
  uint64_t n = 0;
  std::vector<RowNote> rows;
  Look look;
  FieldNotes notes{};

  // Samples [from, to) of a block go to the module.
  void take(const BlockReadings &r, size_t from, size_t to) {
    for (size_t i = from; i < to;) {
      const size_t step = i / kStep, m = std::min(to, (step + 1) * kStep) - i;
      const uint64_t at = n + (i - from) - static_cast<uint64_t>(r.late);  // (under 0 at first: the ring's end)
      const uint8_t v = step < r.over.size() ? r.over[step] : RowNote::kUnknown;
      for (size_t k = 0; k < m; k++) over[(at + k) & kMask] = v;
      i += m;
    }
    for (const uint32_t c : r.clicks)
      if (c >= from && c < to) clicks.push_back(n + (c - from));
    n += to - from;
    while (!clicks.empty() && clicks.front() + kMask < n) clicks.pop_front();
  }

  const FieldNotes *of(const kp::FieldFacts &f, const kp::VideoStd &std, bool mends) {
    rows.assign(f.rows.size(), {});
    for (size_t k = 0; k < rows.size(); k++) row(f.rows[k], std, rows[k]);
    look = Look{f.look.gain, f.look.offset, f.look.colour};
    notes = {f.field, mends, f.start / kp::kDecoderFs, &look, rows.data(), static_cast<int>(rows.size())};
    return &notes;
  }

private:
  void row(const kp::RowFacts &f, const kp::VideoStd &std, RowNote &r) const {
    r.flags = static_cast<uint8_t>((f.drawn ? RowNote::kDrawn : 0) | (f.locked ? RowNote::kLocked : 0) |
                                   (f.kept ? RowNote::kKept : 0) | (f.colour ? RowNote::kColour : 0));
    r.torn_run = f.torn_run, r.tip = f.tip, r.blank = f.blank, r.colour_noise = f.colour_noise;
    const double x0 = f.start + std.window.start_us * 1e-6 * kp::kDecoderFs, w = 15 * kSamplesPerPixel;
    if (!f.drawn || x0 < 0 || x0 + static_cast<double>(kMask) < static_cast<double>(n)) return;
    const auto edge = [&](int c) { return static_cast<uint64_t>(x0 + c * w); };
    for (int c = 0; c < RowNote::kCells; c++) {
      uint8_t least = 255;
      static_assert(15 * kSamplesPerPixel < kStep);  // (three places in a cell of 22 samples: a value holds for 32)
      for (const double at : {0.0, 0.5, 1.0})
        if (const uint8_t v = over[std::min(static_cast<uint64_t>(x0 + (c + at) * w), n - 1) & kMask]; v != RowNote::kUnknown)
          least = std::min(least, v);
      r.over[c] = least == 255 ? RowNote::kUnknown : least;
    }
    const uint64_t from = edge(0), to = edge(RowNote::kCells);
    for (auto i = std::lower_bound(clicks.begin(), clicks.end(), from - BlockReadings::kClick); i != clicks.end() && *i < to; ++i)
      for (uint64_t s = std::max(*i, from), e = std::min(*i + BlockReadings::kClick, to); s < e; s++) {
        uint8_t &d = r.dots[std::min(static_cast<int>((static_cast<double>(s) - x0) / w), RowNote::kCells - 1)];
        if (d < 255) d++;
      }
  }
};

Layered::Layered(double fs, double shift, kp::FrameSink sink, bool boost, const kp::PictureOpts &p, double clock)
    : _fs(std::max(fs, 20e6)), _shift(shift), _clock(clock), _boost(boost), _sink(std::move(sink)), _picture(p) {
  assert(takes(fs));
  if (fs < 20e6) _up = std::make_unique<BringUp>(fs, shift);
  if (boost) _parts = std::make_unique<Parts>(_fs, shift, clock);
  _noting = std::make_unique<Noting>();
  _fe = _now = make();
}
Layered::~Layered() = default;

// (at 10 MS/s too: docs/DEVELOPMENT.md)
kp::PictureOpts Layered::picture() const {
  kp::PictureOpts p = _picture.load(std::memory_order_relaxed);
  p.follow_carrier = _boost;
  return p;
}

std::shared_ptr<kp::FrontEnd> Layered::make() {
  const auto sink = [this](const kp::Frame &f) {
    _noted = f.facts && f.finished() ? _noting->of(*f.facts, f.height == kp::kPal.window.frame_lines() ? kp::kPal : kp::kNtsc, _boost) : nullptr;
    if (_sink) _sink(f);
    _noted = nullptr;
  };
  return std::make_shared<kp::FrontEnd>(_fs, _shift, sink, kp::DecoderOpts{.clock_hz = _clock}, picture());
}

// Block::readings.over of the block in hand, `late` samples back in the stream as the block then is.
void Layered::read_carrier(Block &b, size_t late) {
  std::vector<uint8_t> &over = b.readings.over;
  over.clear();
  b.readings.late = Noting::kStep;
  if (!_picture.load(std::memory_order_relaxed).facts) return _noting->late_over.clear();
  const size_t steps = (b.d.d.size() + Noting::kStep - 1) / Noting::kStep;
  auto &last = _noting->last;
  if (b.d.power.empty()) {
    over.assign(steps, RowNote::kGood), last[0] = last[1] = {};
  } else {
    float taps[kp::kFirTaps];
    kp::ChannelFilter::taps(b.d.filter_mhz, kp::kDecoderFs, taps);
    if (_up) {  // (a 10 MS/s stream has noise in 10 of the 20 MHz)
      const double mid = _up->seam.centre() - _shift / 1e6 - static_cast<double>(b.d.filter_centre);
      _noting->reading.band(mid - 5, mid + 5);
    }
    _noting->reading.tune(taps);
    for (const auto &p : b.d.power) {
      over.push_back(_noting->reading.of(p.in + last[0].in + last[1].in, p.off + last[0].off + last[1].off));
      last[1] = last[0], last[0] = p;
    }
  }
  if (late == 0) return;
  auto &q = _noting->late_over;
  q.resize(std::max(q.size(), late / Noting::kStep), RowNote::kUnknown);
  for (uint8_t &v : over) q.push_back(v), v = q.front(), q.pop_front();
}

void Layered::demod(const cf *x, size_t n, Block &out, const kp::StreamCut &cut) {
  bool anew = _stuck.exchange(false);
  if (_up) {
    anew |= _up->run(x, n) && _young.load(std::memory_order_relaxed);
    x = _up->up.data(), n = _up->up.size();
  }
  if (anew) _fe = make(), _restarts++;
  if (_parts && _parts->stuck.wanted()) {
    _parts->plain.demod(x, n, _parts->out);
    _parts->stuck.feed(_parts->out.d.data(), _parts->out.d.size());
  }
  _fe->set_picture(picture());
  _fe->demod(x, n, out.d, cut);
  out.fe = _fe, out.d.cut = {}, out.cut = {}, out.cut_at = 0;
  const size_t late = _boost ? static_cast<size_t>(Clicks::kDelay) : 0, made = out.d.d.size();
  if (cut.lost || cut.gap) _cuts.emplace_back(late, cut);
  out.readings.clicks.clear();
  read_carrier(out, late);
  if (_boost) {
    _parts->clicks.run(out.d.d.data(), made, _period.load(std::memory_order_relaxed),
                       _picture.load(std::memory_order_relaxed).facts ? &out.readings.clicks : nullptr);
    // the module's marks, as late
    auto &marks = out.d.noisy;
    marks.resize((made + kMark - 1) / kMark, 0);
    _marks.resize(std::max(_marks.size(), late / kMark), 0);
    for (uint8_t &g : marks) {
      _marks.push_back(g);
      g = _marks.front(), _marks.pop_front();
    }
  }
  for (; !_cuts.empty() && _cuts.front().first < made; _cuts.pop_front()) {
    out.cut_at = _cuts.front().first / kMark * kMark;
    out.cut.lose(_cuts.front().second, 0);
  }
  for (auto &c : _cuts) c.first -= made;
}

void Layered::decode(const Block &b) {
  if (b.fe != _now) {
    const kp::DecoderStats was = _now->stats();
    _frames += was.frames, _losses += was.losses + !was.acquiring;
    _now = b.fe;
    _noting->n = 0, _noting->clicks.clear();
  }
  if (b.cut.lost || b.cut.gap) {
    const auto part = [&](size_t from, size_t to, const kp::StreamCut &cut) {
      _part.d.assign(b.d.d.begin() + static_cast<long>(from), b.d.d.begin() + static_cast<long>(to));
      _part.noisy.clear();
      if (!b.d.noisy.empty()) _part.noisy.assign(b.d.noisy.begin() + static_cast<long>(from / kMark), b.d.noisy.end());
      _part.cut = cut;
      _part.t_end = b.d.t_end > 0 ? b.d.t_end - static_cast<double>(b.d.d.size() - to) / kp::kDecoderFs : 0;
      // (as Decoder::lost has it: not while it acquires, nor over what tears the stream)
      if (cut.lost && !cut.torn() && !_now->stats().acquiring) _noting->n += cut.lost;
      _noting->take(b.readings, from, to);
      _now->decode(_part);
    };
    if (b.cut_at) part(0, b.cut_at, {});
    part(b.cut_at, b.d.d.size(), b.cut);
  } else {
    _noting->take(b.readings, 0, b.d.d.size());
    _now->decode(b.d);
  }
  const kp::DecoderStats s = _now->stats();
  const double lines = static_cast<double>(s.lines);
  _period.store(s.acquiring ? 0 : static_cast<float>(s.line_us * kp::kDecoderFs / 1e6), std::memory_order_relaxed);
  _young.store(s.acquiring || lines * s.line_us < 0.2e6, std::memory_order_relaxed);
  if (!_boost) return;
  const bool wanting = !s.acquiring && s.lines >= 256 && s.lock_recent < 0.8f;
  if (_parts->stuck.stuck(wanting, static_cast<double>(b.d.d.size()) / kp::kDecoderFs)) {
    KP_LOGI("video: lost lock (the signal scores %.2f without the filter, which was at %+.2f MHz), a new decoder",
            _parts->stuck.score(), s.filter_centre);
    _stuck = true;
  }
}

kp::DecoderStats Layered::stats() const {
  kp::DecoderStats s = _now->stats();
  s.frames += _frames, s.losses += _losses;
  return s;
}

}  // namespace kepyur
