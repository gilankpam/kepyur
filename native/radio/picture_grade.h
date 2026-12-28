// A measure of the picture (the sync's depth over its noise) held over half seconds, for the apps' edges: poor once
// a window's mean is under `line`, ok again only once one is over `back` (above `line`), so a picture on the line
// does not flicker.
#pragma once
#include <cstdint>

namespace kp {

// The picture grade's lines (PictureGrade: poor under the first, ok again over the second), by the sync's depth over its
// noise (DecoderStats::sync_snr).
// Set on recordings by where the picture turns hard to fly on (docs/DEVELOPMENT.md, "Picture grade").
// shortcut: first guess from recordings, confirm in the air
constexpr float kPoorSyncSnr = 7.f, kOkSyncSnr = 9.f;

class PictureGrade {
 public:
  static constexpr int64_t kWindowMs = 500;
  PictureGrade(float line, float back) : line_(line), back_(back) {}

  // weight 0: ignored. A window closes on the first add kWindowMs or more after it opened, that add's value with it.
  // Nothing added for 2 windows (no picture: lost, or another channel): forgotten, poor with it.
  void add(float value, double weight, int64_t now_ms) {
    if (weight <= 0) return;
    if (last_ms_ >= 0 && now_ms - last_ms_ > 2 * kWindowMs) reset();
    last_ms_ = now_ms;
    if (w_ == 0) t0_ = now_ms;
    sum_ += value * weight, w_ += weight;
    if (now_ms - t0_ < kWindowMs) return;
    const double mean = sum_ / w_;
    if (!poor_ && mean < line_) poor_ = true;
    else if (poor_ && mean > back_) poor_ = false;
    sum_ = w_ = 0;
  }
  bool poor() const { return poor_; }
  void reset() { poor_ = false, sum_ = w_ = 0; }  // (keeps last_ms_: add() sets it)

 private:
  float line_, back_;
  bool poor_ = false;
  double sum_ = 0, w_ = 0;
  int64_t t0_ = 0, last_ms_ = -1;
};

// The picture's torn lines (DecoderStats::rows_torn), for the same edges: a weak signal's sync can read clean where its picture
// is torn (Weak signal boost quiets the one and not the other). Poor once more than kPoor of a window's rows were torn,
// ok again once fewer than kOk were. A lock's first kSettleMs do not count: the channel filter comes in, and a good
// picture's rows are torn until it has.
class TornGrade {
 public:
  // Set on recordings by where the picture is torn (docs/DEVELOPMENT.md, "Picture grade").
  // shortcut: first guess from recordings, confirm in the air
  static constexpr float kPoor = 0.15f, kOk = 0.07f;
  static constexpr int64_t kSettleMs = 500;

  // The decoder's counts as they stand (DecoderStats): rows torn, rows drawn, acquisitions.
  void add(uint64_t torn, uint64_t drawn, uint64_t acquisitions, int64_t now_ms) {
    if (acquisitions != acquisitions_) acquisitions_ = acquisitions, lock_ms_ = now_ms;
    const uint64_t t = torn - torn_, d = drawn - drawn_;
    torn_ = torn, drawn_ = drawn;
    if (d == 0 || now_ms - lock_ms_ < kSettleMs) return;
    clean_.add(1 - static_cast<float>(t) / static_cast<float>(d), static_cast<double>(d), now_ms);
  }
  bool poor() const { return clean_.poor(); }
  void reset() { *this = {}; }  // another decoder: its counts begin at 0

 private:
  PictureGrade clean_{1 - kPoor, 1 - kOk};  // the share of rows that are not torn
  uint64_t torn_ = 0, drawn_ = 0, acquisitions_ = 0;
  int64_t lock_ms_ = 0;
};

}  // namespace kp
