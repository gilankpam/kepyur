// kepyur: how far the carrier is over the noise, for the notes. See carrier_reading.h.
#include "carrier_reading.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>

#include "field_notes.h"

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
  _taps[kTaps / 2] = -1;  // (tune() anew)
}

void CarrierReading::tune(const float taps[kTaps]) {
  if (!std::memcmp(taps, _taps, sizeof _taps)) return;
  std::memcpy(_taps, taps, sizeof _taps);
  // (the filter's response is real, the taps being the same from both ends)
  constexpr int kPoints = 160, kMid = kTaps / 2;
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

uint8_t CarrierReading::of(float in, float off) const {
  if (_taken < 0.02f) return RowNote::kUnknown;
  const float noise = off / _taken;  // in 10 MHz
  const float ratio = (in - _through * noise) / std::max(noise, 1e-20f);
  return static_cast<uint8_t>(std::clamp(db_of(std::max(ratio, 1e-3f)) + 11.5f, 1.f, 60.f));
}

}  // namespace kp
