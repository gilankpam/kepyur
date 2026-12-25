// kepyur: the live SNR of the watched carrier (spectrum.h carrier_snr), twice a second, of 12 ms of the stream.
//
// Of those 12 ms one FFT every 205 us, the same time apart at every rate: one a bank at 40 MS/s. All that fit, half
// overlapped (~940 at 40 MS/s), took a Quest 3S 45 ms by turns with the watch, which has 26 ms of queue there. On 26
// recordings a reading is 0.2 to 0.6 dB rms off that one, which itself moves by 0.04 to 1 dB rms, once 2.9, when its
// 12 ms begin 2 ms later. (Spread out over the stream as fpvDROID's LiveSnr is, 95d3db8, which takes twice as many.)
#pragma once
#include <algorithm>
#include <cmath>
#include <optional>
#include <vector>

#include "spectrum.h"

namespace kp {

class LiveSnr {
public:
  static constexpr int kN = 1024;  // samples an FFT
  // Another watch: its first reading begins with the next block.
  void restart() { _left = 0, _next_ms = 0; }
  // The stream's next n samples at fs, sample(i) the i-th, and the time now. With the last block of a reading: its dB.
  // sample() is asked only for what an FFT takes.
  template <class Sample>
  std::optional<float> block(size_t n, double fs, int64_t t_ms, Sample &&sample) {
    if (!_left || fs != _fs) {
      if (!_left && t_ms < _next_ms) return {};
      _fs = fs;
      _left = static_cast<size_t>(kSpan * fs);
      std::fill(_power.begin(), _power.end(), 0.f);
    }
    const size_t step = static_cast<size_t>(std::lround(kStep * fs));
    for (size_t at = 0; at + kN <= n; at += step) {
      for (int k = 0; k < kN; k++) _x[k] = sample(at + k);
      _fft.run(_x.data(), _window.data(), _bins.data());
      for (int k = 0; k < kN; k++) _power[k] += std::norm(_bins[k]);
    }
    _left -= std::min(_left, n);
    if (_left) return {};
    _next_ms = t_ms + kEveryMs;
    std::vector<float> db(kN);  // (from -fs / 2 on)
    for (int k = 0; k < kN; k++) db[k] = 10 * std::log10(_power[(k + kN / 2) % kN] + 1e-20f);
    return carrier_snr(db, fs, std::min(kBand, 0.4 * fs));
  }

private:
  static constexpr double kSpan = 0.012;         // s of the stream a reading is of
  static constexpr double kStep = 8192 / 40e6;   // s from one FFT to the next
  static constexpr int64_t kEveryMs = 500;       // from a reading's end to the next one's start
  static constexpr double kBand = 8e6;  // +- span the BW20 RX filter passes flat (-0.3 dB at 9.25 MHz, -3 at 10.25)
  Fft _fft{kN};
  std::vector<float> _window = hann(kN), _power = std::vector<float>(kN);
  std::vector<cf> _x = std::vector<cf>(kN), _bins = std::vector<cf>(kN);
  double _fs = 0;
  size_t _left = 0;      // samples of the reading in hand still to come; 0: none is
  int64_t _next_ms = 0;  // when the next one begins
};

}  // namespace kp
