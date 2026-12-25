// kp_decoder_tests: the decoder's sync tracking on a signal made here (ctest: "decoder"): the lock, strips, the
// picture window, levels that jump or slide, the vertical flywheel, and the comb filter's picture. A weak
// signal has a program of its own (weak_signal_tests.cpp); what the two share is in decoder_tests.h.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <map>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

#include "biquad.h"
#include "decoder_tests.h"
#include "deinterlace.h"
#include "field_rhythm.h"
#include "filter_colour.h"
#include "log.h"
#include "picture_filters.h"
#include "rings.h"
#include "sync_levels.h"
#include "video.h"

// ---------------------------------------------------------------------------------------- the checks

static void locks_on_a_clean_signal() {
  const DecoderStats &st = clean();
  CHECK(!st.acquiring && st.acquisitions == 1 && st.losses == 0);
  CHECK(st.rephases == 0);
  CHECK(st.lock_recent > 0.95f);
  CHECK(std::fabs(st.line_us - 63.5556) < 0.01);
  CHECK(std::fabs(st.tip - kTip) < 0.1f && std::fabs(st.blank - kBlank) < 0.1f);
}

// A dip that runs into the hsync from the front (the black edge of an OSD character at the end of a line, a
// click): the pulse begins 0.85 us early and is that much longer. The grid stays where it is: no line is lost,
// and nothing re-phases.
static void a_dip_ahead_of_the_hsync() {
  const DecoderStats st = decode(video(0.4, on_the_grid, [](Signal &s, int64_t line, double start) {
    if (line % 97 == 40) s.put(start - 0.85 * kUs, start, kTip - 1.f);
  }));
  CHECK(st.rephases == 0);
  CHECK(st.acquisitions == 1 && st.losses == 0);
  CHECK(st.lines_locked == clean().lines_locked);
}

// One that splits the hsync: 1.3 us of it, a gap, and the rest, which alone is long enough to be an hsync and
// begins 1.6 us late.
static void a_gap_in_the_hsync() {
  const DecoderStats st = decode(video(0.4, on_the_grid, [](Signal &s, int64_t line, double start) {
    if (line % 97 == 40) s.put(start + 1.3 * kUs, start + 1.6 * kUs, kBlank + 1.f);
  }));
  CHECK(st.rephases == 0);
  CHECK(st.lines_locked == clean().lines_locked);
}

// The transmitter's line timing steps: every line from one on comes later. Inside the window (5.1 us either
// side of where the hsync is due) the line PLL follows without losing a line; past it the grid re-phases, once.
static void a_step_in_the_line_timing() {
  for (const double us : {0.5, 1.5, 4.0, -0.5, -4.0}) {
    const DecoderStats st = decode(video(0.4, [us](int64_t line) { return line >= 3000 ? us * kUs : 0.0; }, nullptr));
    CHECK(st.rephases == 0);
    CHECK(st.lines_locked == clean().lines_locked);
    if (st.rephases || st.lines_locked != clean().lines_locked)
      std::fprintf(stderr, "  step %+.1f us: %llu re-phases, %llu lines locked (clean: %llu)\n", us,
                   (unsigned long long)st.rephases, (unsigned long long)st.lines_locked,
                   (unsigned long long)clean().lines_locked);
  }
  const DecoderStats st = decode(video(0.4, [](int64_t line) { return line >= 3000 ? 12.0 * kUs : 0.0; }, nullptr));
  CHECK(st.rephases == 1);
  CHECK(st.acquisitions == 1 && st.losses == 0);
}

// A dark-to-bright edge kEdgeUs into every picture line, and where it lies in each of a picture's rows [y0, y1), in
// pixels to a fraction (NaN: none within reach of its place): how straight the picture's lines are.
constexpr double kEdgeUs = 30;
static void edge_line(Signal &s, int64_t, double start) { s.put(start + 9.4 * kUs, start + kEdgeUs * kUs, 0.5f); }
static std::vector<double> edge_rows(const Picture &p, int y0, int y1) {
  constexpr int kWidth = 720;
  const PictureWindow &win = kNtsc.window;
  const int x0 = static_cast<int>((kEdgeUs - 7 - win.start_us) / win.width_us * kWidth), x1 = x0 + 200;
  std::vector<double> at(y1 - y0, NAN);
  for (int y = y0; y < y1; y++) {
    const uint8_t *row = p.px.data() + static_cast<size_t>(y) * kWidth * 4 + 1;  // green
    const double mid = 0.5 * (row[4 * x0] + row[4 * x1]);
    for (int x = x0; x < x1; x++)
      if (row[4 * x] < mid && row[4 * (x + 1)] >= mid) {
        at[y - y0] = x + (mid - row[4 * x]) / (row[4 * (x + 1)] - row[4 * x]);
        break;
      }
  }
  return at;
}

// Each hsync's edge a sample or two early or late at random, the picture where it was (what noise does to the
// edge): the picture's lines stay straight. The edge, found in each row of the last picture, wanders 0.39 px rms
// (0.18 with every hsync on time: the rows' own rounding); the line PLL taking 60 % of each hsync's error, as before
// tinkerglass's calmer loop, 0.53 px.
static void hsyncs_off_by_a_sample_leave_the_lines_straight() {
  Noise nz{12345};
  const Watched w = watched(video(0.4, on_the_grid, [&](Signal &s, int64_t line, double start) {
    edge_line(s, line, start);
    const int j = static_cast<int>(nz.uniform() * 5) - 2;  // -2 .. 2 samples
    if (j < 0) s.put(start + j, start, kTip);
    else s.put(start, start + j, kBlank);
  }), PictureOpts{});
  CHECK(w.st.acquisitions == 1 && w.st.losses == 0 && !w.pics.empty());
  if (w.pics.empty()) return;
  std::vector<double> at = edge_rows(w.pics.back(), 100, 380);
  std::erase_if(at, [](double a) { return std::isnan(a); });
  CHECK(at.size() > 250);
  double m = 0, v = 0;
  for (const double a : at) m += a / at.size();
  for (const double a : at) v += (a - m) * (a - m) / at.size();
  const bool ok = std::sqrt(v) < 0.46;
  CHECK(ok);
  if (shown(ok)) std::fprintf(stderr, "  the edge wanders %.2f px rms over %zu rows\n", std::sqrt(v), at.size());
}

// ... and a signal that has really moved is still followed at once. Every line from one in the middle of a picture
// on comes 4 us later (a gap in the stream that the line PLL's window still takes in): 8 of the rows drawn after it
// are more than a pixel out of place with the PLL at 60 %, 464 (more than a field, by up to 50 px) with the calmer
// loop taking a sixteenth of that error like any other, 36 now. (Colour off: these signals have no burst.)
static void a_step_is_followed_within_a_few_lines() {
  const Watched w = watched(video(0.6, [](int64_t line) { return line >= 5630 ? 4.0 * kUs : 0.0; }, edge_line),
                            PictureOpts{}, nullptr, DecoderOpts{.colour = false});
  CHECK(w.st.rephases == 0 && w.st.losses == 0 && w.pics.size() > 20);
  if (w.pics.size() <= 20) return;
  const std::vector<double> last = edge_rows(w.pics.back(), 100, 380);
  const double place = last[last.size() / 2];
  int off = 0;
  for (size_t i = 8; i < w.pics.size(); i++)  // (the first pictures are the lock's)
    for (const double a : edge_rows(w.pics[i], 8, 476)) off += !(std::fabs(a - place) <= 1);
  const bool ok = off < 60;
  CHECK(ok);
  if (shown(ok)) std::fprintf(stderr, "  %d rows more than a pixel out of place after a step of 4 us\n", off);
}

// A camera whose line is 500 ppm longer than the standard's (a clock that is no crystal) has its picture where any
// other has it: the line period follows the camera's. (Kept within 250 ppm of the standard, as tinkerglass has it,
// the grid trailed such a camera's hsyncs, and the whole picture stood 3 px to the side.)
static void a_camera_off_the_standard_is_drawn_in_place() {
  Tv off = kNtscTv;
  off.line_us *= 1 + 500e-6;
  double place[2] = {};
  for (int i = 0; i < 2; i++) {
    const Watched w = watched(video(0.6, on_the_grid, edge_line, i ? off : kNtscTv), PictureOpts{}, nullptr,
                              DecoderOpts{.colour = false});
    CHECK(w.st.losses == 0 && !w.pics.empty());
    if (w.pics.empty()) return;
    std::vector<double> at = edge_rows(w.pics.back(), 100, 380);
    std::nth_element(at.begin(), at.begin() + at.size() / 2, at.end());
    place[i] = at[at.size() / 2];
  }
  const bool ok = std::fabs(place[1] - place[0]) < 1;
  CHECK(ok);
  if (shown(ok)) std::fprintf(stderr, "  a camera 500 ppm off is drawn %+.1f px from its place\n", place[1] - place[0]);
}

// ---------------------------------------------------------------------------------------- strips

// With strips on, the pictures are the same as without them, lines and times, and every field goes out in strips
// that add up to it: whatever smooth lines and the comb filter (which draws each line a line late, a PAL line two
// lines late) do.
static void strips_add_up_to_the_frames() {
  // (each signal ends in the middle of a field: in strips a field is done with its last line, whole when the next
  // one begins, so at a field's end the strips would be a picture ahead)
  for (const auto &[tv, seconds] : {std::pair{&kNtscTv, 0.3}, std::pair{&kPalTv, 0.31}}) {
    const Signal s = moving_stripes(seconds, *tv);
    // a field's lines, kStripRows to a strip (a strip may wait a line for smooth lines): 8 for NTSC's 242, 9 for
    // PAL's 288
    const int strips = (tv->std.window.lines + kStripRows - 1) / kStripRows;
    for (int combo = 0; combo < 4; combo++) {
      PictureOpts p;
      p.smooth_lines = combo & 1;
      p.comb = combo & 2;
      const std::vector<Picture> plain = frames_of(s, p);
      p.strips = true;
      int per_frame = 0;
      const std::vector<Picture> in_strips = frames_of(s, p, &per_frame);
      CHECK(plain.size() >= tv->fields(seconds - kLockS) && plain.size() == in_strips.size());
      bool same = plain.size() == in_strips.size(), same_times = same;
      for (size_t i = 0; same && i < plain.size(); i++) {
        same = plain[i].px == in_strips[i].px;
        const LineTimes &a = plain[i].times, &b = in_strips[i].times;
        same_times &= a.t_first == b.t_first && a.t_last == b.t_last;
      }
      CHECK(same);
      CHECK(same_times);
      const bool count_ok = per_frame >= strips - 1 && per_frame <= strips + 1;
      CHECK(count_ok);
      if (shown(same && count_ok))
        std::fprintf(stderr, "  %s, smooth %d comb %d: %zu / %zu frames, %d strips a frame\n", tv->std.name,
                     p.smooth_lines, p.comb, plain.size(), in_strips.size(), per_frame);
    }
  }
}

// A frame's times: its first line was taken about a field (262.5 lines) before its last, and after the frame
// before's last. A decoder that is not told when its samples were taken says nothing.
static void frames_say_when_their_lines_were_taken() {
  const Signal s = moving_stripes(0.3);
  const std::vector<Picture> f = frames_of(s, PictureOpts{});
  CHECK(f.size() >= 8);
  for (size_t i = 2; i < f.size(); i++) {
    const double lines = (f[i].times.t_last - f[i].times.t_first) * kFs / kT;
    CHECK(lines > 235 && lines < 245);  // first row to last row: 241 lines apart
    if (i > 2) CHECK(f[i].times.t_first > f[i - 1].times.t_last);
  }
  int frames = 0, timed = 0;
  FrontEnd fe(kFs, 0, [&](const Frame &fr) {
    frames++;
    timed += fr.times.t_first != 0 || fr.times.t_last != 0;
  });
  fe.decode(s.d, {});
  CHECK(frames >= 8 && timed == 0);
}

// ---------------------------------------------------------------------------------------- the picture window

// A camera sends more than the standard's active picture. On a lit NTSC recording its picture ran 8.85-62.3 us after
// the hsync, on lines 19-258 or 20-259 (by field) after the line of the field's first broad pulse (video_std.h).
// All of that is in the frame, with blanking either side: each field's 240 lines, and each line its whole width.
static void the_window_keeps_the_whole_picture() {
  constexpr float kWhite = 4.f;  // 0.8 of black to white
  constexpr int kLit = 140, kDark = 40;
  const Signal s = video(0.3, on_the_grid, [](Signal &s, int64_t line, double start) {
    s.put(start + 9.4 * kUs, start + 62.0 * kUs, kBlank);
    // the line's number after the line of its field's first broad pulse (the field's half line 6)
    const int64_t field = 2 * line / kHalfLinesPerField, broad = (field * kHalfLinesPerField + 6) / 2;
    const int64_t top = field % 2 ? 20 : 19, n = line - broad;
    if (n >= top && n < top + 240) s.put(start + 8.85 * kUs, start + 62.3 * kUs, kWhite);
  });
  const std::vector<Picture> f = frames_of(s, PictureOpts{});
  CHECK(f.size() >= 12);
  // a field's row (each is two lines of the frame) at x: its red
  const auto px = [](const Picture &p, int row, int x) { return p.px[(static_cast<size_t>(2 * row) * 720 + x) * 4]; };
  int tops[2] = {}, left = 720, right = -1;
  bool ok = f.size() >= 12;
  for (size_t i = 4; i < f.size(); i++) {
    int first = -1, last = -1, lit = 0;
    for (int r = 0; r < kNtsc.window.lines; r++) {
      if (px(f[i], r, 360) <= kLit) continue;
      lit++;
      if (first < 0) first = r;
      last = r;
      // across: one lit run, with dark columns at both ends
      int x0 = 0, x1 = 719;
      while (x0 < 720 && px(f[i], r, x0) <= kLit) x0++;
      while (x1 > x0 && px(f[i], r, x1) <= kLit) x1--;
      for (int x = x0; x <= x1; x++) ok &= px(f[i], r, x) > kLit;
      ok &= px(f[i], r, 0) < kDark && px(f[i], r, 719) < kDark;
      left = std::min(left, x0);
      right = std::max(right, x1);
    }
    ok &= lit == 240 && last - first == 239 && px(f[i], 0, 360) < kDark;
    if (first == 1 || first == 2) tops[first - 1]++;
    else ok = false;
  }
  ok &= tops[0] > 0 && tops[1] > 0;  // both fields: the one with its picture a line lower reaches the last row
  CHECK(ok);
  if (shown(ok))
    std::fprintf(stderr, "  %zu frames: picture from row 1 in %d, from row 2 in %d; lit columns %d..%d\n", f.size(), tops[0],
                 tops[1], left, right);
}

// ---------------------------------------------------------------------------------------- level jumps

// The whole signal, sync and picture alike, moved by by(seconds) MHz. A transmitter whose video input is AC-coupled
// does that when the picture's brightness changes: seen from a camera pointed at a light flashing at 7 Hz, which
// moved the sync by 1.3 times its depth with every flash (a Pixel 8 Pro's log, 2026-11-25).
static Signal moved(Signal s, const std::function<double(double)> &by) {
  for (size_t i = 0; i < s.d.size(); i++) s.d[i] += static_cast<float>(by(static_cast<double>(i) / kFs));
  return s;
}

// by() for a light flashing at 7 Hz: the signal down by mhz while it is lit (the second half of each flash), and
// each move taking tau seconds (an RC coupling's exponential; 0: at once).
static std::function<double(double)> flashing(double mhz, double tau) {
  return [=](double t) {
    const double ph = t * 7 - std::floor(t * 7);  // 0..1 through a flash
    if (t * 7 < 0.5) return 0.0;                  // not lit before the first flash
    const bool lit = ph >= 0.5;
    const double since = (lit ? ph - 0.5 : ph) / 7, to = lit ? -mhz : 0, from = lit ? 0 : -mhz;
    return tau > 0 ? to + (from - to) * std::exp(-since / tau) : to;
  };
}

static constexpr int kJumpsASecond = 13;  // at 7 Hz, the first after half a flash

// The lock holds through them, whichever way the signal moves, by less or more than the sync depth, at once or
// over a few milliseconds: the line grid stays, no field is started that is none, and all but a few lines at each
// jump find their hsync. (A jump that lands on the lines of a vertical sync hides it: they have no hsync to read
// the new levels from, and are over before the lines after them have said. The flywheel begins that field.)
static void the_levels_jump_with_a_flashing_light() {
  const Signal plain = video(1.0, on_the_grid, nullptr);
  const DecoderStats steady = decode(plain);
  CHECK(steady.acquisitions == 1 && steady.losses == 0);
  for (const double depths : {0.6, 1.3, 2.0, -0.6, -1.3, -2.0})
    for (const double tau : {0.0, 0.5e-3, 2e-3, 5e-3}) {
      const DecoderStats st = decode(moved(plain, flashing(depths * (kBlank - kTip), tau)));
      const long long missed = static_cast<long long>(steady.lines_locked) - static_cast<long long>(st.lines_locked);
      const bool ok = st.acquisitions == 1 && st.losses == 0 && st.rephases == 0 && st.fields == steady.fields &&
                      missed <= kJumpsASecond * 8 &&
                      (tau > 0 || st.level_jumps == kJumpsASecond);  // (a slow move is partly followed without)
      CHECK(ok);
      if (shown(ok))
        std::fprintf(stderr, "  %+.1f depths over %.1f ms: %llu acquisitions, %llu losses, %llu re-phases, %llu fields "
                     "(steady: %llu), %lld lines without their hsync, %llu level jumps\n", depths, tau * 1e3,
                     (unsigned long long)st.acquisitions, (unsigned long long)st.losses,
                     (unsigned long long)st.rephases, (unsigned long long)st.fields,
                     (unsigned long long)steady.fields, missed, (unsigned long long)st.level_jumps);
    }
}

// Blocks of the stream lost, the decoder told how much (FrontEnd::lost): its lines and fields run on over the holes.
// Nothing re-phases, no hold begins, no picture goes missing, and soon after the last hole they are the whole signal's
// again. Every second block of 50, and single holes up to 90 ms (a decode thread that was away). Not told, the first
// of these re-phases the grid or has the hold take over.
static void the_lines_run_on_over_lost_blocks() {
  struct Loss {
    int gone, kept, times;
    bool told = true;
  };
  constexpr double kBlockS = 4096 / kFs;
  for (const Tv *tv : kBothTv) {
    const Signal s = moving_stripes(0.8, *tv);
    const Watched whole = watched(s, PictureOpts{});
    for (const Loss l : {Loss{1, 1, 25}, Loss{17, 0, 1}, Loss{220, 0, 1}, Loss{440, 0, 1}, Loss{1, 1, 25, false}}) {
      std::vector<Picture> pics;
      FrontEnd fe(kFs, 0, [&](const Frame &f) {
        if (f.finished()) pics.push_back(Picture{std::vector<uint8_t>(f.data, f.data + static_cast<size_t>(f.width) * f.height * 4), f.times});
      });
      int missing = 0;
      const int first = static_cast<int>(0.4 / kBlockS), end = first + (l.gone + l.kept) * l.times;
      for (int i = 0; static_cast<size_t>(i) * 4096 < s.d.size(); i++) {
        if (i >= first && i < end && (i - first) % (l.gone + l.kept) < l.gone) {
          missing++;
          continue;
        }
        if (missing && l.told) fe.lost(missing * kBlockS);
        missing = 0;
        const size_t at = static_cast<size_t>(i) * 4096;
        fe.decode({s.d.begin() + at, s.d.begin() + std::min(s.d.size(), at + 4096)});
      }
      const DecoderStats st = fe.stats();
      const size_t after = static_cast<size_t>(tv->fields(0.8 - end * kBlockS)) - 2;
      const bool ok = l.told ? st.rephases == 0 && st.holds == 0 && st.losses == 0 && pics.size() == whole.pics.size() &&
                                 same_pictures(pics, whole.pics, after, 2)
                           : st.rephases + st.holds > 0;
      CHECK(ok);
      if (shown(ok))
        std::fprintf(stderr, "  %s, %d x %d blocks lost%s: %llu re-phases, %llu holds, %llu losses, %zu pictures of %zu, the last %zu %s\n",
                     tv->std.name, l.times, l.gone, l.told ? "" : " (not told)", (unsigned long long)st.rephases,
                     (unsigned long long)st.holds, (unsigned long long)st.losses, pics.size(), whole.pics.size(), after,
                     same_pictures(pics, whole.pics, after, 2) ? "the same" : "not the same");
    }
  }
}

// The line a hole cuts in two is the one left out, wherever in a line the hole begins: with every line of the picture
// alike, no row of any picture changes and no levels are read off the cut.
static void a_hole_anywhere_in_a_line_leaves_no_mark() {
  // (an NTSC line is no whole number of samples: its edges are drawn up to 18 of 255 apart from line to line, PAL's
  // the same. The wrong line left out: 54 and more)
  constexpr int kWithin = 24;
  for (const Tv *tv : kBothTv) {
    const double T = tv->line_us * kUs;
    const Signal s = video(0.3, on_the_grid, edge_line, *tv);
    const Watched whole = watched(s, PictureOpts{});
    for (int place = 0; place < 16; place++) {
      std::vector<Picture> pics;
      FrontEnd fe(kFs, 0, [&](const Frame &f) {
        if (f.finished()) pics.push_back(Picture{std::vector<uint8_t>(f.data, f.data + static_cast<size_t>(f.width) * f.height * 4), f.times});
      });
      // (100 lines into a field, 3.7 lines long)
      const size_t from = std::llround((10 * tv->per_field / 2 + 100 + place / 16.0) * T), to = from + std::llround(3.7 * T);
      const auto feed_part = [&](size_t a, size_t b) {
        for (; a < b; a += 4096) fe.decode({s.d.begin() + a, s.d.begin() + std::min(b, a + 4096)});
      };
      feed_part(0, from);
      fe.lost(static_cast<double>(to - from) / kFs);
      feed_part(to, s.d.size());
      const DecoderStats st = fe.stats();
      const bool ok = same_pictures(pics, whole.pics, 0, kWithin) && st.level_jumps == whole.st.level_jumps && st.rephases == 0;
      CHECK(ok);
      if (shown(ok))
        std::fprintf(stderr, "  %s, a hole from %d/16 of a line: %zu pictures of %zu, %s, %llu level jumps\n", tv->std.name, place,
                     pics.size(), whole.pics.size(), same_pictures(pics, whole.pics, 0, kWithin) ? "the same" : "not the same",
                     (unsigned long long)st.level_jumps);
    }
  }
}

// And the picture keeps its brightness: its grey is drawn against the levels as they are after the jump, the lines
// that showed the jump against their own.
static void the_picture_keeps_its_grey_through_a_jump() {
  const Signal plain = video(1.0, on_the_grid, nullptr);
  const auto mid = [](const Picture &p, int row) { return p.px.data() + (static_cast<size_t>(row) * 720 + 360) * 4; };
  const std::vector<Picture> steady = frames_of(plain, PictureOpts{});
  CHECK(steady.size() >= 50);
  if (steady.size() < 50) return;
  const uint8_t grey[3] = {mid(steady[20], 240)[0], mid(steady[20], 240)[1], mid(steady[20], 240)[2]};
  const auto off_rows = [&](const std::vector<Picture> &f) {
    int off = 0;
    for (size_t i = 4; i < f.size(); i++)
      for (int row = 16; row < 464; row++)
        for (int c = 0; c < 3; c++)
          if (std::abs(mid(f[i], row)[c] - grey[c]) > 6) { off++; break; }
    return off;
  };
  CHECK(off_rows(steady) == 0);
  for (const double depths : {1.3, -1.3}) {
    const std::vector<Picture> f = frames_of(moved(plain, flashing(depths * (kBlank - kTip), 0)), PictureOpts{});
    const int off = off_rows(f);
    // the line the jump is in is off from there on; a field's line is two of the frame's, and smooth lines spread
    // it over one more either side
    const bool ok = f.size() == steady.size() && off <= kJumpsASecond * 4;
    CHECK(ok);
    if (shown(ok))
      std::fprintf(stderr, "  %+.1f depths: %zu frames (steady: %zu), %d rows off their grey\n", depths, f.size(),
                          steady.size(), off);
  }
}

// The same AC coupling under a bright sky over dark ground: the levels slide down through the upper part of every
// field and up again through the lower, by most of a sync depth (one camera: 0.85 depths, a hundredth of the
// depth a line). Followed line by line there is nothing to jump to: the lock holds, no jump is counted, and the
// picture keeps its grey all the way down. Without the following (follow_levels off) the kept levels are a
// quarter of the depth behind before anything is done about it, and rows are off their grey by the hundred.
static std::function<double(double)> sliding(double mhz) {
  return [=](double t) {
    const double ph = t * 59.94 - std::floor(t * 59.94);  // 0..1 through a field
    return -mhz * (ph < 0.45 ? ph / 0.45 : (1 - ph) / 0.55);
  };
}
static void the_levels_slide_down_every_field() {
  const Signal plain = video(1.0, on_the_grid, nullptr);
  const Watched base = watched(plain, PictureOpts{});
  const DecoderStats &steady = base.st;
  const std::vector<Picture> &still = base.pics;
  const auto mid = [](const Picture &p, int row) { return p.px.data() + (static_cast<size_t>(row) * 720 + 360) * 4; };
  CHECK(still.size() >= 50);
  if (still.size() < 50) return;
  const uint8_t grey[3] = {mid(still[20], 240)[0], mid(still[20], 240)[1], mid(still[20], 240)[2]};
  const auto off_rows = [&](const std::vector<Picture> &f) {
    int off = 0;
    for (size_t i = 4; i < f.size(); i++)
      for (int row = 16; row < 464; row++)
        for (int c = 0; c < 3; c++)
          if (std::abs(mid(f[i], row)[c] - grey[c]) > 8) { off++; break; }
    return off;
  };
  for (const double depths : {0.5, 0.85, 1.2}) {
    const Signal s = moved(plain, sliding(depths * (kBlank - kTip)));
    const Watched w = watched(s, PictureOpts{});
    const DecoderStats &st = w.st;
    const std::vector<Picture> &f = w.pics, bare = frames_of(s, PictureOpts{}, nullptr, kNoLevels);
    const int off = off_rows(f), off_bare = off_rows(bare);
    const long long missed = static_cast<long long>(steady.lines_locked) - static_cast<long long>(st.lines_locked);
    const bool ok = st.acquisitions == 1 && st.losses == 0 && st.rephases == 0 && st.fields == steady.fields &&
                    st.level_jumps <= 1 && missed <= 64 && f.size() == still.size() && off == 0 &&
                    (depths < 0.8 || off_bare > 2000 || bare.size() + 10 < still.size());
    CHECK(ok);
    if (shown(ok))
      std::fprintf(stderr, "  %.2f depths down and up a field: %llu losses, %llu re-phases, %llu fields (steady: %llu), "
                   "%lld lines without their hsync, %llu level jumps, %zu pictures (steady: %zu), %d rows off their "
                   "grey (without the following: %d, in %zu pictures)\n", depths, (unsigned long long)st.losses,
                   (unsigned long long)st.rephases, (unsigned long long)st.fields, (unsigned long long)steady.fields,
                   missed, (unsigned long long)st.level_jumps, f.size(), still.size(), off, off_bare, bare.size());
  }
}

// ---------------------------------------------------------------------------------------- the vertical flywheel

// The rhythm by itself (field_rhythm.h), on line numbers alone: where a field begins for the starts found, or for
// none found. NTSC: an odd field (kind 0) of 262 lines, then an even one (kind 1) of 263.
static void the_rhythm_on_line_numbers() {
  using Start = std::optional<FieldStart>;
  const int64_t lines = 262;
  const FieldStart none{-1, 0}, odd{0, 100}, even{1, 362}, next_odd{0, 625};
  {
    FieldRhythm r;
    CHECK(r.overdue(none, 5000) == std::nullopt);  // no rhythm before the first start
    // the standard's rhythm is taken as read from the first start found
    CHECK(r.found(none, odd, lines) == Start(odd));
    CHECK(r.overdue(odd, even.line + 1) == std::nullopt);  // a start may yet be found a line late
    CHECK(r.overdue(odd, even.line + 2) == Start(even));   // none two lines on: the field begins where it was due
    CHECK(r.found(odd, even, lines) == Start(even));
    // a start a line or two off, or on its line as the other kind, is put where it was due
    CHECK(r.found(even, FieldStart{0, 626}, lines) == Start(next_odd));
    CHECK(r.found(even, FieldStart{0, 627}, lines) == Start(next_odd));
    CHECK(r.found(even, FieldStart{1, 625}, lines) == Start(next_odd));
    CHECK(r.found(even, FieldStart{0, 624}, lines) == Start(next_odd));
    CHECK(r.found(even, next_odd, lines) == Start(next_odd));
    // far off: passed over. The third in a row is where the field begins, and the standard's rhythm is forgotten
    CHECK(r.found(even, FieldStart{0, 500}, lines) == std::nullopt);
    CHECK(r.found(even, FieldStart{0, 501}, lines) == std::nullopt);
    CHECK(r.found(even, FieldStart{0, 502}, lines) == Start(FieldStart{0, 502}));
    CHECK(r.overdue(FieldStart{0, 502}, 5000) == std::nullopt);
    // the source's own is learnt once it is seen twice running: here fields that are all alike, 262 lines each,
    // the first of them found three fields on
    CHECK(r.found(FieldStart{0, 502}, FieldStart{0, 1288}, lines) == Start(FieldStart{0, 1288}));
    CHECK(r.overdue(FieldStart{0, 1288}, 5000) == std::nullopt);
    CHECK(r.found(FieldStart{0, 1288}, FieldStart{0, 1550}, lines) == Start(FieldStart{0, 1550}));
    CHECK(r.overdue(FieldStart{0, 1550}, 1812 + 2) == Start(FieldStart{0, 1812}));
    // ... and the standard's again when it leads from one start found to the next
    r.forget();
    CHECK(r.found(FieldStart{0, 1550}, FieldStart{1, 1812}, lines) == Start(FieldStart{1, 1812}));
    CHECK(r.overdue(FieldStart{1, 1812}, 2075 + 2) == Start(FieldStart{0, 2075}));
  }
  {
    // a jump in the stream loses the count of lines: nothing is due, and the next start found is taken as it is
    FieldRhythm r;
    CHECK(r.found(none, odd, lines) == Start(odd));
    r.forget();
    CHECK(r.overdue(odd, 5000) == std::nullopt);
    CHECK(r.found(odd, FieldStart{1, 437}, lines) == Start(FieldStart{1, 437}));
    CHECK(r.overdue(FieldStart{1, 437}, 700 + 2) == Start(FieldStart{0, 700}));
  }
  {
    // ... and in a faint signal, whose next vertical sync may be many fields off, the fields go on as they were
    // until one shows: that one is taken as it is, and the rhythm runs on from it
    FieldRhythm r;
    CHECK(r.found(none, odd, lines) == Start(odd));
    r.doubt();
    CHECK(r.overdue(odd, even.line + 2) == Start(even));
    CHECK(r.seen(even, FieldStart{0, 600}, lines, FieldRhythm::Signal::held) == Start(FieldStart{0, 600}));
    CHECK(r.overdue(FieldStart{0, 600}, 862 + 2) == Start(FieldStart{1, 862}));
    CHECK(r.seen(FieldStart{0, 600}, FieldStart{1, 880}, lines, FieldRhythm::Signal::held) == std::nullopt);  // (no longer)
  }
  {
    // Vertical syncs seen off the rhythm (FieldRhythm::seen), 15 lines early here and ten fields apart: in a faint
    // signal, which shows few of them, the second is where the fields begin; in any other it takes three, and
    // each within eight fields of the one before.
    for (const FieldRhythm::Signal signal : {FieldRhythm::Signal::held, FieldRhythm::Signal::faint, FieldRhythm::Signal::steady}) {
      const bool faint = signal != FieldRhythm::Signal::steady;
      FieldRhythm r;
      CHECK(r.found(none, odd, lines) == Start(odd));
      CHECK(r.seen(even, FieldStart{0, 610}, lines, signal) == std::nullopt);
      const Start second = r.seen(FieldStart{1, 2987}, FieldStart{0, 3235}, lines, signal);
      CHECK(second == (faint ? Start(FieldStart{0, 3235}) : std::nullopt));
    }
  }
}

// A wrong rhythm learnt in a fade is dropped once the source shows the standard's. Every rhythm that can be learnt (a
// step within 3 lines of the standard's, to either kind of field), from every place in the fields it can be taken up at;
// then a good PAL signal, its field starts found both ways, as the decoder asks for them (close_line). Fields then begin
// where the source's do and nowhere else. (Before, 28 of these 9408 never came right: four fields drawn for
// three, a fault seen on the Quest, or every other field some lines off its place.)
static void a_wrong_rhythm_is_unlearnt() {
  constexpr int64_t kField = 312, kFrame = 2 * kField + 1, kSettled = 20 * kFrame, kEnd = 24 * kFrame;
  int tried = 0, wrong = 0;
  for (int64_t len0 = kField - 3; len0 <= kField + 3; len0++)
    for (int64_t len1 = kField - 3; len1 <= kField + 3; len1++)
      for (int next = 0; next < 4; next++)
        for (int64_t phase = 1; phase < kFrame; phase += 13) {
          FieldRhythm r;
          FieldStart hand{-1, 0};
          const auto at = [&](int kind, int64_t line) {
            if (const auto f = r.found(hand, FieldStart{kind, line}, kField)) hand = *f;
          };
          // the standard's is given up for three starts far off it, and then each step is seen twice
          int64_t n = -20000;
          at(0, n);
          for (int i = 0; i < 3; i++) at(0, n += 100);
          const int64_t len[2] = {len0, len1};
          const int to[2] = {next & 1, next >> 1};
          for (int i = 0; i < 6; i++) at(to[hand.kind], hand.line + len[hand.kind]);
          hand.line = 0;  // (taken up at line 0; the source's fields begin at `phase`)
          const auto source = [&](int64_t line) -> std::optional<FieldStart> {
            const int64_t q = ((line - phase) % kFrame + kFrame) % kFrame;
            if (q != 0 && q != kField) return std::nullopt;
            return FieldStart{q == 0 ? 0 : 1, line};
          };
          bool ok = true;
          for (int64_t line = 1; line < kEnd; line++) {
            const auto begin = [&](const std::optional<FieldStart> &f) {
              if (!f) return;
              hand = *f;
              if (line >= kSettled) ok &= source(f->line) == f;
            };
            if (const auto s = source(line - 3)) begin(r.seen(hand, *s, kField, FieldRhythm::Signal::steady));
            const auto run = source(line - 1);  // (a run is looked at with the line after it: pending_start)
            if (run) begin(r.found(hand, *run, kField));
            if (!source(line)) begin(r.overdue(hand, line));
          }
          tried++, wrong += !ok;
        }
  CHECK(wrong == 0);
  if (shown(wrong == 0)) std::fprintf(stderr, "  %d of %d wrong rhythms stay\n", wrong, tried);
}

// The signal with the vertical sync of some fields damaged: of its 6 half lines of broad pulses, the first
// gone(field) are blanked. 6: the field has no vertical sync; 2 or 3: it shows a line late; 1: it shows as the
// other kind of field's.
static Signal without_vertical_sync(Signal s, const std::function<int(int64_t)> &gone,
                                    int per_field = kHalfLinesPerField) {
  const int64_t fields = static_cast<int64_t>(static_cast<double>(s.d.size()) / (kT / 2)) / per_field + 1;
  for (int64_t f = 0; f < fields; f++) {
    const double t = static_cast<double>(f * per_field + 6) * (kT / 2);
    s.put(t, t + gone(f) * (kT / 2), kBlank);
  }
  return s;
}

// Two fields of three without their vertical sync: every picture comes out, and the same as with it. Interlaced
// fields, the rhythm taken as read; and fields that are all alike, a rhythm the source has to show first (its first
// few fields are begun where the standard's would be, then its own is learnt: after that its pictures are the ones
// a decoder without the flywheel draws). Without the flywheel the fields with no vertical sync are not drawn.
static void fields_coast_through_a_missing_vertical_sync() {
  for (const int per_field : {525, 524}) {
    const Signal s = moving_stripes(1.0, kNtscTv.fields_of(per_field));
    const int from = per_field == 525 ? 8 : 20;  // once the rhythm is had
    const auto two_of_three = [](int64_t f0) { return [f0](int64_t f) { return f >= f0 && f % 3 != 0 ? 6 : 0; }; };
    const Signal hit = without_vertical_sync(s, two_of_three(from), per_field);
    const std::vector<Picture> whole = frames_of(s, PictureOpts{});
    const Watched coasted = watched(hit, PictureOpts{}, nullptr, DecoderOpts{}, kLateCoasted);
    // ... and gone from the very start: the rhythm is had from the fields that are found, a few fields apart
    const DecoderStats sparse = decode(without_vertical_sync(s, two_of_three(0), per_field));
    const bool sparse_ok = sparse.frames + 30 >= whole.size() && sparse.losses == 0;
    CHECK(sparse_ok);
    if (shown(sparse_ok))
      std::fprintf(stderr, "  %d half lines a field, two vertical syncs in three gone from the start: %llu pictures of "
                   "%zu (%llu coasted)\n", per_field, (unsigned long long)sparse.frames, whole.size(),
                   (unsigned long long)sparse.fields_coasted);
    const DecoderStats &st = coasted.st;
    const DecoderStats bare = decode(hit, kNoFlywheel);
    const bool learnt = same_pictures(whole, frames_of(s, PictureOpts{}, nullptr, kNoFlywheel), 40);
    const bool ok = whole.size() >= 50 && same_pictures(whole, coasted.pics) && learnt && st.fields_coasted >= 20 &&
                    st.acquisitions == 1 && st.losses == 0 && bare.frames + 20 <= whole.size() &&
                    bare.fields_coasted == 0;
    CHECK(ok);
    if (shown(ok))
      std::fprintf(stderr, "  %d half lines a field: %zu pictures (the last 40 as without the flywheel: %d), %zu with "
                   "two vertical syncs in three gone (%llu coasted), %llu without the flywheel\n", per_field,
                   whole.size(), learnt, coasted.pics.size(), (unsigned long long)st.fields_coasted,
                   (unsigned long long)bare.frames);
  }
}

// The vertical sync damaged at its start, so that it is found a line late, or as the other kind of field's: the
// field begins where it is due all the same, as the kind it is, and the pictures are the same. Without the
// flywheel they are not: the field is drawn a line off, or into the other field's lines.
static void a_field_start_found_off_is_put_right() {
  const Signal s = moving_stripes(1.0);
  const std::vector<Picture> whole = frames_of(s, PictureOpts{});
  for (const int gone : {1, 2, 3}) {
    const Signal hit = without_vertical_sync(s, [gone](int64_t f) { return f >= 8 && f % 3 != 0 ? gone : 0; });
    const Watched w = watched(hit, PictureOpts{}, nullptr, DecoderOpts{}, kLateCoasted);
    const DecoderStats &st = w.st;
    const bool same = same_pictures(whole, w.pics);
    const bool bare = same_pictures(whole, frames_of(hit, PictureOpts{}, nullptr, kNoFlywheel, kLateCoasted));
    const bool ok = same && !bare && st.starts_put_right + st.fields_coasted >= 15 && st.losses == 0;
    CHECK(ok);
    if (shown(ok))
      std::fprintf(stderr, "  %d half lines of the vertical sync gone: pictures the same %d (without the flywheel %d), "
                   "%llu starts put right, %llu fields coasted\n", gone, same, bare,
                   (unsigned long long)st.starts_put_right, (unsigned long long)st.fields_coasted);
  }
}

// The source's fields move: 125 lines of it are cut out (a whole number of samples, so the line grid is unbroken).
// The field starts found are then all elsewhere than the rhythm says. Three of them in a row and they are
// believed: the pictures after that are the source's.
static void a_new_rhythm_is_believed() {
  const Signal s = moving_stripes(1.0);
  const size_t at = static_cast<size_t>(std::llround(40 * 125 * kT)), cut = static_cast<size_t>(std::llround(125 * kT));
  Signal moved_on;
  moved_on.d.assign(s.d.begin(), s.d.begin() + at);
  moved_on.d.insert(moved_on.d.end(), s.d.begin() + at + cut, s.d.end());
  const std::vector<Picture> whole = frames_of(s, PictureOpts{});
  const Watched w = watched(moved_on, PictureOpts{}, nullptr, DecoderOpts{}, kLateCoasted);
  const std::vector<Picture> &after = w.pics;
  const DecoderStats &st = w.st;
  const bool same = same_pictures(whole, after, 30, 3), ok = same && after.size() + 6 >= whole.size() && st.losses == 0;
  CHECK(ok);
  if (shown(ok))
    std::fprintf(stderr, "  125 lines cut out: %zu pictures (whole: %zu), the last 30 the same %d, %llu coasted\n",
                 after.size(), whole.size(), same, (unsigned long long)st.fields_coasted);
}

// The two together and each by itself, on the light flashing at 7 Hz: following the levels keeps the lock, and the
// flywheel begins the field whose vertical sync a jump landed on. The flywheel alone does not help there: with
// the lock gone at every flash there is no rhythm left to go by.
static void levels_and_flywheel_together_and_apart() {
  const Signal plain = video(1.0, on_the_grid, nullptr);
  const DecoderStats steady = decode(plain);
  for (const double depths : {1.3, -1.3, -2.0}) {
    const Signal s = moved(plain, flashing(depths * (kBlank - kTip), 0.5e-3));
    const DecoderStats both = decode(s), levels = decode(s, kNoFlywheel),
                       fly = decode(s, kNoLevels), neither = decode(s, kNeither);
    const bool ok = both.losses == 0 && both.fields == steady.fields && levels.losses == 0 &&
                    levels.fields + 1 >= steady.fields && fly.losses >= 5 && neither.losses >= 5 &&
                    fly.frames + 20 < both.frames;
    CHECK(ok);
    if (shown(ok))
      std::fprintf(stderr, "  %+.1f depths: fields / losses with both %llu / %llu, levels alone %llu / %llu, flywheel "
                   "alone %llu / %llu, neither %llu / %llu (steady: %llu)\n", depths,
                   (unsigned long long)both.fields, (unsigned long long)both.losses,
                   (unsigned long long)levels.fields, (unsigned long long)levels.losses,
                   (unsigned long long)fly.fields, (unsigned long long)fly.losses,
                   (unsigned long long)neither.fields, (unsigned long long)neither.losses,
                   (unsigned long long)steady.fields);
  }
}

// Smooth lines: a pixel made up between two field rows stays between the pixels straight above and below it, colour
// by colour, whichever of its five directions the search took. In fine texture and in noise it takes chance ones,
// which would bring values in from across an edge. A clean diagonal edge is still drawn along the diagonal.
static void smooth_lines_stay_between_their_neighbours() {
  const int W = 64, A = 16;
  const size_t rowb = static_cast<size_t>(W) * 4;
  Deinterlacer deint;
  std::vector<uint8_t> field(rowb * A), frame(rowb * 2 * A);
  const auto line = [&](int y) { return frame.data() + y * rowb; };
  // The frame smooth lines makes of the field; true when the field's own rows are in it as they are
  const auto smooth = [&](bool upper) {
    deint.smooth(field.data(), upper, W, A, frame.data(), 0, 2 * A);
    bool kept = true;
    for (int y = upper ? 0 : 1; y < 2 * A; y += 2)
      kept &= std::equal(line(y), line(y) + rowb, field.data() + (y >> 1) * rowb);
    return kept;
  };
  // The bytes of the lines made up that are outside the frame lines above and below them (the field's rows; at the
  // frame's edge, the one there is)
  const auto outside = [&](bool upper) {
    int n = 0;
    for (int y = upper ? 1 : 0; y < 2 * A; y += 2) {
      const uint8_t *above = line(y > 0 ? y - 1 : y + 1), *below = line(y < 2 * A - 1 ? y + 1 : y - 1);
      for (size_t i = 0; i < rowb; i++)
        n += line(y)[i] < std::min(above[i], below[i]) || line(y)[i] > std::max(above[i], below[i]);
    }
    return n;
  };
  Noise nz{0x9e3779b97f4a7c15ull};
  for (auto &v : field) v = static_cast<uint8_t>(nz.uniform() * 256);  // texture as fine as it gets
  for (const bool upper : {true, false}) {
    CHECK(smooth(upper));
    CHECK(outside(upper) == 0);  // (the search takes chance directions here: without the clamp, ~1400 bytes are)
  }
  // A clean diagonal edge, dark to bright, 2 pixels further left at each field row. Each line made up between two
  // rows has it halfway between theirs, at full contrast: a diagonal, where doubled lines would make a staircase.
  for (int r = 0; r < A; r++)
    for (int x = 0; x < W; x++)
      for (int c = 0; c < 4; c++) field[r * rowb + x * 4 + c] = x + 2 * r < 48 ? 30 : 220;
  const auto edge = [&](int y) {  // a frame line's first bright pixel
    int x = 0;
    while (x < W && line(y)[x * 4] == 30) x++;
    return x;
  };
  for (const bool upper : {true, false}) {
    CHECK(smooth(upper));
    bool diagonal = true;
    for (int y = upper ? 1 : 2; y < 2 * A - 1; y += 2) {  // the lines made up with a row above and below
      const int e = (edge(y - 1) + edge(y + 1)) / 2;
      for (int x = 0; x < W; x++)
        for (int c = 0; c < 4; c++) diagonal &= line(y)[x * 4 + c] == (x < e ? 30 : 220);
    }
    CHECK(diagonal);
  }
}

// ---------------------------------------------------------------------------------------- the comb filter

constexpr PictureOpts kComb{.comb = true}, kNotch{.comb = false};

// Stripes as fine as the subcarrier, the same on every line, are brightness: colour is the other way round on the
// next line (PAL: on the next but one). The notch chain cannot tell (it takes them out of the brightness and draws
// them as colour); the comb filter, with the lines above and below to go by (PAL: two above and two below), keeps
// them as the grey stripes they are. (The decoder finds which standard it is by itself.)
static void stripes_at_the_subcarrier_stay_brightness() {
  for (const Tv *tv : kBothTv) {
    const Signal s = colour_video(*tv, 0.2, [&](double us) {
      return Yuv{1.5 + (us > 20 && us < 50 ? 0.8 * std::sin(2 * M_PI * tv->sub_hz * 1e-6 * us) : 0.0), 0, 0};
    });
    const Watched comb = watched(s, kComb), notch = watched(s, kNotch);
    CHECK(std::string_view(comb.st.std_name) == tv->std.name && comb.st.acquisitions == 1 && comb.st.losses == 0);
    CHECK(comb.st.colour && notch.st.colour);
    CHECK(comb.pics.size() >= tv->fields(0.2 - kLockS) && comb.pics.size() == notch.pics.size());
    if (comb.pics.empty() || notch.pics.empty()) continue;
    const Stretch c = stretch(comb.pics.back(), 24, 46, tv->std), n = stretch(notch.pics.back(), 24, 46, tv->std);
    // (0.8 MHz each way is 41 of 255 levels: a ripple of 29 when all of it is drawn)
    const bool ok = c.ripple > 24 && c.tint < 3 && n.ripple < 6 && n.tint > 20;
    CHECK(ok);
    if (shown(ok))
      std::fprintf(stderr, "  %s, stripes at the subcarrier: with the comb filter ripple %.1f, from grey %.1f; with the "
                   "notch chain %.1f, %.1f\n", tv->std.name, c.ripple, c.tint, n.ripple, n.tint);
  }
}

// ... 0.4 s of them, and what a decoder makes of that with the comb filter and with the notch chain (made once for
// each standard)
struct Bars {
  Signal s;
  Watched comb, notch;
};
static const Bars &bars(const Tv &tv) {
  static std::map<const Tv *, Bars> made;
  auto at = made.find(&tv);
  if (at == made.end()) {
    Signal s = bar_video(tv, 0.4);
    Watched comb = watched(s, kComb), notch = watched(s, kNotch);
    at = made.emplace(&tv, Bars{std::move(s), std::move(comb), std::move(notch)}).first;
  }
  return at->second;
}
// Flat colours come out at the colours that were sent, flat, with the comb filter and without: the comb is another
// way to the same picture, not another picture.
static void flat_colours_come_out_as_sent() {
  for (const Tv *tv : kBothTv)
    for (const bool on : {true, false}) {
      const Watched &w = on ? bars(*tv).comb : bars(*tv).notch;
      CHECK(w.st.colour && w.st.losses == 0);
      if (w.pics.empty()) continue;
      for (int bar = 0; bar < 5; bar++) {
        const BarDrawn d = bar_drawn(w.pics.back(), *tv, bar);
        const bool ok = d.off < 2 && d.m.ripple < 2;
        CHECK(ok);
        if (shown(ok))
          std::fprintf(stderr, "  %s bar %d, comb filter %s: drawn %.0f %.0f %.0f (ripple %.1f), sent %.0f %.0f %.0f: "
                       "off by %.1f\n", tv->std.name, bar, on ? "on" : "off", d.m.r, d.m.g, d.m.b, d.m.ripple, d.r, d.g,
                       d.b, d.off);
      }
    }
}

// Behind the front end's channel filter a weak signal's burst comes out smaller, and its colours with it. The filter
// is 6 sync depths wide round the middle of the signal's swing, and of PAL's subcarrier on the burst it cuts most of
// the side below blanking: at 8 MHz (a sync 1.31 MHz deep, as shallow as a PAL transmitter's comes) a third of the
// burst is left. The colour killer still takes that for a burst (more than 0.08 of the sync depth; a whole one is a
// quarter), and the comb filter keeps the colour on as the notch chain does, at the colours sent. (The comb filter's
// way to the burst has the resampler onto the pixel grid in it, whose edge is not far above PAL's subcarrier: it
// keeps 0.92 of the burst, and of the picture's colour as much. The killer goes by the burst's size in the signal,
// which the separator gives back: LineSeparator::burst_of.)
static void a_third_of_the_burst_keeps_the_colour() {
  for (const Tv *tv : kBothTv) {
    const Signal s = bar_video(*tv, 0.3, 1.0 / 3);
    for (const bool on : {true, false}) {
      const Watched w = watched(s, on ? kComb : kNotch);
      CHECK(w.st.acquisitions == 1 && w.st.losses == 0 && !w.pics.empty());
      if (w.pics.empty()) continue;
      double off = 0;
      for (int bar = 0; bar < 5; bar++) off = std::max(off, bar_drawn(w.pics.back(), *tv, bar).off);
      const bool ok = w.st.colour && off < 2;
      CHECK(ok);
      if (shown(ok))
        std::fprintf(stderr, "  %s, a third of the burst, comb filter %s: colour %s, the bars at most %.1f off the "
                     "colours sent\n", tv->std.name, on ? "on" : "off", w.st.colour ? "on" : "off", off);
    }
  }
}

// (fpvDROID's the_comb_comes_and_goes_while_decoding is not here: kepyur's decoder takes the comb filter as it is
// made, the Radio at the next watch, so that its filters can run a piece ahead of the pulse tracking.)

// With the comb filter the sync path's low-pass goes four samples a step (FourAhead): the same filter in another
// order of arithmetic. Its outputs are the section's own, a sample at a time, to 5 millionths of a MHz at the
// decoder's 20 MS/s (22 at 40 MS/s, where the section's state is larger against what it gives; the levels it is
// read against are half a MHz and more apart), with a state the section's own steps go on from; and through
// PictureFilters the sync path's low-pass is the same to the last bit however the samples are cut into pieces where
// a four ends, and as near as that cut anywhere. (fpvDROID's; kepyur: its PictureFilters gives the low-pass alone,
// the median is video.cpp's.)
static void the_sync_path_four_samples_a_step() {
  // discriminator output as the sync path has it: a level, a pulse every so often, noise as large as both (MHz)
  std::vector<float> d(200000);
  unsigned seed = 12345;
  for (size_t i = 0; i < d.size(); i++) {
    seed = seed * 1664525u + 1013904223u;
    d[i] = (i % 1271 < 94 ? -3.3f : -1.2f) + 5.f * (static_cast<float>(seed >> 8) / 16777216.f - 0.5f);
  }
  constexpr float kNear = 2e-5f, kNearAnyRate = 1e-4f;
  for (const double fs : {10e6, 20e6, 40e6}) {
    Biquad one, four;
    one.design(1.0e6, fs);
    four = one;
    FourAhead ahead;
    ahead.design(one);
    std::vector<float> y1(d.size()), y4(d.size());
    for (size_t i = 0; i < d.size(); i++) y1[i] = one.run(d[i]);
    // (in pieces of every length from 1 to 511: the samples before a piece's first four and behind its last go
    // through the section's own steps)
    for (size_t at = 0, piece = 1; at < d.size(); at += piece, piece = piece % 511 + 1) {
      const size_t n = std::min(piece, d.size() - at);
      ahead.run(four, d.data() + at, n, y4.data() + at, at);
    }
    float worst = 0;
    for (size_t i = 0; i < d.size(); i++) worst = std::max(worst, std::fabs(y1[i] - y4[i]));
    const bool ok = worst < (fs == 20e6 ? kNear : kNearAnyRate);
    CHECK(ok);
    if (shown(ok))
      std::fprintf(stderr, "  %.0f MS/s: four samples a step, %.2g MHz from one at a time at most\n", fs / 1e6,
                   worst);
  }
  // through the filters, raw: in pieces of 512, of 300 (a four ends where each does) and of 301
  const auto sync_of = [&](size_t piece) {
    PictureFilters f(20e6, true);
    SampleRings R;
    std::vector<float> m(d.size());
    for (size_t at = 0; at < d.size(); at += piece) {
      const size_t n = std::min(piece, d.size() - at);
      f.run(R, d.data() + at, n, m.data() + at, true);
    }
    return m;
  };
  const std::vector<float> m512 = sync_of(512), m300 = sync_of(300), m301 = sync_of(301);
  CHECK(m512 == m300);
  Biquad lp;
  lp.design(1.0e6, 20e6);
  float worst = 0, worst301 = 0;
  for (size_t i = 0; i < d.size(); i++) {
    const float y = lp.run(d[i]);
    worst = std::max(worst, std::fabs(m512[i] - y));
    worst301 = std::max(worst301, std::fabs(m301[i] - y));
  }
  const bool ok = worst < kNear && worst301 < kNear;
  CHECK(ok);
  if (shown(ok))
    std::fprintf(stderr, "  the sync path with the comb filter: %.2g MHz from a sample at a time at most (pieces of "
                 "301: %.2g)\n", worst, worst301);
}

// The comb filter is how the decoder draws: on unless a test turns it off (there is no setting for it).
static void the_comb_filter_is_on_by_default() { CHECK(PictureOpts{}.comb); }

// The adapter's 10 MHz channel (FilterColour::set_chip) with its centre under the carrier: both of a colour's
// sidebands in its flat part, nothing to undo. (0.8 MHz off it is not: a sideband 4.4 MHz out is 0.81.)
static void chip_colour_flat_when_centred() {
  FilterColour f(20e6);
  f.set_std(kNtsc);
  f.set_chip(0);
  CHECK(f.on() && std::fabs(f.gain(0) - 1) < 0.01 && std::fabs(f.gain(0.2f) - 1) < 0.01 && f.gain(-0.8f) > 1.05);
}

// The carrier 2 MHz above the chip's centre: the upper sideband (5.58 MHz from the centre, past the stream's edge) at
// 0.02, the lower at 1: G = (0.02 + 1) / 2, the colour drawn 1 / G = 1.96 times.
static void chip_colour_undoes_a_cut_sideband() {
  FilterColour f(20e6);
  f.set_std(kNtsc);
  f.set_chip(-2);
  const double g = 2 / (FilterColour::chip10(2 + 3.579545) + FilterColour::chip10(2 - 3.579545));
  CHECK(std::fabs(f.gain(0) - g) < 0.02 && std::fabs(g - 1.96) < 0.02);
}

// ------------------------------------------------------------------- brightness, contrast and saturation

static void the_look_is_held_to_its_range() {
  constexpr Look none = PictureOpts{}.look();
  CHECK(none.gain == 1 && none.offset == 0 && none.colour == 1);
  constexpr Look low = PictureOpts{.brightness = -128, .contrast = -128, .saturation = -128}.look();
  CHECK(low.gain == 0 && low.offset == -0.5f && low.colour == 0);
  constexpr Look high = PictureOpts{.brightness = 100, .contrast = 100, .saturation = 100}.look();
  CHECK(high.gain == 2 && high.offset == 0.5f && high.colour == 4);
}

static PictureOpts with_comb(PictureOpts p, bool comb) {
  p.comb = comb;
  return p;
}
static void show_bar(const char *what, const Tv &tv, bool comb, const PictureOpts &p, int bar, const BarDrawn &d) {
  std::fprintf(stderr, "  %s, %s, comb filter %s, %+d %+d %+d, bar %d: drawn %.0f %.0f %.0f, wanted %.0f %.0f %.0f\n", what,
               tv.std.name, comb ? "on" : "off", p.brightness, p.contrast, p.saturation, bar, d.m.r, d.m.g, d.m.b, d.r, d.g,
               d.b);
}

// Each value does to the bars what video.h says, on both ways to a picture, and the decoder goes on as it did.
static void the_picture_is_adjusted_as_asked() {
  constexpr PictureOpts kSets[] = {{.brightness = 20}, {.brightness = -20}, {.contrast = 20}, {.contrast = -40},
                                   {.saturation = 40}, {.saturation = -100},
                                   {.brightness = 10, .contrast = -20, .saturation = 30}};
  for (const Tv *tv : kBothTv)
    for (const bool comb : {true, false})
      for (const PictureOpts &set : kSets) {
        const Watched &plain = comb ? bars(*tv).comb : bars(*tv).notch, w = watched(bars(*tv).s, with_comb(set, comb));
        CHECK(w.pics.size() == plain.pics.size() && w.st.acquisitions == plain.st.acquisitions &&
              w.st.losses == plain.st.losses);
        if (w.pics.empty()) continue;
        for (int bar = 0; bar < 5; bar++) {
          const BarDrawn d = bar_drawn(w.pics.back(), *tv, bar, set);
          const bool ok = d.off < 3 && (set.saturation > -100 || d.m.tint < 1);
          CHECK(ok);
          if (shown(ok)) show_bar("adjusted", *tv, comb, set, bar, d);
        }
      }
}

// A picture without colour: brighter and with more contrast, and no colour however much is asked for.
static void a_grey_picture_is_adjusted_too() {
  constexpr PictureOpts kSet{.brightness = 10, .contrast = 20, .saturation = 100};
  for (const Tv *tv : kBothTv)
    for (const bool comb : {true, false}) {
      const Watched w = watched(bars(*tv).s, with_comb(kSet, comb), nullptr, DecoderOpts{.colour = false});
      CHECK(!w.pics.empty() && !w.st.colour);
      if (w.pics.empty()) continue;
      const BarDrawn d = bar_drawn(w.pics.back(), *tv, 4, kSet);
      const bool ok = d.off < 3 && d.m.tint < 1;
      CHECK(ok);
      if (shown(ok)) show_bar("grey", *tv, comb, kSet, 4, d);
    }
}

// What is brighter than white (a sky, 1.2 of black to white here) is cut to white; with the contrast down it is not.
static void contrast_down_brings_back_what_was_over_white() {
  for (const Tv *tv : kBothTv) {
    const Signal s = colour_video(*tv, 0.2, [](double) { return Yuv{6.0, 0, 0}; });
    for (const bool comb : {true, false}) {
      const Watched plain = watched(s, with_comb({}, comb)), down = watched(s, with_comb({.contrast = -30}, comb));
      CHECK(!plain.pics.empty() && !down.pics.empty());
      if (plain.pics.empty() || down.pics.empty()) continue;
      const double a = stretch(plain.pics.back(), 24, 46, tv->std).g, b = stretch(down.pics.back(), 24, 46, tv->std).g;
      const bool ok = a > 254 && std::fabs(b - 214.2) < 3;
      CHECK(ok);
      if (shown(ok))
        std::fprintf(stderr, "  %s, comb filter %s, over white: %.0f, with the contrast down %.0f\n", tv->std.name,
                     comb ? "on" : "off", a, b);
    }
  }
}

// Changed in the middle of the stream: the pictures after are the new ones, on the same lock.
static void adjusting_while_it_runs_keeps_the_lock() {
  constexpr PictureOpts kSet{.brightness = 10, .contrast = -20, .saturation = 30};
  for (const Tv *tv : kBothTv)
    for (const bool comb : {true, false}) {
      const Signal &s = bars(*tv).s;
      std::vector<Picture> pics;
      FrontEnd fe(kFs, 0, [&](const Frame &f) {
        pics.push_back({std::vector<uint8_t>(f.data, f.data + static_cast<size_t>(f.width) * f.height * 4), {}});
      }, DecoderOpts{}, with_comb({}, comb));
      feed(fe, s, [&](size_t at) { if (at > s.d.size() / 2) fe.set_picture(with_comb(kSet, comb)); });
      const DecoderStats st = fe.stats();
      CHECK(st.acquisitions == 1 && st.losses == 0 && pics.size() > 4);
      if (pics.size() <= 4) continue;
      for (int bar = 0; bar < 5; bar++) {
        const BarDrawn a = bar_drawn(pics[1], *tv, bar), b = bar_drawn(pics.back(), *tv, bar, kSet);
        const bool ok = a.off < 3 && b.off < 3;
        CHECK(ok);
        if (shown(ok)) show_bar("before", *tv, comb, {}, bar, a), show_bar("after", *tv, comb, kSet, bar, b);
      }
    }
}

int main() {
  if (std::getenv("KP_TEST_DEBUG")) set_log_debug(true);
  the_comb_filter_is_on_by_default();
  locks_on_a_clean_signal();
  a_dip_ahead_of_the_hsync();
  a_gap_in_the_hsync();
  a_step_in_the_line_timing();
  hsyncs_off_by_a_sample_leave_the_lines_straight();
  a_step_is_followed_within_a_few_lines();
  a_camera_off_the_standard_is_drawn_in_place();
  strips_add_up_to_the_frames();
  frames_say_when_their_lines_were_taken();
  the_window_keeps_the_whole_picture();
  the_levels_jump_with_a_flashing_light();
  the_lines_run_on_over_lost_blocks();
  a_hole_anywhere_in_a_line_leaves_no_mark();
  the_picture_keeps_its_grey_through_a_jump();
  the_levels_slide_down_every_field();
  the_rhythm_on_line_numbers();
  a_wrong_rhythm_is_unlearnt();
  fields_coast_through_a_missing_vertical_sync();
  a_field_start_found_off_is_put_right();
  a_new_rhythm_is_believed();
  levels_and_flywheel_together_and_apart();
  smooth_lines_stay_between_their_neighbours();
  stripes_at_the_subcarrier_stay_brightness();
  flat_colours_come_out_as_sent();
  a_third_of_the_burst_keeps_the_colour();
  the_sync_path_four_samples_a_step();
  chip_colour_flat_when_centred();
  chip_colour_undoes_a_cut_sideband();
  the_look_is_held_to_its_range();
  the_picture_is_adjusted_as_asked();
  a_grey_picture_is_adjusted_too();
  contrast_down_brings_back_what_was_over_white();
  adjusting_while_it_runs_keeps_the_lock();
  std::printf("%d checks, %d failed\n", g_checks, g_failed);
  return g_failed ? 1 : 0;
}
