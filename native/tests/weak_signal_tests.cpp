// kp_weak_signal_tests: the decoder on a weak signal made here (ctest: "weak_signal.*"): the hold and its fold, a fade,
// a weak signal from the start, nothing for a moment, a dropout, a block missing, colour in noise, the channel
// filter and the colour behind it, how noisy a clean signal's sync reads, and a signal upside down (from the start,
// and only at first). What it shares with kp_decoder_tests (decoder_tests.cpp) is in decoder_tests.h.
//
//   kp_weak_signal_tests              every case; exits 1 if any fails
//   kp_weak_signal_tests NAME...      those cases alone (--list: their names), as ctest runs them: an entry a case
#include <algorithm>
#include <array>
#include <deque>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <initializer_list>
#include <optional>
#include <random>
#include <utility>
#include <vector>

#include "cases.h"
#include "channel_filter.h"
#include "clicks.h"
#include "decoder_tests.h"
#include "filter_colour.h"
#include "fold.h"
#include "log.h"
#include "ridge.h"
#include "sync_noise.h"
#include "video.h"

// ---------------------------------------------------------------------------------------- a weak signal

// The fold by itself (fold.h), on a fold made here: blanking at 0, an hsync 4.7 us long down at -2 that begins at
// `edge` (bins, to a fraction: a bin an edge falls in has its share of both levels), picture from 9.4 us after it.
// The hsync is found by its shape, its edge to a hundredth of a bin, and its levels. In a whole line's fold too,
// where it lies across the fold's ends, and where something dark in the picture looks like a pulse as well (less
// deep than the sync is): the hsync is the line's best pulse and the lowest thing in it, and the dark bar, looked at
// by itself, is not. A fold of nothing has none. And a fold that does not wrap shows a pulse only by what lies in it:
// looked for past its ends, the hsync is found where it is; and where its edge could only be measured over a stretch
// that begins before the fold's first bin, there is none.
static void the_fold_finds_the_hsync() {
  const auto level = [](Fold &f, double from, double to, float v) {  // bins [from, to) at v, wrapping
    const int K = static_cast<int>(f.v.size());
    for (int i = static_cast<int>(std::floor(from)); i < to; i++) {
      const double share = std::min<double>(i + 1, to) - std::max<double>(i, from);
      float &bin = f.v[static_cast<size_t>(((i % K) + K) % K)];
      bin += static_cast<float>(share) * (v - bin);
    }
  };
  {
    Fold f;  // a stretch around where the hsync is due, a sample to a bin
    f.shape(static_cast<size_t>(21 * kUs), kFs, 1, false);
    const double edge = 7 * kUs + 3.3;
    level(f, edge, edge + 4.7 * kUs, kTip);
    const std::optional<FoldPulse> p = f.pulse(f.bins(2.5), f.bins(11.5));
    CHECK(p && std::fabs(p->edge - edge) < 0.01 && std::fabs(p->tip - kTip) < 0.01f && std::fabs(p->blank - kBlank) < 0.01f &&
          std::fabs(p->depth - (kBlank - kTip)) < 0.01f);
    Fold none;
    none.shape(f.v.size(), kFs, 1, false);
    CHECK(!none.pulse(none.bins(2.5), none.bins(11.5)));
    // (looked for from the fold's first bin to its last: only where all a pulse is first judged by lies in the fold)
    const std::optional<FoldPulse> all = f.pulse(0, static_cast<int>(f.v.size()) - 1);
    CHECK(all && std::fabs(all->edge - edge) < 0.01 && std::fabs(all->depth - (kBlank - kTip)) < 0.01f);
    // As a dropout's noise leaves it now and then: down near the tip's level from its first bin, with a slight
    // rise where the earliest pulse looked for has its front porch. That passes for a pulse by its shape. Its edge:
    // the fold is under half way wherever that begins to look, the area then has the edge 0.3 us into the fold,
    // and the stretch around there would begin 0.4 us before the first bin. No edge, so no pulse: not one whose
    // edge is made of what lies before the fold's sums in memory, or a read that the allocator does not allow.
    Fold low;
    low.shape(f.v.size(), kFs, 1, false);
    level(low, 0, 7 * kUs, kTip);
    level(low, 1.6 * kUs, 2.2 * kUs, kTip + 0.1f);
    CHECK(!low.pulse(low.bins(2.5), low.bins(11.5)));
  }
  {
    Fold f;  // a whole line, four samples to a bin, the hsync two bins before its end
    const int K = static_cast<int>(kT / 4);
    f.shape(static_cast<size_t>(K), kFs, 4, true);
    const double edge = K - 2.4, bar = f.bins(30);
    level(f, edge, edge + f.bins(4.7), kTip);
    level(f, edge + f.bins(9.4), edge + f.bins(62), kGrey);
    level(f, bar, bar + f.bins(5), 0.2f);  // something dark in the picture, as long as a pulse (not as deep)
    const std::optional<FoldPulse> p = f.pulse(0, K - 1), dark = f.pulse(static_cast<int>(bar) - 4, static_cast<int>(bar) + 4);
    CHECK(p && std::fabs(p->edge - edge) < 0.01 && std::fabs(p->tip - kTip) < 0.01f && p->lowest_there());
    // (the bar passes for a pulse by its shape, but lies well above the lowest thing in the line)
    CHECK(dark && std::fabs(dark->edge - bar) < 0.5 && dark->tip > p->lowest + 0.25f * dark->depth);
  }
}

// Noisy or not goes by how much of the time (sync_noise.h): one noisy moment in ten is not noise; noisy most of
// the time is, after some thirty measurements at a fiftieth each; between the two limits it stays what it was;
// and it is clean again once it has been over the upper one for four fifths of the time.
static void noisy_by_how_much_of_the_time() {
  NoisyLatch l{12, 16};
  for (int i = 0; i < 300; i++) l.update(i % 10 == 0 ? 5.f : 30.f, 0.02f);
  CHECK(!l.noisy);
  int n = 0;
  while (!l.noisy && n < 1000) l.update(5.f, 0.02f), n++;
  CHECK(l.noisy && n > 20 && n < 40);
  for (int i = 0; i < 300; i++) l.update(14.f, 0.02f);
  CHECK(l.noisy);
  n = 0;
  while (l.noisy && n < 1000) l.update(30.f, 0.02f), n++;
  CHECK(!l.noisy && n > 60 && n < 100);
}

// The channel filter goes by the sync's noise with two measures of "lately" (channel_filter.h): in within a tenth
// of a second of a noisy sync, out only when the sync has been clean for about a second. A sync that is noisy for
// 0.2 s and clean for 0.3 s, over and over (a signal at the edge), keeps the filter in all through.
static void the_channel_filter_stays_through_a_wavering_sync() {
  ChannelFilter f(kFs, kFs, 0);
  const double block = 65536 / kFs;
  auto feed = [&](float snr, double seconds) {
    for (double t = 0; t < seconds; t += block) f.steer({false, snr, kTip, kBlank, kBlank - kTip}, block);
  };
  feed(60, 0.5);
  CHECK(f.width() == 0);
  feed(15, 0.15);
  CHECK(f.width() > 0);  // in
  int out = 0;
  for (int i = 0; i < 8; i++) {
    feed(15, 0.2);
    feed(60, 0.3);
    if (f.width() == 0) out++;
  }
  CHECK(out == 0);
  feed(60, 0.5);
  CHECK(f.width() > 0);  // not yet
  feed(60, 1.0);
  CHECK(f.width() == 0);  // out, a second and a half after the sync turned clean for good
}

// A watch that began weak has no sync depth to size the filter by (the levels read too shallow): kUnknownMhz then, not
// the widest (channel_filter.h).
static void a_weak_start_gets_the_narrower_filter() {
  ChannelFilter f(kFs, kFs, 0);
  for (int i = 0; i < 100; i++) f.steer({false, 5, kTip, kTip + 0.4f, 0}, 65536 / kFs);
  CHECK(f.width() == 8);
}

// A weak signal's levels read deeper than the transmitter's sync is: with a depth from clean lines the filter goes by
// that, and a block in which that depth reads far too deep does not widen it; without one, by the levels.
static void a_clean_depth_sizes_the_filter() {
  for (const float ref : {1.15f, 0.f}) {
    ChannelFilter f(kFs, kFs, 0);
    float widest = 0;
    for (int i = 0; i < 100; i++) {
      f.steer({false, 5, kTip, kTip + 1.8f, i == 50 ? ref * 1.4f : ref}, 65536 / kFs);
      widest = std::max(widest, f.width());
    }
    CHECK(widest == (ref > 0 ? 7 : 11));
  }
}

// A faded signal through a decoder with the switches o, once (whole: the clean signal's pictures). What came out, how
// many of its pictures begin where the clean signal's do, whether the last 8 are the clean signal's to a rounding, and
// whether the signal was kept all through: the lock never lost, one acquisition, no re-phase, every picture out and
// each in its place, the last 8 the clean signal's.
struct Kept {
  Watched w;
  size_t placed = 0;
  bool same = false, ok = false;
};
static Kept kept_through(const std::vector<Picture> &whole, const Signal &f, const DecoderOpts &o = DecoderOpts{}) {
  Kept k{watched(f, PictureOpts{}, nullptr, o, 18)};
  const DecoderStats &st = k.w.st;
  k.placed = in_place(whole, k.w.pics);
  k.same = same_pictures(whole, k.w.pics, 8, 3);
  k.ok = st.losses == 0 && st.acquisitions == 1 && st.rephases == 0 && k.w.pics.size() == whole.size() &&
         k.placed == k.w.pics.size() && k.same;
  return k;
}

// 0.4 s of a signal in which a line's own hsync is a matter of chance (noise through the sync path as large as
// half the sync is deep, or as large as all of it, and the sync half as deep as it was): the lock is not lost,
// every picture comes out and begins where the signal's does, and afterwards the pictures are the clean signal's
// again, to the pixel: no line and no field was slipped. Without the hold the lock goes, and pictures with it.
static void the_grid_is_held_through_a_fade() {
  const Signal s = moving_stripes(1.0);
  const std::vector<Picture> whole = frames_of(s, PictureOpts{});
  for (const float sd : {3.f, 6.f}) {
    const Signal f = faded(s, 0.3, 0.7, 0.5f, sd);
    const Kept k = kept_through(whole, f);
    const DecoderStats &st = k.w.st;
    const DecoderStats bare = decode(f, kNoHold);
    const bool ok = k.ok && st.holds >= 1 && !st.holding && bare.losses >= 1 && bare.frames + 5 <= whole.size();
    CHECK(ok);
    if (shown(ok))
      std::fprintf(stderr, "  a fade, noise %.0f MHz: %zu pictures of %zu, %zu in place, the last 8 the same %d; %llu holds, "
                   "%llu losses, %llu re-phases, %llu coasted; without the hold %llu pictures, %llu losses\n", sd,
                   k.w.pics.size(), whole.size(), k.placed, k.same, (unsigned long long)st.holds,
                   (unsigned long long)st.losses, (unsigned long long)st.rephases,
                   (unsigned long long)st.fields_coasted, (unsigned long long)bare.frames,
                   (unsigned long long)bare.losses);
  }
}

// Such a signal from the first sample: it is acquired, the fold holds its lines, and its fields are found by what
// their half lines are (the broad pulses do not show as one run under the threshold in that noise): nearly every
// picture comes out, in its place. Without the hold next to none does.
static void a_weak_signal_from_the_start() {
  const Signal s = moving_stripes(1.0);
  const std::vector<Picture> whole = frames_of(s, PictureOpts{});
  const Signal f = faded(s, 0, 1.0, 0.5f, 6.f);
  const Kept k = kept_through(whole, f);
  const DecoderStats &st = k.w.st;
  const DecoderStats bare = decode(f, kNoHold);
  const size_t got = k.w.pics.size();
  const bool ok = st.losses == 0 && st.holding && got + 8 >= whole.size() && k.placed + 2 >= got && bare.frames * 2 < got;
  CHECK(ok);
  if (shown(ok))
    std::fprintf(stderr, "  weak from the start: %zu pictures of %zu, %zu in place; %llu acquisitions, %llu losses, %llu "
                 "holds; without the hold %llu pictures\n", got, whole.size(), k.placed,
                 (unsigned long long)st.acquisitions, (unsigned long long)st.losses, (unsigned long long)st.holds,
                 (unsigned long long)bare.frames);
}

// No signal at all, only noise, for 0.2 s: the grid runs on at the line period, pictures of noise come out in
// their places, and when the signal is back so are its pictures, to the pixel. For 0.8 s, after a lock of 0.6 s:
// the lock is given up after as long as it had lasted, and found again when the signal is back.
static void nothing_for_a_moment_and_for_long() {
  const Signal s = moving_stripes(1.8);
  const std::vector<Picture> whole = frames_of(s, PictureOpts{});
  const Kept k = kept_through(whole, faded(s, 0.6, 0.8, 0.f, 6.f));
  const DecoderStats &st = k.w.st;
  const DecoderStats gone = decode(faded(s, 0.6, 1.4, 0.f, 6.f));
  CHECK(k.ok);
  CHECK(gone.losses == 1 && gone.acquisitions == 2 && !gone.acquiring && gone.lock_recent > 0.9f);
  if (shown(k.ok && gone.losses == 1))
    std::fprintf(stderr, "  nothing for 0.2 s: %zu pictures of %zu, %zu in place, the last 8 the same %d, %llu losses, %llu "
                 "re-phases; for 0.8 s: %llu losses, %llu acquisitions, lock %.2f\n", k.w.pics.size(), whole.size(),
                 k.placed, k.same, (unsigned long long)st.losses, (unsigned long long)st.rephases,
                 (unsigned long long)gone.losses, (unsigned long long)gone.acquisitions, gone.lock_recent);
}

// The signal gone altogether for a second, after 1.4 s of it, as when the transmitter is out of reach for a
// moment: the lines and the fields coast through the noise (nothing found in it moves them), the lock is kept,
// and when the signal is back so are its pictures, in their places, to the pixel. Without coasting the lock is
// given up after half a second and found again only after the signal is back: pictures are missing.
static void a_dropout_is_coasted_through() {
  const Signal s = moving_stripes(2.8);
  const std::vector<Picture> whole = frames_of(s, PictureOpts{});
  const Signal f = faded(s, 1.4, 2.4, 0.f, 6.f);
  const Kept k = kept_through(whole, f);
  const DecoderStats &st = k.w.st;
  const DecoderStats bare = decode(f, kNoCoast);
  const bool ok = k.ok && bare.losses == 1 && bare.acquisitions == 2 && bare.frames + 5 <= whole.size();
  CHECK(ok);
  if (shown(ok))
    std::fprintf(stderr, "  gone for 1 s: %zu pictures of %zu, %zu in place, the last 8 the same %d; %llu losses, %llu "
                 "re-phases, %llu coasted; without coasting %llu pictures, %llu losses, %llu acquisitions\n",
                 k.w.pics.size(), whole.size(), k.placed, k.same, (unsigned long long)st.losses,
                 (unsigned long long)st.rephases, (unsigned long long)st.fields_coasted,
                 (unsigned long long)bare.frames, (unsigned long long)bare.losses,
                 (unsigned long long)bare.acquisitions);
}

// The pictures of v begun from t0 s on, and before t1, as when they began, without their pixels (in_place).
static std::vector<Picture> begun(const std::vector<Picture> &v, double t0, double t1 = 1e9) {
  std::vector<Picture> out;
  for (const Picture &p : v)
    if (p.times.t_first >= kT0 + t0 && p.times.t_first < kT0 + t1) out.push_back(Picture{{}, p.times});
  return out;
}

// A block of samples missing from such a signal, as when the phone drops one: 30 lines and a part of a line. From
// there on the signal's lines are not where the grid has them, and its fields begin 30 lines early. The fold of
// the whole line shows where the hsync has gone, and the grid is put there; the pictures go on coming meanwhile,
// at the rhythm they had, and 0.2 s on they begin where the signal's do. Two ways for it to go: nothing like a
// pulse is left where the grid is (stripes, the signal 20 us early); or there is the dark edge of something in the
// picture there, which passes for a pulse (a bar 15 us into each line, the signal 15 us early), and the hsync,
// lower than anything in the picture, is the whole line's best pulse all the same.
static void a_block_missing_from_a_weak_signal() {
  struct Case {
    const char *name;
    Signal s;
    double us;
  };
  const Signal bar = video(1.6, on_the_grid, [](Signal &s, int64_t, double start) {
    s.put(start + 15 * kUs, start + 20 * kUs, 0.2f);
  });
  for (Case c : {Case{"stripes, 20 us early", moving_stripes(1.6), 20}, Case{"a dark bar where the grid is", bar, 15}}) {
    const size_t at = static_cast<size_t>(0.6 * kFs);
    c.s.d.erase(c.s.d.begin() + at, c.s.d.begin() + at + static_cast<size_t>(30 * kT + c.us * kUs));
    // (as a strong signal, its lines found again at once, no field is begun between the jump and the next
    // vertical sync found: the picture in hand at the jump comes out a field late)
    const std::vector<Picture> whole = frames_of(c.s, PictureOpts{}, nullptr, DecoderOpts{}, 300);
    const Signal f = faded(c.s, 0, 1.6, 0.5f, 6.f);
    const Watched w = watched(f, PictureOpts{}, nullptr, DecoderOpts{}, 18);
    const std::vector<Picture> &got = w.pics;
    const DecoderStats &st = w.st;
    const std::vector<Picture> after = begun(got, 0.8, 1.6);
    const size_t meanwhile = begun(got, 0.6, 0.8).size(), due = begun(whole, 0.8, 1.6).size(), placed = in_place(whole, after);
    const bool ok = st.losses == 0 && st.acquisitions == 1 && st.rephases >= 1 && st.rephases <= 2 && meanwhile >= 10 &&
                    after.size() + 1 >= due && placed + 1 >= after.size();
    CHECK(ok);
    if (shown(ok))
      std::fprintf(stderr, "  a block missing, %s: %llu re-phases, %llu losses; %zu pictures in the 0.2 s after it, then %zu "
                   "of %zu, %zu in place\n", c.name, (unsigned long long)st.rephases, (unsigned long long)st.losses,
                   meanwhile, after.size(), due, placed);
  }
}

// ---------------------------------------------------------------------------------------- colour in noise

// A wave of `cycles` cycles a line (on the samples' clock) added to the signal over [from_us, to_us) of the line
// that begins at start, as far as that lies inside the signal.
static void wave(Signal &s, double start, double from_us, double to_us, double cycles, double amp, double ph) {
  const double w = 2 * M_PI * cycles / kT;
  const int64_t a = std::max<int64_t>(0, std::llround(start + from_us * kUs));
  const int64_t b = std::min<int64_t>(static_cast<int64_t>(s.d.size()), std::llround(start + to_us * kUs));
  for (int64_t i = a; i < b; i++) s.d[i] += static_cast<float>(amp * std::cos(w * static_cast<double>(i) + ph));
}

// The grey picture in one colour: a burst on every picture line's back porch (40 IRE peak to peak, as the sync is
// deep) and a subcarrier across the picture, `hue` radians from the burst. NTSC: 227.5 cycles a line. more: what
// else is done to each picture line (video()'s damage).
static Signal coloured(double seconds, double hue,
                       const std::function<void(Signal &, int64_t, double)> &more = nullptr) {
  return video(seconds, on_the_grid, [&](Signal &s, int64_t line, double start) {
    wave(s, start, 5.3, 7.8, 227.5, 1.0, M_PI);
    wave(s, start, 9.4, 62.0, 227.5, 0.6, M_PI + hue);
    if (more) more(s, line, start);
  });
}

// What colour the middle of the last `back` pictures has on average: red and blue against green, 0..255.
static std::pair<double, double> tint(const std::vector<Picture> &v, size_t back) {
  double rg = 0, bg = 0, n = 0;
  for (size_t k = 1; k <= back && k <= v.size(); k++) {
    const std::vector<uint8_t> &px = v[v.size() - k].px;
    const size_t w = 720, h = px.size() / 4 / w;
    for (size_t y = h / 4; y < 3 * h / 4; y += 2)
      for (size_t x = w / 4; x < 3 * w / 4; x += 2) {
        const uint8_t *p = &px[4 * (y * w + x)];
        rg += p[0] - p[1];
        bg += p[2] - p[1];
        n++;
      }
  }
  return {rg / std::max(n, 1.0), bg / std::max(n, 1.0)};
}

// How noisy the sync is, is read where a line is flat. A clean signal in colour reads clean: its burst does not
// count (read on the porch alone it got through the sync path's low-pass enough to pass for noise: never more than
// 36 depths of sync to one of noise), and neither does a picture that begins bright 8.7 us after the sync's edge,
// as one camera's does, nor a sync tip that is not flat on a quarter of the lines. The front end's channel filter
// and the colour go by this number.
// In those three the flat tips say so, whatever the porch reads. With a ripple on every tip the porch alone has to:
// its burst and the early picture still leave the reading over 36, where the channel filter stays out. (The porch
// read sample by sample, not in pairs, gave 32 there; read as far as 8.8 us, 10; as it is, 47.)
static void a_clean_signal_reads_clean() {
  // the picture from 8.7 us on, bright; a ripple of 0.9 MHz on the sync tip
  const auto early = [](Signal &s, double start) { s.put(start + 8.7 * kUs, start + 9.4 * kUs, kGrey + 1.5f); };
  const auto ripple = [](Signal &s, double start) { wave(s, start, 0.5, 4.2, 0.9e6 * kT / kFs, 0.15 * (kBlank - kTip), 0); };
  const DecoderStats a = decode(coloured(1.0, 1.0));
  const DecoderStats b = decode(coloured(1.0, 1.0, [&](Signal &s, int64_t, double start) { early(s, start); }));
  const DecoderStats c = decode(coloured(1.0, 1.0, [&](Signal &s, int64_t line, double start) {
    if (line % 4 == 0) ripple(s, start);
  }));
  const DecoderStats d = decode(coloured(1.0, 1.0, [&](Signal &s, int64_t, double start) {
    early(s, start);
    ripple(s, start);
  }));
  const bool ok = a.sync_snr > 60 && b.sync_snr > 60 && c.sync_snr > 60 && d.sync_snr > 36 &&
                  a.losses + b.losses + c.losses + d.losses == 0 && a.colour && b.colour && c.colour && d.colour;
  CHECK(ok);
  if (shown(ok))
    std::fprintf(stderr, "  sync snr of a clean signal in colour %.0f, with a bright picture from 8.7 us %.0f, with a "
                 "ripple on a quarter of the sync tips %.0f, on all of them and with that picture %.0f\n", a.sync_snr,
                 b.sync_snr, c.sync_snr, d.sync_snr);
}

// A noisy signal keeps its colour. One line's burst is mostly noise then, and the decoder used to show no colour
// (with the hold), or bands of wrong colour (without): now the bursts are averaged over many lines, and the
// picture's colour is the clean signal's: the same hue, and the paler the larger the noise (a tenth of the clean
// signal's saturation where the noise through the colour path is some three times the burst). A noisy signal
// without a burst gets no colour from its noise.
static void a_noisy_signal_keeps_its_colour() {
  for (const double hue : {0.6, 2.4, 4.4}) {
    const Signal s = coloured(1.0, hue);
    const std::vector<Picture> whole = frames_of(s, PictureOpts{});
    const auto [r0, b0] = tint(whole, 8);
    const double size0 = std::hypot(r0, b0);
    double left[2] = {};
    bool ok = clean().colour == false && size0 > 20;
    int i = 0;
    for (const float sd : {1.5f, 3.f}) {
      const Signal f = faded(s, 0, 1.0, 0.5f, sd);
      const Watched w = watched(f, PictureOpts{}, nullptr, DecoderOpts{}, 18);
      const std::vector<Picture> &got = w.pics;
      const DecoderStats &st = w.st;
      const auto [r1, b1] = tint(got, 16);
      const double turn = std::fabs(std::remainder(std::atan2(b1, r1) - std::atan2(b0, r0), 2 * M_PI));
      left[i] = std::hypot(r1, b1) / std::max(size0, 1e-9);
      const bool one = st.colour && got.size() + 2 >= whole.size() && turn < 0.3;
      ok = ok && one;
      if (shown(one))
        std::fprintf(stderr, "  colour in noise %.1f MHz, hue %.1f: clean red-green %+.0f blue-green %+.0f; noisy %+.0f %+.0f "
                     "(%.0f %% of the size, %.2f rad off), colour %s, %zu pictures of %zu\n", sd, hue, r0, b0, r1, b1,
                     100 * left[i], turn, st.colour ? "on" : "off", got.size(), whole.size());
      i++;
    }
    CHECK(ok);
    CHECK(left[0] < 1.1 && left[0] > left[1] && left[1] > 0.05);
  }
  const DecoderStats grey = decode(faded(video(1.0, on_the_grid, nullptr), 0, 1.0, 0.5f, 3.f));
  CHECK(!grey.colour && grey.holding);
}

// Brightness reaches a noisy signal's colour with the comb filter off too (LineDrawer::draw_colour_calm, a loop of its
// own): 20 is a tenth of black to white, 25.5 levels, on every pixel but those that are black or white in either.
static void a_noisy_signals_brightness_with_the_comb_off() {
  const Signal f = faded(coloured(1.0, 0.6), 0, 1.0, 0.5f, 1.5f);
  const auto pictures = [&](int8_t brightness) {
    const Watched w = watched(f, PictureOpts{.comb = false, .brightness = brightness}, nullptr, DecoderOpts{}, 18);
    CHECK(w.st.colour);
    return w.pics;
  };
  const std::vector<Picture> as_is = pictures(0), brighter = pictures(20);
  int least = 255, most = -255;
  size_t n = 0;
  for (size_t k = as_is.size() / 2; k < std::min(as_is.size(), brighter.size()); k++)
    for (size_t i = 0; i < as_is[k].px.size(); i++) {
      const int a = as_is[k].px[i], b = brighter[k].px[i];
      if (i % 4 == 3 || a == 0 || b == 255) continue;
      least = std::min(least, b - a), most = std::max(most, b - a);
      n++;
    }
  const bool ok = as_is.size() == brighter.size() && n > 1000000 && least >= 25 && most <= 26;
  CHECK(ok);
  if (shown(ok)) std::fprintf(stderr, "  brightness 20: %d to %d levels up, over %zu values\n", least, most, n);
}

// ---------------------------------------------------------------------------------------- the channel filter

// The signal on its carrier, as the adapter gives it: FM with the discriminator's output as its frequency, the
// carrier `above` MHz over the stream's middle, and white noise `cnr_db` under the carrier (in the whole stream).
// (the signal's levels here are the test signal's: sync tip at -2 MHz, white near +4)
static std::vector<cf> on_a_carrier(const Signal &s, double cnr_db, double above) {
  std::vector<cf> x(s.d.size());
  Noise noise{0x2545f4914f6cdd1dull};
  const double sd = cnr_db > 90 ? 0 : std::sqrt(0.5 / std::pow(10, cnr_db / 10));
  double ph = 0;
  for (size_t i = 0; i < x.size(); i++) {
    ph = std::remainder(ph + 2 * M_PI * (s.d[i] + above) * 1e6 / kFs, 2 * M_PI);
    const auto [nr, ni] = noise.normal2(sd);
    x[i] = cf(static_cast<float>(std::cos(ph) + nr), static_cast<float>(std::sin(ph) + ni));
  }
  return x;
}

// The stream through a whole front end (the discriminator too), the carrier `above` MHz over its middle. late: how many
// blocks wait between its two halves (the radio has a thread for each, and a queue between them).
static Watched watch(const std::vector<cf> &x, double above, const DecoderOpts &o = DecoderOpts{}, PictureOpts p = {},
                     double fs = kFs, size_t late = 0) {
  Watched w;
  FrontEnd fe(fs, above * 1e6, [&](const Frame &f) {
    if (!f.finished()) return;
    const size_t bytes = static_cast<size_t>(f.width) * f.height * 4;
    w.pics.push_back(Picture{std::vector<uint8_t>(f.data, f.data + bytes), f.times});
  }, o, p);
  struct Block {
    std::vector<float> d;
    std::vector<uint8_t> noisy;
    double t;
    unsigned cuts;
  };
  std::deque<Block> q;
  for (size_t at = 0; at < x.size() || !q.empty(); at += 4096) {
    if (at < x.size()) {
      const size_t n = std::min<size_t>(4096, x.size() - at);
      Block &b = q.emplace_back();
      fe.demod(x.data() + at, n, b.d, &b.noisy);
      b.t = kT0 + static_cast<double>(at + n - 1) / fs, b.cuts = fe.cuts();
      if (q.size() <= late) continue;
    }
    const Block &b = q.front();
    fe.cut_at(b.cuts);
    fe.decode(b.d, b.t, b.noisy.empty() ? nullptr : b.noisy.data());
    q.pop_front();
    w.widest = std::max(w.widest, fe.stats().filter_mhz);
  }
  w.st = fe.stats();
  return w;
}

// A clean signal never has the filter in, and its pictures are the ones a front end without the filter draws (the
// stream only comes 11 samples later). A noisy one has it in within a tenth of a second, as wide as six of the
// transmitter's sync depths, not retuned over and over, with the decoder's levels where they were, and more of
// the lines find their hsync than without it. From the first sample too, when the signal has never been better:
// the filter is put by a weak signal's own shrunken levels, and does not run off with them.
static void a_noisy_signal_gets_a_channel_filter() {
  DecoderOpts none;
  none.channel_filter = false;
  const Signal s = moving_stripes(0.8);
  const double above = 1.5;
  {
    const std::vector<cf> x = on_a_carrier(s, 99, above);
    const Watched with = watch(x, above), without = watch(x, above, none);
    const bool ok = with.widest == 0 && with.st.filter_changes == 0 && with.st.losses == 0 &&
                    with.pics.size() == without.pics.size() && same_pictures(with.pics, without.pics, 20, 3);
    CHECK(ok);
    if (shown(ok))
      std::fprintf(stderr, "  clean: filter %.0f MHz at its widest, %llu changes, %zu pictures (without: %zu), sync snr "
                   "%.0f\n", with.widest, (unsigned long long)with.st.filter_changes, with.pics.size(),
                   without.pics.size(), with.st.sync_snr);
  }
  for (const double cnr : {6.0, 3.0}) {
    // clean for 0.25 s, then the noise; and the noise from the start
    for (const bool from_start : {false, true}) {
      std::vector<cf> x = on_a_carrier(s, cnr, above);
      if (!from_start) {
        const std::vector<cf> clean = on_a_carrier(s, 99, above);
        std::copy(clean.begin(), clean.begin() + static_cast<long>(0.25 * kFs), x.begin());
      }
      const Watched with = watch(x, above), without = watch(x, above, none);
      const float depth = kBlank - kTip;
      const bool ok = with.st.filter_mhz >= 7 && with.st.filter_mhz <= 13 && with.st.filter_changes <= 4 &&
                      with.st.losses == 0 && with.st.lines_locked > without.st.lines_locked &&
                      std::fabs(with.st.tip - without.st.tip) < 0.25f * depth &&
                      std::fabs(with.st.blank - without.st.blank) < 0.25f * depth &&
                      with.pics.size() + 3 >= without.pics.size();
      CHECK(ok);
      if (shown(ok))
        std::fprintf(stderr, "  carrier %.0f dB over the noise%s: filter %.0f MHz, %llu changes, lines locked %llu "
                     "(without: %llu), tip %.2f blank %.2f (without: %.2f %.2f), sync snr %.1f (without: %.1f), %zu "
                     "pictures (without: %zu), %llu losses\n", cnr, from_start ? " from the start" : "",
                     with.st.filter_mhz, (unsigned long long)with.st.filter_changes,
                     (unsigned long long)with.st.lines_locked, (unsigned long long)without.st.lines_locked,
                     with.st.tip, with.st.blank, without.st.tip, without.st.blank, with.st.sync_snr,
                     without.st.sync_snr, with.pics.size(), without.pics.size(), (unsigned long long)with.st.losses);
    }
  }
}

// A weak signal whose carrier sits 3 MHz under the frequency the stream is tuned to (channel_filter.h: the
// discriminator's noise pulls its sync tip up to the blanking), with a VTX's levels (the sync tip 4.3 MHz under the
// carrier, the blanking 2: the test signal's swing is narrower, and its tip 2 under the tuning is no trouble), the
// carrier 1 and 3 dB over the noise of the whole stream. Without the filter there acquisition never found it, at
// either. It is acquired within half a second, nine of its pictures in ten begin where they do with the stream
// tuned to its carrier, to two microseconds (not a sync's length late, 4.7, nor a line off: at 1 dB a picture's start
// wanders by up to 1.8 through the width the spectrum gives the filter, channel_filter.h), and at least half as many
// of its lines find their hsync. And where there is only noise, with its power off the middle (as at 40 MS/s, where the
// stream is tuned 7 MHz off the chip's middle, and the adapter's noise is stronger there): the filter goes no
// further than 5 MHz after it, and is out for about half of the time at least.
static void a_weak_signal_under_its_tuning_is_acquired() {
  Signal s = moving_stripes(1.2);
  for (float &v : s.d) v = 1.15f * v - 2.f;
  const double us = 1e-6, off = 3;
  for (const double cnr : {1.0, 3.0}) {
    const std::vector<cf> x = on_a_carrier(s, cnr, -off);
    const Watched at = watch(x, -off), under = watch(x, 0);
    size_t placed = 0;
    for (const Picture &g : under.pics) {
      double best = 1e9;
      for (const Picture &c : at.pics) best = std::min(best, std::fabs(c.times.t_first - g.times.t_first));
      if (best < 2 * us) placed++;
    }
    const size_t want = at.pics.size() - static_cast<size_t>(0.5 * 60);  // (half a second's pictures late at most)
    const bool ok = under.st.acquisitions == 1 && under.st.losses == 0 && under.pics.size() >= want &&
                    placed * 10 >= under.pics.size() * 9 && under.st.lines_locked * 2 >= at.st.lines_locked;
    CHECK(ok);
    if (shown(ok))
      std::fprintf(stderr, "  %.0f dB, the carrier %.0f MHz under the tuning: %zu pictures, %zu of them in place (tuned to "
                   "it: %zu), lines locked %llu (tuned to it: %llu), %llu acquisitions, %llu losses\n", cnr, off,
                   under.pics.size(), placed, at.pics.size(), (unsigned long long)under.st.lines_locked,
                   (unsigned long long)at.st.lines_locked, (unsigned long long)under.st.acquisitions,
                   (unsigned long long)under.st.losses);
  }
  {
    // noise alone, its power 8 MHz over the middle: white noise and as much again in a band 4 MHz wide around there
    const size_t n = static_cast<size_t>(3.0 * kFs);
    std::vector<cf> x(n);
    Noise noise{0x9e3779b97f4a7c15ull};
    float br = 0, bi = 0;
    const double a = 1 - 2 * M_PI * 2e6 / kFs;  // (a one-pole low-pass, 2 MHz to its corner)
    for (size_t i = 0; i < n; i++) {
      const auto [r, q] = noise.normal2(1.0);
      const auto [r2, q2] = noise.normal2(1.0);
      br = static_cast<float>(a * br + (1 - a) * r2 * 4);
      bi = static_cast<float>(a * bi + (1 - a) * q2 * 4);
      const double ph = 2 * M_PI * 8e6 / kFs * static_cast<double>(i);
      x[i] = cf(static_cast<float>(r), static_cast<float>(q)) +
             cf(br, bi) * cf(static_cast<float>(std::cos(ph)), static_cast<float>(std::sin(ph)));
    }
    FrontEnd fe(kFs, 0, [](const Frame &) {}, DecoderOpts{}, PictureOpts{});
    std::vector<float> d;
    size_t blocks = 0, in = 0;
    float furthest = 0;
    for (size_t at = 0; at < n; at += 4096) {
      const size_t m = std::min<size_t>(4096, n - at);
      fe.demod(x.data() + at, m, d);
      fe.decode(d, kT0 + static_cast<double>(at + m - 1) / kFs);
      blocks++;
      if (fe.stats().filter_mhz > 0) in++;
      furthest = std::max(furthest, std::fabs(fe.stats().filter_centre));
    }
    const bool ok = fe.stats().acquisitions == 0 && furthest <= 5.f && in > 0 && in * 10 <= blocks * 6;
    CHECK(ok);
    if (shown(ok))
      std::fprintf(stderr, "  noise alone, its power off the middle: the filter in for %zu of %zu blocks, at most %.2f "
                   "MHz off the middle, %llu acquisitions\n", in, blocks, furthest,
                   (unsigned long long)fe.stats().acquisitions);
  }
}

// The last pictures' middles, each against the one before: of a still scene, the noise (of 255).
static double change(const std::vector<Picture> &v) {
  double sum = 0;
  size_t cnt = 0;
  for (size_t k = v.size() > 8 ? v.size() - 8 : 1; k < v.size(); k++)
    for (size_t i = v[k].px.size() / 4; i < 3 * v[k].px.size() / 4; i += 4, cnt++)
      sum += std::abs(static_cast<int>(v[k].px[i + 1]) - static_cast<int>(v[k - 1].px[i + 1]));
  return cnt ? sum / static_cast<double>(cnt) : 1e9;
}

// fpvDROID's three for a weak signal's picture, as kepyur has them hooked in: the carrier followed
// (DecoderOpts::follow_carrier), Hold torn lines and the noise filter (PictureOpts). A still scene in colour, so that
// what changes from one picture to the next is noise: with the three there is much less of it on a weak signal, and a
// clean signal's pictures are what they were.
static void a_weak_signal_is_cleaner_with_fpvdroids_three() {
  DecoderOpts follow;
  follow.follow_carrier = true;
  const PictureOpts three{.hold_torn = true, .noise_filter = true};
  const Signal s = coloured(0.8, 0.6);
  const double above = 1.5;
  {
    const std::vector<cf> x = on_a_carrier(s, 4, above);
    const Watched with = watch(x, above, follow, three), without = watch(x, above);
    const double a = change(with.pics), b = change(without.pics);
    const bool ok = with.pics.size() >= 10 && with.st.losses == 0 && a < 0.6 * b;
    CHECK(ok);
    if (shown(ok))
      std::fprintf(stderr, "  4 dB: a picture differs from the one before by %.1f of 255 with the three, %.1f without "
                   "(%zu pictures, %llu losses, rows held %llu)\n", a, b, with.pics.size(),
                   (unsigned long long)with.st.losses, (unsigned long long)with.st.rows_held);
  }
  {
    const std::vector<cf> x = on_a_carrier(s, 99, above);
    const Watched with = watch(x, above, follow, three), without = watch(x, above);
    const bool ok = with.pics.size() == without.pics.size() && same_pictures(with.pics, without.pics, 20, 3) &&
                    with.st.rows_held == 0;
    CHECK(ok);
    if (shown(ok))
      std::fprintf(stderr, "  clean: %zu pictures with the three, %zu without, rows held %llu\n", with.pics.size(),
                   without.pics.size(), (unsigned long long)with.st.rows_held);
  }
}

// The torn lines are counted with Hold torn lines off too, for the apps' warning (radio/picture_grade.h: TornGrade), of
// every row drawn, and none is held then. A clean signal has none.
static void torn_lines_are_counted_without_holding_them() {
  const Signal s = coloured(0.8, 0.6);
  const double above = 1.5;
  for (const double cnr : {99.0, -2.0}) {
    const Watched w = watch(on_a_carrier(s, cnr, above), above);
    const double share = static_cast<double>(w.st.rows_torn) / static_cast<double>(std::max<uint64_t>(1, w.st.rows_drawn));
    const bool ok = w.st.rows_held == 0 && w.st.rows_drawn >= w.pics.size() * 200 && (cnr > 50 ? share == 0 : share > 0.3 && share <= 1);
    CHECK(ok);
    if (shown(ok))
      std::fprintf(stderr, "  %.0f dB: %llu of %llu rows torn, %llu held, %zu pictures\n", cnr, (unsigned long long)w.st.rows_torn,
                   (unsigned long long)w.st.rows_drawn, (unsigned long long)w.st.rows_held, w.pics.size());
  }
}

// Clicks out of the discriminator's output (clicks.h), on lines made here. A click (a turn in area, most of it in two
// samples) goes, towards black or white, wherever the stream's chunks end. As large a pulse that stands over many lines
// stays, but for its first line and its last, and so does anything the picture can have: a post from black to white.
// All else is what it was, kDelay samples later.
static void clicks_go_and_posts_stay() {
  constexpr int kLine = 1280, kLines = 60;
  constexpr float kTurn = 20;  // MHz in one sample
  std::vector<float> clean(kLine * kLines);
  for (size_t i = 0; i < clean.size(); i++) clean[i] = 1.5f + 0.3f * std::sin(static_cast<float>(i % kLine) * 0.01f);
  const auto pulse = [](std::vector<float> &d, size_t at, float area) {
    d[at - 1] += 0.4f * area, d[at] += 0.4f * area, d[at - 2] += 0.1f * area, d[at + 1] += 0.1f * area;
  };
  for (size_t line = 20; line < 40; line++) pulse(clean, line * kLine + 300 + line / 4, kTurn);
  for (size_t i = 0; i < 4; i++) clean[10 * kLine + 700 + i] -= 4.8f;
  std::vector<float> d = clean;
  std::vector<size_t> clicks;
  for (size_t line = 4; line < kLines - 4; line += 3)
    for (const size_t x : {500 + 3 * line, 1000 - 2 * line}) clicks.push_back(line * kLine + x);
  for (size_t k = 0; k < clicks.size(); k++) pulse(d, clicks[k], k % 2 ? kTurn : -kTurn);
  for (const size_t chunk : {size_t{8192}, size_t{777}, size_t{7}}) {
    Clicks c(20e6);
    std::vector<float> out = d;
    for (size_t at = 0; at < out.size(); at += chunk) c.run(out.data() + at, std::min(chunk, out.size() - at), kLine);
    float worst = 0;  // (a click's samples get one level, on a slope of 0.003 a sample)
    size_t other = 0;
    for (size_t i = 0; i + Clicks::kDelay < out.size(); i++) {
      if ((i / kLine == 20 || i / kLine == 39) && i % kLine < 400) continue;  // (the post's ends)
      const float off = std::fabs(out[i + Clicks::kDelay] - clean[i]);
      worst = std::max(worst, off);
      const bool in_one = std::any_of(clicks.begin(), clicks.end(), [&](size_t k) { return i + 4 >= k && i <= k + 3; });
      if (off > 0 && !in_one) other++;
    }
    const bool ok = worst < 0.03f && other == 0;
    CHECK(ok);
    if (shown(ok)) std::fprintf(stderr, "  chunks of %zu: %.3f MHz off at most, %zu samples changed beside the clicks\n", chunk, worst, other);
  }
}

// ... and in the whole front end: a signal that is weak for 4 ms now and then, too short for the channel filter to come
// in, has a tenth of the black dots in a bright field with them taken out, and a clean one has the same pictures.
static void a_weak_picture_has_fewer_clicks() {
  DecoderOpts with, without;
  with.follow_carrier = with.ridge = without.follow_carrier = without.ridge = with.clicks = true;
  const double above = 1.5;
  for (const Tv *tv : kBothTv) {
    // (a level field: what is far off its row's middle is noise)
    const Signal s = colour_video(*tv, 0.6, [](double) { return Yuv{3.0, 0.1, 0.1}; });
    const auto dots = [](const Watched &w) {
      size_t n = 0;
      for (const Picture &p : w.pics)
        for (size_t y = 100; y < 380; y++)
          for (size_t x = 100; x < 620; x++) {
            const uint8_t *px = p.px.data() + 4 * (y * 720 + x);
            n += (77 * px[0] + 150 * px[1] + 29 * px[2]) / 256 < 20;  // (its brightness: the colour has noise of its own)
          }
      return n;
    };
    const std::vector<cf> fine = on_a_carrier(s, 99, above), weak = on_a_carrier(s, 6, above);
    std::vector<cf> x = fine;
    for (size_t i = static_cast<size_t>(0.2 * kFs); i < x.size(); i++)
      if (std::fmod(static_cast<double>(i) / kFs, 0.047) < 0.004) x[i] = weak[i];
    const Watched a = watch(x, above, with), b = watch(x, above, without);
    const Watched c = watch(fine, above, with), d = watch(fine, above, without);
    const bool ok = dots(b) > 300 && dots(a) * 10 < dots(b) && a.st.losses == 0 && same_pictures(c.pics, d.pics, 10, 1);
    CHECK(ok);
    if (shown(ok))
      std::fprintf(stderr, "  %s: %zu black pixels in a level bright field with the clicks taken out, %zu without\n", tv->std.name, dots(a), dots(b));
  }
}

// A transmitter whose levels slide with its picture (decoder_tests.h: sliding), gone for 3 ms now and then: a line's sync
// is then half noise, and the levels must not go after it. A level grey field keeps its brightness, but for a few rows.
static void short_dips_leave_the_brightness() {
  DecoderOpts boost;
  boost.follow_carrier = boost.ridge = boost.clicks = true;
  const PictureOpts three{.hold_torn = true, .noise_filter = true};
  const double above = 1.5;
  for (const Tv *tv : kBothTv) {
    const Signal s = moved(video(1.5, on_the_grid, nullptr, *tv), sliding(0.85 * (kBlank - kTip)));
    const std::vector<cf> fine = on_a_carrier(s, 99, above), weak = on_a_carrier(s, -6, above);
    std::vector<cf> x = fine;
    for (size_t i = static_cast<size_t>(0.3 * kFs); i < x.size(); i++)
      if (std::fmod(static_cast<double>(i) / kFs, 0.0231) < 0.003) x[i] = weak[i];
    const auto row = [](const Picture &p, size_t y) {
      int sum = 0;
      for (size_t c = 100; c < 620; c++) sum += p.px[4 * (y * 720 + c) + 1];
      return sum / 520;
    };
    const Watched w = watch(x, above, boost, three), still = watch(fine, above, boost, three);
    CHECK(!still.pics.empty());
    if (still.pics.empty()) return;
    const int grey = row(still.pics.back(), 240);
    size_t off = 0, rows = 0;
    for (const Picture &p : w.pics)
      for (size_t y = 20; y < 460; y++, rows++) off += std::abs(row(p, y) - grey) > 30;
    const bool ok = rows > 20000 && off * 100 < rows && w.st.losses == 0;
    CHECK(ok);
    if (shown(ok))
      std::fprintf(stderr, "  %s: %.2f %% of the rows in a brightness that is not theirs, %llu losses\n", tv->std.name,
                   100.0 * static_cast<double>(off) / static_cast<double>(rows), (unsigned long long)w.st.losses);
  }
}

// A signal whose sync depth changes for good, its picture with it (another transmitter on the channel, without a gap): the
// depth is learnt anew (SyncLevels::measure), and the grey is what it was half a second later.
static void another_sync_depth_is_learnt() {
  DecoderOpts boost;
  boost.follow_carrier = boost.ridge = boost.clicks = true;
  const double above = 1.5;
  for (const Tv *tv : kBothTv)
    for (const float times : {0.6f, 1.5f}) {
      Signal s = video(1.0, on_the_grid, nullptr, *tv);
      for (size_t i = s.d.size() / 2; i < s.d.size(); i++) s.d[i] *= times;
      const Watched w = watch(on_a_carrier(s, 99, above), above, boost);
      const auto grey = [](const Picture &p) { return static_cast<int>(p.px[4 * (240 * 720 + 360) + 1]); };
      CHECK(w.pics.size() > 40);
      if (w.pics.size() <= 40) return;
      const int before = grey(w.pics[15]), after = grey(w.pics.back());
      const bool ok = std::abs(after - before) <= 4;
      CHECK(ok);
      if (shown(ok)) std::fprintf(stderr, "  %s, the depth times %.1f: a grey of %d, and then %d\n", tv->std.name, times, before, after);
    }
}

// The follower's marks (FrontEnd::demod's noisy) come out as late as the clicks' repair makes the stream: those of a front
// end with it are those of one without, Clicks::kDelay samples on.
static void the_marks_wait_for_the_clicks_repair() {
  const double above = 1.5;
  const Signal s = bar_video(kNtscTv, 0.6);
  std::vector<cf> x = on_a_carrier(s, 6, above);
  const std::vector<cf> gone = on_a_carrier(s, -12, above);
  for (size_t i = 0; i < x.size(); i++)
    if (i % 23456 < 1500) x[i] = gone[i];
  const auto marks = [&](bool clicks) {
    DecoderOpts o;
    o.follow_carrier = true, o.clicks = clicks;
    FrontEnd fe(kFs, above * 1e6, [](const Frame &) {}, o);
    std::vector<uint8_t> all, noisy;
    std::vector<float> d;
    for (size_t at = 0; at + 4096 <= x.size(); at += 4096) {
      fe.demod(x.data() + at, 4096, d, &noisy);
      fe.decode(d, 0, noisy.data());
      all.insert(all.end(), noisy.begin(), noisy.end());
    }
    return all;
  };
  const std::vector<uint8_t> with = marks(true), without = marks(false);
  // of the marks set in the second half (the filter is in), how many are set in the other so many marks on
  const auto same = [&](size_t on) {
    size_t set = 0, both = 0;
    for (size_t i = without.size() / 2; i + on < with.size(); i++) set += without[i] != 0, both += without[i] && with[i + on];
    return static_cast<double>(both) / static_cast<double>(std::max<size_t>(1, set));
  };
  constexpr size_t kLate = Clicks::kDelay / 32;  // (TornLines::kMark)
  const bool ok = same(kLate) > 0.99 && same(0) < 0.5;
  CHECK(ok);
  if (shown(ok))
    std::fprintf(stderr, "  %.2f of the marks are there %zu later, %.2f at once\n", same(kLate), kLate, same(0));
}

// ... and without the boost a signal that stays weak is drawn against the levels it has in the noise, nearer to each
// other than the transmitter's: the picture's are too, and against the transmitter's own it would come out flat.
static void a_weak_signal_keeps_its_contrast_without_the_boost() {
  const double above = 1.5;
  const Signal s = colour_video(kNtscTv, 1.6, [](double us) { return Yuv{us < 36 ? 0.5 : 3.5, 0, 0}; });
  std::vector<cf> x = on_a_carrier(s, 99, above);
  const std::vector<cf> weak = on_a_carrier(s, -2, above);
  std::copy(weak.begin() + static_cast<long>(0.6 * kFs), weak.end(), x.begin() + static_cast<long>(0.6 * kFs));
  const Watched w = watch(x, above);
  const auto contrast = [](const Picture &p) {
    double sum = 0;
    for (size_t y = 100; y < 380; y++)
      for (size_t c = 0; c < 200; c++) sum += p.px[4 * (y * 720 + 450 + c) + 1] - p.px[4 * (y * 720 + 70 + c) + 1];
    return sum / (280 * 200);
  };
  CHECK(w.pics.size() > 60);
  if (w.pics.size() <= 60) return;
  const double before = contrast(w.pics[20]), after = contrast(w.pics.back());
  const bool ok = w.st.holding && after > 0.75 * before;
  CHECK(ok);
  if (shown(ok)) std::fprintf(stderr, "  %.0f of 255 between dark and bright, and weak %.0f (held: %d)\n", before, after, w.st.holding);
}

// Blocks missing ahead of demod() (the radio's), and outputs of demod() dropped on the way to decode() (its queue), of a
// clean signal of bars, all lines alike: no row is torn, with the boost, which holds the stream back (Clicks::kDelay,
// Ridge::kDelay), and without. (One line a hole is not drawn: it keeps what it had, which is the same.)
static void a_hole_tears_no_line_with_the_boost() {
  DecoderOpts boost;
  boost.follow_carrier = boost.ridge = boost.clicks = true;
  const double above = 1.5;
  constexpr int kEvery = 37;  // blocks: the holes come at other places of a line and of a field
  for (const Tv *tv : kBothTv) {
    const std::vector<cf> x = on_a_carrier(bar_video(*tv, 0.7), 99, above);
    for (const bool boosted : {false, true})
      for (const auto &[ahead, behind] : {std::pair{1, 0}, std::pair{0, 1}, std::pair{2, 1}, std::pair{2, 2}}) {
        std::vector<Picture> pics;
        FrontEnd fe(kFs, above * 1e6, [&](const Frame &f) {
          if (f.finished()) pics.push_back(Picture{std::vector<uint8_t>(f.data, f.data + static_cast<size_t>(f.width) * f.height * 4), f.times});
        }, boosted ? boost : DecoderOpts{});
        std::vector<float> d;
        double missing = 0, dropped = 0;
        size_t before = 0;  // pictures ahead of the first hole
        int holes = 0;
        for (int i = 0; static_cast<size_t>(i + 1) * 4096 <= x.size(); i++) {
          const int k = i < 1500 ? -1 : (i - 1500) % kEvery;  // (0.3 s in: it has its colour)
          if (k >= 0 && k < ahead) {
            if (k == 0 && holes++ == 0) before = pics.size();
            missing += 4096 / kFs;
            continue;
          }
          if (missing > 0) fe.missing(std::exchange(missing, 0));
          fe.demod(x.data() + static_cast<size_t>(i) * 4096, 4096, d);
          if (k >= ahead && k < ahead + behind) {  // (what of the hole ahead comes out in it is gone with it)
            if (k == 0 && holes++ == 0) before = pics.size();
            dropped += 4096 / kFs + fe.hole().seconds;
            continue;
          }
          if (dropped > 0) fe.lost(std::exchange(dropped, 0));
          fe.decode(d, 0, nullptr, fe.hole());
        }
        CHECK(before > 5 && pics.size() > before + 10);
        if (before <= 5 || pics.size() <= before + 10) return;
        size_t torn = 0;
        const std::vector<uint8_t> &still = pics[before - 1].px;
        for (size_t p = before; p < pics.size(); p++)
          for (size_t y = 4; y < static_cast<size_t>(tv->std.window.frame_lines()) - 4; y++) {
            int off = 0;
            for (size_t c = 0; c < 720; c++) off += std::abs(pics[p].px[4 * (y * 720 + c) + 1] - still[4 * (y * 720 + c) + 1]) > 40;
            torn += off > 8;
          }
        const DecoderStats st = fe.stats();
        const bool ok = torn == 0 && st.rephases == 0 && st.losses == 0;
        CHECK(ok);
        if (shown(ok))
          std::fprintf(stderr, "  %s, boost %s, %d blocks missing and %d dropped: %.1f rows torn a hole (%d holes), %llu re-phases\n",
                       tv->std.name, boosted ? "on" : "off", ahead, behind, static_cast<double>(torn) / holes, holes,
                       (unsigned long long)st.rephases);
      }
  }
}

// The follower and the ridge together (FrontEnd::hand_over), on the same still scene. While the follower has a
// picture the ridge stays out and the pictures are no noisier than the follower's own. Faded to where the follower
// has snow (a reading of about -5 dB) the ridge is in, and there is much less noise. Faded to nothing it is out
// again: the snow says so.
static void the_ridge_takes_over_under_the_follower() {
  DecoderOpts follow, both;
  follow.follow_carrier = both.follow_carrier = both.ridge = true;
  const PictureOpts three{.hold_torn = true, .noise_filter = true};
  const Signal s = coloured(0.8, 0.6);
  const double above = 1.5;
  const std::vector<cf> fair = on_a_carrier(s, 4, above);
  for (const double cnr : {4.0, -8.0, -40.0}) {
    std::vector<cf> x = on_a_carrier(s, cnr, above);
    std::copy_n(fair.begin(), x.size() / 4, x.begin());  // (it fades: the first quarter is the fair signal's)
    const Watched w = watch(x, above, both, three), f = watch(x, above, follow, three);
    const double a = change(w.pics), b = change(f.pics);
    const bool ok = cnr > 0 ? !w.st.ridge && a < 1.1 * b : cnr > -20 ? w.st.ridge && a < 0.7 * b : !w.st.ridge;
    CHECK(ok);
    if (shown(ok))
      std::fprintf(stderr, "  %.0f dB: ridge %s, the follower reads %.1f dB; a picture differs from the one before by "
                   "%.1f of 255, %.1f with the follower alone (%zu pictures, %zu)\n", cnr, w.st.ridge ? "in" : "out",
                   w.st.carrier_db, a, b, w.pics.size(), f.pics.size());
  }
}

// The noise filter takes as much of the grain out of a flat colour in PAL as in NTSC: PAL's brightness has more noise
// for the noise its bursts show (NoiseFilter::kDetailNoisePal; with NTSC's number a quarter more of the grain was left).
static void the_noise_filter_takes_pals_grain_as_ntscs() {
  const double above = 1.5;
  double left[2] = {};
  for (int k = 0; k < 2; k++) {
    const std::vector<cf> x = on_a_carrier(colour_video(*kBothTv[k], 0.5, [](double) { return Yuv{2.5, 0.3, 0.2}; }), 20, above);
    const Watched as_is = watch(x, above), filtered = watch(x, above, DecoderOpts{}, PictureOpts{.noise_filter = true});
    CHECK(as_is.pics.size() >= 10 && as_is.st.colour && filtered.st.colour);
    left[k] = change(filtered.pics) / change(as_is.pics);
  }
  const bool ok = left[0] < 0.7 && std::fabs(left[1] / left[0] - 1) < 0.1;
  CHECK(ok);
  if (shown(ok)) std::fprintf(stderr, "  20 dB: %.3f of the grain left in NTSC, %.3f in PAL\n", left[0], left[1]);
}

// A signal that reaches the antenna by two ways, so that its sync comes in stronger than its picture, fades to 4 dB under
// the noise and is back. The filter and the levels can be beside it by then, each holding the other there, and it was
// not locked again a second later in 5 of 6 such fades (stuck_lock.h). In a fade that lasts nothing starts over. (With
// the clicks taken out the lines are found half a second longer while the filter goes off beside this signal, so it is
// back 1.3 s after the fade and not 0.8.)
static void a_fade_leaves_no_lock_beside_the_signal() {
  DecoderOpts boost;
  boost.follow_carrier = boost.ridge = true;
  boost.clicks = true;
  const PictureOpts three{.hold_torn = true, .noise_filter = true};
  const double above = 1.5, from = 0.4;
  const std::vector<cf> direct = on_a_carrier(bar_video(kPalTv, 2.6), 99, above);
  std::vector<cf> clean(direct.size());
  double power = 0;
  for (size_t i = 2; i < clean.size(); i++) {
    clean[i] = direct[i] - 0.85f * direct[i - 2];  // (the way round 30 m longer, and turned)
    power += std::norm(clean[i]) / static_cast<double>(clean.size());
  }
  for (const auto &[to, seed] : {std::pair{0.8, 0}, std::pair{0.85, 1}, std::pair{0.9, 2}, std::pair{1.9, 3}}) {
    std::vector<cf> x = clean;
    Noise noise{0x1234567ull + static_cast<uint64_t>(seed) * 7919};
    const double sd = std::sqrt(power * std::pow(10, 0.4) / 2);
    for (size_t i = static_cast<size_t>(from * kFs); i < std::min(x.size(), static_cast<size_t>(to * kFs)); i++) {
      const auto [r, q] = noise.normal2(sd);
      x[i] += cf(static_cast<float>(r), static_cast<float>(q));
    }
    const bool back = to < 1.5;
    if (!back) x.resize(static_cast<size_t>(to * kFs));
    const Watched w = watch(x, above, boost, three);
    const bool ok = back ? w.st.lock_recent > 0.9f : w.st.losses == 0;
    CHECK(ok);
    if (shown(ok))
      std::fprintf(stderr, "  faded from %.2f to %.2f s: lock %.2f at the end, %llu losses, the filter %.0f MHz at "
                   "%+.2f\n", from, to, w.st.lock_recent, (unsigned long long)w.st.losses, w.st.filter_mhz,
                   w.st.filter_centre);
  }
}

// ---------------------------------------------------------------------------------------- the colour behind it

// What the channel filter takes of a colour (filter_colour.h), measured here on the filter itself: a carrier at one
// level with a small wobble at the subcarrier's rate, through the filter and a discriminator, against the same
// without the filter. FilterColour::gain is one over that to 3 %, for both standards' subcarriers, a narrow filter
// and a wide one, at every level from the sync tip to white. And what is taken is not the same at every level, or
// there would be nothing to even out. With the filter out there is not.
static void the_filter_takes_of_a_colour_by_its_brightness() {
  // how much of the wobble is left: level and centre in MHz above the tuned carrier, fsc in Hz
  const auto left_of = [](ChannelFilter &f, float centre, double level, double fsc) {
    constexpr int n = 4096, H = ChannelFilter::kHistory;
    std::vector<float> r(n + H), q(n + H);  // (mixed as demod() mixes: the filter's middle at 0)
    const double w = 2 * M_PI * fsc / kFs;
    double ph = 0;
    for (int i = 0; i < n; i++) {
      ph += 2 * M_PI * (level - centre + 0.3 * std::cos(w * i)) * 1e6 / kFs;
      r[H + i] = static_cast<float>(std::cos(ph));
      q[H + i] = static_cast<float>(std::sin(ph));
    }
    // the wobble's size in what a discriminator makes of n samples (the first 64 left out: the filter fills)
    const auto size = [&](const float *yr, const float *yi) {
      std::vector<double> d;
      double mean = 0;
      for (int i = 65; i < n; i++) {
        d.push_back(std::atan2(yi[i] * yr[i - 1] - yr[i] * yi[i - 1], yr[i] * yr[i - 1] + yi[i] * yi[i - 1]));
        mean += d.back();
      }
      mean /= static_cast<double>(d.size());
      std::complex<double> acc = 0;
      for (size_t i = 0; i < d.size(); i++) acc += (d[i] - mean) * std::polar(1.0, -w * static_cast<double>(i));
      return std::abs(acc);
    };
    const double plain = size(r.data() + H, q.data() + H);
    const ChannelFilter::Stream s = f.run(r.data(), q.data(), n);
    return size(s.r, s.q) / plain;
  };
  for (const VideoStd *std_ : {&kNtsc, &kPal})
    for (const float depth : {1.3f, 2.0f}) {
      // a noisy sync brings the filter in: six sync depths wide, its middle 1.75 depths above the tip (here 0.5)
      ChannelFilter f(kFs, kFs, 0);
      const float tip = 0.5f - 1.75f * depth;
      for (int i = 0; i < 100; i++) f.steer({false, 15, tip, tip + depth, depth}, 65536 / kFs);
      f.retune();
      const ChannelFilter::Shape shape = f.in_use();
      FilterColour colour(kFs);
      colour.set_std(*std_);
      colour.set_filter(shape);
      double least = 1e9, most = 0, worst = 0;
      for (int k = 0; k <= 14; k++) {  // tip .. white, 3.5 depths above it
        const float level = tip + 0.25f * depth * static_cast<float>(k);
        const double left = left_of(f, shape.centre, level, std_->fsc);
        least = std::min(least, left);
        most = std::max(most, left);
        worst = std::max(worst, std::fabs(left * colour.gain(level) - 1));
      }
      const bool ok = shape.width == std::round(6 * depth) && shape.centre == 0.5f && colour.on() && worst < 0.03 &&
                      most > 1.1 * least;
      CHECK(ok);
      if (shown(ok))
        std::fprintf(stderr, "  %s, filter %.0f MHz wide at %+.2f MHz: %.2f to %.2f of a colour left between tip and "
                     "white, the gain off by %.1f %% at worst\n", std_->name, shape.width, shape.centre, least, most,
                     100 * worst);
    }
  FilterColour none(kFs);
  none.set_std(kNtsc);
  none.set_filter({});
  CHECK(!none.on());
}

// ... and in the picture: the grey picture in one pale colour, once dark and once bright, on a carrier through a
// whole front end. The signal is clean, so the filter is held in (DecoderOpts::channel_filter_in). As the filter
// leaves the colour, the bright picture's is a seventh and more paler than the dark one's. Evened out the two are
// alike to 3 %, and as large as without the filter to 5 %. The hue stays where it was all through. Both ways a
// line is drawn: by the line drawer (the comb filter off) and by the whole-line comb (on).
static void the_colour_is_evened_out_behind_the_filter() {
  struct Seen {
    double size, hue;  // of the picture's colour: red and blue against green, as tint() has them
    DecoderStats st;
  };
  const auto seen = [](float level, const DecoderOpts &o, bool comb) {
    const Signal s = video(0.6, on_the_grid, [&](Signal &sig, int64_t, double start) {
      sig.put(start + 9.4 * kUs, start + 62.0 * kUs, level);
      wave(sig, start, 5.3, 7.8, 227.5, 1.0, M_PI);
      wave(sig, start, 9.4, 62.0, 227.5, 0.3, M_PI + 1.0);
    });
    const double above = 1.5;
    PictureOpts pic;
    pic.comb = comb;
    const Watched w = watch(on_a_carrier(s, 99, above), above, o, pic);
    const auto [rg, bg] = tint(w.pics, 8);
    return Seen{std::hypot(rg, bg), std::atan2(bg, rg), w.st};
  };
  constexpr DecoderOpts kOut{}, kLeft{.filter_colour = false, .channel_filter_in = true},
      kEvened{.channel_filter_in = true};
  constexpr float kDark = 0.75f, kBright = 4.0f;  // (blanking at 0, white at 5)
  for (const bool comb : {false, true}) {
    const Seen out_d = seen(kDark, kOut, comb), out_b = seen(kBright, kOut, comb);
    const Seen left_d = seen(kDark, kLeft, comb), left_b = seen(kBright, kLeft, comb);
    const Seen even_d = seen(kDark, kEvened, comb), even_b = seen(kBright, kEvened, comb);
    const auto near = [](double a, double b, double by) { return std::fabs(a / b - 1) < by; };
    const bool filters = out_d.st.filter_mhz == 0 && out_b.st.filter_mhz == 0 && left_d.st.filter_mhz == 12 &&
                         left_b.st.filter_mhz == 12 && even_d.st.filter_mhz == 12 && even_b.st.filter_mhz == 12;
    bool colour = true, hue = true;
    for (const Seen *s : {&out_d, &out_b, &left_d, &left_b, &even_d, &even_b}) {
      colour &= s->st.colour && s->st.losses == 0 && s->size > 10;
      hue &= std::fabs(s->hue - out_d.hue) < 0.08;
    }
    const bool ok = filters && colour && hue && near(out_b.size, out_d.size, 0.03) &&
                    left_b.size < 0.86 * left_d.size && near(even_b.size, even_d.size, 0.03) &&
                    near(even_d.size, out_d.size, 0.05) && near(even_b.size, out_b.size, 0.05);
    CHECK(ok);
    if (shown(ok))
      std::fprintf(stderr, "  comb filter %s: the colour's size, dark and bright: without the filter %.1f %.1f, behind "
                   "it as it leaves them %.1f %.1f, evened out %.1f %.1f (hues %.2f %.2f, %.2f %.2f, %.2f %.2f; filter "
                   "%.0f MHz)\n", comb ? "on" : "off", out_d.size, out_b.size, left_d.size, left_b.size, even_d.size,
                   even_b.size, out_d.hue, out_b.hue, left_d.hue, left_b.hue, even_d.hue, even_b.hue,
                   even_d.st.filter_mhz);
  }
}

// ---------------------------------------------------------------------------------------- a signal upside down

// A transmitter with inverted video sends the signal upside down: the sync at the high-frequency end. Here that is
// the stream turned over (every sample's Q negated: every frequency becomes its negative, the noise's with it): the
// same signal with the same noise the other way up, of which the decoder has to make the same pictures, every one,
// to a level of any byte (a rounding: the burst's reference is half a turn round). The decoder is tuned 1 MHz under
// the carrier, so that neither blanking nor the middle of the signal's swing is at 0 (where the two sides of 0
// cannot be told apart):
//  - a clean signal in colour, drawn by the line drawer (the comb filter off) and by the whole-line comb (on). The
//    comb took its lines against blanking on the wrong side of 0, and the picture was darker by twice blanking's
//    distance from 0: most of it black;
//  - a noisy one, with the channel filter in, and its middle where the signal's is: at minus the upright one's. It
//    was put on the upright one's side, off by twice the middle's distance from the carrier.
// (The levels are kept the signal's right way up, sync_levels.h: what works in the stream has to turn them back.)
static void a_signal_upside_down_is_the_same_picture() {
  const auto over = [](std::vector<cf> x) {
    for (cf &v : x) v = std::conj(v);
    return x;
  };
  const double above = 1.5, tuned = above - 1.0;  // the carrier, and where the decoder is tuned (MHz over the middle)
  {
    const std::vector<cf> up = on_a_carrier(coloured(0.6, 1.0), 99, above), down = over(up);
    for (const bool comb : {false, true}) {
      PictureOpts pic;
      pic.comb = comb;
      const Watched u = watch(up, tuned, {}, pic), d = watch(down, -tuned, {}, pic);
      const auto [rg, bg] = tint(d.pics, 8);
      const bool ok = u.st.sign > 0 && d.st.sign < 0 && std::fabs(d.st.blank - 1.f) < 0.05f && u.st.colour &&
                      d.st.colour && d.st.losses == 0 && std::hypot(rg, bg) > 10 && same_pictures(u.pics, d.pics, 0, 1);
      CHECK(ok);
      if (shown(ok))
        std::fprintf(stderr, "  upside down, comb filter %s: sign %+.0f (upright %+.0f), tip %.2f blank %.2f, %zu "
                     "pictures (upright %zu), the same: %s\n", comb ? "on" : "off", d.st.sign, u.st.sign, d.st.tip,
                     d.st.blank, d.pics.size(), u.pics.size(), same_pictures(u.pics, d.pics, 0, 1) ? "yes" : "no");
    }
  }
  {
    const std::vector<cf> up = on_a_carrier(moving_stripes(0.8), 6, above), down = over(up);
    const Watched u = watch(up, tuned), d = watch(down, -tuned);
    const bool ok = u.st.sign > 0 && d.st.sign < 0 && u.st.filter_mhz >= 7 && d.st.filter_mhz == u.st.filter_mhz &&
                    d.st.lines_locked == u.st.lines_locked && d.st.losses == u.st.losses &&
                    same_pictures(u.pics, d.pics, 0, 1);
    CHECK(ok);
    if (shown(ok))
      std::fprintf(stderr, "  upside down, carrier 6 dB over the noise: filter %.0f MHz (upright %.0f), lines locked "
                   "%llu (upright %llu), %zu pictures (upright %zu), the same: %s\n", d.st.filter_mhz, u.st.filter_mhz,
                   (unsigned long long)d.st.lines_locked, (unsigned long long)u.st.lines_locked, d.pics.size(),
                   u.pics.size(), same_pictures(u.pics, d.pics, 0, 1) ? "yes" : "no");
  }
  // ... and the filter's middle by itself: 1.75 sync depths above the tip for an upright signal, at minus that
  // for one upside down
  for (const float sign : {+1.f, -1.f}) {
    ChannelFilter f(kFs, kFs, 0);
    for (int i = 0; i < 100; i++) f.steer({false, 15, -1.f, 1.f, 2.f, sign}, 65536 / kFs);
    f.retune();
    CHECK(f.in_use().width == 12 && f.in_use().centre == sign * 2.5f);
  }
}

// ... and a signal acquired upside down that is the right way up after it. A VTX that was just powering up passed
// acquisition with its sync at the wrong end (2026-12-06: "sync high end ... score 0.44"); once its picture was
// there, the grid found the picture's bright parts for pulses, re-phased from one to the next, and the lock was never
// given up: a grey flicker until the channel was changed. Here the first 0.1 s of a clean signal in colour are
// upside down (acquired as such, rightly), and the rest upright: the decoder sees that it is plainly the other way up
// now (UpsideDown, acquire.h), acquires it again within a few tenths of a second, and from half a second on every
// picture is there, in its place, the last 8 the upright signal's to a rounding.
static void acquired_upside_down_then_upright() {
  const double above = 1.5, tuned = above - 1.0;  // as above
  const Signal s = coloured(1.2, 1.0);
  Signal f = s;
  for (size_t i = 0; i < static_cast<size_t>(0.1 * kFs); i++) f.d[i] = -f.d[i];
  const Watched up = watch(on_a_carrier(s, 99, above), tuned), w = watch(on_a_carrier(f, 99, above), tuned);
  const DecoderStats &st = w.st;
  const std::vector<Picture> after = begun(w.pics, 0.5);
  const size_t due = begun(up.pics, 0.5).size(), placed = in_place(up.pics, after);
  const bool ok = st.losses == 1 && st.acquisitions == 2 && st.sign > 0 && st.colour && st.lock_recent > 0.9f &&
                  after.size() == due && placed == due && same_pictures(up.pics, w.pics, 8, 3);
  CHECK(ok);
  if (shown(ok))
    std::fprintf(stderr, "  acquired upside down, then upright: %llu losses, %llu acquisitions, sign %+.0f, lock %.2f; "
                 "%zu pictures in all (upright %zu), from 0.5 s %zu of %zu, %zu in place, the last 8 the same: %s\n",
                 (unsigned long long)st.losses, (unsigned long long)st.acquisitions, st.sign, st.lock_recent,
                 w.pics.size(), up.pics.size(), after.size(), due, placed,
                 same_pictures(up.pics, w.pics, 8, 3) ? "yes" : "no");
}

// The adapter's 10 MHz channel at 10 MS/s (the analog rate setting's 10): the stream low-passed (-6 dB at edge_hz) and
// every other sample kept.
static std::vector<cf> ten_msps(const std::vector<cf> &x, double edge_hz) {
  constexpr int kTaps = 63;  // (a Hann-windowed sinc)
  std::vector<float> h(kTaps);
  for (int i = 0; i < kTaps; i++) {
    const double k = i - kTaps / 2, fc = edge_hz / kFs;
    const double w = 0.5 - 0.5 * std::cos(2 * M_PI * (i + 0.5) / kTaps);
    h[i] = static_cast<float>((k == 0 ? 2 * fc : std::sin(2 * M_PI * fc * k) / (M_PI * k)) * w);
  }
  std::vector<cf> x10(x.size() / 2);
  for (size_t j = 0; j < x10.size(); j++) {
    cf a{};
    for (int i = 0; i < kTaps; i++) {
      const long at = static_cast<long>(2 * j) - i;
      if (at >= 0) a += h[i] * x[static_cast<size_t>(at)];
    }
    x10[j] = a;
  }
  return x10;
}

// The channel at 10 MS/s (flat to +-4.4 MHz). The front end brings it up to 20 MS/s before its mixer: the decoder locks and reads the same
// levels as from the same signal at 20 MS/s, with the carrier off the chip's centre too, and draws as many pictures.
// Where the whole swing (here -2..+4 MHz of the carrier) fits the channel, the pictures' brightness is 20 MS/s's
// (within 3.5 levels a pixel on average; at 10 MS/s straight through: 4.6 clean, 19 with noise). The colour is not
// compared: the narrow channel changes it (FilterColour::set_chip).
static void ten_msps_decodes_as_twenty() {
  const Signal s = moving_stripes(0.8);
  for (const double cnr : {99.0, 6.0}) {
    for (const double above : {0.0, 1.0, -1.5}) {
      const std::vector<cf> x = on_a_carrier(s, cnr, above);
      const std::vector<cf> x10 = ten_msps(x, 4.7e6);
      const Watched w20 = watch(x, above), w10 = watch(x10, above, DecoderOpts{}, PictureOpts{}, 10e6);
      double diff = 0;  // the last 10 pictures' brightness, mean difference a pixel
      size_t nd = 0;
      for (size_t i = 1; i <= 10 && i <= std::min(w10.pics.size(), w20.pics.size()); i++) {
        const std::vector<uint8_t> &a = w10.pics[w10.pics.size() - i].px, &b = w20.pics[w20.pics.size() - i].px;
        for (size_t k = 0; k + 3 < a.size(); k += 4)
          diff += std::abs((a[k] + a[k + 1] + a[k + 2]) - (b[k] + b[k + 1] + b[k + 2])) / 3.0, nd++;
      }
      diff /= static_cast<double>(std::max<size_t>(nd, 1));
      const bool ok = w10.st.losses == 0 && w10.st.lock_recent > 0.95f && std::fabs(w10.st.tip - w20.st.tip) < 0.1f &&
                      std::fabs(w10.st.blank - w20.st.blank) < 0.1f && w10.pics.size() + 1 >= w20.pics.size() &&
                      w10.pics.size() <= w20.pics.size() + 1 && nd > 0 && (above != -1.5 || diff < 3.5);
      CHECK(ok);
      if (shown(ok))
        std::fprintf(stderr, "  carrier %.0f dB over the noise, %+.1f MHz: 10 MS/s lock %.2f tip %.2f blank %.2f, %zu "
                     "pictures, %llu losses, brightness %.1f levels off; 20 MS/s tip %.2f blank %.2f, %zu pictures\n", cnr,
                     above, w10.st.lock_recent, w10.st.tip, w10.st.blank, w10.pics.size(),
                     (unsigned long long)w10.st.losses, diff, w20.st.tip, w20.st.blank, w20.pics.size());
    }
  }
}

// A swing that does not fit the channel at 10 MS/s (seam.h): the sync tip 5.2 MHz from the chip's centre comes in at the
// other end of the band, as white, and is put back where it was. Below the band, and above it (upside down). A PAL camera
// on R4 did this (rec/pal-10): the lines were lost all the time.
// And whenever the transmitter comes on: acquisition may be through its stretch before the cut has moved. And with the
// decoder behind by a few blocks, or a full queue of them: those are of before the move.
static void a_tip_past_the_edge_of_ten_msps() {
  const Signal s = moving_stripes(0.6);
  for (const double side : {-1.0, 1.0}) {
    std::vector<cf> x = on_a_carrier(s, 99, -3.2);
    if (side > 0)
      for (cf &v : x) v = std::conj(v);
    const Watched w20 = watch(x, side * 3.2);
    const std::vector<cf> x10 = ten_msps(x, 5.6e6);
    for (const auto &[on_ms, late] : {std::pair{0, 0}, {7, 0}, {14, 0}, {21, 0}, {28, 0}, {35, 0}, {42, 0}, {49, 0}, {56, 0},
                                      {0, 5}, {21, 5}, {42, 5}, {0, 128}, {21, 128}, {42, 128}}) {
      std::vector<cf> y;
      Noise rnd{0x9e3779b97f4a7c15ull};
      for (int i = 0; i < on_ms * 10000; i++) {
        const auto [a, b] = rnd.normal2(1e-3);
        y.push_back(cf(static_cast<float>(a), static_cast<float>(b)));
      }
      y.insert(y.end(), x10.begin(), x10.end());
      const Watched w10 = watch(y, side * 3.2, DecoderOpts{}, PictureOpts{}, 10e6, static_cast<size_t>(late));
      const bool ok = w10.st.losses <= 1 && w10.st.rephases <= 1 && w10.st.lock_recent > 0.95f &&
                      std::fabs(w10.st.tip - w20.st.tip) < 0.15f && std::fabs(w10.st.blank - w20.st.blank) < 0.15f &&
                      w10.pics.size() + 8 >= w20.pics.size();
      CHECK(ok);
      if (shown(ok))
        std::fprintf(stderr, "  tip at %+.1f MHz, on at %d ms, %d blocks late: 10 MS/s lock %.2f tip %.2f blank %.2f, %zu pictures, %llu "
                     "losses, %llu re-phases; 20 MS/s tip %.2f blank %.2f, %zu pictures\n", side * 5.2, on_ms, late,
                     w10.st.lock_recent, w10.st.tip, w10.st.blank, w10.pics.size(), (unsigned long long)w10.st.losses,
                     (unsigned long long)w10.st.rephases, w20.st.tip, w20.st.blank, w20.pics.size());
    }
  }
}

// A bright PAL picture 8.2 MHz wide at 10 MS/s: the room between white and the tip is no wider than that between the tip and
// black, and the cut still goes to the first. With the tip inside the band (4.2 MHz from the chip's centre) the lock is left
// alone from beginning to end; past its edge (5.2) it comes as soon as the cut has moved. The carrier is where a scan puts
// it, 4.6 MHz over the tip.
static void a_bright_picture_keeps_its_tip_at_ten_msps() {
  const auto bright = [](Signal &s, int64_t, double at) {
    for (int k = 0; k < 10; k++) {
      s.put(at + (11 + 5 * k) * kUs, at + (15 + 5 * k) * kUs, 3.5f + 0.1f * static_cast<float>(k));
      s.put(at + (15 + 5 * k) * kUs, at + (16 + 5 * k) * kUs, 6.2f);
    }
  };
  const Signal s = video(1.5, on_the_grid, bright, kPalTv);
  for (const double tip : {-4.2, -5.2}) {
    const std::vector<cf> x10 = ten_msps(on_a_carrier(s, 25, tip - kTip), 5.6e6);
    for (const int from : {0, 100, 200, 300, 400, 500}) {  // (samples: a line is 640)
      const Watched w = watch({x10.begin() + from, x10.end()}, tip + 4.6, DecoderOpts{}, PictureOpts{}, 10e6);
      const bool ok = w.st.losses == 0 && w.st.rephases == 0 && w.st.lock_recent > 0.95f && w.st.sign > 0 &&
                      std::fabs(w.st.tip + 4.6f) < 0.15f && w.pics.size() >= (tip > -5 ? 71u : 67u);
      CHECK(ok);
      if (shown(ok))
        std::fprintf(stderr, "  tip at %.1f MHz, from sample %d: lock %.2f tip %.2f, %zu pictures, %llu losses, %llu "
                     "re-phases\n", tip, from, w.st.lock_recent, w.st.tip, w.pics.size(), (unsigned long long)w.st.losses,
                     (unsigned long long)w.st.rephases);
    }
  }
}

// The 10 MHz channel takes most of a PAL burst where blanking lies near its edge (rec/pal-10: 9 % of the sync depth is
// left, of 31 at 20 MS/s), and the colour killer goes by what it leaves (FilterColour::left_by_chip): every row is in colour,
// from a camera whose burst is weaker as well (as long as the noise leaves it steady: 12 dB is too little for that one).
// Without a burst there is none, from the noise either.
static void a_burst_cut_by_the_ten_msps_channel_keeps_the_colour() {
  for (const auto &[burst, cnrs] : {std::pair{1.0, std::array{99.0, 12.0, 8.0}}, {0.6, {99.0, 25.0, 18.0}}, {0.0, {99.0, 12.0, 5.0}}}) {
    const double burst_mhz = burst;
    const Signal s = video(0.8, on_the_grid, [burst_mhz](Signal &g, int64_t line, double at) {
      const double swing = line % 2 ? M_PI / 4 : -M_PI / 4;
      wave(g, at, 5.6, 7.8, 283.75, burst_mhz, M_PI + swing);
      if (burst_mhz > 0) wave(g, at, 10.5, 62.0, 283.75, 0.6, M_PI / 2);
    }, kPalTv);
    for (const double cnr : cnrs) {
      const Watched w = watch(ten_msps(on_a_carrier(s, cnr, -5.2 - kTip), 5.6e6), -5.2 + 4.6, DecoderOpts{}, PictureOpts{}, 10e6);
      size_t rows = 0, in_colour = 0;  // of the last 10 pictures' middle
      for (size_t k = 1; k <= 10 && k <= w.pics.size(); k++) {
        const std::vector<uint8_t> &px = w.pics[w.pics.size() - k].px;
        const size_t width = 720, h = px.size() / 4 / width;
        for (size_t y = h / 8; y < 7 * h / 8; y++, rows++) {
          bool any = false;
          for (size_t x = width / 4; x < 3 * width / 4 && !any; x++) {
            const uint8_t *c = &px[4 * (y * width + x)];
            any = std::abs(c[0] - c[1]) > 3 || std::abs(c[2] - c[1]) > 3;
          }
          in_colour += any;
        }
      }
      const double share = static_cast<double>(in_colour) / static_cast<double>(std::max<size_t>(rows, 1));
      const bool ok = rows > 0 && w.st.losses == 0 && (burst > 0 ? share > 0.99 : share == 0);
      CHECK(ok);
      if (shown(ok))
        std::fprintf(stderr, "  burst %.1f MHz, carrier %.0f dB over the noise: %.1f %% of the rows in colour, lock %.2f, sync snr "
                     "%.0f, %llu losses\n", burst, cnr, 100 * share, w.st.lock_recent, w.st.sync_snr, (unsigned long long)w.st.losses);
    }
  }
}

// The ridge demodulator by itself (ridge.h), on a line made here: a sync pulse, a porch and three flat stretches of
// picture, the same every line, as a frequency; white noise over the whole stream. At a carrier 3 dB over the noise in
// 7 MHz the discriminator's output, even averaged over 16 samples, is off by most of a MHz; the ridge is in and
// follows the picture to a fraction of that. On a clean signal it stays out, and what comes back is the
// discriminator's own output, kDelay samples late.
static void the_ridge_reads_what_the_discriminator_cannot() {
  constexpr int kLine = 1271, kLines = 400;
  const auto level = [](int at) { return at < 94 ? -2.0f : at < 190 ? -0.9f : at < 600 ? 0.5f : at < 900 ? -0.5f : 1.5f; };
  for (const double cnr : {3.0, 40.0}) {
    std::mt19937 rng(7);
    // (the noise over all 20 MHz, as the adapter gives it: the 7 MHz around the carrier hold 7/20 of it)
    std::normal_distribution<float> noise(0.f, static_cast<float>(std::sqrt(0.5 * 20 / 7 / std::pow(10, cnr / 10))));
    const size_t n = static_cast<size_t>(kLine) * kLines;
    std::vector<float> r(n), q(n), d(n), want(n);
    double ph = 0;
    cf last{1, 0};
    for (size_t j = 0; j < n; j++) {
      want[j] = level(static_cast<int>(j % kLine));
      ph += 2 * M_PI * want[j] * 1e6 / kFs;
      const cf x = cf(static_cast<float>(std::cos(ph)), static_cast<float>(std::sin(ph))) + cf(noise(rng), noise(rng));
      r[j] = x.real(), q[j] = x.imag();
      d[j] = static_cast<float>(std::arg(x * std::conj(last)) * kFs / (2 * M_PI) / 1e6);
      last = x;
    }
    const std::vector<float> disc = d;
    Ridge ridge(kFs);
    ridge.set_line(kLine, 262);
    const int lengths[] = {4096, 1000, 50, 77, 3000};  // (uneven, down to fewer samples than four hops span)
    for (size_t j = 0, k = 0, m; j < n; j += m, k++) {
      m = std::min<size_t>(lengths[k % 5], n - j);
      ridge.run(&r[j], &q[j], &d[j], static_cast<int>(m), 0, true);
    }
    // the picture's flat stretches of the later lines, clear of their edges
    double off = 0, off_disc = 0, same = 0;
    size_t m = 0;
    for (size_t j = static_cast<size_t>(kLine) * 100; j + Ridge::kDelay < n; j++) {
      const int at = static_cast<int>(j % kLine);
      if (at < 230 || (at > 560 && at < 640) || (at > 860 && at < 940) || at > 1230) continue;
      float mean = 0;
      for (int k = -8; k < 8; k++) mean += disc[j + k] / 16;
      off += std::pow(d[j + Ridge::kDelay] - want[j], 2), off_disc += std::pow(mean - want[j], 2);
      same += std::fabs(d[j + Ridge::kDelay] - disc[j]);
      m++;
    }
    off = std::sqrt(off / m), off_disc = std::sqrt(off_disc / m), same /= m;
    const bool ok = cnr < 10 ? ridge.in() && off < 0.25 && off_disc > 2 * off : !ridge.in() && same == 0;
    CHECK(ok);
    if (shown(ok))
      std::fprintf(stderr, "  carrier %.0f dB over the noise: ridge %s, off by %.2f MHz rms (the discriminator over 16 samples "
                   "%.2f), %.3f MHz from the discriminator's own, strongest bin %.0f over the noise\n", cnr,
                   ridge.in() ? "in" : "out", off, off_disc, same, ridge.peak());
  }
}

// Every case, in the order they are run in (cases.h; ctest has an entry for each: native/CMakeLists.txt).
static const TestCase kCases[] = {
    KP_CASE(the_fold_finds_the_hsync),
    KP_CASE(noisy_by_how_much_of_the_time),
    KP_CASE(the_channel_filter_stays_through_a_wavering_sync),
    KP_CASE(a_weak_start_gets_the_narrower_filter),
    KP_CASE(a_clean_depth_sizes_the_filter),
    KP_CASE(the_grid_is_held_through_a_fade),
    KP_CASE(a_weak_signal_from_the_start),
    KP_CASE(nothing_for_a_moment_and_for_long),
    KP_CASE(a_dropout_is_coasted_through),
    KP_CASE(a_block_missing_from_a_weak_signal),
    KP_CASE(a_clean_signal_reads_clean),
    KP_CASE(a_noisy_signal_keeps_its_colour),
    KP_CASE(a_noisy_signals_brightness_with_the_comb_off),
    KP_CASE(a_noisy_signal_gets_a_channel_filter),
    KP_CASE(a_weak_signal_is_cleaner_with_fpvdroids_three),
    KP_CASE(torn_lines_are_counted_without_holding_them),
    KP_CASE(clicks_go_and_posts_stay),
    KP_CASE(a_weak_picture_has_fewer_clicks),
    KP_CASE(short_dips_leave_the_brightness),
    KP_CASE(another_sync_depth_is_learnt),
    KP_CASE(the_marks_wait_for_the_clicks_repair),
    KP_CASE(a_weak_signal_keeps_its_contrast_without_the_boost),
    KP_CASE(a_hole_tears_no_line_with_the_boost),
    KP_CASE(the_ridge_takes_over_under_the_follower),
    KP_CASE(the_noise_filter_takes_pals_grain_as_ntscs),
    KP_CASE(a_fade_leaves_no_lock_beside_the_signal),
    KP_CASE(a_weak_signal_under_its_tuning_is_acquired),
    KP_CASE(the_filter_takes_of_a_colour_by_its_brightness),
    KP_CASE(the_colour_is_evened_out_behind_the_filter),
    KP_CASE(a_signal_upside_down_is_the_same_picture),
    KP_CASE(acquired_upside_down_then_upright),
    KP_CASE(ten_msps_decodes_as_twenty),
    KP_CASE(a_tip_past_the_edge_of_ten_msps),
    KP_CASE(a_bright_picture_keeps_its_tip_at_ten_msps),
    KP_CASE(a_burst_cut_by_the_ten_msps_channel_keeps_the_colour),
    KP_CASE(the_ridge_reads_what_the_discriminator_cannot),
};

int main(int argc, char **argv) {
  if (std::getenv("KP_TEST_DEBUG")) set_log_debug(true);
  run_cases(kCases, argc, argv);
  std::printf("%d checks, %d failed\n", g_checks, g_failed);
  return g_failed ? 1 : 0;
}
