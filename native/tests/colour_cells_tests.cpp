// kepyur: fpvDROID's (its native/tests/colour_cells_tests.cpp, 20dc7eb, PAL's two cases of 10fafe2, and two of kepyur's).
// kp_colour_cells_tests: a noisy signal's colour in cells of the picture, by themselves (colour_cells.h; ctest:
// "colour_cells.*"), on rows made here; as the notch chain draws it, calm (line_draw.h); and PAL's in the whole decoder.
// (NTSC's there: weak_signal_tests.cpp, a_noisy_signal_keeps_its_colour.)
//
//   kp_colour_cells_tests              every case; exits 1 if any fails
//   kp_colour_cells_tests NAME...      those cases alone (--list: their names), as ctest runs them: an entry a case
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <vector>

#include "cases.h"
#include "colour_cells.h"
#include "decoder_tests.h"
#include "filter_colour.h"
#include "line_draw.h"

constexpr int kWidth = 720, kRows = 240, kBefore = 56, kAfter = 24;  // (the separator's margins)
constexpr float kScale = 0.8f;  // the row's units to U and V's

// Fields of a picture whose colour is at(field, row, x) (U and V), with noise of rms sd on each of the two, of so many
// pixels' width: as the colour filter leaves it, 5 pixels alike. The cells have every second pixel of it.
struct Fields {
  ColourCells<Lanes32> cells;
  Noise noise{0x9e3779b97f4a7c15ull};
  std::function<cf(int, int, int)> at;
  double sd;
  int field = 0;
  std::vector<cf> out;    // the picture's rows as they were drawn, U and V, at every second pixel
  Fields(std::function<cf(int, int, int)> at_, double sd_) : at(std::move(at_)), sd(sd_), out(kWidth * kRows) {
    cells.set_width(kWidth);
  }
  void next() {
    std::vector<float> u((kBefore + kWidth + kAfter) / 2), v(u.size());
    for (int k = 0; k < kRows; k++) {
      cf n{};
      for (size_t i = 0; i < 2 * u.size(); i++) {
        if (i % 5 == 0) {
          const auto [a, b] = noise.normal2(sd);
          n = cf(static_cast<float>(a), static_cast<float>(b));
        }
        const cf z = (at(field, k, static_cast<int>(i) - kBefore) + n) / kScale;
        if (i % 2 == 0) u[i / 2] = z.real(), v[i / 2] = z.imag();
      }
      cells.smooth(&u[kBefore / 2], &v[kBefore / 2], kScale, static_cast<float>(2 * sd * sd / (kScale * kScale)),
                   static_cast<uint64_t>(field) + 1, k, k > 0);
      for (int x = 0; x < kWidth; x += 2)
        out[static_cast<size_t>(k) * kWidth + x] = kScale * cf(u[(kBefore + x) / 2], v[(kBefore + x) / 2]);
    }
    field++;
  }
  // How far the last field drawn is from want(row, x), rms, over rows and pixels [.., ..).
  double off(const std::function<cf(int, int)> &want, int row0 = 0, int row1 = kRows, int x0 = 0,
             int x1 = kWidth) const {
    double sum = 0;
    for (int k = row0; k < row1; k++)
      for (int x = x0; x < x1; x += 2) sum += std::norm(out[static_cast<size_t>(k) * kWidth + x] - want(k, x));
    return std::sqrt(sum / ((row1 - row0) * (x1 - x0) / 2));
  }
  cf mean(int row0, int row1, int x0, int x1) const {
    cf sum{};
    for (int k = row0; k < row1; k++)
      for (int x = x0; x < x1; x += 2) sum += out[static_cast<size_t>(k) * kWidth + x];
    return sum / static_cast<float>((row1 - row0) * (x1 - x0) / 2);
  }
};

// Four broad bars of colour under noise half as large again as the colours: a tenth of the noise is left in the bars'
// middles after ten fields (0.09), the colours have three quarters of their strength and more (0.78: they are drawn
// paler the less sure they are), and the bars are where they were: the colour changes from one bar's to the next
// within 20 pixels. The field before says as much as the rows above do: at the top of the picture, where there are
// few of those, less of the first field's noise is left by the tenth (0.83 of it).
static void a_noisy_picture_keeps_its_colours() {
  static const cf kBars[4] = {{0.15f, 0.1f}, {-0.1f, 0.2f}, {0.05f, -0.15f}, {-0.15f, -0.1f}};
  const auto bars = [](int, int, int x) { return kBars[std::clamp(x, 0, kWidth - 1) / (kWidth / 4)]; };
  Fields f(bars, 0.2);
  const auto at_the_top = [&] {
    return f.off([&](int, int) { return f.mean(0, 6, 24, kWidth / 4 - 24); }, 0, 6, 24, kWidth / 4 - 24);
  };
  f.next();
  const double first = at_the_top();
  for (int i = 1; i < 10; i++) f.next();
  const double tenth = at_the_top();
  double noise = 0, strength = 1, edge = 0;
  for (int b = 0; b < 4; b++) {
    const int x0 = b * kWidth / 4 + 24, x1 = (b + 1) * kWidth / 4 - 24;
    const cf m = f.mean(0, kRows, x0, x1);
    noise = std::max(noise, f.off([&](int, int) { return m; }, 0, kRows, x0, x1));
    strength = std::min<double>(strength, (m * std::conj(kBars[b])).real() / std::norm(kBars[b]));
    if (b < 3) {
      const int at = (b + 1) * kWidth / 4;
      edge = std::max<double>(edge, std::abs(f.mean(0, kRows, at + 16, at + 24) - f.mean(0, kRows, at + 40, at + 80)) /
                                        std::abs(kBars[b + 1] - kBars[b]));
    }
  }
  const bool ok = noise < 0.11 * 0.283 && strength > 0.72 && edge < 0.15 && tenth < 0.9 * first;
  CHECK(ok);
  if (shown(ok))
    std::fprintf(stderr,
                 "  noise larger than the colours: %.3f of it left (rms), the colours at %.2f and over, %.2f of the step "
                 "still to go 16 to 24 pixels past an edge; at the top %.2f of the first field's noise\n",
                 noise / 0.283, strength, edge, tenth / first);
}

// The light changes: the whole picture goes from one colour to another at once (a red light flashing at 7 Hz, four
// fields a flash). By the second field after it, nine tenths of the way
// (0.89; fpvDROID's cells 0.91: colour_cells.h, kOwnNoise).
static void a_change_of_the_light_is_followed() {
  const cf kA{0.05f, -0.05f}, kB{-0.05f, 0.25f};
  Fields f([&](int field, int, int) { return field < 12 ? kA : kB; }, 0.1);
  for (int i = 0; i < 12; i++) f.next();
  double way[2];
  for (double &w : way) {
    f.next();
    w = ((f.mean(0, kRows, 0, kWidth) - kA) * std::conj(kB - kA)).real() / std::norm(kB - kA);
  }
  const bool ok = way[0] > 0.7 && way[1] > 0.88;
  CHECK(ok);
  if (shown(ok))
    std::fprintf(stderr, "  the light changes: %.3f of the way in the first field, %.3f in the second\n", way[0],
                 way[1]);
}

// A weak spell, clean fields between, which do not come here, and another weak spell, in another colour: nothing of the
// first one's is left in it, its first field is what it is with no spell before. (A row's last field was taken for the
// one before, however long ago it was: the second spell began in the first one's colours.) After one field missed, what
// was there two fields ago still counts.
static void what_a_row_had_long_ago_is_forgotten() {
  const cf kA{0.1f, 0.15f}, kB{-0.1f, -0.15f};
  const auto way = [&](int before, int missed) {  // how much of kB the first field has after `before` fields of kA
    Fields f([&](int field, int, int) { return field < before ? kA : kB; }, 0.3);
    for (int i = 0; i < before; i++) f.next();
    f.field += missed;
    f.next();
    return (f.mean(0, kRows, 0, kWidth) * std::conj(kB)).real() / std::norm(kB);
  };
  const double none = way(0, 0), long_ago = way(12, 40), just_now = way(12, 1);
  const bool ok = none > 0.5 && std::fabs(long_ago - none) < 0.03 && just_now < 0.6 * none;
  CHECK(ok);
  if (shown(ok))
    std::fprintf(stderr,
                 "  another colour 40 fields after a weak spell: %.2f of its strength in the first field, %.2f with no "
                 "spell before; 1 field after it %.2f\n", long_ago, none, just_now);
}

// A row with next to no noise is left as it is, fine detail and all; and where there is noise alone, nothing of it is
// drawn as strong colour.
static void little_noise_leaves_the_detail_and_noise_alone_is_pale() {
  const auto fine = [](int, int k, int x) {
    return cf(0.1f + 0.1f * std::sin(static_cast<float>(x) * 0.7f),
              k % 2 ? 0.1f : -0.1f * std::cos(static_cast<float>(x) * 0.45f));
  };
  Fields f(fine, 0.002);
  for (int i = 0; i < 4; i++) f.next();
  const double off = f.off([&](int k, int x) { return fine(0, k, x); });
  Fields g([](int, int, int) { return cf{}; }, 0.4);
  for (int i = 0; i < 10; i++) g.next();
  const double left = g.off([](int, int) { return cf{}; });
  const bool ok = off < 0.02 && left < 0.1 * 0.566;
  CHECK(ok);
  if (shown(ok))
    std::fprintf(stderr,
                 "  fine detail with next to no noise: %.4f off (rms; it is 0.1 high); noise alone: %.3f of it left\n",
                 off, left / 0.566);
}

// Rows drawn by the notch chain (line_draw.h), PAL's: what is drawn takes of the colour of the row right above alone, and
// only if that was drawn the same way. Two red rows as they come, then calm ones that turn blue half way: the first as it
// comes after them is as blue as they are (and not half red, of the last one drawn so, 188 rows up); and so is one after a
// row that did not come, whatever was drawn above that.
static void a_row_takes_colour_from_the_one_above_alone() {
  const FilterColour none(kFs);
  LineDrawer drawer(kWidth, kFs, none);
  drawer.set_std(kPal);
  std::vector<uint32_t> pixels(kWidth);
  const cf red{0.05f, -0.25f}, blue{-0.3f, 0.05f};  // (the colour ring's, on the reference)
  const auto drawn = [&](int64_t k, cf colour, bool calm) {
    SampleRings R;
    R.n = R.w = 2000;
    std::fill(R.luma.begin(), R.luma.end(), 1.5f);
    std::fill(R.chroma.begin(), R.chroma.end(), colour);
    LineInfo l;
    l.ls = 100, l.k = k, l.field = 0;
    l.colour.on = true, l.colour.size = 0.5f;
    if (calm) l.colour.calm = {0.1f, 3};
    drawer.draw(pixels.data(), R, l, {+1, kTip, kBlank, 0});
    return pixels[kWidth / 2];
  };
  drawn(10, red, false);
  drawn(11, red, false);
  uint32_t calm = 0;
  for (int64_t k = 12; k < 200; k++) calm = drawn(k, k < 100 ? red : blue, true);
  const uint32_t after = drawn(200, blue, false), next = drawn(201, blue, false);
  drawn(202, red, false);
  const uint32_t after_gap = drawn(204, blue, false);
  const bool ok = calm == next && after == next && after_gap == next;
  CHECK(ok);
  if (shown(ok))
    std::fprintf(stderr, "  blue rows: calm %06x, the first as it comes %06x, the next %06x, one after a row that did not come %06x\n",
                 calm & 0xffffff, after & 0xffffff, next & 0xffffff, after_gap & 0xffffff);
}

// A noisy PAL signal keeps its colours through the notch chain and the comb filter: four bars of colour as they are sent,
// each within 0.06 rad of its hue, at 63 to 86 and 36 to 52 hundredths of its strength. (One is of V alone: with V not
// turned back on the lines that have it switched, there is nothing left of it.)
static void a_noisy_pal_signal_keeps_its_colours() {
  constexpr double kSeconds = 1.0;
  const Signal s = bar_video(kPalTv, kSeconds);
  for (const float sd : {1.5f, 3.f})
    for (const bool comb : {false, true}) {
      const Watched w = watched(faded(s, 0, kSeconds, 0.5f, sd), PictureOpts{.comb = comb, .noise_filter = comb}, nullptr,
                                DecoderOpts{}, 18);
      double turned = 0, least = 9, most = 0;
      for (int bar = 0; bar < 4; bar++) {  // (the fifth is white)
        std::complex<double> drawn{}, sent{};  // red and blue over green, added up over the pictures
        for (const Picture &p : w.pics) {
          const BarDrawn d = bar_drawn(p, kPalTv, bar);
          drawn += std::complex<double>(d.m.r - d.m.g, d.m.b - d.m.g);
          sent += std::complex<double>(d.r - d.g, d.b - d.g);
        }
        turned = std::max(turned, std::fabs(std::arg(drawn * std::conj(sent))));
        const double left = std::abs(drawn) / std::abs(sent);
        least = std::min(least, left);
        most = std::max(most, left);
      }
      const bool ok = w.st.colour && !w.pics.empty() && turned < 0.3 && least > 0.3 && most < 1.2;
      CHECK(ok);
      if (shown(ok))
        std::fprintf(stderr, "  PAL's bars in noise %.1f MHz, comb filter %s: colour %s, at most %.2f rad off, %.0f to "
                     "%.0f %% of their strength (%zu pictures)\n", sd, comb ? "on" : "off",
                     w.st.colour ? "on" : "OFF", turned, 100 * least, 100 * most, w.pics.size());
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
    }, DecoderOpts{}, PictureOpts{});
    constexpr size_t kBlock = 4096, kEvery = 146;  // (30 ms)
    std::vector<float> block;
    size_t blocks = 0;
    for (size_t at = 0; at < s.d.size(); blocks++) {
      if (blocks > 5 * kEvery && blocks % kEvery == 0) {  // (once it has its colour)
        const size_t hole = 8192 + 37 * (blocks / kEvery);
        fe.lost(static_cast<double>(hole) / kFs);
        at += hole;
        if (at >= s.d.size()) break;
      }
      block.assign(s.d.begin() + at, s.d.begin() + std::min(s.d.size(), at + kBlock));
      at += block.size();
      fe.decode(block, kT0 + static_cast<double>(at - 1) / kFs);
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

// kepyur: a signal that is noisy at one brightness alone, as one that comes by two ways is (at that brightness its carrier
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

// Every case, in the order they are run in (cases.h; ctest has an entry for each: native/CMakeLists.txt).
static const TestCase kCases[] = {
    KP_CASE(a_noisy_picture_keeps_its_colours),
    KP_CASE(a_change_of_the_light_is_followed),
    KP_CASE(what_a_row_had_long_ago_is_forgotten),
    KP_CASE(little_noise_leaves_the_detail_and_noise_alone_is_pale),
    KP_CASE(a_row_takes_colour_from_the_one_above_alone),
    KP_CASE(a_noisy_pal_signal_keeps_its_colours),
    KP_CASE(missing_samples_leave_a_noisy_signals_colours),
    KP_CASE(noise_at_one_brightness_is_calmed_there_alone),
};

int main(int argc, char **argv) {
  run_cases(kCases, argc, argv);
  std::printf("%d checks, %d failed\n", g_checks, g_failed);
  return g_failed ? 1 : 0;
}
