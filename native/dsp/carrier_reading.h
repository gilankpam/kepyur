// kepyur: how far the carrier is over the noise, every 32 samples, for the notes (field_notes.h). As CarrierStrength has
// it: what the channel filter took off the stream is noise, and there is as much of it a MHz inside the filter as
// outside. This one is there with and without Weak signal boost, and knows that a 10 MS/s stream has noise in 10 of its
// 20 MHz only.
#pragma once
#include <cstdint>
#include <vector>

#include "even_fir.h"

namespace kp {

class CarrierReading {
public:
  explicit CarrierReading(double fs) : _fs(fs) {}
  // The noise reaches from..to MHz of the stream (as it is where the filter sits). Without this: all of it.
  void band(double from, double to);
  // A chunk as the channel filter left it (yr, yq) and as it was before it (xr, xq; as late as y), and that filter's
  // taps. Adds to `over` until it has n more samples' worth, as BlockReadings::over.
  void read(const float *yr, const float *yq, const float *xr, const float *xq, int n, const float taps[EvenFir::kTaps],
            std::vector<uint8_t> &over);
  // ... and where the filter is out.
  void good(int n, std::vector<uint8_t> &over);
  // The reading by sums made elsewhere (layered/): of the power behind the filter tune() was given, and of what it took off.
  void tune(const float taps[EvenFir::kTaps]) { gains(taps); }
  uint8_t of(float in, float off) const;
  void begin() { _due = 0; }  // a new block, with nothing in `over` yet
  static constexpr int kLate = 32;  // samples: `over` tells of the stream so much before

private:
  void put(int n, std::vector<uint8_t> &over);
  void gains(const float taps[EvenFir::kTaps]);

  double _fs, _from = -1e9, _to = 1e9;
  float _taps[EvenFir::kTaps] = {};
  float _through = 0, _taken = 1;  // of noise of 1 a sample in 10 MHz: what goes through the filter, and what it takes
  float _in[3] = {}, _out[3] = {}; // the last whole steps' sums, the newest first
  float _sum_in = 0, _sum_out = 0; // the step in hand's
  int _have = 0;
  uint8_t _now = 0;
  size_t _due = 0;
};

}  // namespace kp
