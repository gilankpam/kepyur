// fpvDROID decoder: the colour through the channel filter, evened out. See filter_colour.h.
#include "filter_colour.h"

#include <algorithm>

namespace kp {

FilterColour::FilterColour(double fs) : _fs(fs) {
  std::fill(std::begin(_gain), std::end(_gain), 1.f);
  std::fill(std::begin(_gain_chip), std::end(_gain_chip), 1.f);
}

double FilterColour::chip10(double mhz) {
  // The halfband that brings the stream up to 20 MS/s (FrontEnd: 23 taps, Hann-windowed; the same formula), at 20 MS/s.
  constexpr int kHb = 23;
  const double w = 2 * M_PI * mhz / 20;
  double hb = 0.5;
  for (int i = 0; i < kHb; i++) {
    const int k = i - kHb / 2;
    if (k != 0) hb += std::sin(M_PI * k / 2) / (M_PI * k) * (0.5 - 0.5 * std::cos(2 * M_PI * (i + 0.5) / kHb)) * std::cos(w * k);
  }
  return hb * (std::fabs(mhz) < 5 ? 1 : 0.1);
}

void FilterColour::set_chip(float dc_mhz) {
  _chip = true;
  _dc = dc_mhz;
  make_chip();
}

void FilterColour::set_std(const VideoStd &s) {
  if (s.fsc == _fsc) return;
  _fsc = s.fsc;
  make();
}

void FilterColour::set_filter(ChannelFilter::Shape filter) {
  const bool reshaped = filter.width != _filter.width;  // (where it sits only moves the table along ...
  const bool moved = filter.width > 0 && filter.centre != _filter.centre;  // ... unless the chip's is in too)
  _filter = filter;
  if (reshaped) make();
  else if (_chip && moved) make_chip();
}

namespace {
// The channel filter's taps' response to a carrier `mhz` from its middle (the filter's own delay left out).
double filter_response(const float *h, double fs, double mhz) {
  constexpr int D = ChannelFilter::kHistory / 2;
  const double w = 2 * M_PI * mhz * 1e6 / fs;
  double acc = h[D];
  for (int t = 0; t < D; t++) acc += 2 * h[t] * std::cos(w * (D - t));
  return acc;
}
}  // namespace

// Outwards from the chip's centre, each side carrying the last gain over where there is too little carrier.
void FilterColour::make_chip() {
  if (_fsc <= 0) return;
  float h[ChannelFilter::kTaps];
  if (_filter.width > 0) ChannelFilter::taps(_filter.width, _fs, h);
  const auto H = [&](double mhz) {
    return chip10(mhz - _dc) * (_filter.width > 0 ? filter_response(h, _fs, mhz - _filter.centre) : 1.0);
  };
  const double sc = _fsc * 1e-6;
  for (const int step : {1, -1}) {
    float gain = 1;
    for (int i = step > 0 ? kNChip / 2 : kNChip / 2 - 1; i >= 0 && i < kNChip; i += step) {
      const double f = _dc + (i + 0.5 - kNChip / 2) / kPerMhz, carrier = H(f);
      if (carrier >= kLeastCarrier) {
        const double g = (H(f + sc) + H(f - sc)) / (2 * carrier);
        gain = static_cast<float>(1 / std::clamp(g, 1 / kMost, kMost));
      }
      _gain_chip[i] = gain;
    }
  }
}

void FilterColour::make() {
  if (_chip) make_chip();
  if (_filter.width <= 0) return;
  float h[ChannelFilter::kTaps];
  ChannelFilter::taps(_filter.width, _fs, h);
  const auto H = [&](double mhz) { return filter_response(h, _fs, mhz); };
  const double sc = _fsc * 1e-6;
  float gain = 1;
  for (int i = 0; i < kN; i++) {
    const double f = (i + 0.5) / kPerMhz, carrier = H(f);
    if (carrier >= kLeastCarrier) {
      const double g = (H(f + sc) + H(f - sc)) / (2 * carrier);
      gain = static_cast<float>(1 / std::clamp(g, 1 / kMost, kMost));
    }
    _gain[i] = gain;
  }
}

}  // namespace kp
