// The repair (dvr/repair.h) on pictures made here: textured, moving by amounts the tests know, with noise they add.
#include <atomic>
#include <cmath>
#include <functional>

#include "cases.h"
#include "decoder_tests.h"
#include "repair.h"

namespace {

constexpr int kW = 720;
constexpr uint8_t kGoodReading = RowNote::kGood;

void check(bool ok, const char *what, double value = 0) {
  g_checks++, g_failed += !ok;
  if (shown(ok)) std::printf("%s %s: %.2f\n", ok ? "  ok  " : "FAILED", what, value);
}

// A scene that has something everywhere: sums of waves in many directions and sizes, and blobs.
double scene(double x, double y, int which = 0) {
  static const std::vector<std::array<double, 4>> waves = [] {
    Noise n{77};
    std::vector<std::array<double, 4>> w;
    for (int i = 0; i < 40; i++) {
      const double turn = n.uniform() * 2 * M_PI, size = 14 * std::pow(20.0, n.uniform());
      w.push_back({2 * M_PI * std::cos(turn) / size, 2 * M_PI * std::sin(turn) / size, n.uniform() * 2 * M_PI, 4 + size / 40});
    }
    return w;
  }();
  double v = 0;
  for (const auto &w : waves) v += w[3] * std::sin(w[0] * (x + 1000 * which) + w[1] * (y - 700 * which) + w[2]);
  return std::clamp(120 + 1.6 * v, 30.0, 220.0);
}

struct Clip {
  int rows;
  std::vector<std::vector<uint8_t>> truth;  // each field's luma (colour(): and its colours)
  std::vector<RepairField> in;
};

using Paint = std::function<double(double x, double y, int t)>;  // y in the picture's lines: a row is two of them
// sigma(t, row): of the noise; its reading in the notes is what the repair's table (boost off) has for that.
uint8_t reading_of(double sigma) {
  static const double s[] = {84, 75, 62, 49, 39.5, 35, 29, 22.5, 17.5, 14.5, 12.5, 10, 8.5, 6.5, 4.5};
  static const int r[] = {1, 5, 7, 9, 11, 13, 15, 17, 19, 21, 23, 25, 27, 29, 31};
  if (sigma < 3.5) return kGoodReading;
  int best = 0;
  for (int i = 0; i < 15; i++)
    if (std::fabs(s[i] - sigma) < std::fabs(s[best] - sigma)) best = i;
  return static_cast<uint8_t>(r[best]);
}
Clip clip(int rows, int fields, const Paint &paint, const std::function<double(int, int)> &sigma, bool noted = true) {
  Clip c{rows, {}, {}};
  Noise noise{5};
  const double ticks = rows == 288 ? 1800 : 1501.5;
  for (int t = 0; t < fields; t++) {
    RepairField f;
    f.i420.resize(static_cast<size_t>(kW * rows * 3 / 2), 128);
    std::vector<uint8_t> truth(static_cast<size_t>(kW * rows));
    f.notes.pts = static_cast<uint64_t>(std::llround(t * ticks)), f.notes.parity = t & 1, f.notes.at_s = t * ticks / 90000;
    f.notes.rows.resize(static_cast<size_t>(rows));
    for (int y = 0; y < rows; y++) {
      const double s = sigma(t, y);
      RowNote &n = f.notes.rows[static_cast<size_t>(y)];
      n.flags = RowNote::kDrawn | RowNote::kLocked | RowNote::kColour;
      std::fill_n(n.over, RowNote::kCells, noted ? reading_of(s) : kGoodReading);
      for (int x = 0; x < kW; x++) {
        const size_t i = static_cast<size_t>(y * kW + x);
        const double v = paint(x, 2 * y + (t & 1), t);
        truth[i] = static_cast<uint8_t>(std::clamp(std::lround(v), 0l, 255l));
        f.i420[i] = static_cast<uint8_t>(std::clamp(std::lround(v + (s > 0 ? noise.normal2(s).first : 0)), 0l, 255l));
      }
    }
    c.truth.push_back(std::move(truth)), c.in.push_back(std::move(f));
  }
  return c;
}
Paint moving(double by_x, double by_y, int which = 0) {
  return [=](double x, double y, int t) { return scene(x - by_x * t, y - by_y * t, which); };
}

// Colours that move with moving(by_x, by_y)'s picture, and noise on them; grey: so many columns at the right have none.
// (A clip has none without.)
void colour(Clip &c, double by_x, double by_y, double sigma, int grey = 0) {
  Noise noise{6};
  const int w = kW / 2, h = c.rows / 2;
  for (int t = 0; t < static_cast<int>(c.in.size()); t++) {
    RepairField &f = c.in[static_cast<size_t>(t)];
    std::vector<uint8_t> &truth = c.truth[static_cast<size_t>(t)];
    truth.resize(f.i420.size());
    size_t i = static_cast<size_t>(kW * c.rows);
    for (int e = 0; e < 2; e++)
      for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++, i++) {
          const double u = 2 * x + 0.5 - by_x * t, v = 4 * y + 1 + (t & 1) - by_y * t;  // (of two pixels, and of two rows)
          const double p = x >= w - grey ? 128 : 128 + 40 * std::sin(u / (e ? 11 : 17) + v / 40) + 30 * std::sin(v / (e ? 19 : 13) - u / 60);
          truth[i] = static_cast<uint8_t>(std::lround(p)), f.i420[i] = static_cast<uint8_t>(std::clamp(std::lround(p + noise.normal2(sigma).first), 0l, 255l));
        }
  }
}

std::vector<std::vector<uint8_t>> repaired(const Clip &c, int threads = 4) {
  Repair r(c.rows, threads);
  std::vector<std::vector<uint8_t>> out;
  const std::atomic<bool> stop = false;
  const bool ok = r.run(c.in, 0, c.in.size(), [&](size_t i, const uint8_t *p) {
    check(i == out.size(), "the fields come in order", static_cast<double>(i));
    out.emplace_back(p, p + c.in[i].i420.size());
  }, stop);
  check(ok && out.size() == c.in.size(), "every field comes out", static_cast<double>(out.size()));
  out.resize(c.in.size(), std::vector<uint8_t>(c.in[0].i420.size()));
  return out;
}

// dB of a field's luma against the truth, within columns [x0, x1) and rows [y0, y1); a little is left out at the edges
double psnr(const std::vector<uint8_t> &a, const std::vector<uint8_t> &b, int x0 = 16, int x1 = kW - 16, int y0 = 8, int y1 = 234) {
  double e = 0;
  for (int y = y0; y < y1; y++)
    for (int x = x0; x < x1; x++) {
      const double d = double(a[static_cast<size_t>(y * kW + x)]) - b[static_cast<size_t>(y * kW + x)];
      e += d * d;
    }
  return 10 * std::log10(255.0 * 255 / std::max(1e-3, e / ((x1 - x0) * (y1 - y0))));
}
double before(const Clip &c, size_t t) { return psnr(c.in[t].i420, c.truth[t]); }

const auto kQuiet = [](int, int) { return 0.0; };

}  // namespace

static void a_clean_picture_is_left_alone() {
  for (const double v : {0.0, 3.0, 12.0}) {
    const Clip c = clip(288, 14, moving(v, 0), [](int, int) { return 2.0; });
    const auto out = repaired(c);
    for (size_t t = 4; t < 10; t++) check(psnr(out[t], c.in[t].i420) >= 40, "clean: hardly changed", psnr(out[t], c.in[t].i420));
    for (size_t t = 4; t < 10; t++) check(psnr(out[t], c.truth[t]) >= before(c, t) - 0.1, "clean: not worse", psnr(out[t], c.truth[t]) - before(c, t));
  }
}

static void noise_goes_down() {
  for (const double sigma : {10.0, 20.0, 35.0}) {
    const Clip c = clip(288, 16, moving(3, 1), [=](int, int) { return sigma; });
    const auto out = repaired(c);
    for (size_t t = 5; t < 11; t++) check(psnr(out[t], c.truth[t]) >= before(c, t) + 4, "noise goes down by 4 dB", psnr(out[t], c.truth[t]) - before(c, t));
  }
}

static void colours_are_repaired_too() {
  for (const auto &[x, y] : {std::pair{0., 0.}, {6., 2.}, {-9., 0.}}) {
    Clip c = clip(288, 16, moving(x, y), [](int, int) { return 20.0; });
    colour(c, x, y, 8);
    const auto out = repaired(c);
    const auto db = [&](const std::vector<uint8_t> &p, size_t t, int plane) {
      double e = 0;
      for (int v = 6; v < 138; v++)
        for (int u = 24; u < kW / 2 - 24; u++) {
          const size_t i = static_cast<size_t>(kW * 288 + (plane * 144 + v) * (kW / 2) + u);
          e += (double(p[i]) - c.truth[t][i]) * (double(p[i]) - c.truth[t][i]);
        }
      return 10 * std::log10(255.0 * 255 * 132 * (kW / 2 - 48) / e);
    };
    for (size_t t = 5; t < 11; t++)
      for (int plane = 0; plane < 2; plane++) check(db(out[t], t, plane) >= db(c.in[t].i420, t, plane) + 3, "the colours' noise goes down by 3 dB", db(out[t], t, plane) - db(c.in[t].i420, t, plane));
  }
}

static void motion_is_found() {
  for (const double by : {0.0, 1.5, 7.0, 20.0}) {
    const Clip c = clip(288, 12, moving(by, -by / 2), [](int, int) { return 4.0; });
    Repair r(288, 4);
    const std::atomic<bool> stop = false;
    r.run(c.in, 0, 12, [](size_t, const uint8_t *) {}, stop);
    std::vector<double> off;
    for (int y = 40; y < 250; y += 16)
      for (int x = 60; x < 660; x += 32) {
        const Repair::Shift s = r.motion(c.in[6].notes.pts, x, y);
        // (a field is half a line off the one before it: in rows, to the other half)
        off.push_back(std::hypot(s.x - by, 2 * (s.y - (-by / 2 + (6 & 1 ? -1 : 1)) / 2)));
      }
    std::nth_element(off.begin(), off.begin() + static_cast<long>(off.size() / 2), off.end());
    check(off[off.size() / 2] <= 0.4, "the motion, px off", off[off.size() / 2]);
  }
}

static void a_bad_field_is_made_from_its_neighbours() {
  const Clip c = clip(288, 15, moving(4, 0), [](int t, int) { return t == 7 ? 70.0 : 3.0; });
  const auto out = repaired(c);
  check(psnr(out[7], c.truth[7]) >= 25, "one field all noise", psnr(out[7], c.truth[7]));
  for (const size_t t : {5u, 6u, 8u, 9u}) check(psnr(out[t], c.truth[t]) >= before(c, t) - 0.1, "... does not spoil the next", psnr(out[t], c.truth[t]) - before(c, t));
}

// The notes say "good" while the picture is not: a dip too short for the decoder to have its filter in.
static void a_dip_the_notes_do_not_know() {
  const Clip c = clip(288, 15, moving(2, 0), [](int t, int y) { return t == 7 && y > 100 && y < 160 ? 40.0 : 2.0; }, false);
  const auto out = repaired(c);
  const double was = psnr(c.in[7].i420, c.truth[7], 16, 704, 104, 156), is = psnr(out[7], c.truth[7], 16, 704, 104, 156);
  check(is >= was + 8, "a dip without a reading", is - was);
}

static void a_cut_does_not_blend() {
  const Clip c = clip(288, 26, [](double x, double y, int t) { return scene(x - 2 * t, y, t >= 13); }, [](int, int) { return 6.0; });
  const auto out = repaired(c);
  for (const size_t t : {12u, 13u}) check(psnr(out[t], c.truth[t]) >= before(c, t) - 0.3, "at a cut", psnr(out[t], c.truth[t]) - before(c, t));
}

static void text_stays_sharp() {
  const auto text = [](double x, double y) {  // strokes as a goggle's OSD has them
    const int a = static_cast<int>(x) - 300, b = static_cast<int>(y) - 200;
    if (a < 0 || a >= 128 || b < 0 || b >= 32) return -1;
    return a % 16 < 3 || (b < 4 && a % 16 < 12) || (b >= 14 && b < 18 && a % 16 < 10) ? 235 : a % 16 < 5 ? 20 : -1;
  };
  const Clip c = clip(288, 16, [&](double x, double y, int t) { const int v = text(x, y); return v >= 0 ? v : scene(x - 6 * t, y - 2 * t); },
                      [](int, int) { return 9.0; });
  const auto out = repaired(c);
  for (size_t t = 5; t < 11; t++) {
    const double was = psnr(c.in[t].i420, c.truth[t], 300, 428, 100, 116), is = psnr(out[t], c.truth[t], 300, 428, 100, 116);
    check(is >= was, "text over a moving picture", is - was);
  }
}

// A door of slats, a fence: stripes `apart` pixels from each other in the middle third, moving with the picture by more than
// half of that a field, so that the nearest stripe that looks the same is the wrong one.
static Paint stripes(double apart, double by) {
  return [=](double x, double y, int t) {
    const double at = x - by * t, plain = scene(at, y);
    if (at < 200 || at >= 440) return plain;
    return std::clamp(0.05 * (plain - 120) + 120 + 45 * std::tanh(3 * std::sin(2 * M_PI * at / apart)), 20.0, 230.0);
  };
}
static void stripes_follow_the_picture() {
  for (const double apart : {6.0, 10.0, 16.0, 24.0})
    for (const double sigma : {3.0, 15.0}) {
      const double by = 0.6 * apart;
      const Clip c = clip(288, 13, stripes(apart, by), [=](int, int) { return sigma; });
      Repair r(288, 4);
      const std::atomic<bool> stop = false;
      r.run(c.in, 0, 13, [](size_t, const uint8_t *) {}, stop);
      std::vector<double> off;
      int wrong = 0;
      for (int y = 24; y < 264; y += 8)
        for (int x = 216; x < 424; x += 16) off.push_back(std::fabs(r.motion(c.in[6].notes.pts, x + static_cast<int>(by * 6), y).x - by)), wrong += off.back() > 1.5;
      std::nth_element(off.begin(), off.begin() + static_cast<long>(off.size() / 2), off.end());
      check(off[off.size() / 2] <= 0.55, "stripes: the motion, px off", off[off.size() / 2]);
      check(wrong * 7 <= static_cast<int>(off.size()), "stripes: places with another motion, %", 100. * wrong / static_cast<double>(off.size()));
    }
}
static void stripes_stay_straight() {
  for (const double apart : {6.0, 10.0, 16.0, 24.0}) {
    const double by = 0.6 * apart;
    const Clip c = clip(288, 13, stripes(apart, by), [](int, int) { return 15.0; });
    const auto out = repaired(c);
    const int x0 = 208 + static_cast<int>(by * 6), x1 = x0 + 224;
    const double was = psnr(c.in[6].i420, c.truth[6], x0, x1), is = psnr(out[6], c.truth[6], x0, x1);
    check(is >= was, "stripes: not worse than before", is - was);
    // how far each row's stripes lie from where they belong: by the phase of their period
    double most = 0;
    for (int y = 16; y < 272; y += 4) {
      const auto phase = [&](const std::vector<uint8_t> &p) {
        double a = 0, b = 0;
        for (int v = y; v < y + 4; v++)
          for (int x = x0; x < x0 + static_cast<int>(apart) * static_cast<int>(224 / apart); x++) {
            const double w = 2 * M_PI * x / apart;
            a += p[static_cast<size_t>(v * kW + x)] * std::cos(w), b += p[static_cast<size_t>(v * kW + x)] * std::sin(w);
          }
        return std::atan2(b, a);
      };
      const double d = std::remainder(phase(out[6]) - phase(c.truth[6]), 2 * M_PI) / (2 * M_PI) * apart;
      most = std::max(most, std::fabs(d));
    }
    check(most <= 0.5, "stripes: the most that one is bent, px", most);
  }
}

// A plain wall beside a textured picture, in the noise as Weak signal boost leaves it: streaks along the rows, other ones
// in each field. They are not to be followed: the wall moves with the rest.
static void streaks_are_no_motion() {
  Clip c = clip(288, 13, [](double x, double y, int t) { const double at = x - 3 * t; return at > 240 ? 130 + 2 * std::sin(at / 40) : scene(at, y - t); },
                [](int, int) { return 14.0; });
  Noise n{9};
  for (RepairField &f : c.in) f.notes.mends = true;
  for (size_t t = 0; t < c.in.size(); t++)
    for (int y = 0; y < 288; y++) {
      double streak = 0;
      for (int x = 0; x < kW; x++) {
        const size_t i = static_cast<size_t>(y * kW + x);
        streak = 0.98 * streak + n.normal2(14 * 0.199).first;
        c.in[t].i420[i] = static_cast<uint8_t>(std::clamp(std::lround(c.truth[t][i] + streak), 0l, 255l));
      }
    }
  Repair r(288, 4);
  const std::atomic<bool> stop = false;
  std::vector<uint8_t> out;
  r.run(c.in, 0, 13, [&](size_t i, const uint8_t *p) { if (i == 6) out.assign(p, p + kW * 288); }, stop);
  double sum = 0;
  int count = 0;
  for (int y = 24; y < 264; y += 8)
    for (int x = 340; x < 700; x += 16) {
      const Repair::Shift s = r.motion(c.in[6].notes.pts, x, y);
      sum += 4 * s.y * s.y, count++;
    }
  check(std::sqrt(sum / count) <= 3, "streaks: the wall moves up and down by", std::sqrt(sum / count));
}

// Weak signal boost, a weak signal: rows that were left as they were frames ago (black, and the notes tell of the signal
// that is not shown), and rows whose sync was not found. The clean field between them does not get their black.
static void black_streaks_stay_away() {
  Clip c = clip(288, 13, moving(3, 0), [](int, int) { return 9.0; });
  Noise n{4};
  for (RepairField &f : c.in) {
    f.notes.mends = true;
    for (RowNote &r : f.notes.rows) std::fill_n(r.over, RowNote::kCells, uint8_t{13});
  }
  for (const size_t t : {3u, 4u, 5u, 7u, 8u, 9u})
    for (int y = 60; y < 200; y++)
      if (n.uniform() < 0.6) {
        RowNote &r = c.in[t].notes.rows[static_cast<size_t>(y)];
        if (t % 2) r.flags |= RowNote::kKept;
        else r.flags &= static_cast<uint8_t>(~RowNote::kLocked), std::fill_n(r.over, RowNote::kCells, uint8_t{3});
        for (int x = 80 + static_cast<int>(100 * n.uniform()); x < 400; x++) c.in[t].i420[static_cast<size_t>(y * kW + x)] = static_cast<uint8_t>(20 + 8 * n.uniform());
      }
  const auto out = repaired(c);
  const double was = psnr(c.in[6].i420, c.truth[6], 80, 400, 60, 200), is = psnr(out[6], c.truth[6], 80, 400, 60, 200);
  check(is >= was - 1.5, "black rows of the fields around", is - was);
}

static void a_gap_is_no_neighbour() {
  Clip c = clip(288, 14, moving(0, 0), [](int t, int) { return t == 6 ? 3.0 : 20.0; });
  const auto near = repaired(c);
  for (size_t t = 7; t < c.in.size(); t++) c.in[t].notes.pts += 90000;
  const auto far = repaired(c);
  // field 7's best neighbour is 6: after the gap it is not used
  check(psnr(near[7], c.truth[7]) > psnr(far[7], c.truth[7]) + 0.5, "a second between them", psnr(near[7], c.truth[7]) - psnr(far[7], c.truth[7]));
  Clip tail = c;
  tail.in.erase(tail.in.begin(), tail.in.begin() + 7), tail.truth.erase(tail.truth.begin(), tail.truth.begin() + 7);
  check(repaired(tail)[0] == far[7], "as if nothing had been before it");
}

static void a_lost_field_is_passed_on() {
  Clip c = clip(288, 16, moving(3, 0), [](int t, int) { return t >= 6 && t < 9 ? 90.0 : 8.0; });
  for (size_t t = 6; t < 9; t++) c.in[t].lost = true;
  const auto out = repaired(c);
  for (size_t t = 6; t < 9; t++) check(out[t] == c.in[t].i420, "static comes out as it went in");
  Clip other = c;
  for (size_t t = 6; t < 9; t++) std::fill(other.in[t].i420.begin(), other.in[t].i420.end(), 200);
  const auto again = repaired(other);
  for (size_t t = 0; t < 16; t++)
    if (!c.in[t].lost) check(out[t] == again[t], "the others are the same whatever it holds", static_cast<double>(t));
}

static void the_split_does_not_matter() {
  const Clip c = clip(242, 40, moving(5, 1), [](int t, int y) { return t % 7 == 3 && y > 60 ? 40.0 : 6.0 + t % 3; });
  const auto whole = repaired(c, 4);
  const std::atomic<bool> stop = false;
  for (const auto [step, threads] : {std::pair<size_t, int>{7, 1}, {25, 3}}) {
    Repair r(242, threads);
    for (size_t from = 0; from < c.in.size(); from += step) {
      const size_t n = std::min(step, c.in.size() - from), left = std::min<size_t>(from, Repair::kReach);
      const size_t right = std::min(c.in.size(), from + n + Repair::kReach);
      r.run(std::span(c.in).subspan(from - left, right - from + left), left, n, [&](size_t i, const uint8_t *p) {
        const size_t t = from - left + i;
        check(std::equal(p, p + whole[t].size(), whole[t].begin()), "the same in pieces", static_cast<double>(t));
      }, stop);
    }
  }
}

static void stop_stops() {
  const Clip c = clip(242, 24, moving(1, 0), kQuiet);
  Repair r(242, 4);
  std::atomic<bool> stop = false;
  int n = 0;
  check(!r.run(c.in, 0, 24, [&](size_t, const uint8_t *) { n++, stop = true; }, stop), "stopped");
  check(n == 1, "and nothing after it", n);
}

static void rows_in_another_brightness() {
  const Clip clean = clip(288, 13, moving(2, 0), [](int, int) { return 4.0; });
  Clip c = clean;
  for (int y = 100; y < 104; y++)
    for (int x = 0; x < kW; x++) {
      uint8_t &v = c.in[6].i420[static_cast<size_t>(y * kW + x)];
      v = static_cast<uint8_t>(std::min(255, v + 25));
    }
  const auto out = repaired(c);
  check(psnr(out[6], c.truth[6], 16, 704, 100, 104) >= 30, "a band of four rows", psnr(out[6], c.truth[6], 16, 704, 100, 104));
}

// NTSC's half lines: the first field's top row and bottom row are black where the second's have a picture, and the other way.
static void the_black_rows_stay_black() {
  const Clip c = clip(242, 14, [](double x, double y, int t) {
    const int row = static_cast<int>(y) / 2;
    return row == 0 || (t & 1 ? row == 1 : row == 241) ? 20. : scene(x - 3 * t, y - t);
  }, [](int, int) { return 9.0; });
  const auto out = repaired(c);
  for (size_t t = 5; t < 9; t++)
    for (const int row : {0, 1, 2, 240, 241}) {
      const double was = psnr(c.in[t].i420, c.truth[t], 16, 704, row, row + 1), is = psnr(out[t], c.truth[t], 16, 704, row, row + 1);
      check(is >= was - 0.3, "a row beside the black ones", is - was);
    }
}

// The camera's black margins at the sides stand still while the picture moves.
static void the_margins_stand_still() {
  for (const auto [left, right] : {std::pair{8, 14}, {3, 8}, {0, 0}}) {
    Clip c = clip(288, 14, [&](double x, double y, int t) {
      const double in = 1 / ((1 + std::exp(-(x - left) * 1.2)) * (1 + std::exp(-(kW - 1 - right - x) * 1.2)));
      return left ? 20 + in * (scene(x - 8 * t, y) - 20) : scene(x - 8 * t, y);
    }, [](int t, int) { return t % 3 ? 8.0 : 30.0; });
    colour(c, 8, 0, 8, right / 2);
    const auto out = repaired(c);
    for (size_t t = 5; t < 9; t++)
      for (const int x : {0, 4, 8, 12, kW - 20, kW - 16, kW - 12, kW - 8, kW - 4}) {
        const double was = psnr(c.in[t].i420, c.truth[t], x, x + 4), is = psnr(out[t], c.truth[t], x, x + 4);
        check(is >= was - 0.5, "columns at the sides", is - was);
      }
    // ... and are cleaned with the same place of the fields around, though the picture beside them moved in from outside
    if (left == 8)
      for (const int x : {0, kW - 8}) {
        const double was = psnr(c.in[6].i420, c.truth[6], x, x + 8), is = psnr(out[6], c.truth[6], x, x + 8);
        check(is >= was + 8, "a noisy field's margins", is - was);
      }
    if (left == 8) {  // ... and their colours
      double was = 0, is = 0;
      for (size_t y = 6; y < 138; y++)
        for (size_t x = kW / 2 - 7; x < kW / 2; x++) {
          const size_t i = kW * 288 + y * (kW / 2) + x;
          was += (c.in[6].i420[i] - 128.0) * (c.in[6].i420[i] - 128.0), is += (out[6][i] - 128.0) * (out[6][i] - 128.0);
        }
      check(10 * std::log10(was / is) >= 6, "a margin's colours", 10 * std::log10(was / is));
    }
  }
}

// A picture that stands still, sent as fields: every picture made of them is that picture, whichever field it is of, and not
// one a line higher and one a line lower by turns; and the field is found in it again as it was, not mixed with what was made up.
static void the_pictures_stand_still() {
  for (const int h : {484, 576}) {
    const auto still = [](int x, int y) { return static_cast<uint8_t>(126 + 80 * std::sin(x / 23.0) * std::sin(y / 5.0)); };
    Pictures pictures;
    std::vector<uint8_t> nv12(static_cast<size_t>(kW * h * 3 / 2));
    for (int t = 0; t < 6; t++) {
      RepairField f;
      f.notes.parity = t & 1;
      f.i420.assign(static_cast<size_t>(kW * (h / 2) + 2 * (kW / 2) * (h / 4)), 128);
      for (int row = 0; row < h / 2; row++)
        for (int x = 0; x < kW; x++) f.i420[static_cast<size_t>(row * kW + x)] = still(x, 2 * row + (t & 1 ? 0 : 1));
      pictures.picture_of(f.i420.data(), h, f.notes.parity, nv12.data());
      int off = 0;
      for (int y = 20; y < h - 20; y++)
        for (int x = 0; x < kW; x++) off = std::max(off, std::abs(nv12[static_cast<size_t>(y * kW + x)] - still(x, y)));
      check(off <= 8, "a still picture's lines", off);
      const RepairField again = field_of(nv12.data(), h, f.notes);
      check(std::equal(again.i420.begin() + 8 * kW, again.i420.begin() + (h / 2 - 8) * kW, f.i420.begin() + 8 * kW), "the field in it again");
    }
  }
}

static void ntsc_and_pal() {
  for (const int h : {484, 576}) {
    std::vector<uint8_t> nv12(static_cast<size_t>(kW * h * 3 / 2));
    for (int y = 0; y < h; y++)
      for (int x = 0; x < kW; x++) nv12[static_cast<size_t>(y * kW + x)] = static_cast<uint8_t>(16 + (x / 4 + y / 2) % 220);
    for (size_t i = static_cast<size_t>(kW * h); i < nv12.size(); i++) nv12[i] = i % 2 ? 90 : 160;
    StoredField notes;
    notes.rows.resize(static_cast<size_t>(h / 2));
    for (RowNote &r : notes.rows) r.flags = 15, std::fill_n(r.over, RowNote::kCells, kGoodReading);
    const RepairField f = field_of(nv12.data(), h, notes);
    check(f.i420.size() == static_cast<size_t>(kW * (h / 2) + 2 * (kW / 2) * (h / 4)), "a field's size", static_cast<double>(f.i420.size()));
    std::vector<uint8_t> back(nv12.size() + 64, 77);
    Pictures().picture_of(f.i420.data(), h, notes.parity, back.data());
    int most = 0;
    for (size_t i = 0; i < nv12.size(); i++)  // (its own lines, and the colours: the lines between are made up)
      if (i >= static_cast<size_t>(kW * h) || i / kW % 2 == 1) most = std::max(most, std::abs(back[i] - nv12[i]));
    check(most <= 1, "to a field and back", most);
    check(std::all_of(back.begin() + static_cast<long>(nv12.size()), back.end(), [](uint8_t v) { return v == 77; }), "nothing written behind it");
    // ... and a field with nothing beside it
    Repair r(h / 2, 1);
    const std::atomic<bool> stop = false;
    r.run(std::span(&f, 1), 0, 1, [&](size_t, const uint8_t *p) { check(psnr({p, p + f.i420.size()}, f.i420) > 40, "alone"); }, stop);
  }
}

// --made FILE: a repaired clip, for scripts/test-half.sh to compare an ARM build's with a PC's.
static int made(const char *file) {
  Clip c = clip(242, 9, moving(5, 1), [](int t, int y) { return t % 3 == 1 && y > 60 ? 40.0 : 8.0; });
  colour(c, 5, 1, 8);
  std::FILE *f = std::fopen(file, "wb");
  if (!f) return 1;
  for (const auto &field : repaired(c)) std::fwrite(field.data(), 1, field.size(), f);
  return std::fclose(f) != 0 || g_failed;
}

int main(int argc, char **argv) {
  if (argc == 3 && !std::strcmp(argv[1], "--made")) return made(argv[2]);
  static constexpr TestCase kCases[] = {
      KP_CASE(a_clean_picture_is_left_alone), KP_CASE(noise_goes_down), KP_CASE(colours_are_repaired_too), KP_CASE(motion_is_found), KP_CASE(a_bad_field_is_made_from_its_neighbours),
      KP_CASE(a_dip_the_notes_do_not_know), KP_CASE(a_cut_does_not_blend), KP_CASE(text_stays_sharp), KP_CASE(streaks_are_no_motion), KP_CASE(black_streaks_stay_away), KP_CASE(stripes_follow_the_picture), KP_CASE(stripes_stay_straight), KP_CASE(a_gap_is_no_neighbour),
      KP_CASE(a_lost_field_is_passed_on), KP_CASE(the_split_does_not_matter), KP_CASE(stop_stops), KP_CASE(rows_in_another_brightness),
      KP_CASE(the_black_rows_stay_black), KP_CASE(the_margins_stand_still), KP_CASE(the_pictures_stand_still), KP_CASE(ntsc_and_pal)};
  run_cases(kCases, argc, argv);
  std::printf("%d checks, %d failed\n", g_checks, g_failed);
  return g_failed != 0;
}
