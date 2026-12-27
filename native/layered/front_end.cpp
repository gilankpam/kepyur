// See front_end.h.
#define kp kepyur  // ours
#include "../dsp/carrier_strength.h"
#include "../dsp/channel_filter.h"
#include "../dsp/clicks.h"
#include "../dsp/ridge.h"
#include "../dsp/seam.h"
#include "../dsp/stuck_lock.h"
#undef kp

#include "front_end.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstring>

#include "carrier_track.h"  // fpvDROID's: how late its output is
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
static_assert(Ridge::kDelay % kMark == 0 && Clicks::kDelay % kMark == 0);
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

// While the module's channel filter is in: the stream mixed, halved at 40 MS/s and filtered once more, as the module does
// it and does not hand out. Late as its output is.
struct Layered::WeakPath {
  static constexpr int kMost = 4096, kFir = EvenFir::kHistory, kKept = 64;
  const double fs, shift;
  const bool halve, follows;
  Ridge ridge{kp::kDecoderFs};
  CarrierStrength strength{kp::kDecoderFs, 0};
  EvenFir fir;
  float width = 0, centre = 0;
  double turn = 0;  // of the mixer, at the next sample, rad
  size_t at = 0;    // ... and that sample's place
  std::vector<float> mr = std::vector<float>(kHb + 1 + kMost), mq = mr;
  WithHistory<float, kKept> xr{kMost}, xq{kMost}, yr{kMost + EvenFir::kOver}, yq{kMost + EvenFir::kOver};
  float over = 4;
  bool armed = false, none = false, weak = false;
  std::atomic<bool> rest{false}, in{false};

  WeakPath(double fs, double shift, bool follows) : fs(fs), shift(shift), halve(fs > kp::kDecoderFs), follows(follows) {
    static_assert(kKept >= kFir && kKept > kp::kTrackDelay);
  }

  // x: n samples of the stream; d: the module's output of them, which becomes the output Ridge::kDelay back.
  void run(const cf *x, size_t n, float *d, size_t nd, float w, float c) {
    if (w > 0 && (w != width || c != centre)) {
      float h[EvenFir::kTaps];
      ChannelFilter::taps(w, kp::kDecoderFs, h);
      fir.set(h), centre = c;
    }
    width = w;
    size_t done = 0;
    for (size_t i = 0; i < n; i += kMost) {
      const int m = static_cast<int>(std::min<size_t>(kMost, n - i));
      const int o = static_cast<int>(halve ? (static_cast<size_t>(m) + 1 - at % 2) / 2 : static_cast<size_t>(m));
      if (o > 0 && done + static_cast<size_t>(o) <= nd) chunk(x + i, m, o, d + done);
      at += static_cast<size_t>(m), done += static_cast<size_t>(o);
    }
    assert(done == nd);
    in = ridge.in(), rest = follows && weak && over < kIn;
  }

private:
  // The hand-over: dsp/demod.cpp's, where these are measured
  static constexpr float kCap = 4, kLately = 0.02f, kIn = 0.71f, kOut = 1, kNone = 0.14f, kSome = 0.17f, kDisarm = 1.41f;

  static constexpr int kOneIn = 4;
  static constexpr float kZeros[kMost] = {};
  int _chunk = 0;
  float _even[kMost / 2 + kHb], _odd[kMost / 2 + kHb];

  // n outputs, two samples of w on from each other
  void halfband(const float *w, int n, float *__restrict out) {
    float *__restrict e = _even, *__restrict m = _odd;
    for (int i = 0; i < n + kHb / 2; i++) e[i] = w[2 * i], m[i] = w[2 * i + 1];  // (one past the last window's end)
    for (int j = 0; j < n; j++) {
      float s = 0.5f * m[j + kHb / 4];
      for (int t = 0; t <= kHb / 4; t++) s += kHalfBand.h[2 * t] * (e[j + t] + e[j + kHb / 2 - t]);
      out[j] = s;
    }
  }

  void chunk(const cf *x, int m, int o, float *d) {
    if (width <= 0) {  // (nothing is looked at: the stream is only held back)
      over = kCap, armed = none = weak = false;
      if (follows) ridge.told(false);
      return ridge.run(kZeros, kZeros, d, o, 0, false);
    }
    // Not near the hand-over only how strong the carrier is is wanted, and one chunk in kOneIn tells that.
    if (follows && !armed && _chunk++ % kOneIn) return ridge.run(kZeros, kZeros, d, o, centre, false);
    constexpr int H = kHb - 1;
    float *__restrict r = mr.data() + H, *__restrict q = mq.data() + H;
    // (turned kBy samples at a time from one sine and cosine)
    constexpr int kBy = 16;
    const double step = -2 * M_PI * (shift + centre * 1e6) / fs;
    float br[kBy], bq[kBy];
    for (int k = 0; k < kBy; k++) br[k] = static_cast<float>(std::cos(step * k)), bq[k] = static_cast<float>(std::sin(step * k));
    const float *__restrict in = reinterpret_cast<const float *>(x);
    for (int i = 0; i < m; i += kBy) {
      const float c = static_cast<float>(std::cos(turn)), s = static_cast<float>(std::sin(turn));
      const int most = std::min(kBy, m - i);
      const auto mix = [&](int k) __attribute__((always_inline)) {
        const float tr = c * br[k] - s * bq[k], tq = c * bq[k] + s * br[k], a = in[2 * (i + k)], b = in[2 * (i + k) + 1];
        r[i + k] = a * tr - b * tq, q[i + k] = a * tq + b * tr;
      };
      if (most == kBy) for (int k = 0; k < kBy; k++) mix(k);
      else for (int k = 0; k < most; k++) mix(k);
      turn = std::remainder(turn + step * most, 2 * M_PI);
    }
    float *a = xr.next(o), *b = xq.next(o);
    if (halve) {
      halfband(mr.data() + at % 2, o, a), halfband(mq.data() + at % 2, o, b);  // (the stream's even samples end a window)
      std::memmove(mr.data(), mr.data() + m, H * sizeof(float));
      std::memmove(mq.data(), mq.data() + m, H * sizeof(float));
    } else {
      std::copy_n(r, o, a), std::copy_n(q, o, b);
    }
    float *fr = yr.next(o), *fq = yq.next(o);
    fir.run(a - kFir, o, fr), fir.run(b - kFir, o, fq);
    if (follows) {
      strength.measure(fr, fq, a - kFir / 2, b - kFir / 2, o, fir.taps());
      over += std::min(1.f, static_cast<float>((armed ? 1 : kOneIn) * o / (kLately * kp::kDecoderFs))) *
              (std::min(std::pow(10.f, strength.db() / 10), kCap) - over);
      none = over < (none ? kSome : kNone);
      armed = !none && over < (armed ? kDisarm : kOut);
      weak = armed && over < (weak ? kOut : kIn);
      ridge.told(weak);
    }
    ridge.run(fr - kp::kTrackDelay, fq - kp::kTrackDelay, d, o, centre, !follows || armed);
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
  if (boost) {
    // (at 10 MS/s the ridge alone, by its own measure: dsp/video.h, DecoderOpts::ridge)
    _weak = std::make_unique<WeakPath>(_fs, shift, fs >= 20e6);
    _parts = std::make_unique<Parts>(_fs, shift, clock);
  }
  _fe = _now = make();
}
Layered::~Layered() = default;

kp::PictureOpts Layered::picture(bool follow) const {
  kp::PictureOpts p = _picture.load(std::memory_order_relaxed);
  p.follow_carrier = follow;
  return p;
}

std::shared_ptr<kp::FrontEnd> Layered::make() {
  return std::make_shared<kp::FrontEnd>(_fs, _shift, _sink, kp::DecoderOpts{.clock_hz = _clock}, picture(false));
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
  _fe->set_picture(picture(_weak && _weak->follows && !_weak->rest));
  _fe->demod(x, n, out.d, cut);
  out.fe = _fe, out.d.cut = {}, out.cut = {}, out.cut_at = 0;
  const size_t late = _boost ? static_cast<size_t>(Ridge::kDelay + Clicks::kDelay) : 0, made = out.d.d.size();
  if (cut.lost || cut.gap) _cuts.emplace_back(late, cut);
  if (_boost) {
    _weak->run(x, n, out.d.d.data(), made, _width.load(std::memory_order_relaxed), _centre.load(std::memory_order_relaxed));
    _parts->clicks.run(out.d.d.data(), made, _period.load(std::memory_order_relaxed));
    // the module's marks, as late; none where the ridge's output goes out, which they do not tell of
    auto &marks = out.d.noisy;
    marks.resize((made + kMark - 1) / kMark, 0);
    _marks.resize(std::max(_marks.size(), late / kMark), 0);
    for (uint8_t &g : marks) {
      _marks.push_back(g);
      if (_weak->in) _marks[Clicks::kDelay / kMark] = 0;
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
  _width.store(s.filter_mhz, std::memory_order_relaxed);
  _centre.store(s.filter_centre, std::memory_order_relaxed);
  _young.store(s.acquiring || lines * s.line_us < 0.2e6, std::memory_order_relaxed);
  if (!_boost) return;
  if (s.line_us > 0) _weak->ridge.set_line(s.line_us * kp::kDecoderFs / 1e6, std::strcmp(s.std_name, "PAL") ? 262 : 312);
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

bool Layered::ridge() const { return _weak && _weak->in; }

}  // namespace kepyur
