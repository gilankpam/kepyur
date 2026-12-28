// kepyur front end: where a 10 MS/s stream's band is cut. Sampled, the band is a circle: what the chip's 10 MHz channel
// lets through just past -5 MHz comes in just under +5. A transmitter whose swing is 7 MHz wide does not always fit
// +-5 MHz at the centres the chip has (a 5 MHz grid): a PAL camera's sync tip at -5.2 MHz read as +4.8, the brightest
// there is, and the lines were lost. Nothing is lost in the stream, only the cut is in the wrong place: so it goes where
// the circle is emptiest, between the tip and white, and the x2 (BringUp in layered/analog_decoder.cpp) puts each side back where it was.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

#include "spectrum.h"

namespace kp {

class Seam {
public:
  // shift_hz: the carrier watched, from the chip's centre. A bright picture leaves no more room between white and the sync
  // tip than there is between the tip and black, and a cut there would take the tip off: that one would put the band's
  // middle 1.4 MHz and more over the carrier, the right one puts it under.
  // shortcut: this takes the sync to be at the low end. An upside-down signal past the edge, its carrier set 1 MHz or more
  // too low, is not put right; go by the decoder's polarity if such a transmitter is ever seen.
  Seam(double fs, double shift_hz)
      : _step(fs / kN / 1e6), _highest(static_cast<int>(std::clamp(shift_hz / 1e6 + kOverMhz, 0.0, kMostMhz) / _step)) {}

  // The stream as it came. True: the cut has moved (centre()).
  bool look(const cf *x, size_t n) {
    for (size_t i = 0; i < n;) {
      const size_t m = std::min(_skip > 0 ? _skip : kN - _fill, n - i);
      if (_skip > 0) {
        _skip -= m;
      } else {
        std::copy(x + i, x + i + m, _buf.begin() + static_cast<long>(_fill));
        if ((_fill += m) == kN) {
          _fill = 0, _skip = kEvery - kN;
          _fft.run(_buf.data(), _win.data(), _bins.data());
          for (size_t k = 0; k < kN; k++) _pow[k] += std::norm(_bins[k]);
          _windows++;
        }
      }
      i += m;
    }
    if (_windows < kWindows) return false;
    _windows = 0;
    // The power (a bin's) about each place for the cut, over what the x2's slope blurs there (kBlurMhz either side)
    const int blur = static_cast<int>(kBlurMhz / _step), most = static_cast<int>(kMostMhz / _step);
    const auto cost = [&](int at) {
      double sum = 0, of = 0;
      for (int k = -blur; k <= blur; k++) {
        const double w = 1 - std::fabs(k) / (blur + 1.0);
        sum += w * w * _pow[static_cast<size_t>(kN / 2 + at + k) % kN], of += w * w;
      }
      return sum / of;
    };
    int best = _at;
    double least = cost(_at) / kBetter;
    for (int at = -most; at <= _highest; at++)
      if (const double c = cost(at); c < least) least = c, best = at;
    // What lay between the two cuts now comes in 10 MHz away: signal, or only the noise there is at the new one?
    const auto bin = [&](int at) { return _pow[static_cast<size_t>(kN / 2 + at) % kN]; };
    double all = 0, moved = 0;
    const double floor = (bin(best - 1) + bin(best) + bin(best + 1)) / 3;
    for (const double p : _pow) all += p;
    for (int at = std::min(_at, best); at <= std::max(_at, best); at++) moved += bin(at) - floor;
    _tore = moved > kSignal * all;
    // A look goes on counting in the ones after it: one that the picture or a fade left short of a part of the signal
    // does not move the cut. Not one of noise alone, which is flat: a signal that comes on is seen for itself.
    double top = 0;
    for (int at = -static_cast<int>(kN) / 2; at < static_cast<int>(kN) / 2; at++) top = std::max(top, cost(at));
    const double keep = top > kSignalOver * cost(best) ? kKeep : 0;
    for (double &p : _pow) p *= keep;
    if (best == _at) return false;
    _at = best;
    return true;
  }
  // The cut's last move took a part of the signal to where it belongs: what was made of the stream before is wrong.
  bool tore() const { return _tore; }
  // The middle of the 10 MHz the stream stands for, MHz from the chip's centre (0: the cut at +-5).
  double centre() const { return _at * _step; }

private:
  // A stretch of kN every kEvery: 3.62 lines PAL, 3.64 NTSC, so that a look goes over the whole of the line. (At 2048, 3.2
  // lines PAL, it saw five places of it, now with the sync among them and now without, and the cut went to the tip.)
  static constexpr size_t kN = 128, kEvery = 2315;
  static constexpr int kWindows = 256;  // a look: 59 ms
  static constexpr double kBlurMhz = 1, kMostMhz = 2, kOverMhz = 0.7;
  static constexpr double kBetter = 2;  // the cut moves for half the power: on noise alone it stays
  static constexpr double kKeep = 0.7;
  static constexpr double kSignalOver = 4;  // the band's fullest place over its emptiest: noise 1.1, signals 12 and more
  // The share of the power that is signal, not noise: what NTSC recordings have between the cuts is 0.06 % and less, a PAL
  // camera's sync tip mostly 0.1 to 3 % (on the chip's slope). Set low: a needless start costs 60 ms of picture, a missed
  // one can cost seconds
  static constexpr double kSignal = 0.0008;
  const double _step;                   // MHz a bin
  const int _highest;                   // the highest the band's middle may go, in bins
  const Fft _fft{kN};
  const std::vector<float> _win = hann(kN);
  std::array<cf, kN> _buf, _bins;
  std::array<double, kN> _pow{};
  size_t _fill = 0, _skip = 0;
  int _windows = 0, _at = 0;
  bool _tore = false;
};

}  // namespace kp
