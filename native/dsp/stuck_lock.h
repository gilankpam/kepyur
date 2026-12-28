// kepyur: a lock that a fade left in the wrong place, on a signal that is good again (only with Weak
// signal boost).
//
// While the signal is weak the channel filter goes where the decoder's levels say, and the levels are what comes through
// the filter. In a fade both can end up beside the signal, and with the carrier followed that is quiet
// enough to go on: each keeps the other where it is, and the picture stays away once the signal is back. (Seen for 43 s
// on a Quest, 2026-12-25; in half of the fades made on one recording, rec/pal-20. The filter out alone, or the decoder
// starting over alone, brought back about half of those; both at once all of them, within 0.7 s.)
//
// So while lines are missing the stream is asked past both: a stretch of it as long as acquisition's goes through a plain
// discriminator, with neither the filter nor the follower, and is scored as acquisition would (score_pulses). A clean
// signal's hsyncs score 0.9 and more; kPlain, and it is not for want of signal that they are missing. (How strong the carrier is
// would be less work, and was tried: by how even its envelope is. A signal that reaches the antenna by several ways has
// a ragged one, and rec/pal-20, with 97 % of its lines, read as noise.)
#pragma once
#include <algorithm>
#include <atomic>
#include <cstddef>
#include <vector>

#define kp fpvdroid
#include "fpvdroid/dsp/acquire.h"
#undef kp

namespace kp {

class StuckLock {
public:
  // fs: of the discriminator's output
  explicit StuckLock(double fs) : _fs(fs / kStep), _buf(static_cast<size_t>(fpvdroid::kAcqS * _fs)) {}

  // ---- demod()'s side ----
  // A stretch is wanted, and goes in here: the plain discriminator's output, n samples.
  bool wanted() const { return _state.load(std::memory_order_acquire) == kWanted; }
  void feed(const float *d, size_t n) {
    // (every kStep-th place of a mean over four times as many, 0.8 us: the hsync is 4.7 us long)
    for (size_t i = 0; i < n; i++) {
      _sum += d[i];
      if (++_in < kStep) continue;
      std::rotate(_last, _last + 1, _last + 4);
      _last[3] = _sum / kStep;
      _sum = 0, _in = 0;
      _buf[_n++] = (_last[0] + _last[1] + _last[2] + _last[3]) / 4;
      if (_n < _buf.size()) continue;
      _n = 0;
      _state.store(kFull, std::memory_order_release);
      return;
    }
  }

  // ---- decode()'s side ----
  // After every block (`seconds` of signal). poor: the decoder has a lock, but misses more lines than on a good signal
  // (beside it, it can still find two in three). True: the filter is to go out and the decoder to start over.
  bool stuck(bool poor, double seconds) {
    // (a filter beside the signal can go to and fro: 0.1 s with the lines, 0.3 s without. So a moment with them takes off
    // no more than it lasted.)
    _for = std::max(0.0, _for + (poor ? seconds : -seconds));
    _well = poor ? 0 : _well + seconds;
    if (_well > kWellS) _wait = kWaitS;
    const int state = _state.load(std::memory_order_acquire);
    if (state == kIdle && _for >= _wait) _state.store(kWanted, std::memory_order_release);
    if (state != kFull) return false;
    float best = 0;
    if (poor) {
      for (const float sign : {1.f, -1.f})
        if (const auto s = fpvdroid::score_pulses(_buf, _buf.size(), _fs, sign)) best = std::max(best, s->score);
      _score = best;
      _for = 0;
    }
    _state.store(kIdle, std::memory_order_release);
    if (best < kPlain) return false;
    // (where that does not help, each time costs a few pictures: less often, then)
    _wait = std::min(2 * _wait, kWaitMostS);
    return true;
  }
  float score() const { return _score; }  // the last stretch's

private:
  static constexpr int kStep = 4;
  static constexpr float kPlain = fpvdroid::UpsideDown::kPlain;
  // poor for so long in all, and as long again after each stretch; twice as long after each time it said to start over, up to
  // the most, until the lines have been well for kWellS
  static constexpr double kWaitS = 0.25, kWaitMostS = 4, kWellS = 1;
  enum { kIdle, kWanted, kFull };         // whose the buffer is: decode()'s but for kWanted
  double _fs;
  std::vector<float> _buf;
  std::atomic<int> _state{kIdle};
  size_t _n = 0;
  int _in = 0;
  float _sum = 0, _last[4] = {};
  double _for = 0, _well = 0, _wait = kWaitS;
  float _score = 0;
};

}  // namespace kp
