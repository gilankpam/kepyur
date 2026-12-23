// The ridge demodulator: what the front end gives the decoder in place of the discriminator's output while the
// signal is too weak for a discriminator (under the FM threshold its output is noise before any filter can help: the
// picture goes to black and white specks).
//
// It does not take the phase's step from sample to sample. It takes the short-time spectrum of the stream (halved in
// rate, 16 samples under a Hann window every 8, 32 points: bins 0.3125 MHz apart), each bin's energy over the noise
// floor, and finds the one frequency track through it that collects the most energy, a jump from bin to bin costing
// in proportion to its size (a Viterbi search; the cost is what makes it a picture's line, flat with edges, and what
// carries it through the noise). Then the search again, each step drawn a little to where the first search has the
// lines above and below and the field before: a bounded pull, and to the first search's result only. A pull to its
// own earlier output feeds on itself (a black band below the blanking lines that never ends).
//
// What comes out is the brightness alone and soft, about 0.6 MHz of it: no colour, no fine detail. Measured on
// rec/indoor-night + noise, picture over noise at a carrier 3 / 0 / -3 dB over the noise in 7 MHz: the discriminator
// -10 / -14 / -19 dB, the ridge +10 / +8 / +6. docs/DEVELOPMENT.md "Weak signal".
#pragma once
#include <atomic>
#include <complex>
#include <cstdint>
#include <vector>

namespace kp {

class Ridge {
public:
  static constexpr int kBins = 21;       // -3.125 .. +3.125 MHz about the stream's 0
  static constexpr int kSlots = 24;      // ... as they are kept: six rows of four (ridge.cpp)
  static constexpr int kHopIn = 16;      // input samples a hop
  static constexpr int kBlock = 64;      // hops searched at a time ...
  static constexpr int kAhead = 24;      // ... with this many beyond them seen first
  // How late the stream comes out, in samples: two blocks for the second search to have the line below, one for
  // the hops to arrive, and the look ahead. 0.17 ms at 20 MS/s. The same whether the ridge is in or not.
  static constexpr int kDelay = kHopIn * (3 * kBlock + kAhead + 2);

  explicit Ridge(double fs);  // fs: the discriminator's rate (20e6)

  // The next n samples. r, q: the stream the discriminator read, `centre` MHz of it at 0. d: the discriminator's
  // output (MHz); it becomes the output kDelay samples back: the discriminator's, or the ridge's where the signal was
  // weak. look: the stream is worth searching (the front end: the channel filter is in); without it nothing is
  // searched and the discriminator's goes through.
  // ar, aq, br, bq: the two antennas' own streams, mixed as r, q are and in step with them (null: none). With them
  // the spectrum is taken of each and the energies added, bin by bin, each over its own noise: nothing has to be
  // lined up, and nothing cancels where the combiner that made r, q had the antennas' phase wrong (a fast fade).
  // The streams may be other ones from one call to the next: the search goes on (they hold the same carrier).
  // r, q null (with the antennas' streams): nothing was demodulated, d holds nothing. What comes out for these
  // samples is the ridge's, and for the kSettle after them, whatever the signal's strength by then.
  void run(const float *r, const float *q, float *d, int n, float centre, bool look, const float *ar = nullptr,
           const float *aq = nullptr, const float *br = nullptr, const float *bq = nullptr);

  // The line's length in samples and the lines in a field (262.5 / 312.5): where the lines above and below and the
  // field before are. Any thread.
  void set_line(double samples, double field_lines) {
    _line.store(static_cast<float>(samples / kHopIn), std::memory_order_relaxed);
    _field_lines.store(static_cast<float>(field_lines), std::memory_order_relaxed);
  }
  bool in() const { return _in.load(std::memory_order_relaxed); }       // the ridge's output is going out
  // run()'s side: the signal is weak by the latch, so the ridge's output goes out for what is coming in now (as far
  // as can be told two blocks behind) and the discriminator's is not looked at
  bool weak() const { return _use; }
  // The latch from outside, for whoever knows the signal's strength better (the front end with the carrier follower,
  // demod.cpp): from the next block searched the ridge's output goes out, or does not. Never called: its own measure.
  void told(bool weak) { _told = weak; }
  // Samples a stream that is demodulated again after a stretch that was not takes to be whole: two blocks of the
  // combiner (Combiner::restart) and the channel filter's history.
  static constexpr int kSettle = 3 * 1024;
  float peak() const { return _peak.load(std::memory_order_relaxed); }  // the strongest bin over the noise, lately

private:
  using cf = std::complex<float>;
  static constexpr int kRing = 256;         // hops of energies kept: three blocks and the look ahead
  static constexpr int kHist = 128;         // hops of a search's scores kept: a block and the look ahead
  static constexpr int kTrack = 32768;      // hops of the first search's track kept: more than a field
  static constexpr int kOut = 8192;         // samples of output kept
  float kLamMhz = 7, kPull = 12, kPullField = 24, kCap = 0.4f;  // TEMP tunable
  static constexpr bool kCap3 = true;       // (pulls() writes three bins a pull: kCap under a bin and a half, 0.47 MHz)
  float kIn = 30, kOutAt = 45;
  static constexpr int kPhases = 96;        // hops in the longest line, and some
  float kFold = 6;         // how much the lines' fold counts beside a hop's own energy  // the block's mean strongest bin over the noise: in below, out above

  // One of the two searches: its scores go on hop by hop, each hop taken once.
  struct Pass {
    float sc[kSlots] = {};    // the scores by slot, after hop next - 1
    std::vector<float> hist;  // kHist x 2 kSlots: the scores each hop set out from and the best into each, for the way back
    uint64_t next = 0;        // the next hop to take
    void start(uint64_t h);
  };

  void hops4(uint64_t h, float centre, const float *const in[2][2]);  // hops h .. h + 3
  // e: hop h's energies by slot, over the noise, the antennas' added; pk: the most of them
  void take(uint64_t h, const float *e, float pk, float centre);
  void block(uint64_t b);
  // The pass's scores on through the hops before `to`, then its track back from there: the bins of [g0, g0 + kBlock).
  void search(Pass &p, uint64_t g0, uint64_t to, bool pulls, uint8_t *bins);
  // What the first search's track a line above and below and a field before adds to the scores of hops [h0, h0 + n).
  void pulls(uint64_t h0, int n, float *add) const;
  float refine(uint64_t h, int bin) const;

  double _df;                                // MHz a bin
  std::atomic<float> _line{79.44f}, _field_lines{262.5f};
  std::atomic<bool> _in{false};
  std::atomic<float> _peak{0};
  uint64_t _n = 0;                           // samples so far
  uint64_t _fresh = 0;                       // ... of them looked at without a break, to now
  uint64_t _first = 0;                       // the first hop of this stretch of looking
  uint64_t _blocks = 0;                      // blocks searched once so far (the next: _blocks)
  int _ants = 1;                             // streams searched: the one, or the two antennas'
  static constexpr int kSpan = 5 * kHopIn;   // samples under four hops: each 32, a hop apart
  float _tail[2][2][kSpan] = {};             // each stream's (r, q) last samples of the call before
  std::vector<float> _e;                     // kRing x kSlots: energy over noise
  std::vector<float> _cen;                   // kRing: `centre` at each hop
  std::vector<float> _pk;                    // kRing: the strongest bin over the noise
  float _noise[2] = {};                      // each stream's noise in a bin ...
  int _noise_n[2] = {};                      // ... and of how many groups of hops it is the mean (up to 256)
  uint64_t _good = 0;                        // the first sample whose discriminator output is whole (kSettle)
  // What is the same in every line (the sync pulse, the porches): each bin's energy by where in the line the hop is,
  // averaged over some 32 lines, less the noise; and how much of it is in one place (0 to 1). A hop's energies have
  // this added where it is sharp. It is why the track goes down into the sync pulses of a signal too weak for one
  // pulse to pay for the two jumps, and the decoder behind has its levels and its lines.
  std::vector<float> _fold, _foldw;          // kPhases x kSlots: the fold; and what it adds to a hop's scores
  std::vector<uint8_t> _phase;               // kRing: where in the line each hop is, counted on from hop to hop
  double _ph = 0;
  std::vector<float> _track;                 // kTrack: first search, MHz of the stream
  Pass _p1, _p2;                             // the first search; the second, with the first's track pulling
  float _ramp[kSlots] = {};                  // what a jump to each slot's bin from bin 0 costs
  float _last = 0;                           // the second search's last hop, for the samples up to its next
  bool _have_last = false;
  bool _use = false;                         // the latch: the ridge goes out
  int8_t _told = -1;                         // ... as told() has it (0, 1); -1: by its own measure
  std::vector<float> _out;                   // kOut: the output by sample
};

}  // namespace kp
