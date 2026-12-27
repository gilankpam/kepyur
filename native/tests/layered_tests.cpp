// fpvDROID's decoder with ours on top (layered/front_end.h), on signals the tests make themselves (fpvDROID's own maker).
#include <random>

#include "../../third_party/fpvDROID/native/tests/cases.h"
#include "../../third_party/fpvDROID/native/tests/decoder_tests.h"
#include "../layered/front_end.h"

namespace {
using kepyur::Layered;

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
  int ridge = 0, blocks = 0, restarts = 0;
};
// x through it a bank at a time. lose: so many samples from `at` on do not come; told: and it is said so.
Seen watch(const std::vector<cf> &x, double fs, double hz, bool boost, size_t at = 0, size_t lose = 0, bool told = true) {
  Seen seen;
  Layered dec(fs, hz, [&](const Frame &f) { seen.pics.emplace_back(f.data, f.data + f.width * f.height * 4); }, boost, {.comb = true});
  Layered::Block b;
  StreamCut cut;
  for (size_t i = 0; i < x.size();) {
    if (lose && i >= at) i += lose, cut.lost = told ? static_cast<uint64_t>(static_cast<double>(lose) * kDecoderFs / fs) : 0, lose = 0;
    const size_t n = std::min<size_t>(8192, x.size() - i);
    dec.demod(x.data() + i, n, b, std::exchange(cut, {}));
    dec.decode(b);
    seen.ridge += dec.ridge(), seen.blocks++;
    i += n;
  }
  seen.st = dec.stats(), seen.restarts = dec.restarts();
  return seen;
}

// Without Weak signal boost, at a rate the module takes, it is the module to the bit.
void without_the_boost_it_is_the_module() {
  for (const double fs : {20e6, 40e6}) {
    const std::vector<cf> x = on_air(video(0.4, on_the_grid, nullptr), fs, -1e6);
    std::vector<std::vector<uint8_t>> pics;
    FrontEnd fe(fs, -1e6, [&](const Frame &f) { pics.emplace_back(f.data, f.data + f.width * f.height * 4); }, {}, {.comb = true});
    for (size_t i = 0; i < x.size(); i += 8192) fe.feed(x.data() + i, std::min<size_t>(8192, x.size() - i));
    const Seen seen = watch(x, fs, -1e6, false);
    CHECK(!pics.empty() && seen.pics == pics);
  }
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

// Samples lost on the way are in their place although the boost holds the stream back: the grid goes on over them. Not
// told of them it has to be found again.
void lost_samples_with_the_boost() {
  const std::vector<cf> x = on_air(video(0.8, on_the_grid, nullptr), 20e6, -1e6);
  for (const size_t lose : {8192u, 3 * 8192u + 77u}) {
    const Seen told = watch(x, 20e6, -1e6, true, 8000000, lose), untold = watch(x, 20e6, -1e6, true, 8000000, lose, false);
    CHECK(told.st.rephases == 0 && told.st.losses == 0 && told.restarts == 0 && told.st.lock_recent > 0.9f);
    CHECK(untold.st.rephases > 0);
    CHECK(told.st.lines_lost > 0);
  }
}

// The ridge is in for a signal under where the module's follower has a picture, and only then: 0 dB out of 10 MHz of
// noise is under the hand-over (-1.5) at 40 MS/s and at 20 alike with -4.
void the_ridge_is_in_when_weak() {
  for (const double fs : {20e6, 40e6}) {
    const Signal s = video(1.2, on_the_grid, nullptr);
    const auto noise = [&](double db) { return static_cast<float>(1000 / std::sqrt(2.) * std::pow(10, -db / 20) * std::sqrt(fs / 10e6)); };
    const Seen weak = watch(on_air(s, fs, -1e6, noise(-4)), fs, -1e6, true), fair = watch(on_air(s, fs, -1e6, noise(9)), fs, -1e6, true);
    CHECK(weak.ridge > weak.blocks / 4);
    CHECK(fair.ridge == 0);
    CHECK(fair.st.lock_recent > 0.9f);
  }
}

constexpr TestCase kCases[] = {
    KP_CASE(without_the_boost_it_is_the_module),
    KP_CASE(ten_ms_has_a_picture),
    KP_CASE(lost_samples_with_the_boost),
    KP_CASE(the_ridge_is_in_when_weak),
};
}  // namespace

int main(int argc, char **argv) {
  run_cases(kCases, argc, argv);
  std::printf("%d checks, %d failed\n", g_checks, g_failed);
  return g_failed ? 1 : 0;
}
