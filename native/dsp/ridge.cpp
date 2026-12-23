// See ridge.h.
#include "ridge.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

#include "vec.h"

namespace kp {
namespace {
constexpr int S = Ridge::kBins, kHalf = S / 2, W = Ridge::kSlots;
// The bins are kept six rows of four: bin i in place i / 6 of row i % 6, so that each of a row's four places holds a
// run of six bins from top to bottom. A search step's running maxima then go down the six rows, four runs at a time
// (vec.h), in place of along the 21 bins one by one. The three places over are no bin: never the best.
constexpr float kNever = -1e30f;
constexpr int slot(int bin) { return 4 * (bin % 6) + bin / 6; }
constexpr int bin_at(int slot) { return 6 * (slot & 3) + (slot >> 2); }
struct Where {  // bins -3 .. S + 2 to their slots, those that are none to the last slot (no bin either)
  int8_t at[S + 6];
  constexpr Where() : at() {
    for (int b = -3; b < S + 3; b++) at[b + 3] = static_cast<int8_t>(b >= 0 && b < S ? slot(b) : W - 1);
  }
  constexpr int operator[](int bin) const { return at[bin + 3]; }
};
constexpr Where kWhere;
inline f4 max4(f4 a, f4 b) { return a > b ? a : b; }
inline f4 min4(f4 a, f4 b) { return a < b ? a : b; }
typedef int i4 __attribute__((vector_size(16)));
// out[l] = {a[l], b[l], c[l], d[l]}
inline void across(f4 a, f4 b, f4 c, f4 d, f4 *out) {
  const f4 ab0 = __builtin_shufflevector(a, b, 0, 4, 1, 5), ab2 = __builtin_shufflevector(a, b, 2, 6, 3, 7);
  const f4 cd0 = __builtin_shufflevector(c, d, 0, 4, 1, 5), cd2 = __builtin_shufflevector(c, d, 2, 6, 3, 7);
  out[0] = __builtin_shufflevector(ab0, cd0, 0, 1, 4, 5), out[1] = __builtin_shufflevector(ab0, cd0, 2, 3, 6, 7);
  out[2] = __builtin_shufflevector(ab2, cd2, 0, 1, 4, 5), out[3] = __builtin_shufflevector(ab2, cd2, 2, 3, 6, 7);
}
constexpr int rev(int i) { return ((i & 1) << 3) | ((i & 2) << 1) | ((i & 4) >> 1) | ((i & 8) >> 3); }
struct Tables {
  std::complex<float> w16[8];
  f4 win[16], turn_r[16], turn_i[16];  // the window; and times half a bin's turn (the odd bins of 32 from a 16-point FFT)
  Tables() {
    for (int i = 0; i < 16; i++) {
      const float w = static_cast<float>(0.5 - 0.5 * std::cos(2 * M_PI * (i + 1) / 17));
      const std::complex<float> t = std::polar(w, static_cast<float>(-2 * M_PI * i / 32));
      win[i] = all4(w), turn_r[i] = all4(t.real()), turn_i[i] = all4(t.imag());
    }
    for (int i = 0; i < 8; i++) w16[i] = std::polar(1.f, static_cast<float>(-2 * M_PI * i / 16));
  }
};
const Tables kT;
// One level of the FFT below over n values, the lengths known where it is compiled: no loop is left, and no test.
template <int half, int n>
inline __attribute__((always_inline)) void level(f4 *re, f4 *im) {
  for (int base = 0; base < n; base += 2 * half)
    for (int j = 0; j < half; j++) {
      const f4 ur = re[base + j], ui = im[base + j], vr = re[base + j + half], vi = im[base + j + half];
      re[base + j] = ur + vr, im[base + j] = ui + vi;
      const f4 dr = ur - vr, di = ui - vi;
      // (22 of the 32 turns are by 1 or by -j: nothing to multiply)
      if (const int w = j * (8 / half); w == 0) re[base + j + half] = dr, im[base + j + half] = di;
      else if (w == 4) re[base + j + half] = di, im[base + j + half] = -dr;
      else {
        const float wr = kT.w16[w].real(), wi = kT.w16[w].imag();
        re[base + j + half] = dr * wr - di * wi, im[base + j + half] = dr * wi + di * wr;
      }
    }
}
// In place, four hops side by side (vec.h); bin k comes out at rev(k). Compiled into where it is used, on arrays
// of its own, and each half finished before the other is begun: the 16 values of a half stay in registers (as a
// function given pointers it stored and loaded every one at every level, the larger part of its time on ARM).
inline __attribute__((always_inline)) void fft16(f4 *re, f4 *im) {
  level<8, 16>(re, im);
  for (int b = 0; b < 16; b += 8) level<4, 8>(re + b, im + b), level<2, 8>(re + b, im + b), level<1, 8>(re + b, im + b);
}
}  // namespace

void Ridge::Pass::start(uint64_t h) {
  next = h;
  for (int s = 0; s < W; s++) sc[s] = bin_at(s) < S ? 0 : kNever;
}

Ridge::Ridge(double fs)
    : _df(fs / 2 / 32 / 1e6), _e(kRing * W), _cen(kRing), _pk(kRing), _fold(kPhases * W), _foldw(kPhases * W),
      _phase(kRing), _track(kTrack), _out(kOut) {
  static_assert(kHist >= kBlock + kAhead && kRing >= 3 * kBlock + kAhead);
  _line.store(static_cast<float>(fs * 63.5556e-6 / kHopIn));
  auto env = [](const char *k, float &v) { if (const char *s = std::getenv(k)) v = static_cast<float>(std::atof(s)); };  // TEMP
  env("KP_R_LAM", kLamMhz), env("KP_R_PULL", kPull), env("KP_R_FIELD", kPullField), env("KP_R_CAP", kCap);
  env("KP_R_IN", kIn), env("KP_R_OUT", kOutAt), env("KP_R_FOLD", kFold);
  _p1.hist.resize(kHist * 2 * W), _p2.hist.resize(kHist * 2 * W);
  const float lam = static_cast<float>(kLamMhz * _df);
  for (int s = 0; s < W; s++) _ramp[s] = lam * bin_at(s);
}

// The energies of hops h .. h + 3, of each stream, each over its noise; all of it four hops side by side. in[a]:
// stream a's r and q, the kSpan samples from the first hop's first.
void Ridge::hops4(uint64_t h, float centre, const float *const in[2][2]) {
  f4 sum[W];
  for (int i = 0; i < W; i++) sum[i] = all4(i < S ? 0.f : kNever);
  for (int a = 0; a < _ants; a++) {
    // at half rate (pairs summed), then sample i of the four hops side by side: half-rate samples i, i + 8, i + 16,
    // i + 24
    f4 x[2][16];
    for (int c = 0; c < 2; c++) {
      f4 half[10];
      for (int k = 0; k < 10; k++) {
        const f4 lo = load4(in[a][c] + 8 * k), hi = load4(in[a][c] + 8 * k + 4);
        half[k] = __builtin_shufflevector(lo, hi, 0, 2, 4, 6) + __builtin_shufflevector(lo, hi, 1, 3, 5, 7);
      }
      for (int k = 0; k < 4; k++) across(half[k], half[k + 2], half[k + 4], half[k + 6], &x[c][4 * k]);
    }
    // bin i of the 21 is bin i - 10 of the 32: the even ones from the one FFT, the odd from the other (the samples
    // first turned by half a bin)
    f4 e[S], all{};
    {
      f4 re[16], im[16];
      for (int i = 0; i < 16; i++) re[i] = x[0][i] * kT.win[i], im[i] = x[1][i] * kT.win[i];
      fft16(re, im);
      for (int i = 0; i < S; i += 2) {
        const int at = rev(((i - kHalf) & 31) >> 1);
        e[i] = re[at] * re[at] + im[at] * im[at], all += e[i];
      }
    }
    {
      f4 re[16], im[16];
      for (int i = 0; i < 16; i++) {
        re[i] = x[0][i] * kT.turn_r[i] - x[1][i] * kT.turn_i[i];
        im[i] = x[0][i] * kT.turn_i[i] + x[1][i] * kT.turn_r[i];
      }
      fft16(re, im);
      for (int i = 1; i < S; i += 2) {
        const int at = rev(((i - kHalf) & 31) >> 1);
        e[i] = re[at] * re[at] + im[at] * im[at], all += e[i];
      }
    }
    // the noise: the bins but the five in a row that hold the most (the carrier in the window's main lobe), the
    // four hops' as one
    f4 five = e[0] + e[1] + e[2] + e[3] + e[4], most = five;
    for (int i = 5; i < S; i++) five += e[i] - e[i - 5], most = max4(most, five);
    const float noise = sum4(all - most) * (1.f / (4 * (S - 5)));
    // (a plain mean of the first 256 groups: after a change of streams the first group's alone is 12 % out, and
    // the latch goes by it)
    _noise_n[a] = std::min(_noise_n[a] + 1, 256);
    _noise[a] += (noise - _noise[a]) / static_cast<float>(_noise_n[a]);
    const float g = 1 / std::max(_noise[a], 1e-20f);
    // shortcut: the antennas count alike; by each one's strength when one of them is far the weaker
    for (int i = 0; i < S; i++) sum[i] += e[i] * g;
  }
  f4 pk = sum[0];
  for (int i = 1; i < S; i++) pk = max4(pk, sum[i]);
  // from a bin's four hops side by side to a hop's bins by slot: row r is bins r, 6 + r, 12 + r, 18 + r
  float rows[4][W];
  for (int r = 0; r < 6; r++) {
    f4 hop[4];
    across(sum[r], sum[6 + r], sum[12 + r], sum[18 + r], hop);
    for (int l = 0; l < 4; l++) store4(&rows[l][4 * r], hop[l]);
  }
  for (int l = 0; l < 4; l++) take(h + l, rows[l], pk[l], centre);
}

// Hop h's energies in, and into the fold.
void Ridge::take(uint64_t h, const float *e, float pk, float centre) {
  const size_t at = h & (kRing - 1);
  std::memcpy(&_e[at * W], e, W * sizeof(float));
  _cen[at] = centre;
  _pk[at] = pk;
  // the fold (of the energies as they are, never of a track: nothing here feeds on what comes out)
  const double line = _line.load(std::memory_order_relaxed);
  if (++_ph >= line) _ph -= line;
  const int p = std::min(static_cast<int>(_ph), kPhases - 1);
  _phase[at] = static_cast<uint8_t>(p);
  float *f = &_fold[p * W], *fw = &_foldw[p * W], most = 0, all = 0;
  const float quiet = _ants == 2 ? 2.f : 1.f;  // noise alone: 1 a stream
  for (int s = 0; s < W; s++) {
    f[s] += (e[s] - quiet - f[s]) * (1.f / 32);
    fw[s] = std::max(f[s], 0.f);
    most = std::max(most, fw[s]), all += fw[s];
  }
  // one frequency's energy lies half in its bin; a picture's, different in every line, lies all over
  const float w = all > 0.5f ? kFold * std::clamp((most / all - 0.25f) * (1 / 0.15f), 0.f, 1.f) : 0.f;
  for (int s = 0; s < W; s++) fw[s] *= w;
}

// The bin's frequency, moved by the parabola through its energy and its neighbours'. MHz of the stream.
float Ridge::refine(uint64_t h, int bin) const {
  const float *e = &_e[(h & (kRing - 1)) * W];
  float off = 0;
  if (bin > 0 && bin < S - 1) {
    const float l = e[kWhere[bin - 1]], m = e[kWhere[bin]], r = e[kWhere[bin + 1]], d = l - 2 * m + r;
    if (d < 0) off = std::clamp(0.5f * (l - r) / d, -0.5f, 0.5f);
  }
  return _cen[h & (kRing - 1)] + static_cast<float>((bin - kHalf + off) * _df);
}

// Each of the four (line above, line below, field before: 262 lines and 263) gives the bins within kCap of where
// its track was that much less than kCap away, by its weight: the bins further off all lose the same, which is to
// say nothing. Two or three bins each: three are written, the third with nothing where it is too far, and one off
// the end into a slot that is no bin (no test, and no branch that goes either way half the time).
void Ridge::pulls(uint64_t h0, int n, float *add) const {
  const float df = static_cast<float>(_df), per = 1 / df, reach = kCap * per;
  const double line = _line.load(std::memory_order_relaxed);
  const double field = std::floor(_field_lines.load(std::memory_order_relaxed)) * line;
  const double back[4] = {line, -line, field, field + line};
  const float weight[4] = {kPull, kPull, kPullField / 2, kPullField / 2};
  const int64_t first = static_cast<int64_t>(_first), end = static_cast<int64_t>(_blocks * kBlock);
  static_assert(kCap3 && kWhere[S + 2] == W - 1);
  std::memset(add, 0, static_cast<size_t>(n) * W * sizeof(float));
  for (int k = 0; k < 4; k++) {
    // (the track there lies between two hops, the same part of the way for all n)
    const double at = static_cast<double>(h0) - back[k], whole = std::floor(at);
    const float part = static_cast<float>(at - whole), w = weight[k] * df;
    const int64_t i0 = static_cast<int64_t>(whole);
    // (the hops that have a track there)
    const int t0 = static_cast<int>(std::clamp<int64_t>(first - i0, 0, n));
    const int t1 = static_cast<int>(std::clamp<int64_t>(end - 1 - i0, 0, n));
    const auto one = [&](int t) {
      const int64_t i = i0 + t;
      const float was = _track[i & (kTrack - 1)] * (1 - part) + _track[(i + 1) & (kTrack - 1)] * part;
      // in bins, where the reach begins; the first bin in it (64: whole numbers of what is over 0) and how far in
      const float from = std::clamp((was - _cen[(h0 + t) & (kRing - 1)]) * per + kHalf, -2.f, S + 1.f) - reach;
      const int lo = 64 - static_cast<int>(64 - from);
      const float off = lo - from - reach;  // the first bin from the old track: under 0
      float *to = add + t * W;
      to[kWhere[lo]] += w * (reach + off);
      to[kWhere[lo + 1]] += w * std::max(reach - std::fabs(off + 1), 0.f);
      to[kWhere[lo + 2]] += w * std::max(reach - (off + 2), 0.f);
    };
    // the same four hops at a time (vec.h) where neither ring turns over under them
    int t = t0;
    for (; t + 4 <= t1; t += 4) {
      const size_t ti = (i0 + t) & (kTrack - 1), ci = (h0 + t) & (kRing - 1);
      if (ti + 5 > kTrack || ci + 4 > kRing) {
        for (int u = 0; u < 4; u++) one(t + u);
        continue;
      }
      const f4 was = load4(&_track[ti]) * (1 - part) + load4(&_track[ti + 1]) * part;
      const f4 from = min4(max4((was - load4(&_cen[ci])) * per + kHalf, all4(-2.f)), all4(S + 1.f)) - reach;
      const i4 lo = 64 - __builtin_convertvector(64 - from, i4);
      const f4 off = __builtin_convertvector(lo, f4) - from - reach, off1 = off + 1;
      const f4 w0 = w * (reach + off), w1 = w * max4(reach - max4(off1, -off1), all4(0.f));
      const f4 w2 = w * max4(reach - (off + 2), all4(0.f));
      for (int u = 0; u < 4; u++) {
        float *to = add + (t + u) * W;
        to[kWhere[lo[u]]] += w0[u], to[kWhere[lo[u] + 1]] += w1[u], to[kWhere[lo[u] + 2]] += w2[u];
      }
    }
    for (; t < t1; t++) one(t);
  }
}

void Ridge::search(Pass &p, uint64_t g0, uint64_t to, bool with_pulls, uint8_t *bins) {
  const int n = static_cast<int>(to - p.next);
  float add[(kBlock + kAhead) * W];
  if (with_pulls) pulls(p.next, n, add);
  f4 sc[6], ramp[6];
  for (int r = 0; r < 6; r++) sc[r] = load4(p.sc + 4 * r), ramp[r] = load4(_ramp + 4 * r);
  for (int t = 0; t < n; t++) {
    const uint64_t h = p.next + t;
    const size_t at = h & (kRing - 1);
    float *from = &p.hist[(h & (kHist - 1)) * 2 * W];
    for (int r = 0; r < 6; r++) store4(from + 4 * r, sc[r]);
    // The best way into each bin, a jump of k bins costing k lam: from below (the greatest score + ramp at or below
    // it) and from above (score - ramp). Down the rows for the four runs of six, then each run takes the greatest of
    // the runs before it (after it). Which bin it was is found again on the way back, with the best into each kept.
    f4 up[6], down[6];
    up[0] = sc[0] + ramp[0];
    for (int r = 1; r < 6; r++) up[r] = max4(up[r - 1], sc[r] + ramp[r]);
    down[5] = sc[5] - ramp[5];
    for (int r = 4; r >= 0; r--) down[r] = max4(down[r + 1], sc[r] - ramp[r]);
    const f4 u = up[5], d = down[0];
    const float u01 = std::max(u[0], u[1]), d23 = std::max(d[2], d[3]);
    const f4 before = {kNever, u[0], u01, std::max(u01, u[2])}, after = {std::max(d[1], d23), d23, d[3], kNever};
    const float *e = &_e[at * W], *fw = &_foldw[_phase[at] * W];
    for (int r = 0; r < 6; r++) {
      f4 gain = load4(e + 4 * r) + load4(fw + 4 * r);
      if (with_pulls) gain += load4(add + t * W + 4 * r);
      const f4 into = max4(max4(up[r], before) - ramp[r], max4(down[r], after) + ramp[r]);
      store4(from + W + 4 * r, into);
      sc[r] = into + gain;
    }
  }
  p.next = to;
  float now[W], best = 2 * kNever;
  int j = 0;
  for (int r = 0; r < 6; r++) store4(now + 4 * r, sc[r]);
  for (int s = 0; s < W; s++)
    if (now[s] > best) best = now[s], j = bin_at(s);
  // (the scores grow with every hop: only their differences matter)
  for (int r = 0; r < 6; r++) store4(p.sc + 4 * r, sc[r] - best);
  const float lam = _ramp[slot(1)];
  for (uint64_t h = to; h-- > g0;) {
    if (h < g0 + kBlock) bins[h - g0] = static_cast<uint8_t>(j);
    // The bin it came from: the one whose score less the jump is the best that came into this one (to the rounding
    // of the two). Its own most hops, else one near: the nearest first. (The best of it and the two beside it without
    // a branch was slower on a Quest than this branch.)
    const float *from = &p.hist[(h & (kHist - 1)) * 2 * W], into = from[W + kWhere[j]];
    const float least = into - 1e-5f * (std::fabs(into) + 1);
    if (from[kWhere[j]] >= least) continue;
    for (int d = 1; d < S; d++) {
      const int below = j - d, above = j + d;
      if (below >= 0 && from[kWhere[below]] - lam * d >= least) {
        j = below;
        break;
      }
      if (above < S && from[kWhere[above]] - lam * d >= least) {
        j = above;
        break;
      }
    }
  }
}

// Block b has its hops and kAhead beyond: the first search's track of it, and where the ridge goes out the second
// search's of the block two before (which has its line below by now).
void Ridge::block(uint64_t b) {
  uint8_t bins[kBlock];
  const uint64_t h0 = b * kBlock;
  search(_p1, h0, h0 + kBlock + kAhead, false, bins);
  float pk = 0;
  for (int t = 0; t < kBlock; t++) {
    _track[(h0 + t) & (kTrack - 1)] = refine(h0 + t, bins[t]);
    pk += _pk[(h0 + t) & (kRing - 1)];
  }
  _blocks = b + 1;
  _peak.store(pk / kBlock, std::memory_order_relaxed);
  if (h0 < _first + 2 * kBlock) return;
  // the latch, by how strong the block is (its mean strongest bin; for the block two back, near enough)
  const float strength = pk / kBlock;
  if (_told >= 0) _use = _told;
  else if (_use ? strength > kOutAt : strength < kIn) _use = !_use;
  const uint64_t g0 = h0 - 2 * kBlock;
  // ... and where there is no discriminator's output, or not a whole one yet (run(): nothing was demodulated)
  const bool out = _use || kHopIn * g0 < _good;
  _in.store(out, std::memory_order_relaxed);
  if (!out) return;  // (the second search is not run for a stream that goes out as the discriminator had it)
  if (_p2.next != g0 + kAhead) _p2.start(g0), _have_last = false;  // in just now: it starts here
  search(_p2, g0, g0 + kBlock + kAhead, true, bins);
  for (int t = 0; t < kBlock; t++) {
    const float f = refine(g0 + t, bins[t]);
    // hop h's value belongs to sample 16 h + 16 (the middle of its window, as the discriminator counts): the samples
    // from the hop before's up to it, on the straight line between the two
    if (_have_last) {
      const uint64_t s0 = kHopIn * (g0 + t);  // (a multiple of 16, as the ring's length is: only the last can wrap)
      float *o = &_out[s0 & (kOut - 1)];
      const float step = (f - _last) * (1.f / kHopIn);
      if ((s0 & (kOut - 1)) + kHopIn < kOut) {
        f4 v = all4(_last) + all4(step) * f4{1, 2, 3, 4};
        for (int i = 1; i <= kHopIn; i += 4, v += all4(4 * step)) store4(o + i, v);
      } else {
        for (int i = 1; i < kHopIn; i++) o[i] = _last + step * i;
        _out[(s0 + kHopIn) & (kOut - 1)] = f;
      }
    }
    _last = f, _have_last = true;
  }
}

void Ridge::run(const float *r, const float *q, float *d, int n, float centre, bool look, const float *ar,
                const float *aq, const float *br, const float *bq) {
  constexpr int kMost = 4096;  // (the ring holds the delay and this much)
  static_assert(kDelay + kMost <= kOut);
  if (n <= 0) return;
  const int ants = ar && aq && br && bq ? 2 : 1;
  if (n > kMost) {
    run(r, q, d, kMost, centre, look, ar, aq, br, bq);
    const int o = ants == 2 ? kMost : 0, ro = r ? kMost : 0;
    run(r + ro, q + ro, d + kMost, n - kMost, centre, look, ar + o, aq + o, br + o, bq + o);
    return;
  }
  if (!r && ants == 2) _good = _n + n + kSettle;
  if (!r && ants != 2) look = false;  // (no stream at all)
  const size_t in = _n & (kOut - 1), in1 = std::min<size_t>(n, kOut - in);
  std::memcpy(&_out[in], d, in1 * sizeof(float)), std::memcpy(&_out[0], d + in1, (n - in1) * sizeof(float));
  if (ants != _ants) {
    // Other streams from here on. The hops in hand are finished as if the stream before were each of the new ones
    // (it holds the same carrier: a hop or two of a spectrum that is a little off), and the noise is taken anew.
    if (ants == 2) std::memcpy(_tail[1], _tail[0], sizeof _tail[0]);
    _noise_n[0] = _noise_n[1] = 0;
    _ants = ants;
  }
  // shortcut: a stream not looked at any more straight after one that was not demodulated has nothing to go out for
  // its last kDelay samples (0.2 ms of zeros, as the channel filter leaves); the ridge kept on to _good if it shows
  if (!look) _fresh = 0, _use = false, _in.store(false, std::memory_order_relaxed);
  else {
    if (_fresh == 0) {  // a new stretch: nothing of the one before is used
      _blocks = ((_n + 2 * kHopIn) / kHopIn + kBlock - 1) / kBlock;  // the first whole block
      _first = _blocks * kBlock;
      _p1.start(_first), _p2.start(0);
      _have_last = false, _use = false, _noise_n[0] = _noise_n[1] = 0, _ph = 0, _good = 0;
      std::fill(_fold.begin(), _fold.end(), 0.f), std::fill(_foldw.begin(), _foldw.end(), 0.f);
      _in.store(false, std::memory_order_relaxed);
    }
    _fresh += n;
    const float *src[2][2] = {{ants == 2 ? ar : r, ants == 2 ? aq : q}, {br, bq}};
    // the four hops h .. h + 3 are whole with sample 16 h + kSpan - 1: sample 15 of every 64
    for (uint64_t s = _n + ((15 - _n) & 63); s < _n + n; s += 4 * kHopIn) {
      if (s + 1 < kSpan + kHopIn) continue;
      const uint64_t h = (s + 1) / kHopIn - 5;
      if (h < _first) continue;
      // their samples: this call's, or the first of them the call before's
      const int from = static_cast<int>(static_cast<int64_t>(s + 1 - kSpan) - static_cast<int64_t>(_n));
      float joined[2][2][kSpan];
      const float *in[2][2] = {};
      for (int a = 0; a < ants; a++)
        for (int c = 0; c < 2; c++) {
          in[a][c] = src[a][c] + from;
          if (from >= 0) continue;
          std::memcpy(joined[a][c], _tail[a][c] + kSpan + from, -from * sizeof(float));
          std::memcpy(joined[a][c] - from, src[a][c], (kSpan + from) * sizeof(float));
          in[a][c] = joined[a][c];
        }
      hops4(h, centre, in);
      // block b can be searched once hop b N + N + kAhead - 1 is in
      if (h + 4 >= kBlock + kAhead && (h + 4 - kAhead) % kBlock == 0) {
        const uint64_t b = (h + 4 - kAhead) / kBlock - 1;
        if (b >= _blocks && b * kBlock >= _first) block(b);
      }
    }
    for (int a = 0; a < ants; a++)  // the last kSpan samples, for the hops that end in the next call
      for (int c = 0; c < 2; c++) {
        const int keep = std::max(0, kSpan - n);
        std::memmove(_tail[a][c], _tail[a][c] + kSpan - keep, keep * sizeof(float));
        std::memcpy(_tail[a][c] + keep, src[a][c] + n - (kSpan - keep), (kSpan - keep) * sizeof(float));
      }
  }
  const size_t at = (_n - kDelay) & (kOut - 1), at1 = std::min<size_t>(n, kOut - at);
  std::memcpy(d, &_out[at], at1 * sizeof(float)), std::memcpy(d + at1, &_out[0], (n - at1) * sizeof(float));
  _n += n;
}

}  // namespace kp
