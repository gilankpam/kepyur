// The apps' decoder (layered/analog_decoder.h): what is ours around fpvDROID's, on signals the tests make themselves.
// ctest: layered.CASE.
#include <complex>
#include <random>

#include "cases.h"
#include "decoder_tests.h"
#include "../layered/analog_decoder.h"

namespace {
constexpr size_t kBank = 8192;

// The signal on a carrier hz from the middle of a stream of fs, 1000 counts large; noise: so much on I and on Q.
std::vector<cf> on_air(const Signal &s, double fs, double hz, float noise = 0) {
  std::mt19937 rng(3);
  std::normal_distribution<float> nd(0.f, 1.f);
  std::vector<cf> x(static_cast<size_t>(static_cast<double>(s.d.size()) * fs / kDecoderFs));
  double at = 0;
  const int fine = static_cast<int>(40e6 / fs);  // (the phase in steps of 40 MS/s)
  for (size_t i = 0; i < x.size(); i++) {
    for (int k = 0; k < fine; k++) at = std::remainder(at + 2 * M_PI * (s.d[(i * static_cast<size_t>(fine) + static_cast<size_t>(k)) / 2] * 1e6 + hz) / 40e6, 2 * M_PI);
    x[i] = std::polar(1000.f, static_cast<float>(at));
    if (noise > 0) x[i] += cf(noise * nd(rng), noise * nd(rng));
  }
  return x;
}

struct Seen {
  std::vector<std::vector<uint8_t>> pics;
  DecoderStats st;
  int restarts = 0;
};
// x through it a bank at a time. lose: so many samples from `at` on do not come; told: and it is said so.
Seen watch(const std::vector<cf> &x, double fs, double hz, bool boost, size_t at = 0, size_t lose = 0, bool told = true) {
  Seen seen;
  AnalogDecoder dec(fs, hz, [&](const Frame &f) { seen.pics.emplace_back(f.data, f.data + f.width * f.height * 4); }, {.boost = boost});
  AnalogDecoder::Block b;
  Missing ahead;
  for (size_t i = 0; i < x.size();) {
    if (lose && i >= at) i += lose, ahead.seconds = told ? static_cast<double>(lose) / fs : 0, lose = 0;
    if (i >= x.size()) break;
    const size_t n = std::min(kBank, x.size() - i);
    dec.demod(x.data() + i, n, b, std::exchange(ahead, {}));
    dec.decode(b);
    i += n;
  }
  seen.st = dec.stats(), seen.restarts = dec.restarts();
  return seen;
}

// 10 MS/s: a picture, also of a transmitter whose sync tip lies past the band's edge and comes in at the other (seam.h).
void ten_ms_has_a_picture() {
  for (const Tv *tv : kBothTv)
    for (const double hz : {0.0, -3e6}) {
      const Seen seen = watch(on_air(video(0.8, on_the_grid, nullptr, *tv), 10e6, hz), 10e6, hz, false);
      CHECK(!seen.st.acquiring && seen.st.lock_recent > 0.9f);
      CHECK(static_cast<double>(seen.pics.size()) > tv->fields(0.8 - 0.3));
    }
}

// What the adapter's 10 MHz channel leaves of a stream of 20 MS/s, at 10: flat to 4.8 MHz from its middle, nothing past 5.9.
std::vector<cf> narrowed(const std::vector<cf> &x) {
  constexpr int kTaps = 63;  // (a Hann-windowed sinc)
  float h[kTaps];
  for (int i = 0; i < kTaps; i++) {
    const double k = i - kTaps / 2, fc = 5.6 / 20;
    h[i] = static_cast<float>((k == 0 ? 2 * fc : std::sin(2 * M_PI * fc * k) / (M_PI * k)) * (0.5 - 0.5 * std::cos(2 * M_PI * (i + 0.5) / kTaps)));
  }
  std::vector<cf> y(x.size() / 2);
  for (size_t j = kTaps; j < y.size(); j++)
    for (size_t i = 0; i < kTaps; i++) y[j] += h[i] * x[2 * j - i];
  return y;
}

// A signal that reaches the antenna by two ways, so that its sync comes in stronger than its picture, fades to 4 dB under
// the noise and is back. The filter and the levels can be beside it by then, each holding the other there: the front end is
// made anew (stuck_lock.h), and the picture is back. In a fade that lasts nothing starts over. The counts go on over a new
// front end: one that began at 0 again had the picture called torn for half a second (TornGrade).
void a_fade_leaves_no_lock_beside_the_signal() {
  const std::vector<cf> direct = on_air(bar_video(kPalTv, 2.6), 20e6, 1.5e6);
  std::vector<cf> clean(direct.size());
  double power = 0;
  for (size_t i = 2; i < clean.size(); i++) {
    clean[i] = direct[i] - 0.85f * direct[i - 2];  // (the way round 30 m longer, and turned)
    power += std::norm(clean[i]) / static_cast<double>(clean.size());
  }
  int restarts = 0;
  for (const auto &[to, seed] : {std::pair{0.8, 0u}, {0.85, 1u}, {0.9, 2u}, {1.9, 3u}}) {
    std::vector<cf> x = clean;
    std::mt19937 rng(seed + 1);
    std::normal_distribution<float> nd(0.f, static_cast<float>(std::sqrt(power * std::pow(10, 0.4) / 2)));
    for (size_t i = static_cast<size_t>(0.4 * 20e6); i < static_cast<size_t>(to * 20e6); i++) x[i] += cf(nd(rng), nd(rng));
    const bool back = to < 1.5;
    if (!back) x.resize(static_cast<size_t>(to * 20e6));
    AnalogDecoder dec(20e6, 1.5e6, nullptr, {.boost = true}, {.hold_torn = true, .noise_filter = true});
    DecoderStats was;
    bool down = false;
    for (size_t i = 0; i + kBank <= x.size(); i += kBank) {
      dec.feed(x.data() + i, kBank);
      const DecoderStats s = dec.stats();
      down |= s.frames < was.frames || s.fields < was.fields || s.acquisitions < was.acquisitions || s.losses < was.losses ||
              s.rows_drawn < was.rows_drawn || s.rows_torn < was.rows_torn || s.rows_held < was.rows_held || s.holds < was.holds ||
              s.level_jumps < was.level_jumps || s.filter_changes < was.filter_changes;
      was = s;
    }
    restarts += dec.restarts();
    const bool ok = !down && (back ? was.lock_recent > 0.9f : dec.restarts() == 0);
    CHECK(ok);
    if (shown(ok)) std::fprintf(stderr, "  back at %.2f s: lock %.2f, %d new front ends%s\n", to, was.lock_recent, dec.restarts(), down ? ", a count went down" : "");
  }
  CHECK(restarts > 0);
}

// A picture's colour as so many times another's, turned by so much: every pixel's, weighed by the other's.
std::complex<double> colour_beside(const std::vector<uint8_t> &a, const std::vector<uint8_t> &b) {
  const auto at = [](const uint8_t *p) {
    const double y = 0.299 * p[0] + 0.587 * p[1] + 0.114 * p[2];
    return std::complex<double>((p[2] - y) * 0.492, (p[0] - y) * 0.877);
  };
  std::complex<double> ab;
  double bb = 0;
  for (size_t i = 0; i + 3 < b.size(); i += 4) ab += at(&a[i]) * std::conj(at(&b[i])), bb += std::norm(at(&b[i]));
  return ab / bb;
}

// The adapter's 10 MHz channel cuts one of a colour's sidebands, and more of the burst's than of the picture's or the other
// way round: 10 MS/s has the colour 20 MS/s has all the same (0.59 of it in NTSC and 0.66 in PAL, not given back). With the
// carrier 1 MHz off the channel's middle not all of it is: 0.74 to 0.9 (0.56 to 0.72).
void ten_ms_has_the_colour_of_twenty() {
  for (const Tv *tv : kBothTv) {
    const std::vector<cf> x = on_air(bar_video(*tv, 0.8), 20e6, 0);
    const Seen wide = watch(x, 20e6, 0, false), narrow = watch(narrowed(x), 10e6, 0, false);
    const bool drawn = wide.pics.size() > 4 && narrow.pics.size() > 4;
    CHECK(drawn);
    if (!drawn) continue;
    const std::complex<double> c = colour_beside(narrow.pics.back(), wide.pics.back());
    const bool ok = std::fabs(std::abs(c) - 1) < 0.1 && std::fabs(std::arg(c)) < 0.1;
    CHECK(ok);
    if (shown(ok)) std::fprintf(stderr, "  %s: %.2f times the colour, turned %.2f rad\n", tv->std.name, std::abs(c), std::arg(c));
  }
}

// Samples lost on the way are in their place although the boost holds the stream back: the grid goes on over them. Not
// told of them it has to be found again.
void lost_samples_with_the_boost() {
  const std::vector<cf> x = on_air(video(0.8, on_the_grid, nullptr), 20e6, -1e6);
  for (const size_t lose : {8192u, 3 * 8192u + 77u}) {
    const Seen told = watch(x, 20e6, -1e6, true, 8000000, lose), untold = watch(x, 20e6, -1e6, true, 8000000, lose, false);
    CHECK(told.st.rephases == 0 && told.st.losses == 0 && told.restarts == 0 && told.st.lock_recent > 0.9f);
    CHECK(untold.st.rephases > 0);
  }
}

// Weak signal boost is at work at every rate, at 10 MS/s too: under noise more lines stay locked with it.
void the_boost_helps_a_weak_signal() {
  for (const double fs : {10e6, 20e6, 40e6}) {
    const auto noise = [&](double db) { return static_cast<float>(1000 / std::sqrt(2.) * std::pow(10, -db / 20) * std::sqrt(fs / 10e6)); };
    const std::vector<cf> x = on_air(video(1.2, on_the_grid, nullptr), fs, -1e6, noise(4));
    const Seen with = watch(x, fs, -1e6, true), without = watch(x, fs, -1e6, false);
    std::printf("%.0f MS/s: %.2f with, %.2f without\n", fs / 1e6, with.st.lock_recent, without.st.lock_recent);
    CHECK(with.st.lock_recent > 0.8f && with.st.lock_recent > without.st.lock_recent + 0.1f);
  }
}

// Blocks dropped on their way from the one thread to the other are missing where they were: the grid goes on over them, and
// so do the notes, whose rows are the ones they tell of. (One block in 40, for a second. With the boost, a block that is
// dropped may have had a hole of its own to tell of.)
void dropped_blocks_are_told() {
  const std::vector<cf> x = on_air(bar_video(kPalTv, 1.2), 20e6, -1e6);
  for (const bool boost : {false, true}) {
    size_t fields = 0, drawn = 0, locked = 0;
    AnalogDecoder dec(20e6, -1e6, [&](const Frame &f) {
      if (!f.finished() || ++fields < 30) return;
      for (int k = 0; k < f.notes->count; k++)
        if (f.notes->rows[k].flags & RowNote::kDrawn) drawn++, locked += (f.notes->rows[k].flags & RowNote::kLocked) != 0;
    }, {.boost = boost}, {.notes = true});
    AnalogDecoder::Block b;
    Missing holes, dropped;
    int k = 0;
    for (size_t i = 0; i + kBank <= x.size(); i += kBank, k++) {
      if (k % 40 == 38) {  // a bank that never came, ahead of the block that is dropped
        holes.lose({}, kBank / 20e6);
        continue;
      }
      dec.demod(x.data() + i, kBank, b, std::exchange(holes, {}));
      if (k % 40 == 39) dropped.lose(b.cut, static_cast<double>(b.d.size()) / kDecoderFs);
      else dec.decode(b, std::exchange(dropped, {}));
    }
    const DecoderStats st = dec.stats();
    const bool ok = st.losses == 0 && st.rephases == 0 && drawn > 5000 && static_cast<double>(locked) >= 0.95 * static_cast<double>(drawn);
    CHECK(ok);
    if (shown(ok)) std::printf("boost %d: losses %d, rephases %d, %zu of %zu rows locked\n", boost, static_cast<int>(st.losses), static_cast<int>(st.rephases), locked, drawn);
  }
}

// Where the carrier goes, for whoever places the stream's middle: of these bars, the sync tip at -2 MHz to white at 3.5.
void the_span_is_where_the_video_is() {
  AnalogDecoder dec(10e6, -1.5e6, {}, {});
  CHECK(!dec.span());
  const std::vector<cf> x = on_air(bar_video(kPalTv, 0.5), 10e6, -1.5e6, 200);
  for (size_t i = 0; i + kBank <= x.size(); i += kBank) dec.feed(x.data() + i, kBank);
  const auto span = dec.span();
  CHECK(span && std::fabs(span->first + 2) < 0.4 && std::fabs(span->second - 3.5) < 0.4);
  if (span) std::printf("span %.2f to %.2f MHz\n", span->first, span->second);
}

// Strips, each field's put together, are the picture that comes without them.
void strips_put_together_are_the_picture() {
  const std::vector<cf> x = on_air(moving_stripes(0.5, kPalTv), 20e6, -1e6);
  const auto pictures = [&](bool strips) {
    std::vector<std::vector<uint8_t>> pics;
    std::vector<uint8_t> px;
    int next = 0;
    AnalogDecoder dec(20e6, -1e6, [&](const Frame &f) {
      const size_t row = static_cast<size_t>(f.width) * 4;
      px.resize(row * static_cast<size_t>(f.height));
      CHECK(f.y0 == next && f.std == &kPal);
      next = f.finished() ? 0 : f.y1;
      std::copy(f.data + static_cast<size_t>(f.y0) * row, f.data + static_cast<size_t>(f.y1) * row, px.begin() + static_cast<long>(static_cast<size_t>(f.y0) * row));
      if (f.finished()) pics.push_back(px);
    }, {}, {.strips = strips});
    for (size_t i = 0; i + kBank <= x.size(); i += kBank) dec.feed(x.data() + i, kBank);
    return pics;
  };
  const auto whole = pictures(false), strips = pictures(true);
  CHECK(whole.size() > 10 && whole == strips);
}

// The stream started again, so many whole lines on: no line shows it, so the decoder has to be told that its fields begin
// elsewhere now. From the third picture on all is in its place, with the boost too, which holds the stream back. (Not told,
// the fields go on where the old stream had them until the vertical syncs have said otherwise. fpvDROID's test, of ours.)
void a_restart_is_told() {
  const std::vector<cf> x = on_air(video(0.7, on_the_grid, [](Signal &s, int64_t line, double start) {
    s.put(start + kPalTv.pic0 * kUs, start + kPalTv.pic1 * kUs, 0.3f + 4 * static_cast<float>(line % 625) / 625);  // (brighter downwards)
  }, kPalTv), 20e6, -1e6);
  const size_t at = static_cast<size_t>(0.4 * 20e6) / kBank * kBank;
  for (const bool boost : {false, true})
    for (const int lines : {55, 130, 205}) {
      const auto pictures = [&](bool jump, bool told) {  // jump: those after it alone
        std::vector<std::vector<uint8_t>> pics;
        AnalogDecoder dec(20e6, -1e6, [&](const Frame &f) { pics.emplace_back(f.data, f.data + f.width * f.height * 4); }, {.boost = boost});
        AnalogDecoder::Block b;
        for (size_t i = 0; i + kBank <= x.size(); i += kBank) {
          const bool here = jump && i == at;
          if (here) i += static_cast<size_t>(lines) * 1280, pics.clear();
          dec.demod(x.data() + i, kBank, b, {.gap = here && told});
          dec.decode(b);
        }
        return pics;
      };
      const auto good = pictures(false, false);
      const auto wrong = [&](const std::vector<std::vector<uint8_t>> &v) {  // from the third on, those like neither field of the still picture
        int n = 0;
        for (size_t k = 2; k < v.size(); k++) {
          size_t off[2] = {0, 0};
          for (size_t f = 0; f < 2; f++)
            for (size_t i = 0; i < v[k].size(); i++) off[f] += std::abs(v[k][i] - good[good.size() - 1 - f][i]) > 6;
          n += std::min(off[0], off[1]) * 50 > v[k].size();
        }
        return n;
      };
      const auto told = pictures(true, true), untold = pictures(true, false);
      CHECK(told.size() > 8 && wrong(told) == 0 && wrong(untold) > 0);
      if (shown(false)) std::printf("boost %d, %d lines on: %d of %zu wrong; untold %d\n", boost, lines, wrong(told), told.size(), wrong(untold));
    }
}

constexpr TestCase kCases[] = {
    KP_CASE(a_restart_is_told), KP_CASE(a_fade_leaves_no_lock_beside_the_signal),
    KP_CASE(dropped_blocks_are_told), KP_CASE(the_span_is_where_the_video_is), KP_CASE(strips_put_together_are_the_picture),
    KP_CASE(ten_ms_has_a_picture), KP_CASE(ten_ms_has_the_colour_of_twenty),
    KP_CASE(lost_samples_with_the_boost),
    KP_CASE(the_boost_helps_a_weak_signal),
};
}  // namespace

int main(int argc, char **argv) {
  run_cases(kCases, argc, argv);
  std::printf("%d checks, %d failed\n", g_checks, g_failed);
  return g_failed ? 1 : 0;
}
