// What layered/patches does to fpvDROID's decoder: kepyur's tests of the same things (colour_cells_tests.cpp,
// decoder_tests.cpp, weak_signal_tests.cpp), of that decoder and with its own signal maker. ctest: patches.CASE.
#include "../../third_party/fpvDROID/native/tests/cases.h"
#include "../../third_party/fpvDROID/native/tests/decoder_tests.h"
#include "channel_filter.h"
#include "field_rhythm.h"
#include "filter_colour.h"

constexpr int kWidth = kPictureWidth;

// The last pictures' middles, each against the one before: of a still scene, the noise (of 255).
static double change(const std::vector<Picture> &v) {
  double sum = 0;
  size_t cnt = 0;
  for (size_t k = v.size() > 8 ? v.size() - 8 : 1; k < v.size(); k++)
    for (size_t i = v[k].px.size() / 4; i < 3 * v[k].px.size() / 4; i += 4, cnt++)
      sum += std::abs(static_cast<int>(v[k].px[i + 1]) - static_cast<int>(v[k - 1].px[i + 1]));
  return cnt ? sum / static_cast<double>(cnt) : 1e9;
}

// A signal that is noisy at one brightness alone, as one that comes by two ways is (at that brightness its carrier
// falls out with itself): the bar of that brightness, its burst and the other bars clean. The bar's colour is calm all the
// same, and as strong as its neighbours', and those are what they are without the noise.
static void noise_at_one_brightness_is_calmed_there_alone() {
  constexpr double kSeconds = 0.6;
  constexpr int kNoisyBar = 2;
  for (const Tv *tv : kBothTv) {
    const Signal clean = bar_video(*tv, kSeconds);
    Signal s = clean;
    Noise noise{0x9e3779b97f4a7c15ull};
    for (size_t i = 8; i + 8 < s.d.size(); i++) {
      float level = 0;  // (over about three turns of the subcarrier)
      for (size_t j = i - 6; j <= i + 6; j++) level += clean.d[j] / 13;
      if (std::fabs(level - kBars[kNoisyBar].y) < 0.25) s.d[i] += static_cast<float>(noise.normal2(1.5).first);
    }
    const Watched w = watched(s, PictureOpts{.comb = true}), c = watched(clean, PictureOpts{.comb = true});
    const auto spread = [&](const Watched &of, int bar) {  // of red and blue over green, about the row's mean, rms
      const double from = kBar0 + kBarUs * bar + 3;
      const auto px = [&](double us) {
        return static_cast<int>(std::lround((us - tv->std.window.start_us) / tv->std.window.width_us * kWidth));
      };
      const Picture &p = of.pics.back();
      double sum = 0;
      int n = 0;
      for (int y = 100; y < 380; y++) {
        std::complex<double> m{};
        double q = 0;
        const int x0 = px(from), x1 = px(from + 4);
        for (int x = x0; x < x1; x++) {
          const uint8_t *at = p.px.data() + 4 * (static_cast<size_t>(y) * kWidth + x);
          const std::complex<double> z(at[0] - at[1], at[2] - at[1]);
          m += z / static_cast<double>(x1 - x0), q += std::norm(z) / (x1 - x0);
        }
        sum += q - std::norm(m), n++;
      }
      return std::sqrt(sum / n);
    };
    const auto strength = [&](int bar) {
      const BarDrawn d = bar_drawn(w.pics.back(), *tv, bar), e = bar_drawn(c.pics.back(), *tv, bar);
      const std::complex<double> a(d.m.r - d.m.g, d.m.b - d.m.g), b(e.m.r - e.m.g, e.m.b - e.m.g);
      return (a * std::conj(b)).real() / std::norm(b);
    };
    const double left = spread(w, kNoisyBar), kept = strength(kNoisyBar), beside = spread(w, 1) - spread(c, 1);
    const bool ok = left < 12 && kept > 0.7 && beside < 1 && std::fabs(strength(1) - 1) < 0.05;
    CHECK(ok);
    if (shown(ok))
      std::fprintf(stderr, "  %s, noisy at one brightness: its colour spread by %.1f levels, at %.2f of its strength; the bar "
                   "beside it %.1f levels more than clean, at %.2f\n", tv->std.name, left, kept, beside, strength(1));
  }
}

// kepyur: samples missing every 30 ms from a noisy signal, the decoder told each time how many (FrontEnd::lost): the bars'
// colours stay within 0.12 rad of what was sent (0.05; 0.22 with the reference left where it was). Bursts this noisy take
// longer than that to show where the reference should be: Decoder::lost, BurstLock::shifted.
static void missing_samples_leave_a_noisy_signals_colours() {
  constexpr double kSeconds = 1.0;
  for (const Tv *tv : kBothTv) {
    const Signal s = faded(bar_video(*tv, kSeconds), 0, kSeconds, 0.5f, 3.f);
    std::vector<Picture> pics;
    FrontEnd fe(kFs, 0, [&](const Frame &f) {
      if (f.finished())
        pics.push_back(Picture{std::vector<uint8_t>(f.data, f.data + static_cast<size_t>(f.width) * f.height * 4), f.times});
    }, DecoderOpts{}, PictureOpts{.comb = true});
    constexpr size_t kBlock = 4096, kEvery = 146;  // (30 ms)
    Demodulated block;
    size_t blocks = 0;
    for (size_t at = 0; at < s.d.size(); blocks++) {
      if (blocks > 5 * kEvery && blocks % kEvery == 0) {  // (once it has its colour)
        const size_t hole = 8192 + 37 * (blocks / kEvery);
        block.cut.lost = hole;
        at += hole;
        if (at >= s.d.size()) break;
      }
      block.d.assign(s.d.begin() + at, s.d.begin() + std::min(s.d.size(), at + kBlock));
      at += block.d.size();
      block.t_end = kT0 + static_cast<double>(at - 1) / kFs;
      fe.decode(block);
      block.cut = {};
    }
    double turned = 0;
    for (int bar = 0; bar < 4; bar++) {
      std::complex<double> drawn{}, sent{};
      for (size_t i = pics.size() / 3; i < pics.size(); i++) {
        const BarDrawn d = bar_drawn(pics[i], *tv, bar);
        drawn += std::complex<double>(d.m.r - d.m.g, d.m.b - d.m.g);
        sent += std::complex<double>(d.r - d.g, d.b - d.g);
      }
      turned = std::max(turned, std::fabs(std::arg(drawn * std::conj(sent))));
    }
    const bool ok = fe.stats().colour && fe.stats().losses == 0 && pics.size() > 30 && turned < 0.12;
    CHECK(ok);
    if (shown(ok))
      std::fprintf(stderr, "  %s, noisy, samples missing every 30 ms: the bars' colours at most %.2f rad off (%zu pictures)\n",
                   tv->std.name, turned, pics.size());
  }
}

// The torn lines are counted with Hold torn lines off too, for the apps' warning (radio/picture_grade.h: TornGrade), of
// every row drawn, and none is held then. A clean signal has none.
static void torn_lines_are_counted_without_holding_them() {
  const Signal s = coloured(0.8, 0.6);
  const double above = 1.5;
  for (const double cnr : {99.0, -2.0}) {
    const Watched w = watch(on_a_carrier(s, cnr, above), above, DecoderOpts{}, kComb);
    const double share = static_cast<double>(w.st.rows_torn) / static_cast<double>(std::max<uint64_t>(1, w.st.rows_drawn));
    const bool ok = w.st.rows_held == 0 && w.st.rows_drawn >= w.pics.size() * 200 && (cnr > 50 ? share == 0 : share > 0.3 && share <= 1);
    CHECK(ok);
    if (shown(ok))
      std::fprintf(stderr, "  %.0f dB: %llu of %llu rows torn, %llu held, %zu pictures\n", cnr, (unsigned long long)w.st.rows_torn,
                   (unsigned long long)w.st.rows_drawn, (unsigned long long)w.st.rows_held, w.pics.size());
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

// The noise filter takes as much of the grain out of a flat colour in PAL as in NTSC: PAL's brightness has more noise
// for the noise its bursts show (NoiseFilter::kDetailNoisePal; with NTSC's number a quarter more of the grain was left).
static void the_noise_filter_takes_pals_grain_as_ntscs() {
  const double above = 1.5;
  double left[2] = {};
  for (int k = 0; k < 2; k++) {
    const std::vector<cf> x = on_a_carrier(colour_video(*kBothTv[k], 0.5, [](double) { return Yuv{2.5, 0.3, 0.2}; }), 20, above);
    const Watched as_is = watch(x, above, DecoderOpts{}, kComb), filtered = watch(x, above, DecoderOpts{}, PictureOpts{.comb = true, .noise_filter = true});
    CHECK(as_is.pics.size() >= 10 && as_is.st.colour && filtered.st.colour);
    left[k] = change(filtered.pics) / change(as_is.pics);
  }
  const bool ok = left[0] < 0.7 && std::fabs(left[1] / left[0] - 1) < 0.1;
  CHECK(ok);
  if (shown(ok)) std::fprintf(stderr, "  20 dB: %.3f of the grain left in NTSC, %.3f in PAL\n", left[0], left[1]);
}

static void the_look_is_held_to_its_range() {
  const Look none = PictureOpts{}.look();
  CHECK(none.gain == 1 && none.offset == 0 && none.colour == 1);
  const Look low = PictureOpts{.brightness = -128, .contrast = -128, .saturation = -128}.look();
  CHECK(low.gain == 0 && low.offset == -0.5f && low.colour == 0);
  const Look high = PictureOpts{.brightness = 100, .contrast = 100, .saturation = 100}.look();
  CHECK(high.gain == 2 && high.offset == 0.5f && high.colour == 4);
}

static PictureOpts with_comb(PictureOpts p, bool comb) {
  p.comb = comb;
  return p;
}
// bar_drawn(), and what it is to be with the brightness, contrast and saturation of p
static BarDrawn bar_as(const Picture &pic, const Tv &tv, int bar, const PictureOpts &p) {
  BarDrawn d = bar_drawn(pic, tv, bar);
  const Look look = p.look();
  const double y = 0.299 * d.r + 0.587 * d.g + 0.114 * d.b, to = look.gain * y + 255 * look.offset;
  const auto as = [&](double v) { return std::clamp(to + look.colour * (v - y), 0., 255.); };
  d.r = as(d.r), d.g = as(d.g), d.b = as(d.b);
  d.off = std::max({std::fabs(d.m.r - d.r), std::fabs(d.m.g - d.g), std::fabs(d.m.b - d.b)});
  return d;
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
  for (const Tv *tv : kBothTv) {
    const Signal s = bar_video(*tv, 0.3);
    for (const bool comb : {true, false})
      for (const PictureOpts &set : kSets) {
        const Watched plain = watched(s, with_comb({}, comb)), w = watched(s, with_comb(set, comb));
        CHECK(w.pics.size() == plain.pics.size() && w.st.acquisitions == plain.st.acquisitions &&
              w.st.losses == plain.st.losses);
        if (w.pics.empty()) continue;
        for (int bar = 0; bar < 5; bar++) {
          const BarDrawn d = bar_as(w.pics.back(), *tv, bar, set);
          const bool ok = d.off < 3 && (set.saturation > -100 || d.m.tint < 1);
          CHECK(ok);
          if (shown(ok)) show_bar("adjusted", *tv, comb, set, bar, d);
        }
      }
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
      const bool ok = a > 254 && std::fabs(b - 255 * 0.7 * 6.0 / (2 * tv->white)) < 3;
      CHECK(ok);
      if (shown(ok))
        std::fprintf(stderr, "  %s, comb filter %s, over white: %.0f, with the contrast down %.0f\n", tv->std.name,
                     comb ? "on" : "off", a, b);
    }
  }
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

// A transmitter whose levels slide with its picture (decoder_tests.h: sliding), gone for 3 ms now and then: a line's sync
// is then half noise, and the levels must not go after it. A level grey field keeps its brightness, but for a few rows.
static void short_dips_leave_the_brightness() {
  const PictureOpts three{.comb = true, .hold_torn = true, .noise_filter = true, .follow_carrier = true};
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
    const Watched w = watch(x, above, {}, three), still = watch(fine, above, {}, three);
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
  const double above = 1.5;
  for (const Tv *tv : kBothTv)
    for (const float times : {0.6f, 1.5f}) {
      Signal s = video(1.0, on_the_grid, nullptr, *tv);
      for (size_t i = s.d.size() / 2; i < s.d.size(); i++) s.d[i] *= times;
      const Watched w = watch(on_a_carrier(s, 99, above), above, {}, PictureOpts{.comb = true, .follow_carrier = true});
      const auto grey = [](const Picture &p) { return static_cast<int>(p.px[4 * (240 * 720 + 360) + 1]); };
      CHECK(w.pics.size() > 40);
      if (w.pics.size() <= 40) return;
      const int before = grey(w.pics[15]), after = grey(w.pics.back());
      const bool ok = std::abs(after - before) <= 4;
      CHECK(ok);
      if (shown(ok)) std::fprintf(stderr, "  %s, the depth times %.1f: a grey of %d, and then %d\n", tv->std.name, times, before, after);
    }
}

// A PAL camera whose burst is at full size only 6.0 us after the sync's edge, as that of rec/pal-* is (the standard: from
// 5.6): the bars have their colours, no stronger. (Read from 5.55 on, 1.12 times as strong.)
static void a_late_pal_burst_leaves_the_colours_their_strength() {
  Tv late = kPalTv;
  late.burst0 = 6.0;
  for (const Tv *tv : {&kPalTv, const_cast<const Tv *>(&late)}) {
    const Watched w = watched(bar_video(*tv, 0.3), kComb);
    CHECK(!w.pics.empty());
    if (w.pics.empty()) continue;
    const double off = bars_off(w.pics.back(), *tv);
    CHECK(off < 4);
    if (shown(off < 4)) std::fprintf(stderr, "  the burst from %.1f us: the bars at most %.1f of 255 off\n", tv->burst0, off);
  }
}

// The adapter's 10 MHz channel (FilterColour::set_chip) with its middle under the carrier: both of a colour's sidebands in
// its flat part, nothing to undo; 0.8 MHz off it is not. The carrier 2 MHz above the middle: the upper sideband (5.58 MHz
// from it, past the stream's edge) at 0.02, the lower at 1, so the colour is drawn 1.96 times.
static void the_ten_mhz_channels_colour_is_given_back() {
  FilterColour f(kDecoderFs);
  f.set_std(kNtsc);
  CHECK(!f.on());
  f.set_chip(0);
  CHECK(f.on() && std::fabs(f.gain(0) - 1) < 0.01 && std::fabs(f.gain(0.2f) - 1) < 0.01 && f.gain(-0.8f) > 1.05);
  f.set_chip(-2);
  CHECK(std::fabs(f.gain(0) - 1.96) < 0.02);
}

static const TestCase kCases[] = {
    KP_CASE(the_ten_mhz_channels_colour_is_given_back),
    KP_CASE(a_weak_start_gets_the_narrower_filter),
    KP_CASE(a_clean_depth_sizes_the_filter),
    KP_CASE(short_dips_leave_the_brightness),
    KP_CASE(another_sync_depth_is_learnt),
    KP_CASE(a_late_pal_burst_leaves_the_colours_their_strength),
    KP_CASE(noise_at_one_brightness_is_calmed_there_alone),
    KP_CASE(missing_samples_leave_a_noisy_signals_colours),
    KP_CASE(torn_lines_are_counted_without_holding_them),
    KP_CASE(a_wrong_rhythm_is_unlearnt),
    KP_CASE(the_noise_filter_takes_pals_grain_as_ntscs),
    KP_CASE(the_look_is_held_to_its_range),
    KP_CASE(the_picture_is_adjusted_as_asked),
    KP_CASE(contrast_down_brings_back_what_was_over_white),
};

int main(int argc, char **argv) {
  run_cases(kCases, argc, argv);
  std::printf("%d checks, %d failed\n", g_checks, g_failed);
  return g_failed ? 1 : 0;
}
