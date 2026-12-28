// kepyur: how far the carrier is over the noise, every 32 samples, for the notes (field_notes.h).
// What the channel filter took off the stream is noise, and there is as much of it a MHz inside the filter as
// outside. This one is there with and without Weak signal boost, and knows that a 10 MS/s stream has noise in 10 of its
// 20 MHz only.
#pragma once
#include <cstdint>

namespace kp {

class CarrierReading {
public:
  explicit CarrierReading(double fs) : _fs(fs) {}
  // The noise reaches from..to MHz of the stream (as it is where the filter sits). Without this: all of it.
  void band(double from, double to);
  // The channel filter's taps ...
  static constexpr int kTaps = 23;
  void tune(const float taps[kTaps]);
  // ... and the reading (RowNote::over) of the power behind it and of what it took off.
  uint8_t of(float in, float off) const;

private:
  double _fs, _from = -1e9, _to = 1e9;
  float _taps[kTaps] = {};
  float _through = 0, _taken = 1;  // of noise of 1 a sample in 10 MHz: what goes through the filter, and what it takes
};

}  // namespace kp
