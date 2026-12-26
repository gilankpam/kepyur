// kepyur front end: clicks taken out of the discriminator's output. See clicks.h.
#include "clicks.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace kp {

namespace {
// MEASURED on carriers with noise put on them, whose clicks are known: 0.6 has 85 to 100 in 100 of them, and hardly any
// that is none, with no filter or one down to +-5 MHz. (By the envelope, which has to vanish there, half of them were
// missed towards the ends of the band: it does so between two samples.) With 0.5 a picture with only a little noise
// (12 dB) gets 1 dB worse.
constexpr float kTurns = 0.6f;
constexpr float kSame = 0.4f;  // a line has it too where it goes this much of the way

float mean(const float *x, int n) {
  float s = 0;
  for (int i = 0; i < n; i++) s += x[i];
  return s / static_cast<float>(n);
}
float middle(float a, float b, float c) { return std::max(std::min(a, b), std::min(std::max(a, b), c)); }
}  // namespace

void Clicks::run(float *d, size_t n, double period, std::vector<uint32_t> *mended) {
  const float *const d0 = d;
  const int line = static_cast<int>(std::lround(period));
  const bool can = line > 0 && line + kAhead + kLong <= kDelay;
  while (n > 0) {
    const int m = static_cast<int>(std::min<size_t>(n, kPiece));
    float *x = _x.take(d, m) - kDelay;
    const float *came = _came.take(d, m) - kDelay;
    if (can) {
      // For each sample j the pair (j - 1, j), four times, less the four samples either side of the click's own six
      // (j - 3 to j + 2). two[i]: the pair that begins 7 samples before the i-th j.
      static_assert(kSide == 4 && kLong == 6);
      const float *j = came + kAhead;
      float two[kPiece + 13];
      uint8_t out[kPiece];
      for (int i = 0; i < m + 13; i++) two[i] = j[i - 7] + j[i - 6];
      const float least = 4 * kTurns * _mhz;
      for (int i = 0; i < m; i++)
        out[i] = std::fabs(4 * two[i + 6] - (two[i] + two[i + 2] + two[i + 10] + two[i + 12])) > least;
      for (const uint8_t *o = out; (o = static_cast<const uint8_t *>(std::memchr(o, 1, out + m - o))); o++) {
        const auto i = o - out;
        if (mend(x + kAhead + i, came + kAhead + i, line) && mended) mended->push_back(static_cast<uint32_t>(d - d0 + i + kAhead - kLong / 2));
      }
    }
    std::copy_n(x, m, d);
    d += m, n -= static_cast<size_t>(m);
  }
}

// The click whose two samples are x[-1] and x[0] (came: the same place in the stream as it came).
bool Clicks::mend(float *x, const float *came, int line) {
  float *own = x - kLong / 2;
  const float *up = came - kLong / 2 - line;
  const float side = 0.5f * (mean(own - kSide, kSide) + mean(own + kLong, kSide)), off = mean(own, kLong) - side;
  const float below = mean(own + line, kLong);
  // (As the line above came: its first line mended would take a post's next one with it, and so on down.)
  if ((mean(up, kLong) - side) / off > kSame && (below - side) / off > kSame) return false;
  std::fill_n(own, kLong, middle(mean(own - line, kLong), below, side));
  return true;
}

}  // namespace kp
