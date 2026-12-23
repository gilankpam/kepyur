// fpvDROID front end: a weak signal's carrier followed ahead of the discriminator. See carrier_track.h.
#include "carrier_track.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "discriminator.h"
#include "half.h"
#include "vec.h"

namespace kp {

namespace {
// Adds `by` times a low-pass cut at mhz to the taps h.
void add_lowpass(std::vector<float> &h, double mhz, double by, double fs) {
  const int n = static_cast<int>(h.size());
  std::vector<double> v(h.size());
  double sum = 0;
  const double fc = mhz * 1e6 / fs;
  for (int i = 0; i < n; i++) {
    const double k = i - n / 2, a = 2 * M_PI * (i + 1) / (n + 1);
    v[i] = (k == 0 ? 2 * fc : std::sin(2 * M_PI * fc * k) / (M_PI * k)) * (0.5 - 0.5 * std::cos(a));
    sum += v[i];
  }
  for (int i = 0; i < n; i++) h[i] += static_cast<float>(by * v[i] / sum);
}
}  // namespace

// (16-bit: 32 more than a chunk, for what the filter reads past it and the turning back writes in eights)
CarrierTrack::CarrierTrack(double fs, bool half, float scale16)
    : _fs(fs), _strength(fs, kDelay), _zr(kMost), _zq(kMost), _freq(kMost), _narrow(half),
      _fr(1 + kMost + EvenFir::kOver), _fq(1 + kMost + EvenFir::kOver), _half(half), _scale16(scale16),
      _zr16(half ? kMost + 32 : 0), _zq16(half ? kMost + 32 : 0), _fr16(half ? _fr.size() + 8 : 0),
      _fq16(_fr16.size()) {
  for (int k = 0; k < kFilters; k++) {
    const float db = static_cast<float>(kFromDb + k) + 0.5f, open = ramp(db, kOpenDb, kOpenAllDb);
    const float colour = std::max(kLeastColour + (1 - kLeastColour) * ramp(db, kColourDb[0], kColourDb[1]), open);
    std::vector<float> h(kTaps, 0.f);
    add_lowpass(h, 0.7 + 0.5 * ramp(db, 0, 6), 1 - open, fs);
    add_lowpass(h, 2.8, open - colour, fs);
    add_lowpass(h, 4.5 + 2.5 * ramp(db, 8, 12), colour, fs);
    _bank.push_back(std::move(h));
  }
}

namespace {
constexpr float kTurn = 4294967296.f;
}

// What each of n samples is turned back by, 2^32 a turn, so that it wraps by itself: the frequencies (freq) added up,
// four samples at a time.
void CarrierTrack::phases(int n, const float *freq, int32_t *phase) {
  typedef int32_t v4s __attribute__((vector_size(16)));
  typedef uint32_t v4w __attribute__((vector_size(16)));
  uint32_t p = _phase;
  int i = 0;
  for (v4w at = {p, p, p, p}; i + 4 <= n; i += 4) {
    const v4w none = {}, a = reinterpret_cast<v4w>(__builtin_convertvector(load4(freq + i) * kTurn, v4s));
    const v4w b = a + __builtin_shufflevector(none, a, 0, 4, 5, 6),
              d = b + __builtin_shufflevector(none, b, 0, 1, 4, 5) + at;
    std::memcpy(phase + i, &d, sizeof d);
    at = __builtin_shufflevector(d, d, 3, 3, 3, 3);
  }
  if (i > 0) p = static_cast<uint32_t>(phase[i - 1]);
  for (; i < n; i++) {
    p += static_cast<uint32_t>(static_cast<int32_t>(freq[i] * kTurn));
    phase[i] = static_cast<int32_t>(p);
  }
  _phase = p;
}

// n samples from (yr, yq) on, turned back by the frequency at each (freq), into (zr, zq).
void CarrierTrack::turn_back(const float *yr, const float *yq, int n, const float *freq,
                             float *__restrict zr, float *__restrict zq) {
  int32_t phase[kMost];
  phases(n, freq, phase);
  for (int k = 0; k < n; k++) {
    // sine and cosine: folded to a quarter turn either side, two short polynomials (to 1e-3)
    const float x = static_cast<float>(phase[k]) * (6.28318531f / kTurn), ax = std::fabs(x);
    const bool far = ax > 1.57079637f;
    const float y = far ? 3.14159274f - ax : ax, y2 = y * y;
    const float s0 = y * (1.f + y2 * (-0.16605f + y2 * 0.00761f)), c0 = 1.f + y2 * (-0.4967f + y2 * 0.03705f);
    const float s = x < 0 ? -s0 : s0, c = far ? -c0 : c0;
    zr[k] = yr[k] * c + yq[k] * s;
    zq[k] = yq[k] * c - yr[k] * s;
  }
}

// kepyur: the same into 16-bit floats, the samples times _scale16: eight at a time. The phase's top 16 bits, folded to
// a quarter turn while they are whole numbers (a 16-bit float holds 11 bits: the angle is then right to 4e-4 rad),
// and turn_back()'s polynomials. zr and zq are written on to the next multiple of 8.
#if defined(__aarch64__)
KP_HALF_CODE void CarrierTrack::turn_back16(const float *yr, const float *yq, int n, const float *freq,
                                            uint16_t *__restrict zr, uint16_t *__restrict zq) {
  using namespace half;
  int32_t phase[kMost + 8];
  phases(n, freq, phase);
  const float32x4_t scale = vdupq_n_f32(_scale16);
  const float16x8_t rad = dup8h(6.28318531f / 65536), one = dup8h(1.f);
  const float16x8_t s1 = dup8h(-0.16605f), s2 = dup8h(0.00761f), c1 = dup8h(-0.4967f), c2 = dup8h(0.03705f);
  const auto eight = [&](const int32_t *ph, const float *r, const float *q, uint16_t *tr, uint16_t *tq) KP_HALF_CODE {
    const int16x8_t p = vcombine_s16(vrshrn_n_s32(vld1q_s32(ph), 16), vrshrn_n_s32(vld1q_s32(ph + 4), 16));
    const uint16x8_t a = vreinterpretq_u16_s16(vabsq_s16(p)), far = vcgtq_u16(a, vdupq_n_u16(16384));
    const float16x8_t y = vmulq_f16(vcvtq_f16_u16(vbslq_u16(far, vsubq_u16(vdupq_n_u16(32768), a), a)), rad);
    const float16x8_t y2 = vmulq_f16(y, y);
    const float16x8_t s0 = vmulq_f16(y, vfmaq_f16(one, y2, vfmaq_f16(s1, y2, s2)));
    const float16x8_t c0 = vfmaq_f16(one, y2, vfmaq_f16(c1, y2, c2));
    const float16x8_t s = vbslq_f16(vcltzq_s16(p), vnegq_f16(s0), s0), c = vbslq_f16(far, vnegq_f16(c0), c0);
    const float16x8_t a16 = vcvt_high_f16_f32(vcvt_f16_f32(vmulq_f32(vld1q_f32(r), scale)), vmulq_f32(vld1q_f32(r + 4), scale));
    const float16x8_t b16 = vcvt_high_f16_f32(vcvt_f16_f32(vmulq_f32(vld1q_f32(q), scale)), vmulq_f32(vld1q_f32(q + 4), scale));
    store8h(tr, vfmaq_f16(vmulq_f16(a16, c), b16, s));
    store8h(tq, vfmsq_f16(vmulq_f16(b16, c), a16, s));
  };
  int i = 0;
  for (; i + 8 <= n; i += 8) eight(phase + i, yr + i, yq + i, zr + i, zq + i);
  if (i < n) {  // (the last few: yr and yq are not read past n)
    float r[8] = {}, q[8] = {};
    std::memcpy(r, yr + i, static_cast<size_t>(n - i) * sizeof(float));
    std::memcpy(q, yq + i, static_cast<size_t>(n - i) * sizeof(float));
    eight(phase + i, r, q, zr + i, zq + i);
  }
}
#endif

// From here on it is followed: until now the stream (yr, yq) was as it came, turned back by nothing.
void CarrierTrack::begin(const float *yr, const float *yq) {
  _following = true;
  _phase = 0;
  _strength.begin();
  _lines.begin();
  float *zr = _zr.anew(), *zq = _zq.anew(), *freq = _freq.anew();
  for (int i = -kTaps; i < 0; i++)
    zr[i] = yr[i - CarrierLines::kAhead], zq[i] = yq[i - CarrierLines::kAhead], freq[i] = 0;
#if defined(__aarch64__)
  if (!_half) return;
  uint16_t *hr = _zr16.anew(), *hq = _zq16.anew();
  for (int i = -kTaps; i < 0; i++) hr[i] = half::to16(zr[i] * _scale16), hq[i] = half::to16(zq[i] * _scale16);
#endif
}

void CarrierTrack::demod(const float *yr, const float *yq, const float *xr, const float *xq, int n, double period,
                         const float taps[EvenFir::kTaps], float centre, float *out) {
  if (!_following) begin(yr, yq);
  _strength.measure(yr, yq, xr, xq, n, taps);
  float *freq = _freq.next(n);
  _lines.take(yr, yq, n, period, _strength, freq);
  const float *ya = yr - CarrierLines::kAhead, *yb = yq - CarrierLines::kAhead;
  float *zr = nullptr, *zq = nullptr;
#if defined(__aarch64__)
  uint16_t *hr = nullptr, *hq = nullptr;  // (the same in 16-bit floats)
  if (_half) hr = _zr16.next(n), hq = _zq16.next(n), turn_back16(ya, yb, n, freq, hr, hq);
  else
#endif
    zr = _zr.next(n), zq = _zq.next(n), turn_back(ya, yb, n, freq, zr, zq);
  // (n samples and the one before them, all as they are given out now: that is what the discriminator wants in front)
  const float k = static_cast<float>(_fs / (2 * M_PI) / 1e6);
  if (_strength.none()) {
    const float *r = yr - kDelay, *q = yq - kDelay;
    discriminate(r, q, n, r[-1], q[-1], k, out);
    for (int i = 0; i < n; i++) out[i] += centre;
    return;
  }
  _narrow.set(_bank[static_cast<size_t>(std::clamp(_strength.db() - kFromDb, 0.f, kFilters - 1.f))].data());
  const float mhz = static_cast<float>(_fs / 1e6), *back = freq - kTaps / 2;
#if defined(__aarch64__)
  if (_half) {  // kepyur: the filter and the discriminator on the 16-bit samples as they are
    _narrow.run16(hr - kTaps, n + 1, _fr16.data());
    _narrow.run16(hq - kTaps, n + 1, _fq16.data());
    discriminate_halves(_fr16.data() + 1, _fq16.data() + 1, n, out, k, centre);
    for (int i = 0; i < n; i++) out[i] += back[i] * mhz;
    return;
  }
#endif
  _narrow.run(zr - kTaps, n + 1, _fr.data());
  _narrow.run(zq - kTaps, n + 1, _fq.data());
  discriminate(_fr.data() + 1, _fq.data() + 1, n, _fr[0], _fq[0], k, out);
  for (int i = 0; i < n; i++) out[i] += back[i] * mhz + centre;
}

}  // namespace kp
