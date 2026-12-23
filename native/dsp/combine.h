// kepyur: two antennas of one receiver (the RTL8812BU's path A and path B, both in every sample word) -> one
// stream for FrontEnd::demod. Each antenna's DC out, B delayed to line up with A (no delay on the adapters
// measured so far), then the two added in phase, each weighted by how clean it is (maximal-ratio combining).
//
// Combining, the weights are AntennaWeights' (antenna_weights.h, fpvDROID's d134c57): the pair with the most signal
// for the noise that comes out with it. The noise is measured beside the carrier, each antenna's and the part the two
// share: the adapter's USB 3 link radiates into both paths, and weights that take the two noises for unrelated add
// that part up as they do the signal. They are made from two short stretches of each BLOCK, and move in a straight
// line through the next one. (2026-12-23, PC replay, both antennas: lines that find their hsync on rec/home-20
// 80.6 -> 90.7 %, rec/home-40 81.1 -> 91.2 %, rec/indoor-night 82.8 -> 93.4 %; none of 45 recordings fewer.)
//
// What follows is the estimate before that. It is still select's, and combining's where the stream has no room
// beside the carrier to measure noise in (10 MS/s: AntennaWeights::measures()).
// How clean: an FM carrier has a constant envelope, noise does not, so each antenna's signal and noise powers
// follow from its own 2nd and 4th moments (s^2 = 2 M2^2 - M4). That needs no assumption about the two
// antennas' gains or noise floors being alike (the chip's AGC sets them per path). The phase between them:
// their cross-correlation. Both per BLOCK of samples, smoothed over a few; the weights move in a straight line
// through each block, so a new weight never steps the phase the discriminator sees. A pair of weights means the
// same turned by any common angle: each new pair is turned to lie nearest the one in use, so an antenna without
// a carrier (whose phase against the other is noise) cannot turn the output.
//
// On a weak signal both estimates can read no carrier at all for long stretches although one antenna has the
// picture (m2m4.h has why). There the stream is one antenna alone: the one whose weak reading (WeakReading) is the
// higher, changed over when the other's is kSwitch times that of the one in use. While a carrier is read, the
// antenna in use is the one weighted the more, so that a fall-back starts from there. (fpvDROID f565441; A alone,
// as it was, lost a picture that only B had.)
//
// The estimates are made of the kBandHz around the carrier, not of the whole stream: each antenna's samples (DC out)
// turned so that the carrier is at 0 Hz and added up in runs of fs / kBandHz. The carrier adds up whole there and the
// noise of the rest of the stream does not, so a weak carrier reads 3 dB further over its noise at 20 MS/s and 6 dB at
// 40, where the estimate has an answer at all (m2m4.h); and whatever else is in the stream is left out of it. That was
// a tone 16.4 MHz over the chip's centre with the chip tuned beside the carrier at 40 MS/s (rules.h analog_centre),
// stronger on B: over the whole stream B read 6 dB better than it was and the phase went by the tone. (Recorded
// 2026-12-16, an R4 VTX with both antennas under the noise, picture over noise of a still scene: one antenna alone
// -4.4 dB, both -6.9 dB over the whole stream, -2.4 dB with only that band kept; at 20 MS/s -4.2 and -3.7.)
//
// select: the cleaner antenna alone instead of the weighted sum, for less work: the sums are taken over
// each block's first kStat samples only, and the output is one antenna, its DC out, turned by one fixed angle.
// It changes over when the other is kSwitch times cleaner, at a block's end, and the angle then turns by the
// phase between the two, so the carrier's phase runs on through the change.
//
// Single-threaded, like the rest of the front end.
#pragma once
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "antenna_weights.h"
#include "m2m4.h"

namespace kp {

class Combiner {
 public:
  using cf = std::complex<float>;
  // Samples B leads A. MEASURED: none (-0.2 samples at 40 MS/s, |correlation| 0.97-0.998 at lag 0) on a T3U Plus
  // with kepyur's settings (2026-11-30, rec/ab-still); wifi-sdr FINDINGS had 146 ns, and a 6-sample delay
  // made the combined picture worse than either antenna's. kp_replay --b prints what a recording shows.
  static constexpr double kLeadNs = 0;
  static int skew_for(double fs) { return static_cast<int>(std::lround(kLeadNs * 1e-9 * fs)); }
  // fs: the sample rate (what the weak reading's slow decay is timed by); shift_hz: where the carrier is in the
  // stream (FrontEnd's shift)
  explicit Combiner(int skew, bool select = false, double fs = 40e6, double shift_hz = 0);
  int selected() const { return _sel; }           // select: the antenna in use (0 = A, 1 = B)
  unsigned long switches() const { return _switches; }
  // a, b: the same n instants of each antenna; the combined stream replaces a. State carries across calls:
  // any chunking gives the same output (up to float rounding).
  void process(cf *a, const cf *b, size_t n);
  // The same from the ADC's integers into 16-bit floats (half.h; fpvDROID's, combine_half.h): x: A's I and Q, then
  // B's; r, q: the combined stream's I and Q, in the same ADC steps. The weights are worked out as process() does;
  // the stream is the same but for the 16-bit floats' rounding. Only where halves(n) says so, and on a core that has
  // the arithmetic (half::cpu_has_fp16); the two kinds of call may take turns.
  bool halves(size_t n) const { return _shared && !_skew && n % 8 == 0 && _fill % 8 == 0; }
#if defined(__aarch64__)
  void process(const int16_t *const x[4], size_t n, uint16_t *r, uint16_t *q);
#endif
  // How a stretch's samples are combined (combine_half.h): sample i (from 0) of both antennas by the weights
  // a + (i + 1) da and b + (i + 1) db, and k + (i + 1) dk added, which is what takes the antennas' DCs out.
  struct Ramp {
    cf a, b, k, da, db, dk;
  };
  // The streams go on after a stretch that was not given to process() (FrontEnd::alone): nothing of the estimates
  // from before it is used. The block that begins here has the weights as they were (wrong by now), the next moves
  // to its own, and from the third the output is whole.
  void restart() {
    _first = true, _fill = 0, _wa_step = _wb_step = cf{};
    for (double &v : _q) v = 0;
    for (float &v : _run) v = 0;
  }
  // Carrier-to-noise of an antenna (0 = A, 1 = B) over the whole sampled band, dB (as measured around the carrier,
  // the noise taken to be as much everywhere): its mean carrier power over
  // its mean noise power since this antenna was last asked (the status asks once a second; the estimate the
  // weights use looks back 0.1 ms, and a reading of that showed one instant of a fade or missed it).
  float snr_db(int ant);

 private:
  static constexpr int BLOCK = 1024;      // 26 us at 40 MS/s: far inside a fade
  static constexpr float kAlpha = 0.25f;  // smoothing of the block sums
  static constexpr float kSnrCap = 30;    // ~15 dB: above it an antenna is clean, and two clean ones count alike
  // DC: the mean of this many blocks (1.6 ms at 40 MS/s, 26 lines). Over one block a flat picture area whose
  // frequency happens to sit at 0 Hz is itself a mean, and taking that out takes the carrier out.
  static constexpr int kDcBlocks = 64;
  static constexpr float kSwitch = 1.41f;  // select: how many times cleaner the other antenna must be (1.5 dB)
  static constexpr int kStat = BLOCK / 8;  // select: samples per block the sums are over (one run: an eighth of
                                           // the other antenna's memory is read, not all of it)
  static constexpr double kBandHz = 10e6;  // the estimates are made of this much of the stream, around the carrier
  // Combining: samples per block the estimates' sums are over, its first half. (The runs cost more a sample than the
  // sums over single samples did. On four weak recordings the whole block had 0.1 to 0.5 % more lines find their
  // hsync at twice the work; a quarter of it lost 6 % on one.)
  static constexpr int kEst = BLOCK / 2;
  void block_done();

  double _fs;
  WeakReading _weak[2];  // combining where neither estimate reads a carrier: each antenna's weak reading ...
  int _alone = 0;        // ... and the antenna used alone (while a carrier is read: the one weighted the more)
  int _skew;
  std::vector<cf> _bw;  // antenna B: _skew samples of history, then the chunk in hand
  const bool _select;
  AntennaWeights _aw;         // combining: the weights by the noise beside the carrier, the antennas' shared part known ...
  const bool _shared;         // ... in use: not select, and the stream has room beside the carrier for that noise
  AntennaWeights::Look _look; // ... and the block in hand's stretches for them
  int _sel = 0;
  unsigned long _switches = 0;
  int _fill = 0;        // samples of the current block done
  bool _first = true, _dc_first = true;
  int _dc_blocks = 0;
  cf _dc[2]{};
  int _dec;                      // samples added into one for the estimates: fs / kBandHz (1, 2, 4 or 8)
  cf _turn[8];                   // the turn that brings the carrier to 0 Hz, over one such run (from where a run
                                 // begins makes no difference to the sums: both antennas are turned alike)
  double _q[6]{};                // this block so far, of such runs u: sum |u|^2, sum |u|^4 of A, the same of B, sum
                                 // a conj(b)
  float _run[4]{};               // the run in hand, where a chunk ended inside one
  double _sx[2][2]{};            // sum x (after DC) over kDcBlocks
  // smoothed, per sample
  double _m2[2]{}, _m4[2]{};
  std::complex<double> _c{};
  float _snr[2]{};
  double _sum_s[2]{}, _sum_n[2]{};  // carrier and noise power of the blocks since snr_db(ant)
  float _last_db[2]{-30, -30};      // what snr_db(ant) gave last (given again if no block came since)
  // weights at the block's first sample, moving by `step` per sample
  cf _wa{1, 0}, _wa_step{}, _wb{}, _wb_step{};
};

}  // namespace kp
