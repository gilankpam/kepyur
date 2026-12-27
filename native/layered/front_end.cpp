// See front_end.h.
#define kp kepyur  // ours
#include "../dsp/clicks.h"
#include "../dsp/seam.h"
#include "../dsp/stuck_lock.h"
#undef kp

#include "front_end.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstring>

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

Layered::Layered(double fs, double shift, kp::FrameSink sink, bool boost, const kp::PictureOpts &p, double clock)
    : _fs(std::max(fs, 20e6)), _shift(shift), _clock(clock), _boost(boost), _sink(std::move(sink)), _picture(p) {
  assert(takes(fs));
  if (fs < 20e6) _up = std::make_unique<BringUp>(fs, shift);
  if (boost) _parts = std::make_unique<Parts>(_fs, shift, clock);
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
  return std::make_shared<kp::FrontEnd>(_fs, _shift, _sink, kp::DecoderOpts{.clock_hz = _clock}, picture());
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
  if (_boost) {
    _parts->clicks.run(out.d.d.data(), made, _period.load(std::memory_order_relaxed));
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
  }
  if (b.cut.lost || b.cut.gap) {
    const auto part = [&](size_t from, size_t to, const kp::StreamCut &cut) {
      _part.d.assign(b.d.d.begin() + static_cast<long>(from), b.d.d.begin() + static_cast<long>(to));
      _part.noisy.clear();
      if (!b.d.noisy.empty()) _part.noisy.assign(b.d.noisy.begin() + static_cast<long>(from / kMark), b.d.noisy.end());
      _part.cut = cut;
      _part.t_end = b.d.t_end > 0 ? b.d.t_end - static_cast<double>(b.d.d.size() - to) / kp::kDecoderFs : 0;
      _now->decode(_part);
    };
    if (b.cut_at) part(0, b.cut_at, {});
    part(b.cut_at, b.d.d.size(), b.cut);
  } else {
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
