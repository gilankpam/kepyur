// kp_field_notes_tests: what the decoder says of each part of a field (field_notes.h, PictureOpts::notes), on signals made
// here, and that saying it changes no picture. ctest: field_notes.CASE.
#include <cstring>
#include <map>
#include <string>

#include "cases.h"
#include "decoder_tests.h"
#include "field_notes.h"

namespace {

constexpr double kAbove = 1.5;  // MHz: the carrier over the stream's middle

struct Mode {
  const char *name;
  bool boost;
  double fs;
};
constexpr Mode kModes[] = {{"10 MS/s", false, 10e6}, {"10 MS/s, boost", true, 10e6}, {"20 MS/s", false, 20e6},
                           {"20 MS/s, boost", true, 20e6}, {"40 MS/s", false, 40e6}, {"40 MS/s, boost", true, 40e6}};

DecoderOpts opts(const Mode &m) {  // (as Radio::watch_analog makes them)
  DecoderOpts o;
  o.ridge = m.boost, o.follow_carrier = m.boost && m.fs >= 20e6, o.clicks = m.boost;
  return o;
}

// The signal on its carrier at m.fs, `db(t)` over the white noise in 10 MHz, t in seconds; at 10 MS/s through a 10 MHz
// channel. (the levels: sync tip at -2 MHz, white near +4)
std::vector<cf> on_air(const Signal &s, double fs, const std::function<double(double)> &db) {
  const double made = std::max(fs, kFs);
  std::vector<cf> x(static_cast<size_t>(static_cast<double>(s.d.size()) * made / kFs));
  Noise noise{0x2545f4914f6cdd1dull};
  double ph = 0;
  for (size_t i = 0; i < x.size(); i++) {
    const double t = static_cast<double>(i) / made;
    ph = std::remainder(ph + 2 * M_PI * (s.d[static_cast<size_t>(t * kFs)] + kAbove) * 1e6 / made, 2 * M_PI);
    const double d = db(t);
    const auto [nr, ni] = noise.normal2(d > 90 ? 0 : std::sqrt(0.5 * made / 10e6 / std::pow(10, d / 10)));
    x[i] = cf(static_cast<float>(std::cos(ph) + nr), static_cast<float>(std::sin(ph) + ni));
  }
  if (fs >= kFs) return x;
  constexpr int kHalf = 47;
  float h[2 * kHalf + 1];
  for (int k = -kHalf; k <= kHalf; k++) {
    const double w = 0.42 + 0.5 * std::cos(M_PI * k / (kHalf + 1)) + 0.08 * std::cos(2 * M_PI * k / (kHalf + 1)), a = 2 * M_PI * 4.6e6 / kFs;
    h[k + kHalf] = static_cast<float>(w * (k ? std::sin(a * k) / (M_PI * k) : a / M_PI));
  }
  std::vector<cf> y;
  for (size_t i = kHalf; i + kHalf < x.size(); i += 2) {
    cf a = 0;
    for (int k = -kHalf; k <= kHalf; k++) a += h[k + kHalf] * x[i + k];
    y.push_back(a);
  }
  return y;
}

struct Seen {
  std::vector<std::vector<uint8_t>> pics;
  std::vector<int> parity;
  std::vector<std::vector<RowNote>> notes;  // of each finished field; empty: none came with it
  bool mends = false;
};

Seen watch(const std::vector<cf> &x, const Mode &m, DecoderOpts o, PictureOpts p) {
  Seen seen;
  FrontEnd fe(m.fs, kAbove * 1e6, [&](const Frame &f) {
    if (!f.finished()) return;
    seen.pics.emplace_back(f.data, f.data + static_cast<size_t>(f.width) * f.height * 4);
    seen.notes.emplace_back();
    if (!f.notes) return;
    CHECK(f.notes->count == f.height / 2);
    seen.notes.back().assign(f.notes->rows, f.notes->rows + f.notes->count);
    seen.parity.push_back(f.notes->parity);
    seen.mends = f.notes->mends;
  }, o, p);
  std::vector<float> d;
  std::vector<uint8_t> noisy;
  for (size_t at = 0; at + 4096 <= x.size(); at += 4096) {
    fe.demod(x.data() + at, 4096, d, &noisy);
    fe.cut_at(fe.cuts());
    fe.read(fe.readings());
    fe.decode(d, 0, noisy.empty() ? nullptr : noisy.data(), fe.hole());
  }
  return seen;
}

PictureOpts picture(const Mode &m, bool notes, bool strips = false) {
  PictureOpts p;
  p.hold_torn = p.noise_filter = m.boost, p.notes = notes, p.strips = strips;
  return p;
}

Signal bars(double seconds) {
  return colour_video(kPalTv, seconds, [](double us) {
    const int bar = static_cast<int>((us - 10.5) / 10.4);
    return Yuv{0.6 + 0.6 * bar, bar % 2 ? 0.5 : -0.4, bar % 3 ? -0.5 : 0.3};
  });
}

// the middle one of what take(row) gives over the rows of the last fields
double median(const Seen &s, size_t fields, const std::function<void(const RowNote &, std::vector<int> &)> &take) {
  std::vector<int> v;
  for (size_t f = s.notes.size() > fields ? s.notes.size() - fields : 0; f < s.notes.size(); f++)
    for (const RowNote &r : s.notes[f]) take(r, v);
  if (v.empty()) return -1;
  std::nth_element(v.begin(), v.begin() + static_cast<long>(v.size() / 2), v.end());
  return v[v.size() / 2];
}
void all_over(const RowNote &r, std::vector<int> &v) { v.insert(v.end(), r.over, r.over + RowNote::kCells); }

// ------------------------------------------------------------------------------------------------ the cases

void notes_change_no_pixel() {
  const Signal s = bars(0.5);
  for (const Mode &m : kModes) {
    const std::vector<cf> x = on_air(s, m.fs, [](double t) { return t < 0.25 ? 14.0 : 5.0; });
    const Seen with = watch(x, m, opts(m), picture(m, true)), without = watch(x, m, opts(m), picture(m, false));
    size_t noted = 0, noted_without = 0;
    for (const auto &n : with.notes) noted += !n.empty();
    for (const auto &n : without.notes) noted_without += !n.empty();
    const bool ok = with.pics.size() > 15 && with.pics == without.pics && noted == with.pics.size() && noted_without == 0;
    CHECK(ok);
    if (shown(ok)) std::fprintf(stderr, "  %s: %zu and %zu pictures, %zu and %zu with notes\n", m.name, with.pics.size(), without.pics.size(), noted, noted_without);
  }
}

void unknown_is_not_clean() {
  const Signal s = bars(0.4);
  const Mode m = kModes[2];
  const std::vector<cf> x = on_air(s, m.fs, [](double) { return 99.0; });
  DecoderOpts none = opts(m);
  none.channel_filter = false;
  const double unknown = median(watch(x, m, none, picture(m, true)), 5, all_over), good = median(watch(x, m, opts(m), picture(m, true)), 5, all_over);
  CHECK(unknown == RowNote::kUnknown);
  CHECK(good == RowNote::kGood);
}

void weak_signal_read(double fs) {
  const Signal s = bars(0.7);
  for (const Mode &m : kModes)
    for (const double db : {3.0, 9.0}) {
      if (m.fs != fs) continue;
      const Seen seen = watch(on_air(s, m.fs, [&](double) { return db; }), m, opts(m), picture(m, true));
      const double read = median(seen, 10, all_over) - 11;
      const bool ok = std::fabs(read - db) <= 2;
      CHECK(ok);
      if (shown(ok)) std::fprintf(stderr, "  %s: %.0f dB read as %.0f\n", m.name, db, read);
    }
}

void a_weak_signal_is_read_at_10() { weak_signal_read(10e6); }
void a_weak_signal_is_read_at_20() { weak_signal_read(20e6); }
void a_weak_signal_is_read_at_40() { weak_signal_read(40e6); }

// A dip of 20 us that begins at a third of the picture, on each line of a flat grey: that is where the reading is lowest.
// (Not on the bars: at 10 MS/s the brightest read some 4 dB low, their carrier being at the 10 MHz channel's edge.)
void dip_place(double fs) {
  const Signal s = video(0.7, on_the_grid, nullptr, kPalTv);
  const double from = 10.5 + 17, line = 64e-6;
  for (const Mode &m : kModes) {
    if (m.fs != fs) continue;
    const Seen seen = watch(on_air(s, m.fs, [&](double t) {
      const double us = std::fmod(t, line) * 1e6;
      return us >= from && us < from + 20 ? -4.0 : 9.0;
    }), m, opts(m), picture(m, true));
    double sum[RowNote::kCells] = {};
    for (size_t f = seen.notes.size() - std::min<size_t>(10, seen.notes.size()); f < seen.notes.size(); f++)
      for (const RowNote &r : seen.notes[f])
        for (int c = 0; c < RowNote::kCells; c++) sum[c] += r.over[c];
    // the dip's middle: where the sums under the halfway lie
    const double lo = *std::min_element(sum, sum + RowNote::kCells), hi = *std::max_element(sum, sum + RowNote::kCells);
    double at = 0, n = 0;
    for (int c = 0; c < RowNote::kCells; c++) if (sum[c] < (lo + hi) / 2) at += c, n++;
    at = at / n + 0.5;
    const double us0 = seen.pics.empty() ? 0 : kPal.window.start_us, cell_us = 15 * kSamplesPerPixel / 20;
    const double due = (from + 10 - us0) / cell_us;
    const bool ok = std::fabs(at - due) <= 1.5 && n * cell_us > 14 && n * cell_us < 27;
    CHECK(ok);
    if (shown(ok)) std::fprintf(stderr, "  %s: the dip at cell %.1f, %.0f of them; it is at %.1f\n", m.name, at, n, due);
  }
}

void a_dip_is_where_it_is_at_10() { dip_place(10e6); }
void a_dip_is_where_it_is_at_20() { dip_place(20e6); }
void a_dip_is_where_it_is_at_40() { dip_place(40e6); }

// Three samples a whole turn off, in the middle of one line of each field: its row has dots, in that place.
void dots_are_counted() {
  const Mode m = kModes[3];
  const auto seen_with = [&](bool click, bool boost) {
    const Signal s = video(0.6, on_the_grid, [&](Signal &g, int64_t line, double start) {
      if (click && line % 100 == 50) g.put(start + 36 * kUs, start + 36 * kUs + 2, kGrey - 9.f);
    }, kPalTv);
    Mode as = m;
    as.boost = boost;
    return watch(on_air(s, m.fs, [](double) { return 99.0; }), as, opts(as), picture(as, true));
  };
  const auto rows_with = [](const Seen &s) {
    int rows = 0, off = 0;
    const int due = static_cast<int>((36 - kPal.window.start_us) * 20 / 22.5);
    for (size_t f = s.notes.size() / 2; f < s.notes.size(); f++)
      for (const RowNote &r : s.notes[f])
        for (int c = 0; c < RowNote::kCells; c++) if (r.dots[c]) rows += std::abs(c - due) <= 1, off += std::abs(c - due) > 1;
    return std::pair{rows, off};
  };
  const Seen with = seen_with(true, true), without = seen_with(false, true), no_boost = seen_with(true, false);
  const auto [rows, off] = rows_with(with);
  const size_t fields = with.notes.size() - with.notes.size() / 2;
  const bool ok = rows >= static_cast<int>(2 * fields) && off == 0 && rows_with(without) == std::pair{0, 0} && with.mends && !no_boost.mends;
  CHECK(ok);
  if (shown(ok)) std::fprintf(stderr, "  %d cells with dots where they are, %d elsewhere, in %zu fields\n", rows, off, fields);
}

// One line in 300 is noise for half its length: with Hold torn lines its row is left as it was, and its note says so.
void a_kept_row_says_so() {
  const Mode m = kModes[3];
  Noise noise{77};
  const Signal s = video(0.8, on_the_grid, [&](Signal &g, int64_t line, double start) {
    if (line % 300 != 60) return;
    for (double us = -1; us < 30; us += 0.05) g.put(start + us * kUs, start + us * kUs + 1, static_cast<float>(-9 + 18 * noise.uniform()));
  }, kPalTv);
  const auto kept = [&](bool hold) {
    PictureOpts p = picture(m, true);
    p.hold_torn = hold;
    const Seen seen = watch(on_air(s, m.fs, [](double) { return 99.0; }), m, opts(m), p);
    size_t rows = 0, torn = 0, all = 0;
    for (size_t f = seen.notes.size() / 2; f < seen.notes.size(); f++)
      for (const RowNote &r : seen.notes[f]) rows += (r.flags & RowNote::kKept) != 0, torn += r.torn_run >= 5, all++;
    return std::array<size_t, 3>{rows, torn, all};
  };
  const auto on = kept(true), off = kept(false);
  const bool ok = on[1] > 5 && on[0] >= on[1] && on[0] < on[2] / 20 && off[0] == 0;
  CHECK(ok);
  if (shown(ok)) std::fprintf(stderr, "  %zu rows kept of %zu, %zu torn; without the switch %zu\n", on[0], on[2], on[1], off[0]);
}

void strips_have_the_same_notes() {
  for (const Mode &m : {kModes[2], kModes[3]}) {
    const std::vector<cf> x = on_air(bars(0.5), m.fs, [](double t) { return t < 0.25 ? 14.0 : 5.0; });
    const Seen whole = watch(x, m, opts(m), picture(m, true)), strips = watch(x, m, opts(m), picture(m, true, true));
    bool same = whole.notes.size() == strips.notes.size() && whole.notes.size() > 15;
    for (size_t f = 0; same && f < whole.notes.size(); f++)
      same = whole.notes[f].size() == strips.notes[f].size() && !std::memcmp(whole.notes[f].data(), strips.notes[f].data(), whole.notes[f].size() * sizeof(RowNote));
    CHECK(same);
  }
}

// Every row of a good signal: drawn, its sync found, in colour, at the levels it was sent; and the fields take turns.
void a_good_field_says_so() {
  const Mode m = kModes[2];
  const Seen s = watch(on_air(bars(0.5), m.fs, [](double) { return 99.0; }), m, opts(m), picture(m, true));
  size_t good = 0, all = 0, turns = 0;
  for (size_t f = s.notes.size() / 2; f < s.notes.size(); f++) {
    turns += s.parity[f] != s.parity[f - 1];
    for (const RowNote &r : s.notes[f])
      all++, good += r.flags == (RowNote::kDrawn | RowNote::kLocked | RowNote::kColour) && std::fabs(r.blank - r.tip - 2) < 0.2;
  }
  const bool ok = all > 2000 && good > all * 98 / 100 && turns == s.notes.size() - s.notes.size() / 2;
  CHECK(ok);
  if (shown(ok)) std::fprintf(stderr, "  %zu of %zu rows good\n", good, all);
}

constexpr TestCase kCases[] = {
    KP_CASE(notes_change_no_pixel), KP_CASE(unknown_is_not_clean), KP_CASE(a_weak_signal_is_read_at_10),
    KP_CASE(a_weak_signal_is_read_at_20), KP_CASE(a_weak_signal_is_read_at_40), KP_CASE(a_dip_is_where_it_is_at_10),
    KP_CASE(a_dip_is_where_it_is_at_20), KP_CASE(a_dip_is_where_it_is_at_40), KP_CASE(dots_are_counted),
    KP_CASE(a_kept_row_says_so),
    KP_CASE(strips_have_the_same_notes), KP_CASE(a_good_field_says_so),
};
}  // namespace

int main(int argc, char **argv) {
  run_cases(kCases, argc, argv);
  std::printf("%d checks, %d failed\n", g_checks, g_failed);
  return g_failed ? 1 : 0;
}
