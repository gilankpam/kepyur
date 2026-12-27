// Radio rules (the list of pilots, what is watched after a scan, USB faults, signal bars, an analog watch's gain): plain asserts,
// exit code.
#undef NDEBUG
#include <cassert>
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>

#include "analog_gain.h"
#include "picture_grade.h"
#include "analog_decoder.h"
#include "rules.h"

using namespace kp;

static Pilot A(double hz, float snr, int64_t seen) {
  Pilot p;
  p.hz = hz, p.snr_db = snr, p.seen_ms = seen;
  return p;
}
static const int64_t kNow = 1000000, kT0 = kNow - 1000;  // a scan that began a second ago

static void test_scan_nothing_ever() {
  std::vector<Pilot> list;
  merge_pilots(list, {});
  assert(list.empty() && next_watch(list, 0, kT0) == 0);
}

static void test_scan_nothing_keeps_watched_channel() {
  std::vector<Pilot> list{A(5658e6, 30, kNow - 120000)};
  merge_pilots(list, {});
  assert(next_watch(list, 5658e6, kT0) == 5658e6 && list.size() == 1);
}

static void test_scan_best_first() {
  std::vector<Pilot> an;
  merge_pilots(an, {A(5800e6, 20, kNow), A(5740e6, 40, kNow)});
  assert(an[0].hz == 5740e6 && next_watch(an, 0, kT0) == 5740e6);
}

static void test_scan_merge_rule() {
  std::vector<Pilot> an{A(5800e6, 30, 1000)};
  merge_pilots(an, {A(5801e6, 20, 2000)});  // the same pilot (within 4 MHz), much weaker
  assert(an.size() == 1 && an[0].snr_db == 30 && an[0].hz == 5800e6 && an[0].seen_ms == 2000);
  merge_pilots(an, {A(5801e6, 28, 3000)});
  assert(an.size() == 1 && an[0].snr_db == 28 && an[0].hz == 5801e6);
  merge_pilots(an, {A(5820e6, 28, 3000)});  // another pilot
  assert(an.size() == 2);
}

// The hump's width (a 10 MS/s watch places the chip by it) comes with the sighting the list keeps.
static void test_merge_keeps_the_hump_width() {
  std::vector<Pilot> list;
  Pilot p = A(5769e6, 30, 1000);
  p.width_hz = 7e6;
  merge_pilots(list, {p});
  assert(list.size() == 1 && list[0].width_hz == 7e6);
  Pilot q = A(5770e6, 29, 2000);
  q.width_hz = 6e6;
  merge_pilots(list, {q});
  assert(list.size() == 1 && list[0].width_hz == 6e6);
}

static Pilot with_pic(Pilot p, uint64_t id) {
  p.pic_id = id, p.pic = std::make_shared<const std::vector<uint8_t>>(4, uint8_t(id));
  return p;
}

static void test_the_newest_picture_stays_with_its_pilot() {
  std::vector<Pilot> l;
  merge_pilots(l, {with_pic(A(5800e6, 30, 1000), 1), with_pic(A(5658e6, 20, 1000), 2)});
  merge_pilots(l, {with_pic(A(5801e6, 20, 2000), 3)});  // much weaker: the measurements stay, the picture is the new one
  assert(l[0].hz == 5800e6 && l[0].snr_db == 30 && l[0].pic_id == 3 && (*l[0].pic)[0] == 3);
  merge_pilots(l, {A(5800e6, 31, 3000)});               // seen again without a picture: the old one is kept
  assert(l[0].snr_db == 31 && l[0].pic_id == 3 && l[0].pic);
  merge_pilots(l, {with_pic(A(5658e6, 45, 4000), 4)});  // now the best: first in the list, with its own picture
  assert(l[0].hz == 5658e6 && l[0].pic_id == 4 && l[1].hz == 5800e6 && l[1].pic_id == 3);
}

static Pilot with_id(Pilot p, uint64_t id) { return p.id = id, p; }

static void test_a_pilot_keeps_its_id() {  // pal-40's carrier moved this far from pass to pass
  std::vector<Pilot> l;
  merge_pilots(l, {with_id(A(5763.1e6, 30, 1000), 1), with_id(A(5800e6, 40, 1000), 2)});
  merge_pilots(l, {with_id(A(5765.6e6, 30, 2000), 3)});  // replaced by the newer sighting
  assert(l.size() == 2 && l[0].id == 2 && l[1].id == 1 && l[1].hz == 5765.6e6);
  merge_pilots(l, {with_id(A(5764e6, 10, 3000), 4)});    // only seen again
  assert(l[1].id == 1 && l[1].seen_ms == 3000);
}

static void test_scan_prefers_watched_over_best() {
  std::vector<Pilot> list;
  merge_pilots(list, {A(5658e6, 40, kNow), A(5769e6, 20, kNow)});
  assert(next_watch(list, 5769e6, kT0) == 5769e6);
  assert(next_watch(list, 0, kT0) == 5658e6);
}

static void test_scan_centres_of_each_band() {
  const auto m = scan_centres(ScanBand::Main), l = scan_centres(ScanBand::Low), b = scan_centres(ScanBand::Both);
  assert(m.size() == 15 && m.front() == 5652e6 && m.back() == 5932e6);
  assert(l.size() == 14 && l.front() == 5370e6 && l.back() == 5630e6);
  assert(b.size() == 29 && b.front() == 5652e6 && b.back() == 5630e6);
}

static void test_a_band_lists_only_its_own() {
  const std::vector<Pilot> all{A(5645e6, 30, kNow), A(5621e6, 30, kNow), A(5362e6, 30, kNow), A(5945e6, 30, kNow)};
  auto m = all, l = all, b = all;
  drop_other_band(m, ScanBand::Main);
  drop_other_band(l, ScanBand::Low);
  drop_other_band(b, ScanBand::Both);
  assert(m.size() == 2 && m[0].hz == 5645e6 && m[1].hz == 5945e6);  // E4 is the main band's
  assert(l.size() == 2 && l[0].hz == 5621e6 && l[1].hz == 5362e6);  // L8 the low band's
  assert(b.size() == 4);
}

static void test_drop_unseen_keeps_seen_in_pass() {
  std::vector<Pilot> l{A(5658e6, 30, kT0 + 10), A(5436e6, 30, kT0 - 1)};
  drop_unseen(l, kT0);
  assert(l.size() == 1 && l[0].hz == 5658e6);
}

static void test_scan_old_pilots_not_auto_watched() {
  // nothing watched before, only a pilot an earlier scan saw: go idle
  std::vector<Pilot> list{A(5732e6, 30, kNow - 120000)};
  merge_pilots(list, {});
  assert(next_watch(list, 0, kT0) == 0 && list.size() == 1);
  // also when it is 20 s old
  std::vector<Pilot> an{A(5800e6, 30, kNow - 20000)};
  assert(next_watch(an, 0, kT0) == 0);
}

static void test_scan_back_to_blind_watch() {
  // watching a frequency nothing was found at, a scan finds nothing: watch it again
  assert(next_watch({}, 5700e6, kT0) == 5700e6);
  // a scan finds something else: that
  std::vector<Pilot> list;
  merge_pilots(list, {A(5800e6, 30, kNow)});
  assert(next_watch(list, 5700e6, kT0) == 5800e6);
}

static void test_scan_drops_gone_channel() {
  // watched 5658 MHz before a rescan; this scan saw only another pilot: 5658 is off the air
  std::vector<Pilot> list{A(5658e6, 30, kNow - 120000)};
  merge_pilots(list, {A(5800e6, 30, kNow)});
  assert(drop_gone(list, 5658e6, kT0));
  assert(list.size() == 1 && list[0].hz == 5800e6);
  assert(next_watch(list, 0, kT0) == 5800e6);  // then the best of this scan
  // nothing seen at all: nothing to resume, go idle
  std::vector<Pilot> none{A(5658e6, 30, kNow - 120000)};
  assert(drop_gone(none, 5658e6, kT0) && none.empty() && next_watch(none, 0, kT0) == 0);
  // a channel tuned by hand (never listed) that this scan didn't see either
  std::vector<Pilot> blind;
  assert(drop_gone(blind, 5700e6, kT0) && blind.empty());
}

static void test_scan_keeps_channel_still_there() {
  // seen again in this scan: kept
  std::vector<Pilot> list{A(5658e6, 30, kNow - 120000)};
  merge_pilots(list, {A(5658e6, 29, kNow)});
  assert(!drop_gone(list, 5658e6, kT0) && list.size() == 1);
  // nothing was watched: nothing to drop
  std::vector<Pilot> h{A(5658e6, 30, kNow - 120000)};
  assert(!drop_gone(h, 0, kT0) && h.size() == 1);
}

static void test_fault_window() {
  FaultWindow f;
  f.add(0);
  f.add(1000);
  assert(!f.unstable(1000));
  f.add(2000);
  assert(f.unstable(2000));
  assert(!f.unstable(7001));
  f.clear();
  assert(!f.unstable(2000));
}

static void test_auto_starts_at_forty() {
  AutoRate a;
  assert(a.rate_sel() == 1);
}

static void test_auto_steps_on_one_percent_drops() {
  AutoRate a;
  a.tuned(0);
  assert(!a.counts(4000, 10000, 0));                         // quiet until 3000: this is the window's start
  assert(!a.counts(9000, 34000, 200));                       // 200 of 24000: 0.8 %
  assert(a.counts(10000, 39000, 400) && a.rate_sel() == 2);  // 400 of 29000 in the last 5 s: 1.4 %
}

// The adapter reopened: wifi-sdr's counts start again from 0. Not a huge share of drops: a new window.
static void test_auto_counts_going_back_start_over() {
  AutoRate a;
  a.tuned(0);
  assert(!a.counts(4000, 10000, 500));
  assert(!a.counts(9000, 34000, 0) && !a.counts(14000, 58000, 100) && a.rate_sel() == 1);
}

static void test_auto_quiet_after_tune_ignores_drops() {
  AutoRate a;
  a.tuned(0);
  assert(!a.counts(1000, 1000, 900) && !a.counts(2000, 2000, 1900) && a.rate_sel() == 1);
}

static void test_auto_steps_on_three_restarts_in_five_seconds() {
  AutoRate a;
  a.tuned(0);
  assert(!a.restart(4000) && !a.restart(6000));
  assert(a.restart(8500) && a.rate_sel() == 2);
  AutoRate b;
  b.tuned(0);
  assert(!b.restart(4000) && !b.restart(6000) && !b.restart(9500));  // 5.5 s apart: no step
}

static void test_auto_steps_on_two_jams_in_thirty_seconds() {
  AutoRate a;
  a.tuned(0);
  assert(!a.jam(1000));  // a jam counts in the quiet time too
  assert(a.jam(25000) && a.rate_sel() == 2);
  assert(!a.jam(60000) && a.jam(80000) && a.rate_sel() == 3);
}

static void test_auto_stops_at_ten() {
  AutoRate a;
  a.tuned(0);
  a.jam(1000), a.jam(2000), a.jam(3000), a.jam(4000);
  assert(a.rate_sel() == 3 && !a.jam(5000) && !a.jam(6000));
}

static void test_auto_reset_goes_back_to_forty() {
  AutoRate a;
  a.tuned(0);
  a.jam(1000);
  a.jam(2000);
  a.reset();
  assert(a.rate_sel() == 1 && !a.jam(3000));
}

static void test_narrow_plan_groups_and_fills() {
  auto p = narrow_scan_plan({5769e6, 5658e6});
  assert(p.size() == 12);  // 5660, 5670, ..., 5770
  assert(p.front().centre_hz == 5660e6 && p.front().carriers_hz == std::vector<double>{5658e6});
  assert(p.back().centre_hz == 5770e6 && p.back().carriers_hz == std::vector<double>{5769e6});
  for (size_t i = 1; i + 1 < p.size(); i++) assert(p[i].carriers_hz.empty() && p[i].centre_hz - p[i - 1].centre_hz == 10e6);
}
static void test_narrow_plan_shares_a_centre() {
  auto p = narrow_scan_plan({5771e6, 5769e6, 5769e6 + 500});  // B3 and R4: both nearest 5770; a duplicate counts once
  assert(p.size() == 1 && p[0].centre_hz == 5770e6 && p[0].carriers_hz.size() == 2);
}
static void test_narrow_plan_empty() { assert(narrow_scan_plan({}).empty()); }

static void test_narrow_centre_on_the_grid() {
  assert(narrow_centre(5769e6, 5769e6) == 5770e6);  // R4, carrier only
  assert(narrow_centre(5658e6, 5658e6) == 5660e6);  // R1
  assert(narrow_centre(5765e6, 5773e6) == 5770e6);  // 8 MHz wide: 0.6 MHz out at 5770 (5765.6..5774.4), 3.6 at 5765
  const double c = narrow_centre(5764e6, 5771e6);   // 1.6 out either way
  assert(c == 5765e6 || c == 5770e6);
  assert(narrow_centre(5762e6, 5770e6) == 5765e6);  // 0.6 MHz out at 5765, 3.6 at 5770
  assert(narrow_centre(5750e6, 5770e6) == 5760e6);  // wider than 8.8: the middle's nearest
}

// The swing from the decoder's levels (the right way up, as sync_levels.h keeps them) in MHz from the carrier.
static void test_level_swing_both_ways_up() {
  const auto [lo, hi] = level_swing(-2.0, -0.9, 1, false);  // NTSC upright: tip to 3.5 depths above it
  assert(std::fabs(lo + 2.0) < 1e-6 && std::fabs(hi - 1.85) < 1e-6);
  const auto [ilo, ihi] = level_swing(-3.0, -1.86, -1, false);  // upside down: the tip at +3 MHz, white below it
  assert(std::fabs(ihi - 3.0) < 1e-6 && std::fabs(ilo + 0.99) < 1e-6);
  const auto [plo, phi] = level_swing(-2.0, -1.0, 1, true);  // PAL: 10/3 depths
  assert(std::fabs(plo + 2.0) < 1e-6 && std::fabs(phi - 4.0 / 3) < 1e-6);
  // levels that leave the carrier out (the decoder on a video folded in from past the channel): the carrier kept in
  const auto [flo, fhi] = level_swing(4.0, 5.6, 1, false);
  assert(flo == 0 && std::fabs(fhi - 9.6) < 1e-6);
}

// Levels a placement may go by: locked, and a sync as clean as the app calls an ok picture.
static void test_levels_trusted_only_when_clean() {
  assert(levels_trusted(false, 0.95f, 12));
  assert(!levels_trusted(false, 0.95f, 6));  // below the poor-picture line's neighbourhood: levels pulled in
  assert(!levels_trusted(true, 0.95f, 12) && !levels_trusted(false, 0.8f, 12));
}

// At 10 MS/s the spectrum shows only +-4 MHz of the chip's centre. A span that runs to one edge goes on past it: taken
// as kTypicalSwing long, so a video mostly below the chip moves it down a step; one that fills both edges stays.
static void test_seen_span_runs_past_an_edge() {
  {
    const auto [lo, hi] = seen_span(5766e6, 5770e6, 5770e6, 5768e6);  // the visible edge 5766: the video goes on below
    assert(lo == 5770e6 - kTypicalSwing && hi == 5770e6);
    assert(narrow_centre(lo, hi) == 5765e6);
  }
  {
    const auto [lo, hi] = seen_span(5767e6, 5772e6, 5770e6, 5769e6);  // inside: as seen
    assert(lo == 5767e6 && hi == 5772e6);
  }
  {
    const auto [lo, hi] = seen_span(5766e6, 5774e6, 5770e6, 5769e6);  // both edges: nothing to go by
    assert(lo == 5766e6 && hi == 5774e6 && narrow_centre(lo, hi) == 5770e6);
  }
  {
    // energy at the edge far from the carrier (a video folded in from beyond the channel): the carrier is in the
    // swing, so the chip does not run off from it (sim, 2026-12-21: 5775 -> 5780 for a carrier at 5773)
    const auto [lo, hi] = seen_span(5776.9e6, 5779e6, 5775e6, 5773e6);
    assert(lo == 5773e6 && narrow_centre(lo, hi) == 5775e6);
  }
}

static void test_snr_bars() {
  assert(snr_bars(10) == 1 && snr_bars(15) == 2 && snr_bars(25) == 3 && snr_bars(35) == 4 && snr_bars(60) == 4);
}

// The picture's grade: a window's mean past the line is poor, back past the other line is ok again, in between it
// stays as it was; nothing changes while a window is open; weights count.
static void test_picture_grade() {
  PictureGrade lo(4.f, 6.f);  // lower is worse (analog sync_snr)
  lo.add(10, 1, 0), lo.add(10, 1, 600);
  assert(!lo.poor());
  lo.add(3, 1, 700), lo.add(3, 1, 1200);
  assert(lo.poor());
  lo.add(5, 1, 1300), lo.add(5, 1, 1800);
  assert(lo.poor());
  lo.add(7, 1, 1900), lo.add(7, 1, 2400);
  assert(!lo.poor());
  lo.add(3, 1, 2500), lo.add(3, 0, 2600);
  assert(!lo.poor());
  lo.reset(), lo.add(1, 1, 3000);
  assert(!lo.poor());
  PictureGrade g(4.f, 6.f);
  g.add(1, 9, 0), g.add(10, 1, 500);
  assert(g.poor());
  // no readings for a while (the picture was lost): what came before is forgotten, poor with it
  g.add(1, 1, 600);                           // a window opened before the gap ...
  g.add(10, 1, 600 + 3 * PictureGrade::kWindowMs);
  assert(!g.poor());                          // ... is not closed with the readings after it
  g.add(10, 1, 600 + 4 * PictureGrade::kWindowMs);
  assert(!g.poor());
}

// The share of torn lines: poor past one line, ok again under the other, by the half second. The first half second of
// a lock does not count, and the grade there was before it stays. The counts only grow: what they grew by counts.
static void test_torn_grade() {
  TornGrade g;
  uint64_t torn = 0, drawn = 0, locks = 1;
  int64_t now = 0;
  const auto run = [&](int percent, int ms) {  // 10 readings a second, 1000 rows in each
    for (int k = 0; k < ms; k += 100) torn += static_cast<uint64_t>(10 * percent), drawn += 1000, now += 100, g.add(torn, drawn, locks, now);
  };
  run(90, 500);
  assert(!g.poor());  // the lock's start
  run(0, 1200);
  assert(!g.poor());
  run(25, 1200);
  assert(g.poor());
  run(10, 1200);
  assert(g.poor());   // between the two lines: as it was
  locks++, run(0, 500);
  assert(g.poor());   // locked anew: not judged yet
  run(0, 1200);
  assert(!g.poor());
  run(10, 1200);
  assert(!g.poor());
  run(25, 1200);
  assert(g.poor());
  g.reset(), torn = drawn = 0;  // another decoder, its counts from 0
  assert(!g.poor());
  run(90, 500), run(0, 1200);
  assert(!g.poor());
  // no rows drawn (no picture): nothing to judge
  for (int k = 0; k < 20; k++) now += 100, g.add(torn, drawn, locks, now);
  assert(!g.poor());
}

// A carrier of `size` counts turning through every phase, cut off at +-limit as the chip's converter does.
static std::vector<std::complex<float>> carrier(float size, float limit) {
  std::vector<std::complex<float>> v(8192);
  for (size_t i = 0; i < v.size(); i++) {
    const float p = 0.37f * static_cast<float>(i);
    v[i] = {std::clamp(size * std::cos(p), -limit, limit), std::clamp(size * std::sin(p), -limit, limit)};
  }
  return v;
}

// An analog watch's Auto gain (analog_gain.h, fpvDROID's rule) as watch_gain_analog drives it: banks every 5 ms of a
// carrier whose size at the top rung is `top` counts rms (15 dB less a rung down), less the DC line the chip adds,
// the stream held by the receiver's limiter at 1300. Starts at 30 dB; a strong signal goes down a rung after a second
// at the ceiling; a collapse takes it back up on a glance, two rungs from the bottom; a step down undone soon doubles
// the next wait.
static void test_analog_gain() {
  AnalogGain g;
  LevelReading level;
  int64_t t = 0;
  // fed until the gain changes or `ms` have gone by; true: it changed
  const auto feed = [&](float top, int64_t ms) {
    for (const int64_t end = t + ms; t < end; t += 5) {
      const float size = std::min(top * std::pow(10.f, float(g.db() - AnalogGain::kTop) / 20), 1300.f);
      std::vector<std::complex<float>> v = carrier(size, 1e9f);
      for (auto &x : v) x += std::complex<float>(10, -7);  // the chip's DC line: left out of the size
      LevelReading::Looked la;
      LevelReading::look(v.data(), v.size(), la);
      level.add(la, nullptr, t);
      bool changed = false;
      if (const auto gl = level.glance(t); gl && g.glanced(*gl, t)) changed = true;
      else if (const auto r = level.reading(t)) changed = g.read(r->size, r->len, t);
      if (changed) {
        g.forget();
        level.restart();
        return true;
      }
    }
    return false;
  };
  assert(g.db() == AnalogGain::kTop);
  assert(!feed(20, 3000) && g.db() == AnalogGain::kTop);  // weak: stays at the top
  assert(!feed(500, 3000));                               // strong but under the ceiling: stays
  int64_t t0 = t;
  assert(feed(5000, 3000) && g.db() == AnalogGain::kMid);  // at the ceiling: down a rung ...
  assert(t - t0 >= AnalogGain::kDownMs && t - t0 <= AnalogGain::kDownMs + 2 * LevelReading::kWindowMs + 10);
  t0 = t;
  assert(feed(5000, 3000) && g.db() == AnalogGain::kLow);  // ... and the next after its own second
  t0 = t;
  assert(feed(20, 1000) && g.db() == AnalogGain::kTop);    // a collapse (behind a wall): two rungs up ...
  assert(t - t0 <= 2 * LevelReading::kGlanceMs + 5);       // ... within a glance or two
  // that step up undid a step down within kBounceMs: the next wait down is twice as long
  t0 = t;
  assert(feed(5000, 5000) && g.db() == AnalogGain::kMid && t - t0 >= 2 * AnalogGain::kDownMs);
  // the size read is the carrier's alone, the DC line out (from the second reading on)
  LevelReading lr;
  std::vector<std::complex<float>> v = carrier(100, 1e9f);
  for (auto &x : v) x += std::complex<float>(30, 30);
  std::optional<LevelReading::Reading> r;
  for (int64_t tt = 0; tt <= 3 * LevelReading::kWindowMs; tt += 5) {
    LevelReading::Looked la;
    LevelReading::look(v.data(), v.size(), la);
    lr.add(la, nullptr, tt);
    if (auto x = lr.reading(tt)) r = x;
  }
  assert(r && std::fabs(r->size - 100) < 2);
}

// The chip's centre for an analog watch: beside the carrier at 40 MS/s, the nearest at 20.
static void test_analog_centre() {
  assert(analog_centre(5769e6, 40e6) == 5775e6);  // R4: 6 MHz under its centre
  assert(analog_centre(5769e6, 20e6) == 5770e6);
  for (double hz = 5362e6; hz <= 5945e6; hz += 0.5e6) {
    const double c = analog_centre(hz, 40e6), d = std::fabs(hz - c);
    assert(std::fmod(c, 5e6) == 0 && d >= 4.5e6 && d <= 7.5e6);
    assert(std::fabs(hz - analog_centre(hz, 20e6)) <= 2.5e6);
  }
}

// A full queue's oldest block goes: the next one says how much is missing, holes ahead of the dropped one included, and
// that the stream was started again. Not told to another decoder's block.
static void test_drop_oldest_tells_the_next() {
  struct Block {
    int fe;
    double span;
    Missing lost;
  };
  std::deque<Block> q{{1, 2, {0.5, true}}, {1, 2, {0.25}}, {2, 2, {}}};
  assert(drop_oldest(q).lost.seconds == 0.5);
  assert(q.size() == 2 && q.front().lost.seconds == 2.75 && q.front().lost.gap);
  drop_oldest(q);
  assert(q.size() == 1 && q.front().lost.seconds == 0 && !q.front().lost.gap);
}

int main() {
  test_drop_oldest_tells_the_next();
  test_analog_centre();
  test_analog_gain();
  test_scan_centres_of_each_band();
  test_a_band_lists_only_its_own();
  test_drop_unseen_keeps_seen_in_pass();
  test_scan_nothing_ever();
  test_scan_nothing_keeps_watched_channel();
  test_scan_best_first();
  test_scan_merge_rule();
  test_merge_keeps_the_hump_width();
  test_the_newest_picture_stays_with_its_pilot();
  test_a_pilot_keeps_its_id();
  test_scan_prefers_watched_over_best();
  test_scan_old_pilots_not_auto_watched();
  test_scan_back_to_blind_watch();
  test_scan_drops_gone_channel();
  test_scan_keeps_channel_still_there();
  test_snr_bars();
  test_fault_window();
  test_auto_starts_at_forty();
  test_auto_steps_on_one_percent_drops();
  test_auto_quiet_after_tune_ignores_drops();
  test_auto_counts_going_back_start_over();
  test_auto_steps_on_three_restarts_in_five_seconds();
  test_auto_steps_on_two_jams_in_thirty_seconds();
  test_auto_stops_at_ten();
  test_auto_reset_goes_back_to_forty();
  test_narrow_plan_groups_and_fills();
  test_narrow_plan_shares_a_centre();
  test_narrow_plan_empty();
  test_narrow_centre_on_the_grid();
  test_level_swing_both_ways_up();
  test_levels_trusted_only_when_clean();
  test_seen_span_runs_past_an_edge();
  test_picture_grade();
  test_torn_grade();
  std::puts("radio_unit: ok");
  return 0;
}
