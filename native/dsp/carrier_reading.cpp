// kepyur: how far the carrier is over the noise, for the notes. See carrier_reading.h.
#include "carrier_reading.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>

#include "field_notes.h"
#include "vec.h"

namespace kp {

// dB of a ratio, to 0.1: by the float's bits (std::log10 for every 32 samples was more than half of what the notes cost)
static float db_of(float ratio) {
  const uint32_t bits = std::bit_cast<uint32_t>(ratio);
  const float m = std::bit_cast<float>((bits & 0x7fffff) | 0x3f800000);  // 1 to 2
  return 3.0103f * (static_cast<float>(static_cast<int>(bits >> 23) - 127) + (-0.3358287f * m + 2.0246657f) * m - 1.6748776f);
}

void CarrierReading::band(double from, double to) {
  if (from == _from && to == _to) return;
  _from = from, _to = to;
  _taps[EvenFir::kTaps / 2] = -1;  // (gains() anew)
}

void CarrierReading::gains(const float taps[EvenFir::kTaps]) {
  if (!std::memcmp(taps, _taps, sizeof _taps)) return;
  std::memcpy(_taps, taps, sizeof _taps);
  // (the filter's response is real, the taps being the same from both ends)
  constexpr int kPoints = 160, kMid = EvenFir::kTaps / 2;
  double through = 0, taken = 0;
  const double step = _fs / 1e6 / kPoints;  // MHz
  for (int p = 0; p < kPoints; p++) {
    const double f = (p + 0.5 - kPoints / 2) * step;
    if (f < _from || f > _to) continue;
    double h = taps[kMid];
    for (int t = 1; t <= kMid; t++) h += 2 * taps[kMid + t] * std::cos(2 * M_PI * f * 1e6 / _fs * t);
    through += h * h * step / 10, taken += (1 - h) * (1 - h) * step / 10;
  }
  _through = static_cast<float>(through), _taken = static_cast<float>(taken);
}

void CarrierReading::put(int n, std::vector<uint8_t> &over) {
  _due += static_cast<size_t>(n);
  over.resize((_due + BlockReadings::kStep - 1) / BlockReadings::kStep, _now);
}

void CarrierReading::good(int n, std::vector<uint8_t> &over) {
  _now = RowNote::kGood;
  _have = 0, _sum_in = _sum_out = 0;
  std::fill_n(_in, 3, 0.f), std::fill_n(_out, 3, 0.f);
  put(n, over);
}

uint8_t CarrierReading::of(float in, float off) const {
  if (_taken < 0.02f) return RowNote::kUnknown;
  const float noise = off / _taken;  // in 10 MHz
  const float ratio = (in - _through * noise) / std::max(noise, 1e-20f);
  return static_cast<uint8_t>(std::clamp(db_of(std::max(ratio, 1e-3f)) + 11.5f, 1.f, 60.f));
}

void CarrierReading::read(const float *yr, const float *yq, const float *xr, const float *xq, int n,
                          const float taps[EvenFir::kTaps], std::vector<uint8_t> &over) {
  constexpr int kStep = static_cast<int>(BlockReadings::kStep);
  gains(taps);
  for (int i = 0; i < n;) {
    const int m = std::min(kStep - _have, n - i);
    float in = 0, out = 0;
    int j = i;
    if (m == kStep) {  // (nearly always)
      f4 a{}, b{}, c{}, d{};
      for (; j < i + m; j += 8) {
        const f4 r0 = load4(yr + j), r1 = load4(yr + j + 4), q0 = load4(yq + j), q1 = load4(yq + j + 4);
        const f4 s0 = load4(xr + j) - r0, s1 = load4(xr + j + 4) - r1, t0 = load4(xq + j) - q0, t1 = load4(xq + j + 4) - q1;
        a += r0 * r0 + q0 * q0, b += r1 * r1 + q1 * q1, c += s0 * s0 + t0 * t0, d += s1 * s1 + t1 * t1;
      }
      a += b, c += d;
      in = a[0] + a[1] + a[2] + a[3], out = c[0] + c[1] + c[2] + c[3];
    }
    for (; j < i + m; j++) {
      const float dr = xr[j] - yr[j], dq = xq[j] - yq[j];
      in += yr[j] * yr[j] + yq[j] * yq[j];
      out += dr * dr + dq * dq;
    }
    _sum_in += in, _sum_out += out, _have += m, i += m;
    if (_have == kStep) {
      // Three steps, 5 us; this value is the middle one's, and stands where the last one is (kLate).
      const float all_in = _sum_in + _in[0] + _in[1], all_out = _sum_out + _out[0] + _out[1];
      _in[1] = _in[0], _out[1] = _out[0], _in[0] = _sum_in, _out[0] = _sum_out;
      _sum_in = _sum_out = 0, _have = 0;
      _now = of(all_in, all_out);
    }
    put(m, over);
  }
}

}  // namespace kp
