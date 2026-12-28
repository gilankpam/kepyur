// The apps' decoder (layered/analog_decoder.h): what is ours around fpvDROID's, on signals the tests make themselves.
// ctest: layered.CASE.
#include <array>
#include <complex>
#include <deque>
#include <random>

#include "cases.h"
#include "clicks.h"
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
Seen watch(const std::vector<cf> &x, double fs, double hz, bool boost, size_t at = 0, size_t lose = 0, bool told = true,
           bool auto_levels = true) {
  Seen seen;
  AnalogDecoder dec(fs, hz, [&](const Frame &f) { seen.pics.emplace_back(f.data, f.data + f.width * f.height * 4); },
                    {.boost = boost, .auto_levels = auto_levels});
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
// (edge: where half is left, MHz)
std::vector<cf> narrowed(const std::vector<cf> &x, double edge = 5.6) {
  constexpr int kTaps = 63;  // (a Hann-windowed sinc)
  float h[kTaps];
  for (int i = 0; i < kTaps; i++) {
    const double k = i - kTaps / 2, fc = edge / 20;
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
// front end: one that began at 0 again had the picture called torn for half a second (TornGrade). So do the fields' times.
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
    double at = -1, worst = 0;  // s: a field's time, and how far the time to the next is off the stream's own
    size_t fed = 0, fed_at = 0;
    AnalogDecoder dec(20e6, 1.5e6, [&](const Frame &f) {
      const double now = f.notes->at_s;
      if (at >= 0) worst = std::max(worst, std::fabs(now - at - static_cast<double>(fed - fed_at) / 20e6));
      at = now, fed_at = fed;
    }, {.boost = true}, {.hold_torn = true, .noise_filter = true, .notes = true});
    DecoderStats was;
    bool down = false;
    for (size_t i = 0; i + kBank <= x.size(); i += kBank) {
      fed = i;
      dec.feed(x.data() + i, kBank);
      const DecoderStats s = dec.stats();
      down |= s.frames < was.frames || s.fields < was.fields || s.acquisitions < was.acquisitions || s.losses < was.losses ||
              s.rows_drawn < was.rows_drawn || s.rows_torn < was.rows_torn || s.rows_held < was.rows_held || s.holds < was.holds ||
              s.level_jumps < was.level_jumps || s.filter_changes < was.filter_changes;
      was = s;
    }
    restarts += dec.restarts();
    const bool ok = !down && worst < 0.03 && (back ? was.lock_recent > 0.9f : dec.restarts() == 0);
    CHECK(ok);
    if (shown(ok)) std::fprintf(stderr, "  back at %.2f s: lock %.2f, %d new front ends, times off by %.3f s%s\n", to, was.lock_recent, dec.restarts(), worst, down ? ", a count went down" : "");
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
        AnalogDecoder dec(20e6, -1e6, [&](const Frame &f) { pics.emplace_back(f.data, f.data + f.width * f.height * 4); },
                          {.boost = boost, .auto_levels = false});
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

// on_air()'s noise for a carrier so many dB over it in the whole stream.
float under(double db) { return static_cast<float>(1000 / std::sqrt(2.) * std::pow(10, -db / 20)); }

// x through it, `late` blocks waiting between its two halves (the radio has a thread for each, and a queue between them).
Seen behind(const std::vector<cf> &x, double fs, double hz, size_t late, bool boost = false) {
  Seen seen;
  AnalogDecoder dec(fs, hz, [&](const Frame &f) { seen.pics.emplace_back(f.data, f.data + f.width * f.height * 4); }, {.boost = boost});
  std::deque<AnalogDecoder::Block> q;
  for (size_t at = 0; at < x.size() || !q.empty(); at += 4096) {
    if (at < x.size()) {
      dec.demod(x.data() + at, std::min<size_t>(4096, x.size() - at), q.emplace_back());
      if (q.size() <= late) continue;
    }
    dec.decode(q.front());
    q.pop_front();
  }
  seen.st = dec.stats(), seen.restarts = dec.restarts();
  return seen;
}

int bright(const uint8_t *p) { return (77 * p[0] + 150 * p[1] + 29 * p[2]) >> 8; }

// The channel at 10 MS/s reads the same levels as the same signal at 20 MS/s, with the carrier off the chip's centre too,
// and draws as many pictures. Where the whole swing (-2 to +4 MHz of the carrier) fits the channel, they are as bright (0.2
// levels a pixel apart, 2.7 in noise).
void ten_msps_decodes_as_twenty() {
  const Signal s = moving_stripes(0.8);
  for (const double cnr : {99.0, 6.0})
    for (const double mhz : {0.0, 1.0, -1.5}) {
      const std::vector<cf> x = on_air(s, 20e6, mhz * 1e6, cnr > 90 ? 0 : under(cnr));
      const Seen wide = watch(x, 20e6, mhz * 1e6, false), slow = watch(narrowed(x, 4.7), 10e6, mhz * 1e6, false);
      double off = 0;  // the last 10 pictures' brightness, a pixel
      size_t n = 0;
      for (size_t i = 1; i <= 10 && i <= std::min(slow.pics.size(), wide.pics.size()); i++) {
        const std::vector<uint8_t> &a = slow.pics[slow.pics.size() - i], &b = wide.pics[wide.pics.size() - i];
        for (size_t k = 0; k + 3 < a.size(); k += 4, n++) off += std::abs(bright(&a[k]) - bright(&b[k]));
      }
      off /= static_cast<double>(std::max<size_t>(n, 1));
      const bool ok = slow.st.losses == 0 && slow.st.lock_recent > 0.95f && std::fabs(slow.st.tip - wide.st.tip) < 0.1f &&
                      std::fabs(slow.st.blank - wide.st.blank) < 0.1f && slow.pics.size() + 1 >= wide.pics.size() &&
                      slow.pics.size() <= wide.pics.size() + 1 && n > 0 && (mhz != -1.5 || off < (cnr > 90 ? 0.5 : 3.5));
      CHECK(ok);
      if (shown(ok))
        std::fprintf(stderr, "  %.0f dB, %+.1f MHz: lock %.2f, tip %.2f for %.2f, blank %.2f for %.2f, %zu pictures for %zu, %d losses, %.1f levels off\n",
                     cnr, mhz, slow.st.lock_recent, slow.st.tip, wide.st.tip, slow.st.blank, wide.st.blank, slow.pics.size(), wide.pics.size(),
                     static_cast<int>(slow.st.losses), off);
    }
}

// A swing that does not fit the channel at 10 MS/s (seam.h): the sync tip 5.2 MHz from the chip's centre comes in at the
// other end of the band, as white, and is put back where it was. Below the band, and above it (upside down). A PAL camera
// on R4 did this (rec/pal-10): the lines were lost all the time. And whenever the transmitter comes on: acquisition may be
// through its stretch before the cut has moved. And with the decoder behind by a few blocks, or a full queue of them: those
// are of before the move.
void a_tip_past_the_edge_of_ten_msps() {
  const Signal s = moving_stripes(0.6);
  for (const double side : {-1.0, 1.0}) {
    std::vector<cf> x = on_air(s, 20e6, -3.2e6);
    if (side > 0)
      for (cf &v : x) v = std::conj(v);
    const double hz = side * 3.2e6;
    const Seen wide = watch(x, 20e6, hz, false);
    const std::vector<cf> x10 = narrowed(x);
    for (const auto &[on_ms, late] : {std::pair{0, 0}, {7, 0}, {14, 0}, {21, 0}, {28, 0}, {35, 0}, {42, 0}, {49, 0}, {56, 0},
                                      {0, 5}, {21, 5}, {42, 5}, {0, 128}, {21, 128}, {42, 128}}) {
      std::mt19937 rng(5);
      std::normal_distribution<float> nd;
      std::vector<cf> y(static_cast<size_t>(on_ms) * 10000);
      for (cf &v : y) v = cf(nd(rng), nd(rng));
      y.insert(y.end(), x10.begin(), x10.end());
      const Seen got = behind(y, 10e6, hz, static_cast<size_t>(late));
      const bool ok = got.st.losses <= 1 && got.st.rephases <= 1 && got.st.lock_recent > 0.95f && std::fabs(got.st.tip - wide.st.tip) < 0.15f &&
                      std::fabs(got.st.blank - wide.st.blank) < 0.15f && got.pics.size() + 8 >= wide.pics.size();
      CHECK(ok);
      if (shown(ok))
        std::fprintf(stderr, "  tip at %+.1f MHz, on at %d ms, %d blocks late: lock %.2f, tip %.2f for %.2f, blank %.2f for %.2f, %zu pictures for %zu, "
                     "%d losses, %d re-phases\n", side * 5.2, on_ms, late, got.st.lock_recent, got.st.tip, wide.st.tip, got.st.blank, wide.st.blank,
                     got.pics.size(), wide.pics.size(), static_cast<int>(got.st.losses), static_cast<int>(got.st.rephases));
    }
  }
}

// A bright PAL picture 8.2 MHz wide at 10 MS/s: the room between white and the tip is no wider than that between the tip and
// black, and the cut still goes to the first. With the tip inside the band (4.2 MHz from the chip's centre) the lock is left
// alone from beginning to end; past its edge (5.2) it comes as soon as the cut has moved. The carrier is where a scan puts
// it, 4.6 MHz over the tip.
void a_bright_picture_keeps_its_tip_at_ten_msps() {
  const Signal s = video(1.5, on_the_grid, [](Signal &g, int64_t, double at) {
    for (int k = 0; k < 10; k++) {
      g.put(at + (11 + 5 * k) * kUs, at + (15 + 5 * k) * kUs, 3.5f + 0.1f * static_cast<float>(k));
      g.put(at + (15 + 5 * k) * kUs, at + (16 + 5 * k) * kUs, 6.2f);
    }
  }, kPalTv);
  for (const double tip : {-4.2, -5.2}) {
    const std::vector<cf> x10 = narrowed(on_air(s, 20e6, (tip - kTip) * 1e6, under(25)));
    for (const int from : {0, 100, 200, 300, 400, 500}) {  // (samples: a line is 640)
      const Seen w = watch({x10.begin() + from, x10.end()}, 10e6, (tip + 4.6) * 1e6, false);
      const bool ok = w.st.losses == 0 && w.st.rephases == 0 && w.st.lock_recent > 0.95f && w.st.sign > 0 &&
                      std::fabs(w.st.tip + 4.6f) < 0.15f && w.pics.size() >= (tip > -5 ? 71u : 67u);
      CHECK(ok);
      if (shown(ok))
        std::fprintf(stderr, "  tip at %.1f MHz, from sample %d: lock %.2f, tip %.2f, %zu pictures, %d losses, %d re-phases\n", tip, from,
                     w.st.lock_recent, w.st.tip, w.pics.size(), static_cast<int>(w.st.losses), static_cast<int>(w.st.rephases));
    }
  }
}

// The 10 MHz channel takes most of a PAL burst where blanking lies near its edge (rec/pal-10: 9 % of the sync depth is
// left, of 31 at 20 MS/s): every row is in colour all the same, from a camera whose burst is weaker as well (as long as the
// noise leaves it steady). Without a burst there is none, from the noise either.
void a_burst_cut_by_the_ten_msps_channel_keeps_the_colour() {
  for (const auto &[burst, cnrs] : {std::pair{1.0, std::array{99.0, 12.0, 8.0}}, {0.6, {99.0, 25.0, 18.0}}, {0.0, {99.0, 12.0, 5.0}}}) {
    const double v = burst > 0 ? 0.6 : 0;
    const Signal s = colour_video(kPalTv, 0.8, [v](double) { return Yuv{kGrey, 0, v}; }, burst);
    for (const double cnr : cnrs) {
      const Seen w = watch(narrowed(on_air(s, 20e6, (-5.2 - kTip) * 1e6, cnr > 90 ? 0 : under(cnr))), 10e6, (-5.2 + 4.6) * 1e6, false);
      size_t rows = 0, in_colour = 0;  // of the last 10 pictures' middle
      for (size_t k = 1; k <= 10 && k <= w.pics.size(); k++) {
        const std::vector<uint8_t> &px = w.pics[w.pics.size() - k];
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
        std::fprintf(stderr, "  burst %.1f, %.0f dB: %.1f %% of the rows in colour, lock %.2f, %d losses\n", burst, cnr, 100 * share, w.st.lock_recent,
                     static_cast<int>(w.st.losses));
    }
  }
}

// Clicks out of the discriminator's output (clicks.h), on lines made here. A click (a turn in area, most of it in two
// samples) goes, towards black or white, wherever the stream's chunks end. As large a pulse that stands over many lines
// stays, but for its first line and its last, and so does anything the picture can have: a post from black to white.
// All else is what it was, kDelay samples later.
void clicks_go_and_posts_stay() {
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

// ... and in the whole decoder: a signal that is weak for 4 ms now and then, too short for the channel filter to come in,
// has a tenth of the black dots in a bright field with the boost, which takes them out.
void a_weak_picture_has_fewer_clicks() {
  for (const Tv *tv : kBothTv) {
    const Signal s = colour_video(*tv, 0.6, [](double) { return Yuv{3.0, 0.1, 0.1}; });
    std::vector<cf> x = on_air(s, 20e6, 1.5e6);
    const std::vector<cf> weak = on_air(s, 20e6, 1.5e6, under(6));
    for (size_t i = static_cast<size_t>(0.2 * 20e6); i < x.size(); i++)
      if (std::fmod(static_cast<double>(i) / 20e6, 0.047) < 0.004) x[i] = weak[i];
    const auto dots = [&](bool boost) {
      size_t n = 0;
      for (const auto &p : watch(x, 20e6, 1.5e6, boost, 0, 0, true, false).pics)
        for (size_t y = 100; y < 380; y++)
          for (size_t c = 100; c < 620; c++) n += bright(&p[4 * (y * 720 + c)]) < 20;
      return n;
    };
    const size_t with = dots(true), without = dots(false);
    const bool ok = without > 300 && with * 10 < without;
    CHECK(ok);
    if (shown(ok)) std::fprintf(stderr, "  %s: %zu black pixels in a level bright field with the boost, %zu without\n", tv->std.name, with, without);
  }
}

// A camera whose black and white are not the standard's (a dull one, and one far over white) is drawn from its own black to
// its own white.
void a_camera_has_its_own_levels() {
  for (const Tv *tv : kBothTv)
    for (const auto &[low, high] : {std::pair{0.2, 0.85}, std::pair{0.0, 1.35}}) {
      const double unit = (tv->v_switch ? 2.33 : 2.5) * (kBlank - kTip), b = low * unit, w = high * unit;
      std::vector<cf> x = on_air(video(1.6, on_the_grid, [&](Signal &s, int64_t line, double start) {
        const double down = static_cast<double>(line % (2 * tv->std.field_lines + 1)) / (2 * tv->std.field_lines + 1);
        for (double us = tv->pic0; us < tv->pic1; us += 0.5) {
          const double in = 0.5 + 0.5 * std::sin(us / 6) * std::sin(down * 90);
          s.put(start + us * kUs, start + (us + 0.5) * kUs, static_cast<float>(b + (w - b) * in));
        }
      }, *tv), 20e6, 1.5e6);
      const auto range = [&](const std::vector<uint8_t> &p) {
        std::vector<int> v;
        for (size_t y = 40; y < 440; y++)
          for (size_t c = 40; c < 680; c++) v.push_back(bright(&p[4 * (y * 720 + c)]));
        std::ranges::sort(v);
        return std::pair{v[v.size() / 50], v[v.size() - v.size() / 50 - 1]};
      };
      const auto [lo, hi] = range(watch(x, 20e6, 1.5e6, false).pics.back());
      const auto [was_lo, was_hi] = range(watch(x, 20e6, 1.5e6, false, 0, 0, true, false).pics.back());
      const bool ok = lo < 20 && hi > 235 && hi < 255 && (low > 0 ? was_lo > 40 && was_hi < 225 : was_hi == 255);
      CHECK(ok);
      if (shown(ok)) std::fprintf(stderr, "  %s, %.2f to %.2f: drawn %d to %d, by the standard %d to %d\n", tv->std.name, low, high, lo, hi, was_lo, was_hi);
    }
}

// A picture that stands still does so on the screen: its fields are not drawn a line higher and a line lower by turns.
void a_still_picture_stands_still() {
  for (const Tv *tv : kBothTv) {
    const Signal s = video(0.6, on_the_grid, [&](Signal &s, int64_t line, double start) {
      const int64_t frame = 2 * tv->std.field_lines + 1, k = line % frame, half = tv->std.field_lines;  // (its line, from the top)
      const double y = static_cast<double>(k > half ? 2 * (k - half) - 1 : 2 * k);
      s.put(start + tv->pic0 * kUs, start + tv->pic1 * kUs, static_cast<float>(2 + 1.5 * std::sin(y / 6)));
    }, *tv);
    const Seen seen = watch(on_air(s, 20e6, 1.5e6), 20e6, 1.5e6, false, 0, 0, true, false);
    const std::vector<uint8_t> &a = seen.pics[seen.pics.size() - 2], &b = seen.pics.back();
    double up = 0, all = 0;  // how far b is above a, by the slopes
    for (size_t y = 40; y < 440; y++) {
      const auto at = [&](const std::vector<uint8_t> &p, size_t line) { return static_cast<double>(bright(&p[4 * (line * 720 + 360)])); };
      const double slope = (at(a, y + 1) - at(a, y - 1) + at(b, y + 1) - at(b, y - 1)) / 4;
      up += slope * (at(b, y) - at(a, y)), all += slope * slope;
    }
    const bool ok = all > 0 && std::fabs(up / all) < 0.15;
    CHECK(ok);
    if (shown(ok)) std::fprintf(stderr, "  %s: a picture %.2f lines from the one before\n", tv->std.name, up / all);
  }
}

// The marks of a block (Block::noisy: noise more than signal) lie where the noise is in it, although the clicks' repair
// holds the stream back: a signal that is gone for 1500 samples now and then.
void the_marks_wait_for_the_clicks_repair() {
  const Signal s = video(0.6, on_the_grid, nullptr);
  std::vector<cf> x = on_air(s, 20e6, 1.5e6, under(6));
  const std::vector<cf> gone = on_air(s, 20e6, 1.5e6, under(-12));
  for (size_t i = 0; i < x.size(); i++)
    if (i % 23456 < 1500) x[i] = gone[i];
  AnalogDecoder dec(20e6, 1.5e6, nullptr, {.boost = true});
  AnalogDecoder::Block b;
  std::vector<uint8_t> marks;
  std::vector<double> rough;  // of every 32 samples: how far each is from the one before
  for (size_t at = 0; at + 4096 <= x.size(); at += 4096) {
    dec.demod(x.data() + at, 4096, b);
    for (size_t i = 0; i < b.d.size(); i += 32) {
      double sum = 0;
      for (size_t k = i + 1; k < i + 32; k++) sum += std::fabs(b.d[k] - b.d[k - 1]);
      rough.push_back(sum);
    }
    marks.insert(marks.end(), b.noisy.begin(), b.noisy.end());
    marks.resize(rough.size());
    dec.decode(b);
  }
  // of the second half (the filter is in), how rough it is where the marks are, so many marks on, against elsewhere
  const auto beside = [&](size_t on) {
    double in = 0, out = 0;
    size_t n_in = 0, n_out = 0;
    for (size_t i = marks.size() / 2; i + on < marks.size(); i++) (marks[i] ? in : out) += rough[i + on], (marks[i] ? n_in : n_out)++;
    return n_in && n_out ? in / static_cast<double>(n_in) / (out / static_cast<double>(n_out)) : 0;
  };
  constexpr size_t kLate = Clicks::kDelay / 32;
  const bool ok = beside(0) > 2 && beside(0) > 1.5 * beside(kLate);
  CHECK(ok);
  if (shown(ok)) std::fprintf(stderr, "  %.2f times as rough where the marks are, %.2f times %zu marks on\n", beside(0), beside(kLate), kLate);
}

// Blocks missing ahead of the decoder, blocks dropped between its two halves, and both at once, every 37th at other places
// of a line and a field: told of them, no line of the still picture is torn, with the boost as without.
void a_hole_tears_no_line() {
  constexpr size_t kN = 4096;
  for (const Tv *tv : kBothTv) {
    const std::vector<cf> x = on_air(bar_video(*tv, 0.7), 20e6, 1.5e6);
    for (const bool boost : {false, true})
      for (const auto &[ahead, behind] : {std::pair{1, 0}, std::pair{0, 1}, std::pair{2, 1}, std::pair{2, 2}}) {
        std::vector<std::vector<uint8_t>> pics;
        AnalogDecoder dec(20e6, 1.5e6, [&](const Frame &f) { pics.emplace_back(f.data, f.data + f.width * f.height * 4); },
                          {.boost = boost, .auto_levels = false});
        AnalogDecoder::Block b;
        Missing missing, dropped;
        size_t before = 0;  // pictures ahead of the first hole
        for (int i = 0; static_cast<size_t>(i + 1) * kN <= x.size(); i++) {
          const int k = i < 1500 ? -1 : (i - 1500) % 37;  // (0.3 s in: it has its colour)
          if (k == 0 && before == 0) before = pics.size();
          if (k >= 0 && k < ahead) {
            missing.lose({}, kN / 20e6);
            continue;
          }
          dec.demod(x.data() + static_cast<size_t>(i) * kN, kN, b, std::exchange(missing, {}));
          if (k >= ahead && k < ahead + behind) dropped.lose(b.cut, static_cast<double>(b.d.size()) / kDecoderFs);
          else dec.decode(b, std::exchange(dropped, {}));
        }
        const bool drawn = before > 5 && pics.size() > before + 10;
        CHECK(drawn);
        if (!drawn) continue;
        size_t torn = 0;
        const std::vector<uint8_t> &still = pics[before - 1];
        for (size_t p = before; p < pics.size(); p++)
          for (size_t y = 4; y < static_cast<size_t>(tv->std.window.frame_lines()) - 4; y++) {
            int off = 0;
            for (size_t c = 0; c < 720; c++) off += std::abs(pics[p][4 * (y * 720 + c) + 1] - still[4 * (y * 720 + c) + 1]) > 40;
            torn += off > 8;
          }
        const DecoderStats st = dec.stats();
        const bool ok = torn == 0 && st.rephases == 0 && st.losses == 0;
        CHECK(ok);
        if (shown(ok))
          std::fprintf(stderr, "  %s, boost %s, %d blocks missing and %d dropped: %zu rows torn in %zu pictures, %d re-phases, %d losses\n", tv->std.name,
                       boost ? "on" : "off", ahead, behind, torn, pics.size() - before, static_cast<int>(st.rephases), static_cast<int>(st.losses));
      }
  }
}

// Brightness, contrast and saturation moved in the middle of the stream: on the same lock the pictures after are those of
// a decoder that had them from the start, and those before of one that never had. A picture without colour gets none.
void sliders_moved_while_it_runs() {
  constexpr PictureOpts kSet{.brightness = 10, .contrast = -20, .saturation = 30}, kAll{.brightness = 10, .contrast = 20, .saturation = 100};
  for (const Tv *tv : kBothTv)
    for (const bool boost : {false, true}) {
      const auto run = [&](const Signal &s, const PictureOpts &first, const PictureOpts &then) {
        const std::vector<cf> x = on_air(s, 20e6, 1.5e6);
        Seen seen;
        AnalogDecoder dec(20e6, 1.5e6, [&](const Frame &f) { seen.pics.emplace_back(f.data, f.data + f.width * f.height * 4); }, {.boost = boost}, first);
        for (size_t i = 0; i + kBank <= x.size(); i += kBank) {
          if (i > x.size() / 2) dec.set_picture(then);
          dec.feed(x.data() + i, kBank);
        }
        seen.st = dec.stats();
        return seen;
      };
      const Signal bars = bar_video(*tv, 0.5);
      const Seen moved = run(bars, {}, kSet), set = run(bars, kSet, kSet), plain = run(bars, {}, {});
      const size_t n = moved.pics.size();
      CHECK(n > 12 && set.pics.size() == n && plain.pics.size() == n && moved.st.acquisitions == 1 && moved.st.losses == 0);
      CHECK(n > 12 && moved.pics[3] == plain.pics[3] && moved.pics[n - 1] == set.pics[n - 1] && moved.pics[n - 2] == set.pics[n - 2] && set.pics[n - 1] != plain.pics[n - 1]);
      const Seen grey = run(video(0.4, on_the_grid, nullptr, *tv), kAll, kAll);
      bool none = !grey.pics.empty();
      for (size_t i = 0; none && i < grey.pics.back().size(); i += 4) none = grey.pics.back()[i] == grey.pics.back()[i + 1] && grey.pics.back()[i] == grey.pics.back()[i + 2];
      CHECK(none);
    }
}

constexpr TestCase kCases[] = {
    KP_CASE(a_restart_is_told), KP_CASE(a_fade_leaves_no_lock_beside_the_signal),
    KP_CASE(dropped_blocks_are_told), KP_CASE(the_span_is_where_the_video_is), KP_CASE(strips_put_together_are_the_picture),
    KP_CASE(ten_ms_has_a_picture), KP_CASE(ten_ms_has_the_colour_of_twenty),
    KP_CASE(lost_samples_with_the_boost),
    KP_CASE(the_boost_helps_a_weak_signal),
    KP_CASE(ten_msps_decodes_as_twenty), KP_CASE(a_tip_past_the_edge_of_ten_msps),
    KP_CASE(a_bright_picture_keeps_its_tip_at_ten_msps), KP_CASE(a_burst_cut_by_the_ten_msps_channel_keeps_the_colour),
    KP_CASE(clicks_go_and_posts_stay), KP_CASE(a_weak_picture_has_fewer_clicks), KP_CASE(a_camera_has_its_own_levels), KP_CASE(a_still_picture_stands_still), KP_CASE(the_marks_wait_for_the_clicks_repair),
    KP_CASE(a_hole_tears_no_line), KP_CASE(sliders_moved_while_it_runs),
};
}  // namespace

int main(int argc, char **argv) {
  run_cases(kCases, argc, argv);
  std::printf("%d checks, %d failed\n", g_checks, g_failed);
  return g_failed ? 1 : 0;
}
