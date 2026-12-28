// A recording's fields made better after the flight. See repair.h.
#include "repair.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <thread>

#if defined(__aarch64__)
#include <arm_neon.h>
#endif

#define kp fpvdroid  // theirs
#include "fpvdroid/dsp/deinterlace.h"
#undef kp

namespace kp {

namespace {

constexpr int kW = 720, kCW = kW / 2;     // a field's luma, its colours
constexpr int kSW = kW / 4;               // the guides, half as high as the field
constexpr int kBlocks = kW / 8;           // of a row
constexpr int kNodes = kSW / 4;           // the motion's points across: every 16 pixels, and every 8 rows down
constexpr int kEdge = 2;                  // rows at the top and the bottom: in NTSC the half lines are there, black in the one
                                          // kind of field where the other has a picture, so they are not for each other
constexpr int kSide = 32;                 // columns at either side in which a camera's black margin is looked for
constexpr int kEach = 3, kMost = 2 * kEach + 1;  // fields looked at either side; all of them and the field itself

// ---- noise -----------------------------------------------------------------------------------------------------------
// What a reading of the carrier over the noise (RowNote::over) means for the picture: its error against the same take
// without the added noise, rms, of 255. Measured 2026-12-26 with scripts/dvr-score.sh on 40 clips: ten takes (its nine and one more, docs/DEVELOPMENT.md), NTSC and PAL,
// 10, 20 and 40 MS/s, four transmitters, at 8 Mbit/s; the takes lie within about a third of it either way. Weak signal
// boost (FieldNotes::mends) smooths the picture before it is recorded.
struct Means {
  int over;
  float boost, plain;
};
constexpr Means kLuma[] = {{1, 45, 84},    {5, 32, 75},    {7, 28, 62},      {9, 22, 49},   {11, 17.5f, 39.5f}, {13, 15.5f, 35},   {15, 13, 29},    {17, 11, 22.5f}, {19, 9.5f, 17.5f},
                           {21, 8.5f, 14.5f}, {23, 7.5f, 12.5f}, {25, 7, 10}, {27, 6, 8.5f}, {29, 5, 6.5f},     {31, 4, 4.5f},     {34, 3.2f, 3.7f}, {61, 3, 3}};
constexpr Means kColour[] = {{1, 10, 11},     {5, 9.5f, 10.5f}, {9, 8.5f, 9.5f}, {11, 7.8f, 8.7f}, {13, 7, 7.8f},  {15, 6.2f, 7}, {17, 5.6f, 6.2f}, {19, 5, 5.5f},
                             {21, 4.5f, 4.8f}, {23, 4, 4.3f},    {25, 3.7f, 3.7f}, {27, 3.3f, 3.3f}, {29, 2.8f, 3}, {34, 2.3f, 2.5f}, {61, 2, 2.2f}};
constexpr float kTorn[2] = {24, 40};    // ... at least, in a row whose longest run of noise is kTornRun or more, or by a mended dot
constexpr int kTornRun = 3;
// A row left as it was some frames before (Hold torn lines): the reading is of the signal that is not shown. And one whose
// sync was not found: its levels and its place are a guess.
// (Measured with the table; the second for boost and a reading of kNoSignal or less.)
constexpr float kKeptRow = 35, kUnlocked = 40, kUnlockedWeak = 90;
constexpr int kNoSignal = 11;
constexpr float kNotDrawn = 170, kNoColour = 15;
constexpr int kUnknownAs = 25;          // a reading that is not known is taken for this one

struct NoiseTable {
  float luma[2][64], colour[2][64];
  NoiseTable() {
    const auto fill = [](std::span<const Means> m, float (*to)[64]) {
      for (int v = 0; v < 64; v++) {
        const int at = std::clamp(v ? v : kUnknownAs, m.front().over, m.back().over);
        size_t i = 1;
        while (m[i].over < at) i++;
        const float a = static_cast<float>(at - m[i - 1].over) / static_cast<float>(m[i].over - m[i - 1].over);
        to[0][v] = m[i - 1].plain + a * (m[i].plain - m[i - 1].plain);
        to[1][v] = m[i - 1].boost + a * (m[i].boost - m[i - 1].boost);
      }
    };
    fill(kLuma, luma), fill(kColour, colour);
  }
};
const NoiseTable &noise_table() {
  static const NoiseTable t;
  return t;
}

// How rough a spot is: the mean square, over a block of 8 pixels, of the picture's second difference along the row of what
// a row differs from the two around it. An edge along or across the rows gives next to nothing; noise gives kRough
// times its variance (white: 9; the discriminator's is stronger the finer it is, the recording's coder takes some of
// that away: measured on the same clips, 5 to 11).
constexpr float kRough = 7;

// ---- the motion's grid ------------------------------------------------------------------------------------------------
struct Flow {                     // at each node: how far the other field's picture of it lies, in pixels of the guide
  std::vector<float> x, y, sure;  // sure: 0 to 1
};

struct Pyramid {
  static constexpr int kLevels = 4;
  int w[kLevels], h[kLevels];
  std::vector<uint8_t> p[kLevels];
  void build(const std::vector<uint8_t> &guide, int rows) {
    w[0] = kSW, h[0] = rows, p[0] = guide;
    for (int l = 1; l < kLevels; l++) {
      const int from = w[l - 1];
      w[l] = w[l - 1] / 2, h[l] = h[l - 1] / 2;
      p[l].resize(static_cast<size_t>(w[l] * h[l]));
      for (int y = 0; y < h[l]; y++) {
        const uint8_t *a = &p[l - 1][static_cast<size_t>(2 * y * from)], *b = a + from;
        uint8_t *o = &p[l][static_cast<size_t>(y * w[l])];
        for (int x = 0; x < w[l]; x++) o[x] = static_cast<uint8_t>((a[2 * x] + a[2 * x + 1] + b[2 * x] + b[2 * x + 1] + 2) >> 2);
      }
    }
  }
};

}  // namespace

struct Repair::Work {
  std::vector<float> rough;        // rows x kBlocks
  std::vector<float> luma;         // variance, rows x kBlocks
  std::vector<float> colour;       // variance, rows/2 x kNodes (8 colour pixels each)
  std::array<float, 2 * kSide> sides;  // the mean of each column there, from the outside in: left, right
  int left = 0, right = 0;             // columns of the margins and their blurred edge, which stand still
  std::vector<uint8_t> guide, clean;  // kSW x rows/2
  std::vector<float> guide_sure;   // one over the guide's variance
  std::vector<float> guide_noise;  // variance, rows/2 x kGuideBlocks
  Flow first[2], flow[2];          // to the field before and the one after
  std::array<bool, 6> done{};      // which stages it has
};

namespace {

constexpr int kGuideBlocks = (kSW + 7) / 8;

// ---- motion between two guides: an 8 x 8 patch at each node, from the coarse level to the fine ------------------------
struct Search {
  const Pyramid &here, &there;
  int node_rows;
  const std::vector<float> *sure;  // of `here`, or null
  bool streaks;  // the noise lies along the rows: Weak signal boost's filter leaves it so

  void level(int l, Flow &o, int turns) const;
  void smooth(Flow &o, float pull) const;
  void run(Flow &o, int from) const {
    if (from == Pyramid::kLevels - 1) o.x.assign(static_cast<size_t>(kNodes * node_rows), 0), o.y = o.x;
    o.sure.assign(o.x.size(), 0);
    for (int l = from; l >= 0; l--) level(l, o, l ? 6 : 4), smooth(o, l ? 1.f : 0.5f);
  }
};

// What one look at a patch gives: d is (there, moved) - here, of its 64 pixels, times 4
struct Sums {
  int d = 0, dd = 0, dx = 0, dy = 0;
};

#if defined(__aarch64__)
inline Sums look(const uint8_t *p, int w, int ax, int ay, const int16_t *t, const int16_t *gx, const int16_t *gy) {
  const uint8x8_t left = vdup_n_u8(static_cast<uint8_t>(64 - ax)), right = vdup_n_u8(static_cast<uint8_t>(ax));
  const auto across = [&](const uint8_t *q) { return vreinterpretq_s16_u16(vshrq_n_u16(vmlal_u8(vmull_u8(vld1_u8(q), left), vld1_u8(q + 1), right), 1)); };
  int32x4_t a = vdupq_n_s32(0), b = a, c = a, d = a;
  int16x8_t h0 = across(p);
  for (int y = 0; y < 8; y++) {
    p += w;
    const int16x8_t h1 = across(p);
    // (ay * 512 would not fit where ay is 64)
    int16x8_t v = vrshrq_n_s16(vaddq_s16(h0, vqrdmulhq_n_s16(vshlq_n_s16(vsubq_s16(h1, h0), 1), static_cast<int16_t>(ay * 256))), 3);
    h0 = h1;
    v = vsubq_s16(v, vshlq_n_s16(vld1q_s16(t + 8 * y), 2));
    const int16x8_t x = vld1q_s16(gx + 8 * y), z = vld1q_s16(gy + 8 * y);
    a = vpadalq_s16(a, v);
    b = vmlal_s16(vmlal_high_s16(b, v, v), vget_low_s16(v), vget_low_s16(v));
    c = vmlal_s16(vmlal_high_s16(c, v, x), vget_low_s16(v), vget_low_s16(x));
    d = vmlal_s16(vmlal_high_s16(d, v, z), vget_low_s16(v), vget_low_s16(z));
  }
  return {vaddvq_s32(a), vaddvq_s32(b), vaddvq_s32(c), vaddvq_s32(d)};
}
#else
inline Sums look(const uint8_t *p, int w, int ax, int ay, const int16_t *t, const int16_t *gx, const int16_t *gy) {
  // (in the NEON's steps, rounded as it rounds: a search that went another way on another machine could find another motion)
  const auto across = [&](const uint8_t *q) { return (q[0] * (64 - ax) + q[1] * ax) >> 1; };
  Sums s;
  for (int y = 0; y < 8; y++, p += w)
    for (int x = 0; x < 8; x++) {
      const int k = 8 * y + x, up = across(p + x), down = across(p + w + x);
      const int v = ((up + (((down - up) * ay + 32) >> 6) + 4) >> 3) - 4 * t[k];
      s.d += v, s.dd += v * v, s.dx += v * gx[k], s.dy += v * gy[k];
    }
  return s;
}
#endif

// How much of what does not fit is taken for the noise's own slopes, up and down more where the noise lies along the rows.
// (0.15 to 0.5 score alike on ten takes; 1 and more loses fast movement)
constexpr float kHold = 0.3f, kHoldStreaks = 1;
// Inverse search: the patch's own slopes say which way a difference points. Its mean is left out of it, so that a change
// of brightness is no motion.
void Search::level(int l, Flow &o, int turns) const {
  const int w = here.w[l], h = here.h[l], step = l < 2 ? 1 : 2;
  const uint8_t *I = here.p[l].data(), *J = there.p[l].data();
  const float scale = 1.f / static_cast<float>(1 << l);
  for (int gy = 0; gy < node_rows; gy += step)
    for (int gx = 0; gx < kNodes; gx += step) {
      const size_t g = static_cast<size_t>(gy * kNodes + gx);
      const int x0 = std::clamp(static_cast<int>(static_cast<float>(gx * 4 + 2) * scale - 3.5f), 1, w - 9);
      const int y0 = std::clamp(static_cast<int>(static_cast<float>(gy * 4 + 2) * scale - 3.5f), 1, h - 9);
      int16_t dx[64], dy[64], t[64];
      int sx = 0, sy = 0, xx = 0, xy = 0, yy = 0;
      for (int y = 0; y < 8; y++) {
        const uint8_t *p = I + (y0 + y) * w + x0;
        for (int x = 0; x < 8; x++) {
          const int k = 8 * y + x;
          dx[k] = static_cast<int16_t>(p[x + 1] - p[x - 1]), dy[k] = static_cast<int16_t>(p[x + w] - p[x - w]), t[k] = p[x];
          sx += dx[k], sy += dy[k], xx += dx[k] * dx[k], xy += dx[k] * dy[k], yy += dy[k] * dy[k];
        }
      }
      const float A = 0.25f * (static_cast<float>(xx) - static_cast<float>(sx) * static_cast<float>(sx) / 64) + 40;
      const float b = 0.25f * (static_cast<float>(xy) - static_cast<float>(sx) * static_cast<float>(sy) / 64);
      const float C = 0.25f * (static_cast<float>(yy) - static_cast<float>(sy) * static_cast<float>(sy) / 64) + 40;
      const float from_x = o.x[g] * scale, from_y = o.y[g] * scale;
      float fx = from_x, fy = from_y, best_x = fx, best_y = fy, best = 1e9f;
      for (int turn = 0;; turn++) {
        const float px = std::clamp(static_cast<float>(x0) + fx, 0.f, static_cast<float>(w) - 9.01f);
        const float py = std::clamp(static_cast<float>(y0) + fy, 0.f, static_cast<float>(h) - 9.01f);
        const int ix = static_cast<int>(px), iy = static_cast<int>(py);
        const Sums s = look(J + iy * w + ix, w, static_cast<int>((px - static_cast<float>(ix)) * 64 + 0.5f),
                            static_cast<int>((py - static_cast<float>(iy)) * 64 + 0.5f), t, dx, dy);
        const float off = (static_cast<float>(s.dd) - static_cast<float>(s.d) * static_cast<float>(s.d) / 64) / 16;
        if (off < best) best = off, best_x = fx, best_y = fy;
        else if (turn) break;
        if (turn == turns) break;
        const float u = 0.125f * (static_cast<float>(s.dx) - static_cast<float>(s.d) * static_cast<float>(sx) / 64);
        const float v = 0.125f * (static_cast<float>(s.dy) - static_cast<float>(s.d) * static_cast<float>(sy) / 64);
        // What does not fit is noise as well, and noise has slopes of its own: the start is held on to by as much, so that
        // a plain wall goes with its surroundings and not with its noise.
        const float hold_x = kHold * off, hold_y = streaks ? kHoldStreaks * off : hold_x, a = A + hold_x, c = C + hold_y, det = 1 / (a * c - b * b);
        const float p = u + hold_x * (fx - from_x), q = v + hold_y * (fy - from_y);
        const float by_x = std::clamp((c * p - b * q) * det, -4.f, 4.f), by_y = std::clamp((a * q - b * p) * det, -4.f, 4.f);
        fx -= by_x, fy -= by_y;
        if (by_x * by_x + by_y * by_y < 4e-4f) break;
      }
      const float half = 0.5f * (A + C), least = half - std::sqrt(std::max(0.f, half * half - (A * C - b * b)));  // the smaller eigenvalue
      const float known = sure ? (*sure)[static_cast<size_t>(std::min(here.h[0] - 1, gy * 4 + 2) * kSW + gx * 4 + 2)] : 1;
      o.sure[g] = least / (least + 600) * 64 / (64 + best) * std::min(1.f, known * 100);
      if (std::fabs(best_x - o.x[g] * scale) > 8 || std::fabs(best_y - o.y[g] * scale) > 8) o.sure[g] *= 0.1f;
      o.x[g] = best_x / scale, o.y[g] = best_y / scale;
    }
  if (step == 2)
    for (int gy = 0; gy < node_rows; gy++)
      for (int gx = 0; gx < kNodes; gx++) {
        const size_t g = static_cast<size_t>(gy * kNodes + gx), s = static_cast<size_t>(gy / 2 * 2 * kNodes + gx / 2 * 2);
        if (g != s) o.x[g] = o.x[s], o.y[g] = o.y[s], o.sure[g] = o.sure[s];
      }
}

// A node that found little takes what its neighbours have; so does one that is far off them.
void Search::smooth(Flow &o, float pull) const {
  constexpr int R = 3;
  constexpr float k[2 * R + 1] = {.03f, .11f, .22f, .28f, .22f, .11f, .03f};
  const size_t n = o.x.size();
  static thread_local std::vector<float> a[3], b[3];
  for (int i = 0; i < 3; i++) a[i].resize(n), b[i].resize(n);
  for (size_t i = 0; i < n; i++) {
    const float w = o.sure[i] + 1e-4f;
    a[0][i] = o.x[i] * w, a[1][i] = o.y[i] * w, a[2][i] = w;
  }
  for (int y = 0; y < node_rows; y++)
    for (int x = 0; x < kNodes; x++)
      for (auto i = 0; i < 3; i++) {
        float s = 0;
        for (int d = -R; d <= R; d++) s += k[d + R] * a[i][static_cast<size_t>(y * kNodes + std::clamp(x + d, 0, kNodes - 1))];
        b[i][static_cast<size_t>(y * kNodes + x)] = s;
      }
  for (int y = 0; y < node_rows; y++)
    for (int x = 0; x < kNodes; x++) {
      float s[3] = {};
      for (int i = 0; i < 3; i++)
        for (int d = -R; d <= R; d++) s[i] += k[d + R] * b[i][static_cast<size_t>(std::clamp(y + d, 0, node_rows - 1) * kNodes + x)];
      const size_t i = static_cast<size_t>(y * kNodes + x);
      const float mx = s[0] / s[2], my = s[1] / s[2], dx = o.x[i] - mx, dy = o.y[i] - my;
      float own = o.sure[i] / (o.sure[i] + pull * std::max(s[2], .02f));
      if (dx * dx + dy * dy > 9) own *= 9 / (dx * dx + dy * dy);
      o.x[i] = mx + own * dx, o.y[i] = my + own * dy;
    }
}

float at(const std::vector<float> &g, float x, float y, int node_rows) {
  x = std::clamp(x, 0.f, kNodes - 1.001f), y = std::clamp(y, 0.f, static_cast<float>(node_rows) - 1.001f);
  const int i = static_cast<int>(x), j = static_cast<int>(y);
  x -= static_cast<float>(i), y -= static_cast<float>(j);
  const float *p = &g[static_cast<size_t>(j * kNodes + i)];
  return (p[0] * (1 - x) + p[1] * x) * (1 - y) + (p[kNodes] * (1 - x) + p[kNodes + 1] * x) * y;
}

// a, and from where that leads on by b
void chain(const Flow &a, const Flow &b, int node_rows, Flow &o) {
  const size_t n = a.x.size();
  o.x.resize(n), o.y.resize(n);
  for (int y = 0; y < node_rows; y++)
    for (int x = 0; x < kNodes; x++) {
      const size_t i = static_cast<size_t>(y * kNodes + x);
      const float u = static_cast<float>(x) + a.x[i] / 4, v = static_cast<float>(y) + a.y[i] / 4;
      o.x[i] = a.x[i] + at(b.x, u, v, node_rows), o.y[i] = a.y[i] + at(b.y, u, v, node_rows);
    }
}

// ---- 8 pixels of a plane from between its pixels: cubic, 32 steps ------------------------------------------------------
struct Cubic {
  int16_t t[33][4];
  Cubic() {
    for (int i = 0; i <= 32; i++) {
      const auto k = [](double d) {
        constexpr double a = -0.6;
        d = std::fabs(d);
        return d < 1 ? (a + 2) * d * d * d - (a + 3) * d * d + 1 : a * d * d * d - 5 * a * d * d + 8 * a * d - 4 * a;
      };
      int sum = 0;
      for (int j = 0; j < 4; j++) t[i][j] = static_cast<int16_t>(std::lrint(64 * k(i / 32. + 1 - j))), sum += t[i][j];
      t[i][i < 16 ? 1 : 2] = static_cast<int16_t>(t[i][i < 16 ? 1 : 2] + 64 - sum);
    }
  }
};
const Cubic kCubic;

// (rows top..bottom are there to be read)
inline void take8(const uint8_t *s, int w, int top, int bottom, float X, float Y, uint8_t *o) {
  int ix = static_cast<int>(std::floor(X));
  const int iy = static_cast<int>(std::floor(Y));
  const int16_t *c = kCubic.t[static_cast<int>((X - static_cast<float>(ix)) * 32 + 0.5f)], *d = kCubic.t[static_cast<int>((Y - static_cast<float>(iy)) * 32 + 0.5f)];
  ix = std::clamp(ix, 1, w - 11);
  const uint8_t *r[4];
  for (int k = 0; k < 4; k++) r[k] = s + std::clamp(iy - 1 + k, top, bottom) * w + ix - 1;
#if defined(__aarch64__)
  // (the outer two taps are never above 0)
  const uint8x8_t a = vdup_n_u8(static_cast<uint8_t>(-c[0])), b = vdup_n_u8(static_cast<uint8_t>(c[1])), e = vdup_n_u8(static_cast<uint8_t>(c[2])), g = vdup_n_u8(static_cast<uint8_t>(-c[3]));
  int32x4_t lo = vdupq_n_s32(2048), hi = lo;
  for (int k = 0; k < 4; k++) {
    const uint8_t *p = r[k];
    const int16x8_t m = vreinterpretq_s16_u16(vmlsl_u8(vmlsl_u8(vmlal_u8(vmull_u8(vld1_u8(p + 1), b), vld1_u8(p + 2), e), vld1_u8(p), a), vld1_u8(p + 3), g));
    lo = vmlal_n_s16(lo, vget_low_s16(m), d[k]);
    hi = vmlal_high_n_s16(hi, m, d[k]);
  }
  vst1_u8(o, vqmovn_u16(vcombine_u16(vqshrun_n_s32(lo, 12), vqshrun_n_s32(hi, 12))));
#else
  int m[4][8];
  for (int k = 0; k < 4; k++)
    for (int x = 0; x < 8; x++) m[k][x] = c[0] * r[k][x] + c[1] * r[k][x + 1] + c[2] * r[k][x + 2] + c[3] * r[k][x + 3];
  for (int x = 0; x < 8; x++) o[x] = static_cast<uint8_t>(std::clamp((d[0] * m[0][x] + d[1] * m[1][x] + d[2] * m[2][x] + d[3] * m[3][x] + 2048) >> 12, 0, 255));
#endif
}

// ---- the blend --------------------------------------------------------------------------------------------------------
struct Source {
  const uint8_t *plane;
  const float *noise;  // variance, a value a block of 8
  const Flow *flow;    // null: the field itself
  float age;           // variance added for how long ago it was
  bool other;          // the other kind of field, its rows between those of this one
};

// Are 8 pixels from x0 on all in a margin (left, right: how wide)? Those stand still, and are looked for in the other fields
// where they are here: where the picture beside them moved to says nothing, and may lie outside.
inline bool in_margin(int x0, int w, int left, int right) { return x0 + 8 <= left || x0 >= w - right; }
// ... and of others, those that are do not move with the picture.
inline void hold_margin(const uint8_t *row, int x0, int w, int left, int right, uint8_t *o) {
  for (int x = x0; x < std::min(x0 + 8, left); x++) o[x - x0] = row[x];
  for (int x = std::max(x0, w - right); x < x0 + 8; x++) o[x - x0] = row[x];
}

// How each source of a block did, for the colours, which go by the luma
struct Shares {
  std::vector<float> fits, misses;  // rows/2 x kNodes x 8 (sources)
};

struct Blend {
  int n = 0, w, h, blocks, node_rows, edge = 0, left = 0, right = 0;  // (edge: see kEdge; left, right: the margins)
  Source from[kMost];
  float node_x, node_y;    // the planes' pixels from node to node ...
  float first_x, first_y;  // ... and where the first is
  float trust = 0;         // the field itself is gone by where its noise is under this (rms), wholly under trust_all
  float trust_all = 0;
  uint8_t *out;
  Shares *shares = nullptr;
  void run() const;

private:
  static constexpr int kKeep = 8, kAround = 3;  // rows in hand; a misfit is looked at over so many either side
  struct Row {                                  // of the rows in hand
    uint8_t taken[kBlocks][kMost][8];           // each source, moved
    uint8_t middle[kBlocks][8];                 // what they agree on
    float noise[kBlocks][8];                    // variance; below 0: not used
    float off[kBlocks][8], due[kBlocks][8];     // its mean square distance from the middle, and what its noise would make that
  };
  void gather(int y, Row &) const;
  void mix(int y, const Row &, const float (*off)[8]) const;
};

// The middle one of seven, pixel by pixel.
#if defined(__aarch64__)
using Eight = uint8x8_t;
inline Eight load8(const uint8_t *p) { return vld1_u8(p); }
inline void store8(uint8_t *p, Eight v) { vst1_u8(p, v); }
inline void order(Eight &a, Eight &b) {
  const Eight l = vmin_u8(a, b);
  b = vmax_u8(a, b), a = l;
}
#else
typedef uint8_t Eight __attribute__((vector_size(8)));
inline Eight load8(const uint8_t *p) {
  Eight v;
  std::memcpy(&v, p, 8);
  return v;
}
inline void store8(uint8_t *p, Eight v) { std::memcpy(p, &v, 8); }
inline void order(Eight &a, Eight &b) {
  const Eight l = a < b ? a : b;
  b = a < b ? b : a, a = l;
}
#endif
inline Eight middle_of(Eight *m) {
  for (const auto [a, b] : {std::pair{0, 5}, {0, 3}, {1, 6}, {2, 4}, {0, 1}, {3, 5}, {2, 6}, {2, 3}, {3, 6}, {4, 5}, {1, 4}, {1, 3}, {3, 4}}) order(m[a], m[b]);
  return m[3];
}

void Blend::gather(int y, Row &r) const {
  float gy = std::clamp((static_cast<float>(y) - first_y) / node_y, 0.f, static_cast<float>(node_rows) - 1.001f);
  const int gj = static_cast<int>(gy);
  gy -= static_cast<float>(gj);
  const float kx = node_x / 4, ky = node_y / 4;  // the flow is in the guide's pixels, four to a node
  const bool outer = y < edge || y >= h - edge;
  const int top = outer ? 0 : edge, bottom = h - 1 - top;
  for (int b = 0; b < blocks; b++) {
    const int x0 = std::min(b * 8, w - 8);
    float gx = std::clamp((static_cast<float>(x0) + 3.5f - first_x) / node_x, 0.f, kNodes - 1.001f);
    const int gi = static_cast<int>(gx);
    gx -= static_cast<float>(gi);
    const size_t g = static_cast<size_t>(gj * kNodes + gi);
    const float w0 = (1 - gx) * (1 - gy), w1 = gx * (1 - gy), w2 = (1 - gx) * gy, w3 = gx * gy;
    const bool still = in_margin(x0, w, left, right);
    float X[kMost], Y[kMost], *v = r.noise[b], least = v[0] = from[0].noise[y * blocks + b];
    for (int i = 1; i < n; i++) {
      const float *a = &from[i].flow->x[g], *d = &from[i].flow->y[g];
      X[i] = static_cast<float>(x0) + kx * (a[0] * w0 + a[1] * w1 + a[kNodes] * w2 + a[kNodes + 1] * w3);
      Y[i] = static_cast<float>(y) + ky * (d[0] * w0 + d[1] * w1 + d[kNodes] * w2 + d[kNodes + 1] * w3);
      if (still) X[i] = static_cast<float>(x0), Y[i] = static_cast<float>(y);
      const bool outside = (!still && (X[i] < static_cast<float>(left - 2) || X[i] > static_cast<float>(w - 6 - right))) || Y[i] < static_cast<float>(top) - 0.5f || Y[i] > static_cast<float>(bottom) + 0.5f ||
                           (outer && (from[i].other || std::fabs(Y[i] - static_cast<float>(y)) > 0.5f));
      v[i] = outside ? 1e5f
                     : from[i].age + from[i].noise[std::min(static_cast<int>(std::max(Y[i], 0.f) + 0.5f), h - 1) * blocks +
                                                   std::min(static_cast<int>(std::max(X[i], 0.f) + 4) >> 3, blocks - 1)];
      least = std::min(least, v[i]);
    }
    float weight[kMost], sum = 0;
    for (int i = 0; i < n; i++) weight[i] = v[i] > 25 * least ? 0 : 1 / v[i], sum += weight[i];
    std::memcpy(r.taken[b][0], from[0].plane + y * w + x0, 8);
    for (int i = 1; i < n; i++)
      if (weight[i] > 0) {
        take8(from[i].plane, w, top, bottom, X[i], Y[i], r.taken[b][i]);
        hold_margin(from[i].plane + y * w, x0, w, left, right, r.taken[b][i]);
      }
    // The middle: of those that are about as good as the best; the mean stands in for the others.
    int share[kMost], left = 256, most = 0;
    for (int i = 0; i < n; i++) {
      share[i] = static_cast<int>(weight[i] * 256 / sum), left -= share[i];
      if (share[i] > share[most]) most = i;
    }
    share[most] = std::min(255, share[most] + left);
    uint16_t mean[8];
    std::fill_n(mean, 8, uint16_t{128});
    for (int i = 0; i < n; i++)
      if (share[i])
        for (int x = 0; x < 8; x++) mean[x] = static_cast<uint16_t>(mean[x] + r.taken[b][i][x] * share[i]);
    uint8_t mean8[8], *mid = r.middle[b];
    for (int x = 0; x < 8; x++) mean8[x] = static_cast<uint8_t>(mean[x] >> 8);
    Eight m[7];
    for (int i = 0; i < 7; i++) m[i] = load8(i < n && weight[i] * least > 0.2f ? r.taken[b][i] : mean8);
    store8(mid, middle_of(m));
    if (trust > 0) {
      const int own = static_cast<int>(64 * std::clamp((trust - std::sqrt(v[0])) / (trust - trust_all), 0.f, 1.f));
      if (own)
        for (int x = 0; x < 8; x++) mid[x] = static_cast<uint8_t>((mid[x] * (64 - own) + r.taken[b][0][x] * own + 32) >> 6);
    }
    for (int i = 0; i < n; i++) {
      if (weight[i] <= 0) {
        r.off[b][i] = r.due[b][i] = 0, v[i] = -1;
        continue;
      }
      const int limit = static_cast<int>(std::min(65025.f, 9 * v[i] + 400));
      int e = 0;
      for (int x = 0; x < 8; x++) {
        const int d = r.taken[b][i][x] - mid[x];
        e += std::min(d * d, limit);
      }
      r.off[b][i] = static_cast<float>(e) / 8, r.due[b][i] = std::min(v[i], 2500.f);
    }
  }
}

void Blend::mix(int y, const Row &r, const float (*off)[8]) const {
  for (int b = 0; b < blocks; b++) {
    const float *v = r.noise[b];
    float weight[kMost], near[kMost], most = 0;
    for (int i = 0; i < n; i++) {
      weight[i] = near[i] = 0;
      if (v[i] < 0) continue;
      // (not the field's own: where it alone is off the middle, that may be a blurred one)
      const float miss = std::max(0.f, 0.2f * off[std::max(0, b - 1)][i] + 0.6f * off[b][i] + 0.2f * off[std::min(blocks - 1, b + 1)][i]);
      if (shares) shares->misses[static_cast<size_t>((y / 2 * kNodes + b / 2) * 8 + i)] += 0.25f * miss;
      weight[i] = 1 / (v[i] + (i ? 2 * miss : 0)), near[i] = 1 / (3 * std::sqrt(v[i] + 16));
      most = std::max(most, weight[i]);
    }
    // each pixel: those far off the middle count for less
    float sum[8] = {}, all[8] = {};
    const uint8_t *mid = r.middle[b];
    for (int i = 0; i < n; i++) {
      if (weight[i] <= 0) continue;
      const uint8_t *p = r.taken[b][i];
      const float k = near[i], wi = weight[i] / most;
      float fits = 0;
      for (int x = 0; x < 8; x++) {
        const float d = static_cast<float>(p[x] - mid[x]);
        float z = d * k;
        z *= z;
        const float o = 1 / (1 + z * z);
        fits += o, sum[x] += wi * o * d, all[x] += wi * o;
      }
      if (shares) shares->fits[static_cast<size_t>((y / 2 * kNodes + b / 2) * 8 + i)] += fits / 32;
    }
    uint8_t *o = out + y * w + std::min(b * 8, w - 8);
    for (int x = 0; x < 8; x++) o[x] = static_cast<uint8_t>(std::clamp(static_cast<float>(mid[x]) + sum[x] / std::max(all[x], 1e-3f) + 0.5f, 0.f, 255.f));
  }
}

void Blend::run() const {
  static thread_local std::vector<Row> rows(kKeep);
  for (int next = 0; next < h + kAround; next++) {
    if (next < h) gather(next, rows[static_cast<size_t>(next % kKeep)]);
    const int y = next - kAround;
    if (y < 0) continue;
    float off[kBlocks][8] = {};
    for (int d = -kAround; d <= kAround; d++) {
      const Row &r = rows[static_cast<size_t>(std::clamp(y + d, 0, h - 1) % kKeep)];
      for (int b = 0; b < blocks; b++)
        for (int i = 0; i < 8; i++) off[b][i] += (r.off[b][i] - r.due[b][i]) / (2 * kAround + 1);
    }
    mix(y, rows[static_cast<size_t>(y % kKeep)], off);
  }
}

}  // namespace

// ---- a run -------------------------------------------------------------------------------------------------------------
// The stages, each of which needs the one before it of the fields around: how far around is what kReach adds up.
struct Repair::Plan {
  std::span<const RepairField> in;
  std::vector<Work *> work;
  int rows, small, node_rows;
  int64_t field;  // ticks from one to the next

  // The field k steps away in a direction, or none: there is a gap, or static, or the recording's end between.
  std::optional<size_t> away(size_t t, int by) const {
    const int step = by < 0 ? -1 : 1;
    for (int k = step; k != by + step; k += step) {
      const int64_t j = static_cast<int64_t>(t) + k;
      if (j < 0 || j >= static_cast<int64_t>(in.size()) || in[static_cast<size_t>(j)].lost) return {};
      const int64_t apart = static_cast<int64_t>(in[static_cast<size_t>(j)].notes.pts) - static_cast<int64_t>(in[static_cast<size_t>(j - step)].notes.pts);
      if (std::abs(apart) * 10 > field * 16) return {};
    }
    return static_cast<size_t>(static_cast<int64_t>(t) + by);
  }

  void rough(size_t t) const;
  void noise(size_t t) const;
  void guide(size_t t) const;
  void motion(size_t t, bool again) const;
  void clean(size_t t) const;
  void blend(size_t t, uint8_t *out) const;
  int sources(size_t t, bool again, std::array<Flow, kMost> &chained, std::array<const Flow *, kMost> &flow, std::array<size_t, kMost> &which, std::array<int, kMost> &steps) const;
  void even_rows(size_t t, std::vector<uint8_t> &luma) const;
};

void Repair::Plan::rough(size_t t) const {
  Work &f = *work[t];
  const uint8_t *Y = in[t].i420.data();
  f.rough.assign(static_cast<size_t>(rows * kBlocks), 0);
  f.sides.fill(0);
  for (int y = 0; y < rows; y++)
    for (int x = 0; x < kSide; x++) {
      const uint8_t *p = Y + y * kW;
      f.sides[static_cast<size_t>(x)] += static_cast<float>(p[x]) / static_cast<float>(rows);
      f.sides[static_cast<size_t>(kSide + x)] += static_cast<float>(p[kW - 1 - x]) / static_cast<float>(rows);
    }
  for (int y = 0; y < rows; y++) {
    const uint8_t *p = Y + y * kW, *u = Y + (y ? y - 1 : 1) * kW, *d = Y + (y < rows - 1 ? y + 1 : rows - 2) * kW;
    int16_t e[kW];
    for (int x = 0; x < kW; x++) e[x] = static_cast<int16_t>(2 * p[x] - u[x] - d[x]);
    for (int b = 0; b < kBlocks; b++) {
      int s = 0;
      for (int x = std::max(1, b * 8); x < std::min(kW - 1, b * 8 + 8); x++) {
        const int v = 2 * e[x] - e[x - 1] - e[x + 1];
        s += std::min(v * v, 1 << 20);
      }
      f.rough[static_cast<size_t>(y * kBlocks + b)] = static_cast<float>(s) / 32;
    }
  }
}

// What the notes say, and what the field has beyond its neighbours'.
void Repair::Plan::noise(size_t t) const {
  Work &f = *work[t];
  const StoredField &n = in[t].notes;
  const NoiseTable &table = noise_table();
  std::vector<const Work *> near;
  for (int k = -3; k <= 3; k++)
    if (k)
      if (const auto j = away(t, k)) near.push_back(work[*j]);
  // The margins: as far as a column is nearer to the outermost ones than to the picture's, and their blurred edge.
  for (size_t side = 0; side < 2; side++) {
    float mean[kSide], out = 0, in = 0;
    for (size_t x = 0; x < kSide; x++) {
      mean[x] = f.sides[side * kSide + x];
      for (const Work *w : near) mean[x] += w->sides[side * kSide + x];
      if (x < 2) out += mean[x] / 2;
      if (x >= kSide - 8) in += mean[x] / 8;
    }
    int wide = 0;
    if (in - out > 15 * static_cast<float>(near.size() + 1)) {
      while (mean[wide] < (in + out) / 2) wide++;
      wide += 4;
    }
    (side ? f.right : f.left) = wide;
  }
  f.luma.resize(static_cast<size_t>(rows * kBlocks));
  f.colour.assign(static_cast<size_t>(small * kNodes), 0);
  // (over 3 blocks and 3 rows: a single one says little)
  const auto smooth = [&](const Work &w, int y, int b) {
    float s = 0;
    for (int v = std::max(0, y - 1); v <= std::min(rows - 1, y + 1); v++)
      for (int x = std::max(0, b - 1); x <= std::min(kBlocks - 1, b + 1); x++) s += w.rough[static_cast<size_t>(v * kBlocks + x)];
    return s / static_cast<float>((std::min(rows - 1, y + 1) - std::max(0, y - 1) + 1) * (std::min(kBlocks - 1, b + 1) - std::max(0, b - 1) + 1));
  };
  for (int y = 0; y < rows; y++) {
    const RowNote &r = n.rows[static_cast<size_t>(y)];
    float luma[RowNote::kCells + 1], colour[RowNote::kCells + 1];
    for (int c = 0; c < RowNote::kCells; c++) {
      float s = table.luma[n.mends][r.over[c] & 63];
      if (r.dots[c] || r.torn_run >= kTornRun) s = std::max(s, kTorn[!n.mends]);
      if (r.flags & RowNote::kKept) s = std::max(s, kKeptRow);
      else if (!(r.flags & RowNote::kLocked)) s = std::max(s, n.mends && r.over[c] <= kNoSignal ? kUnlockedWeak : kUnlocked);
      if (!(r.flags & RowNote::kDrawn)) s = kNotDrawn;
      luma[c] = s * s;
      s = !(r.flags & RowNote::kDrawn) ? kNotDrawn : !(r.flags & RowNote::kColour) ? kNoColour : table.colour[n.mends][r.over[c] & 63];
      colour[c] = s * s;
    }
    luma[RowNote::kCells] = luma[RowNote::kCells - 1], colour[RowNote::kCells] = colour[RowNote::kCells - 1];
    for (int b = 0; b < kBlocks; b++) {
      const float c = std::max(0.f, static_cast<float>(b * 8 + 4) / 15 - 0.5f);
      const int i = static_cast<int>(c);
      float v = luma[i] + (c - static_cast<float>(i)) * (luma[i + 1] - luma[i]);
      if (near.size() >= 2) {
        float e[6];
        for (size_t k = 0; k < near.size(); k++) e[k] = smooth(*near[k], y, b);
        std::nth_element(e, e + near.size() / 2, e + near.size());
        v = std::max(v, (smooth(f, y, b) - 1.5f * e[near.size() / 2]) / kRough);
      }
      f.luma[static_cast<size_t>(y * kBlocks + b)] = v;
    }
    if (y / 2 < small)
      for (int b = 0; b < kNodes; b++) f.colour[static_cast<size_t>(y / 2 * kNodes + b)] += 0.5f * colour[std::min(RowNote::kCells - 1, (b * 16 + 8) / 15)];
  }
}

void Repair::Plan::guide(size_t t) const {
  Work &f = *work[t];
  const uint8_t *Y = in[t].i420.data();
  const size_t n = static_cast<size_t>(kSW * small);
  static thread_local std::vector<float> a, w, a2, w2;
  a.resize(n), w.resize(n), a2.resize(n), w2.resize(n);
  // Eight pixels across for one, 1 1 2 2 2 2 1 1: of stripes 6 px apart nothing is left, and little of those up to 10. By
  // four pixels alone they come out as other, wider ones, which move the other way.
  float value[kW / 2 + 2], weight[kW / 2 + 2];  // of two pixels, both rows; one more at each end
  for (int y = 0; y < small; y++) {
    const int row = std::clamp(2 * y, kEdge, rows - kEdge - 2);
    const uint8_t *p = Y + row * kW, *q = p + kW;
    const float *n0 = &f.luma[static_cast<size_t>(row * kBlocks)], *n1 = n0 + kBlocks;
    for (int b = 0; b < kBlocks; b++) {
      const float u = 1 / n0[b], v = 1 / n1[b];
      for (int x = b * 4; x < b * 4 + 4; x++)
        value[x + 1] = u * static_cast<float>(p[2 * x] + p[2 * x + 1]) + v * static_cast<float>(q[2 * x] + q[2 * x + 1]), weight[x + 1] = u + v;
    }
    value[0] = value[1], weight[0] = weight[1], value[kW / 2 + 1] = value[kW / 2], weight[kW / 2 + 1] = weight[kW / 2];
    for (int x = 0; x < kSW; x++) {
      const float *g = &value[2 * x], *h = &weight[2 * x];
      a[static_cast<size_t>(y * kSW + x)] = (g[0] + 2 * g[1] + 2 * g[2] + g[3]) / 12, w[static_cast<size_t>(y * kSW + x)] = (h[0] + 2 * h[1] + 2 * h[2] + h[3]) / 6;
    }
  }
  for (int y = 0; y < small; y++) {
    const size_t u = static_cast<size_t>(std::max(0, y - 1) * kSW), c = static_cast<size_t>(y * kSW), d = static_cast<size_t>(std::min(small - 1, y + 1) * kSW);
    for (size_t x = 0; x < kSW; x++) a2[c + x] = a[u + x] + 2 * a[c + x] + a[d + x], w2[c + x] = w[u + x] + 2 * w[c + x] + w[d + x];
  }
  f.guide.resize(n), f.guide_sure.resize(n);
  for (int y = 0; y < small; y++)
    for (int x = 0; x < kSW; x++) {
      const size_t c = static_cast<size_t>(y * kSW), l = c + static_cast<size_t>(std::max(0, x - 1)), m = c + static_cast<size_t>(x), r = c + static_cast<size_t>(std::min(kSW - 1, x + 1));
      const float s = w2[l] + 2 * w2[m] + w2[r];
      f.guide[m] = static_cast<uint8_t>((a2[l] + 2 * a2[m] + a2[r]) / s + 0.5f), f.guide_sure[m] = s / 16;
    }
  f.guide_noise.resize(static_cast<size_t>(small * kGuideBlocks));
  for (int y = 0; y < small; y++)
    for (int b = 0; b < kGuideBlocks; b++) {
      float s = 0;
      for (int i = 0; i < 8; i++) s += f.guide_sure[static_cast<size_t>(y * kSW + std::min(b * 8, kSW - 8) + i)];
      f.guide_noise[static_cast<size_t>(y * kGuideBlocks + b)] = 8 / s;
    }
}

void Repair::Plan::motion(size_t t, bool again) const {
  Work &f = *work[t];
  static thread_local Pyramid here, there;
  here.build(again ? f.clean : f.guide, small);
  for (int d = 0; d < 2; d++) {
    Flow &o = (again ? f.flow : f.first)[d];
    const auto j = away(t, d ? 1 : -1);
    if (!j) {
      o.x.assign(static_cast<size_t>(kNodes * node_rows), 0), o.y = o.x, o.sure = o.x;
      continue;
    }
    there.build(again ? work[*j]->clean : work[*j]->guide, small);
    if (again) o = f.first[d];
    Search{here, there, node_rows, again ? nullptr : &f.guide_sure, in[t].notes.mends}.run(o, again ? 1 : Pyramid::kLevels - 1);
  }
}

// The field itself and those it is blended with, and the way to each.
int Repair::Plan::sources(size_t t, bool again, std::array<Flow, kMost> &chained, std::array<const Flow *, kMost> &flow, std::array<size_t, kMost> &which,
                          std::array<int, kMost> &steps) const {
  int n = 1;
  which[0] = t, steps[0] = 0, flow[0] = nullptr;
  for (int d = 0; d < 2; d++)
    for (int k = 1; k <= kEach; k++) {
      const auto j = away(t, d ? k : -k);
      if (!j) break;
      const Work &last = *work[d ? *j - 1 : *j + 1];
      const Flow &on = (again ? last.flow : last.first)[d];
      const size_t i = static_cast<size_t>(n++);
      if (k == 1) flow[i] = &on;
      else chain(*flow[i - 1], on, node_rows, chained[i]), flow[i] = &chained[i];
      which[i] = *j, steps[i] = k;
    }
  return n;
}

void Repair::Plan::clean(size_t t) const {
  Work &f = *work[t];
  f.clean.resize(f.guide.size());
  static thread_local std::array<Flow, kMost> chained;
  std::array<const Flow *, kMost> flow;
  std::array<size_t, kMost> which;
  std::array<int, kMost> steps;
  Blend b{};
  b.n = sources(t, false, chained, flow, which, steps);
  b.w = kSW, b.h = small, b.blocks = kGuideBlocks, b.node_rows = node_rows, b.node_x = b.node_y = 4, b.first_x = b.first_y = 2;
  for (size_t i = 0; i < static_cast<size_t>(b.n); i++)
    b.from[i] = {work[which[i]]->guide.data(), work[which[i]]->guide_noise.data(), flow[i], i ? static_cast<float>(2 + steps[i] * steps[i]) : 0, false};
  b.out = f.clean.data();
  b.run();
}

// A third of a row that is off the cleaned guide by more than kBand, and its other two the same way: put right by the middle
// one of the three.
void Repair::Plan::even_rows(size_t t, std::vector<uint8_t> &luma) const {
  constexpr float kBand = 5;
  const Work &f = *work[t];
  for (int y = kEdge; y < rows - kEdge; y++) {
    const int near = std::min(small - 1, y / 2);
    const uint8_t *g = &f.clean[static_cast<size_t>(near * kSW)], *g2 = &f.clean[static_cast<size_t>(std::clamp(near + (y & 1 ? 1 : -1), 0, small - 1) * kSW)];
    uint8_t *p = &luma[static_cast<size_t>(y * kW)];
    float off[3];
    for (int k = 0; k < 3; k++) {
      float a = 0, all = 0;
      for (int b = k * kBlocks / 3; b < (k + 1) * kBlocks / 3; b++) {
        int v = 0;
        for (int x = 0; x < 8; x++) v += p[b * 8 + x];
        const float due = 0.375f * static_cast<float>(g[2 * b] + g[2 * b + 1]) + 0.125f * static_cast<float>(g2[2 * b] + g2[2 * b + 1]);
        const float w = 1 / f.luma[static_cast<size_t>(y * kBlocks + b)];
        a += w * std::clamp(due - static_cast<float>(v) / 8, -60.f, 60.f), all += w;
      }
      off[k] = a / all;
    }
    const bool one_way = (off[0] > 0) == (off[1] > 0) && (off[1] > 0) == (off[2] > 0);
    if (!one_way || std::min({std::fabs(off[0]), std::fabs(off[1]), std::fabs(off[2])}) <= kBand) continue;
    std::sort(off, off + 3);
    const int by = static_cast<int>(std::lrint(off[1]));
    for (int x = 0; x < kW; x++) p[x] = static_cast<uint8_t>(std::clamp(p[x] + by, 0, 255));
  }
}

void Repair::Plan::blend(size_t t, uint8_t *out) const {
  const Work &f = *work[t];
  static thread_local std::array<Flow, kMost> chained;
  static thread_local std::vector<uint8_t> own;
  static thread_local Shares shares;
  std::array<const Flow *, kMost> flow;
  std::array<size_t, kMost> which;
  std::array<int, kMost> steps;
  own.assign(in[t].i420.begin(), in[t].i420.begin() + kW * rows);
  even_rows(t, own);
  shares.fits.assign(static_cast<size_t>((small + 1) * kNodes * 8), 0), shares.misses = shares.fits;
  Blend b{};
  b.n = sources(t, true, chained, flow, which, steps);
  b.w = kW, b.h = rows, b.blocks = kBlocks, b.node_rows = node_rows, b.node_x = 16, b.node_y = 8, b.first_x = 9.5f, b.first_y = 4.5f;
  b.trust = 17.2f, b.trust_all = 10.3f, b.edge = kEdge, b.left = f.left, b.right = f.right;
  for (size_t i = 0; i < static_cast<size_t>(b.n); i++)
    b.from[i] = {i ? in[which[i]].i420.data() : own.data(), work[which[i]]->luma.data(), flow[i], i ? static_cast<float>(9 + 2 * steps[i] * steps[i]) : 0,
                 in[which[i]].notes.parity != in[t].notes.parity};
  b.out = out, b.shares = &shares;
  b.run();

  // the colours: as the luma of their place was blended, by their own noise
  const size_t luma = static_cast<size_t>(kW * rows), plane = static_cast<size_t>(kCW * small);
  const int left = (f.left + 1) / 2, right = (f.right + 1) / 2;
  for (int y = 0; y < small; y++) {
    float gy = std::clamp((static_cast<float>(y) - 1.5f) / 4, 0.f, static_cast<float>(node_rows) - 1.001f);
    const int gj = static_cast<int>(gy);
    gy -= static_cast<float>(gj);
    for (int bx = 0; bx < kNodes; bx++) {
      float sum[2][8] = {}, all = 0;
      const size_t here = static_cast<size_t>(y * kNodes + bx);
      const bool still = in_margin(bx * 8, kCW, left, right);
      for (size_t i = 0; i < static_cast<size_t>(b.n); i++) {
        float X = static_cast<float>(bx * 8), Y = static_cast<float>(y), v = f.colour[here];
        if (i) {
          const float *a = &flow[i]->x[static_cast<size_t>(gj * kNodes + bx)], *d = &flow[i]->y[static_cast<size_t>(gj * kNodes + bx)];
          if (!still) X += 2 * (a[0] * (1 - gy) + a[kNodes] * gy), Y += d[0] * (1 - gy) + d[kNodes] * gy;
          if (X < -1 || Y < -0.5f || X > kCW - 7 || Y > static_cast<float>(small) - 0.5f) continue;
          v = work[which[i]]->colour[static_cast<size_t>(std::min(static_cast<int>(std::max(Y, 0.f) + 0.5f), small - 1) * kNodes +
                                                         std::min(static_cast<int>(std::max(X, 0.f) + 4) >> 3, kNodes - 1))] +
              static_cast<float>(3 + steps[i] * steps[i]);
        }
        const float w = (shares.fits[here * 8 + i] + 1e-3f) / (v + 0.5f * shares.misses[here * 8 + i]);
        if (w < 0.02f * all) continue;
        const uint8_t *from = in[which[i]].i420.data() + luma;
        uint8_t z[8];
        all += w;
        for (size_t c = 0; c < 2; c++) {
          if (i) take8(from + c * plane, kCW, 0, small - 1, X, Y, z), hold_margin(from + c * plane + y * kCW, bx * 8, kCW, left, right, z);
          else std::memcpy(z, from + c * plane + y * kCW + bx * 8, 8);
          for (int x = 0; x < 8; x++) sum[c][x] += w * static_cast<float>(z[x]);
        }
      }
      for (size_t c = 0; c < 2; c++)
        for (int x = 0; x < 8; x++) out[luma + c * plane + static_cast<size_t>(y * kCW + bx * 8 + x)] = static_cast<uint8_t>(sum[c][x] / all + 0.5f);
    }
  }
}

// ---- outside -------------------------------------------------------------------------------------------------------------

Repair::Repair(int rows, int threads) : _rows(rows), _threads(std::max(1, threads)) {}
Repair::~Repair() = default;

void Repair::each(size_t from, size_t to, const std::function<void(size_t)> &job, const std::atomic<bool> &stop) const {
  std::atomic<size_t> next = from;
  const auto work = [&] {
    for (size_t i; !stop && (i = next++) < to;) job(i);
  };
  std::vector<std::thread> others;
  for (int k = 1; k < _threads && from + static_cast<size_t>(k) < to; k++) others.emplace_back(work);
  work();
  for (std::thread &t : others) t.join();
}

bool Repair::run(std::span<const RepairField> in, size_t first, size_t count, const std::function<void(size_t, const uint8_t *i420)> &out,
                 const std::atomic<bool> &stop) {
  if (in.empty() || !count) return !stop;
  Plan p{in, {}, _rows, _rows / 2, _rows / 8, _rows == 288 ? 1800 : 1501};
  _work.erase(_work.begin(), _work.lower_bound(in.front().notes.pts));
  for (const RepairField &f : in) {
    auto &w = _work[f.notes.pts];
    if (!w) w = std::make_unique<Work>();
    p.work.push_back(w.get());
  }
  // each stage for the fields that the next one looks at, unless an earlier call had them
  int stage = 0;
  const auto make = [&](size_t around, const auto &job) {
    const size_t from = first - std::min(first, around), to = std::min(in.size(), first + count + around);
    const size_t s = static_cast<size_t>(stage++);
    each(from, to, [&](size_t t) {
      if (p.work[t]->done[s] || in[t].lost) return;
      job(t);
      p.work[t]->done[s] = true;
    }, stop);
    return !stop;
  };
  static_assert(kReach == 9);
  if (!make(9, [&](size_t t) { p.rough(t); }) || !make(6, [&](size_t t) { p.noise(t); }) || !make(6, [&](size_t t) { p.guide(t); }) ||
      !make(5, [&](size_t t) { p.motion(t, false); }) || !make(3, [&](size_t t) { p.clean(t); }) || !make(2, [&](size_t t) { p.motion(t, true); }))
    return false;
  const size_t size = in[first].i420.size();
  std::vector<uint8_t> made(size * static_cast<size_t>(_threads));
  for (size_t from = first; from < first + count; from += static_cast<size_t>(_threads)) {
    const size_t to = std::min(first + count, from + static_cast<size_t>(_threads));
    each(from, to, [&](size_t t) {
      uint8_t *o = &made[(t - from) * size];
      if (in[t].lost) std::copy(in[t].i420.begin(), in[t].i420.end(), o);
      else p.blend(t, o);
    }, stop);
    for (size_t t = from; t < to; t++) {
      if (stop) return false;
      out(t, &made[(t - from) * size]);
    }
  }
  return true;
}

Repair::Shift Repair::motion(uint64_t pts, int x, int row) const {
  const Flow &f = _work.at(pts)->flow[0];
  const float u = (static_cast<float>(x) - 9.5f) / 16, v = (static_cast<float>(row) - 4.5f) / 8;
  return {-4 * at(f.x, u, v, _rows / 8), -2 * at(f.y, u, v, _rows / 8)};
}

RepairField field_of(const uint8_t *nv12, int height, StoredField notes) {
  RepairField f;
  const int rows = height / 2, small = rows / 2;
  f.i420.resize(static_cast<size_t>(kW * rows + 2 * kCW * small));
  f.notes = std::move(notes);
  uint8_t *o = f.i420.data();
  for (int y = 0; y < rows; y++) o = std::copy_n(nv12 + (2 * y + (f.notes.parity == 0)) * kW, kW, o);
  // (the picture's colour rows are the field's rows, one each)
  const uint8_t *c = nv12 + kW * height;
  for (int e = 0; e < 2; e++)
    for (int y = 0; y < small; y++)
      for (int x = 0; x < kCW; x++) *o++ = static_cast<uint8_t>((c[2 * y * kW + 2 * x + e] + c[(2 * y + 1) * kW + 2 * x + e] + 1) >> 1);
  return f;
}

struct Pictures::Work {
  fpvdroid::Deinterlacer lines;
  std::vector<uint8_t> drawn;
  std::vector<uint32_t> field, frame;  // the brightness four times over: it takes pixels
};
Pictures::Pictures() : _w(std::make_unique<Work>()) {}
Pictures::~Pictures() = default;

void Pictures::picture_of(const uint8_t *i420, int height, int parity, uint8_t *nv12) {
  const int rows = height / 2, small = rows / 2;
  // (the first and last rows are black in every field, and no part of the picture: as the decoder has it)
  const auto &window = (rows == fpvdroid::kPal.window.lines ? fpvdroid::kPal : fpvdroid::kNtsc).window;
  const int top = window.lit_from, lit = std::min(window.lit_to, rows) - top;
  for (int y = 0; y < height; y++) std::memcpy(nv12 + y * kW, i420 + y / 2 * kW, kW);
  const auto size = static_cast<size_t>(kW * lit);
  _w->drawn.assign(static_cast<size_t>(lit), 1), _w->field.resize(size), _w->frame.resize(2 * size);
  for (size_t i = 0; i < size; i++) _w->field[i] = i420[static_cast<size_t>(top * kW) + i] * 0x01010101u;
  _w->lines.smooth(reinterpret_cast<const uint8_t *>(_w->field.data()), _w->drawn.data(), parity == 1, kW, lit,
                   reinterpret_cast<uint8_t *>(_w->frame.data()), 0, 2 * lit);
  for (size_t i = 0; i < 2 * size; i++) nv12[static_cast<size_t>(2 * top * kW) + i] = static_cast<uint8_t>(_w->frame[i]);
  uint8_t *c = nv12 + kW * height;
  for (int e = 0; e < 2; e++) {
    const uint8_t *p = i420 + kW * rows + e * kCW * small;
    for (int y = 0; y < rows; y++) {  // (a row lies a quarter of the small ones' distance from the nearest)
      const uint8_t *a = p + std::min(y / 2, small - 1) * kCW, *b = p + std::clamp(y / 2 + (y & 1 ? 1 : -1), 0, small - 1) * kCW;
      for (int x = 0; x < kCW; x++) c[y * kW + 2 * x + e] = static_cast<uint8_t>((3 * a[x] + b[x] + 2) >> 2);
    }
  }
}

}  // namespace kp
