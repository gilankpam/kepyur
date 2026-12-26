// kepyur front end: clicks taken out of the discriminator's output (DecoderOpts::clicks, with Weak signal boost).
//
// Where noise is for a moment as large as the carrier it turns the carrier's phase once round. The discriminator makes
// a pulse of that, a whole turn in its area and mostly in two samples, towards the middle of the band: a black dot in a
// bright sky, a white one in a dark bush. Many come in dips of a few milliseconds, too short for the channel filter
// and what is behind it to come in, so this is for whatever goes to the decoder.
//
// A click is where two samples next to each other go kTurns of a turn out of line with what is either side. From black
// to white and back is less (0.48 in two samples of the widest camera seen, 4.8 MHz). A signal that comes by two ways
// can do it at a real edge, a white post on a dark wall: that goes on from line to line, so where the line above and the
// one below both have the like of it there, it stays.
// A click's samples get one level: the middle one of the line above's there, the line below's, and what is either side.
// For the line below to be seen the stream goes out kDelay samples late, always.
#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

#include "history.h"

namespace kp {

class Clicks {
public:
  static constexpr int kDelay = 1312;  // samples: a PAL line at 20 MS/s, and room for a click's own

  explicit Clicks(double fs) : _mhz(static_cast<float>(fs / 1e6)), _x(kPiece), _came(kPiece) {}  // fs: d's rate

  // The next n samples of the discriminator's output (MHz), which become those kDelay back. period: the decoder's line,
  // samples (0: it has none, and nothing is taken out).
  // mended (null: not wanted): where in d each click taken out begins is added, its kLong samples from there on.
  void run(float *d, size_t n, double period, std::vector<uint32_t> *mended = nullptr);
  static constexpr int kLong = 6;                      // a click's own samples, its two in the middle

private:
  static constexpr int kPiece = 4096;
  static constexpr int kAhead = 8;                     // a click is looked for so long before its first sample goes out
  static constexpr int kSide = 4;                      // the samples either side
  bool mend(float *x, const float *came, int line);

  float _mhz;
  WithHistory<float, 2 * kDelay> _x, _came;  // the stream, mended; and as it came
};

}  // namespace kp
