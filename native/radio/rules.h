// The radio's rules, kept apart from the hardware so they can be tested: how a scan's sightings merge into the
// list of pilots and what is watched next, when stream restarts count as an unstable USB link, signal bars from
// analog's SNR and HDZero's EVM, the gain that follows the signal level (HDZero), and the fixed gain of an analog
// watch (AnalogGain).
#pragma once
#include <array>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <string>
#include <utility>
#include <vector>

namespace kp {

enum class Kind { Analog, Hdz };
enum : int { kAnalog = 1, kHdz = 2, kBoth = 3 };  // the systems a scan looks for, a bit each
inline const char *kind_name(Kind k) { return k == Kind::Hdz ? "hdzero" : "analog"; }

// A video signal a scan found, of either system.
struct Pilot {
  Kind kind = Kind::Analog;
  double hz = 0;         // carrier (analog: as measured; HDZero: the channel's)
  std::string name;      // nearest standard channel ("R4"), "" if none
  std::string std_name;  // analog: NTSC / PAL; HDZero: "HDZero"
  float snr_db = 0;      // analog: the hump over the noise floor
  float evm_db = 0;      // HDZero: the decoder's constellation error, more negative is better
  int64_t seen_ms = 0;   // steady-clock ms of the last scan that saw it
  int bars() const;      // 1..4, comparable between the systems
};

// The channels an HDZero scan visits, by frequency: every one a VTX can be set to (fpvDROID's list, its #53: Raceband,
// the Lowband, E1, F1, F2, F4).
inline constexpr std::array<std::pair<const char *, double>, 20> kHdzChannels{{
    {"L1", 5362e6}, {"L2", 5399e6}, {"L3", 5436e6}, {"L4", 5473e6}, {"L5", 5510e6}, {"L6", 5547e6}, {"L7", 5584e6},
    {"L8", 5621e6}, {"R1", 5658e6}, {"R2", 5695e6}, {"E1", 5705e6}, {"R3", 5732e6}, {"F1", 5740e6}, {"F2", 5760e6},
    {"R4", 5769e6}, {"F4", 5800e6}, {"R5", 5806e6}, {"R6", 5843e6}, {"R7", 5880e6}, {"R8", 5917e6},
}};

// Merge sightings into `list`. The same pilot (same kind, within 4 MHz) is replaced by the newer sighting unless
// that is much worse (analog: over 3 dB less SNR; HDZero: over 3 dB more EVM), then only seen_ms is updated. One
// carrier is one pilot: an analog sighting within 8 MHz of an HDZero pilot seen in the same minute is dropped
// (analog's hump finder takes humps as wide as HDZero's), and so is an HDZero sighting within 25 MHz of a better
// one of the same minute (the front end locks on the edge of a VTX 20 MHz away: F1 and F2). Sorted best first: most bars, HDZero before analog
// among equals, then each system's own measure.
void merge_pilots(std::vector<Pilot> &list, const std::vector<Pilot> &found);

// What to watch after a scan that began at scan_t0_ms; hz 0 = go idle. In order: the listed pilot of
// resume_kind within 4 MHz of resume_hz (what was watched before the scan, or asked for); the best pilot seen
// in this scan; resume_hz itself if > 0 (nothing there now, but it was asked for or being watched).
struct Next {
  double hz;
  Kind kind;
};
Next next_watch(const std::vector<Pilot> &list, double resume_hz, Kind resume_kind, int64_t scan_t0_ms);

// After a whole scan: the channel watched before it (resume_hz, resume_kind) is off the air when its system was
// scanned and nothing of that kind within 4 MHz was seen since scan_t0_ms. Then its row is dropped from `list` and
// true says not to resume it (next_watch with resume_hz 0: the best of this scan, else idle).
bool drop_gone(std::vector<Pilot> &list, double resume_hz, Kind resume_kind, int systems, int64_t scan_t0_ms);

// Stream restarts during a watch: unstable at 3 or more within the last 5 s.
class FaultWindow {
 public:
  void add(int64_t now_ms);
  bool unstable(int64_t now_ms) const;
  void clear() { t_.clear(); }

 private:
  std::deque<int64_t> t_;
};

// 1..4 bars. HDZero's EVM: -13 dB -> 1, -16 -> 2, -19 -> 3, -22 -> 4. Analog's SNR: 15 dB -> 2, 25 -> 3, 35 -> 4.
int evm_bars(float evm_db);
// The gain of an analog watch on Auto (fpvDROID's pick, dcb5b75 #29). The chip's own gain control is made for
// Wi-Fi frames: its frame detector takes FM video for the start of a frame about once a line and steps the gain
// (up to some 13 dB, for 12 us, and back), and each step leaves an offset at the stream's zero frequency: black
// streaks on a middling signal, noise on a stronger one. The stepping buys nothing: an FM signal has one size and
// only must not be clipped. And with the chip's control on, wifi-sdr cannot give a 20 MS/s stream its 20 MHz
// receive filter (the capture freezes: wifi-sdr RxSettings::wide), so 10 to 20 MHz from the centre folds in.
// So Auto is a fixed gain with the frame detector off:
//   kHigh  what the chip idles at with its own control on (IGI 0x40): weak signals were received with it all along
//   kLow   the chip's least, while the stream is clipped at kHigh (a transmitter a metre or two away)
// Clipped is read from the samples' shape, sum(I^4 + Q^4) / sum((I^2 + Q^2)^2): 3/4 for a signal of one size at any
// phase, and for noise; less once I and Q are cut off and the round carrier turns square (fpvDROID's recordings:
// clipped ones 0.67-0.70, the others 0.749-0.78). Back up once the stream, as kHigh would show it, has stayed
// under kMargin of the size it was clipped at for kUpMs; a step up that clips again within kBounceMs halves the
// margin for the next. The clock is the caller's (ms, steady). NOT MEASURED on kepyur's adapters or phone.
class AnalogGain {
 public:
  static constexpr double kHigh = 15, kLow = 0;  // dB on wifi-sdr's scale (RxSettings::gain_db)
  static constexpr int64_t kWindowMs = 50;       // a reading of the stream
  static constexpr int kClippedWindows = 2;      // clipped readings in a row before the gain goes down
  static constexpr int64_t kUpMs = 400, kBounceMs = 5000;
  static constexpr int64_t kSettleMs = 100;      // after a change nothing is read: samples from before it are on
                                                 // their way, and the chip may take a few tries to have the gain
  static constexpr float kClipped = -0.01f;      // the shape, less 3/4: clipped under this ...
  static constexpr float kClipSize = 250;        // ... on a stream at least this large (counts rms)
  static constexpr float kMargin = 0.5f, kMinMargin = 0.125f;
  static constexpr int kStride = 8;              // every so many samples are looked at
  static constexpr double kSameCarrierHz = 1e6;  // a watch within this of the last one is of the same carrier
  static float high_over_low() { return static_cast<float>(std::pow(10.0, (kHigh - kLow) / 20)); }

  // A watch of the carrier at hz begins. Another carrier than the last: kHigh again, nothing known of where it clips.
  void watch_started(double hz);
  // n samples of the watched stream as the chip gave them (either antenna), taken at t_ms. True: gain() has changed.
  bool watch(const std::complex<float> *iq, size_t n, int64_t t_ms);
  double gain() const { return _c.low ? kLow : kHigh; }
  float shape() const { return _c.shape; }  // the last reading: the shape less 3/4 ...
  float size() const { return _c.size; }    // ... and the stream's size, counts rms

 private:
  struct Carrier {
    bool low = false;
    double s4 = 0, p2 = 0, pw = 0;  // the reading under way
    size_t n = 0;
    int64_t t0 = -1;         // when it began (< 0: with the next samples)
    int64_t settle_ms = 0;   // nothing is read before this
    int64_t up_ms = -1;      // when the gain last went up (< 0: never)
    int clipped_n = 0, calm_n = 0;
    float clip_size = 0;     // the stream's size at kHigh when it was found clipped
    float margin = kMargin;
    float shape = 0, size = 0;
  };
  void changed(int64_t t_ms);
  Carrier _c;
  double _hz = 0;  // the carrier _c is of
};

int snr_bars(float snr_db);

// The gain during a watch, from the level of the samples (rms in 12-bit ADC units). Too little gain leaves a
// weak signal under the ADC's own noise, too much overloads the receiver (dsp/hdz/README.md "Gain"). Outside
// kLow..kHigh the gain moves towards kTarget in whole dB, at most kUp up and kDown down per stretch, and the
// stretch after a change is skipped (it holds samples of both gains). MEASURED: clean at rms 411, overloaded at
// 810; an overloaded receiver limits at rms ~1250, so the level it shows is never above the true one and a
// large step down cannot overshoot (kDown is what 1250 asks for).
class GainControl {
 public:
  static constexpr double kTarget = 150, kLow = 85, kHigh = 260;  // rms
  static constexpr double kUp = 6, kDown = 18;                    // dB per change
  explicit GainControl(double gain_db = 12, double max_db = 0) : gain_(gain_db), max_(max_db) {}
  double update(double rms);  // one stretch of samples; returns the gain to use from now on
  double gain() const { return gain_; }

 private:
  double gain_, max_;
  bool skip_ = false;
};

}  // namespace kp
