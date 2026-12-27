// kp_layered: one recording through three decoders, the same samples to each: ours, fpvDROID's as it is, and that with ours
// on top (layered/front_end.h). For the trial in docs/DEVELOPMENT.md, "fpvDROID's decoder with ours on top".
//
//   kp_layered ours|module|layered REC.cs16 --fs HZ --centre HZ --offset HZ [--b REC-b.cs16] [--start S] [--seconds S]
//       [--boost] [--cnr DB] [--dip AT:LONG] [--lose AT:SAMPLES] [--frames]
//   Two antennas: fpvDROID's combiner for its decoder, but at 10 MS/s ours, which reads no noise beside the carrier (there
//   is no room for any). --boost: as the app with Weak signal boost on. --cnr: noise added (as kp_replay's). --dip: the signal 26 dB down for so
//   long, with noise 15 dB under what it was. --lose: so many samples missing at AT, told to the decoder. The adapter's DC
//   filter is undone as on a watch. --frames: the pictures to stdout.
#define kp kepyur  // ours
#include "../dsp/combine.h"
#include "../dsp/dc_restore.h"
#include "../dsp/video.h"
#undef kp

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <random>
#include <string>
#include <utility>

#include "adapter_lines.h"
#include "combine.h"
#include "front_end.h"

using cf = std::complex<float>;
using Clock = std::chrono::steady_clock;

struct Now {  // what is asked of either's stats
  bool acquiring;
  uint64_t lines, locked, losses;
  float recent;
};

int main(int argc, char **argv) {
  if (argc < 3) return std::fprintf(stderr, "see the top of kp_layered.cpp\n"), 2;
  const std::string which = argv[1], file = argv[2];
  std::string file_b;
  double fs = 40e6, centre = 5770e6, offset = -1e6, start = 0, seconds = 0, cnr = 0, dip_at = 0, dip_long = 0, lose_at = 0;
  long lose = 0;
  bool boost = false, frames = false;
  for (int i = 3; i < argc; i++) {
    const std::string k = argv[i];
    const auto v = [&] { return i + 1 < argc ? argv[++i] : (std::fprintf(stderr, "%s: a value is missing\n", k.c_str()), std::exit(2), ""); };
    if (k == "--fs") fs = std::atof(v());
    else if (k == "--centre") centre = std::atof(v());
    else if (k == "--offset") offset = std::atof(v());
    else if (k == "--b") file_b = v();
    else if (k == "--start") start = std::atof(v());
    else if (k == "--seconds") seconds = std::atof(v());
    else if (k == "--cnr") cnr = std::atof(v());
    else if (k == "--dip") std::sscanf(v(), "%lf:%lf", &dip_at, &dip_long);
    else if (k == "--lose") std::sscanf(v(), "%lf:%ld", &lose_at, &lose);
    else if (k == "--boost") boost = true;
    else if (k == "--frames") frames = true;
    else return std::fprintf(stderr, "%s?\n", k.c_str()), 2;
  }
  const bool ours = which == "ours";
  if (!ours && which != "module" && which != "layered") return std::fprintf(stderr, "%s?\n", which.c_str()), 2;
  if (!kepyur::Layered::takes(fs) || (which == "module" && fs == 10e6)) return std::fprintf(stderr, "not at %g MS/s\n", fs / 1e6), 2;
  std::FILE *f = std::fopen(file.c_str(), "rb"), *g = file_b.empty() ? nullptr : std::fopen(file_b.c_str(), "rb");
  if (!f || (!file_b.empty() && !g)) return std::perror("recording"), 1;

  constexpr size_t kBank = 8192;
  std::vector<int16_t> raw(2 * 65536);
  std::vector<cf> x(65536), y(65536);
  const auto read = [&](std::FILE *from, std::vector<cf> &to, size_t n) {
    n = std::fread(raw.data(), 4, n, from);
    for (size_t i = 0; i < n; i++) to[i] = cf(raw[2 * i] / 16.f, raw[2 * i + 1] / 16.f);
    return n;
  };
  const auto seek = [&](double at) {
    for (std::FILE *q : {f, g})
      if (q) std::fseek(q, static_cast<long>(at * fs) * 4, SEEK_SET);
  };
  seek(start);
  double power = 0;
  const size_t some = read(f, x, 65536);
  for (size_t i = 0; i < some; i++) power += std::norm(x[i]);
  power /= static_cast<double>(std::max<size_t>(1, some));
  const auto sd_at = [&](double db) { return static_cast<float>(std::sqrt(power / std::pow(10, db / 10) * (fs / 18e6) / 2)); };
  const float sd = cnr > 0 ? sd_at(cnr) : 0, dip_sd = sd_at(15);
  seek(start);
  std::mt19937 rng(1);
  std::normal_distribution<float> nd(0.f, 1.f);

  uint64_t shown = 0;
  const auto show = [&](const uint8_t *px, int w, int h) {
    shown++;
    if (frames) std::fwrite(px, 1, static_cast<size_t>(w) * static_cast<size_t>(h) * 4, stdout);
  };
  double t_comb = 0, t_demod = 0, t_decode = 0;
  const auto since = [](Clock::time_point t) { return std::chrono::duration<double>(Clock::now() - t).count(); };

  // One block through: the antennas combined, demodulated, decoded. lost: samples of the stream missing ahead of it.
  std::function<void(size_t, long)> put;
  std::function<Now()> now;
  std::function<std::string()> more = [] { return std::string(); };
  // ours
  std::unique_ptr<kepyur::FrontEnd> fe;
  std::unique_ptr<kepyur::Combiner> comb;
  std::vector<float> d;
  std::vector<uint8_t> noisy;
  // theirs, and that with ours on top
  std::unique_ptr<kp::FrontEnd> module;
  std::unique_ptr<kepyur::Layered> layered;
  kepyur::Layered::Block block;
  const double clock = kp::AdapterLines::clock_from(centre), used = fs < 20e6 || g ? 0 : clock;
  kp::Combiner comb2(kp::Combiner::Stream{fs, offset, fs < 20e6 ? 0 : clock});
  const kp::PictureOpts pic{.comb = true, .hold_torn = boost, .noise_filter = boost, .follow_carrier = boost};
  const auto sink = [&](const kp::Frame &fr) { show(fr.data, fr.width, fr.height); };
  const auto cut_of = [&](long lost) { return kp::StreamCut{.lost = static_cast<uint64_t>(std::llround(static_cast<double>(lost) * kp::kDecoderFs / fs))}; };
  if (g && (ours || fs < 20e6)) comb = std::make_unique<kepyur::Combiner>(kepyur::Combiner::skew_for(fs), false, fs, offset);
  const auto combine = [&](size_t n) {
    if (comb) comb->process(x.data(), y.data(), n);
    else if (g) comb2.process(x.data(), y.data(), n);
  };
  if (ours) {
    kepyur::DecoderOpts o;
    o.ridge = o.clicks = boost, o.follow_carrier = boost && fs >= 20e6;
    fe = std::make_unique<kepyur::FrontEnd>(fs, offset, [&](const kepyur::Frame &fr) { show(fr.data, fr.width, fr.height); }, o,
                                            kepyur::PictureOpts{.hold_torn = boost, .noise_filter = boost});
    put = [&](size_t n, long lost) {
      auto t = Clock::now();
      combine(n);
      t_comb += since(t), t = Clock::now();
      if (lost) fe->missing(static_cast<double>(lost) / fs);
      fe->demod(x.data(), n, d, &noisy);
      t_demod += since(t), t = Clock::now();
      fe->cut_at(fe->cuts());
      fe->decode(d, 0, noisy.empty() ? nullptr : noisy.data(), fe->hole());
      t_decode += since(t);
    };
    now = [&] { const auto s = fe->stats(); return Now{s.acquiring, s.lines, s.lines_locked, s.losses, s.lock_recent}; };
  } else if (which == "module") {
    module = std::make_unique<kp::FrontEnd>(fs, offset, sink, kp::DecoderOpts{.clock_hz = used}, pic);
    put = [&](size_t n, long lost) {
      auto t = Clock::now();
      combine(n);
      t_comb += since(t), t = Clock::now();
      module->demod(x.data(), n, block.d, cut_of(lost));
      t_demod += since(t), t = Clock::now();
      module->decode(block.d);
      t_decode += since(t);
    };
    now = [&] { const auto s = module->stats(); return Now{s.acquiring, s.lines, s.lines_locked, s.losses, s.lock_recent}; };
  } else {
    layered = std::make_unique<kepyur::Layered>(fs, offset, sink, boost, pic, used);
    put = [&](size_t n, long lost) {
      auto t = Clock::now();
      combine(n);
      t_comb += since(t), t = Clock::now();
      layered->demod(x.data(), n, block, cut_of(lost));
      t_demod += since(t), t = Clock::now();
      layered->decode(block);
      t_decode += since(t);
    };
    now = [&] { const auto s = layered->stats(); return Now{s.acquiring, s.lines, s.lines_locked, s.losses, s.lock_recent}; };
    more = [&] { return ", decoders made anew " + std::to_string(layered->restarts()); };
  }

  kepyur::DcRestore dc_a(fs), dc_b(fs);  // (ours, for all three: the streams stay the same)
  const bool undc = fs >= 20e6 && std::fabs(offset) < 5e6;
  const size_t total = seconds > 0 ? static_cast<size_t>(seconds * fs) : SIZE_MAX;
  double bad_until = 0;  // when the lock was last poor
  long missing = 0;
  size_t done = 0;
  while (done < total) {
    const double at = static_cast<double>(done) / fs;
    if (lose && at >= lose_at) {
      for (std::FILE *q : {f, g})
        if (q) std::fseek(q, lose * 4, SEEK_CUR);
      missing = std::exchange(lose, 0);
    }
    size_t n = read(f, x, std::min(kBank, total - done));
    if (g) n = std::min(n, read(g, y, n));
    if (!n) break;
    const bool dip = dip_long > 0 && at >= dip_at && at < dip_at + dip_long;
    for (std::vector<cf> *v : {&x, &y}) {
      if (v == &y && !g) break;
      if (dip)
        for (size_t i = 0; i < n; i++) (*v)[i] *= 0.05f;
      if (const float s = dip ? dip_sd : sd; s > 0)
        for (size_t i = 0; i < n; i++) (*v)[i] += cf(s * nd(rng), s * nd(rng));
    }
    if (undc) {
      dc_a.run(x.data(), n);
      if (g) dc_b.run(y.data(), n);
    }
    put(n, std::exchange(missing, 0));
    done += n;
    if (const Now s = now(); s.acquiring || s.recent < 0.8f) bad_until = static_cast<double>(done) / fs;
  }
  const Now s = now();
  const double T = static_cast<double>(done) / fs;
  std::fprintf(stderr, "%s: %.2f s, frames %llu, losses %llu, lines locked %.1f%%, lock last poor at %.2f s, cpu ms a second: combine %.0f, demod %.0f, decode %.0f%s\n",
               which.c_str(), T, static_cast<unsigned long long>(shown), static_cast<unsigned long long>(s.losses),
               s.lines ? 100. * static_cast<double>(s.locked) / static_cast<double>(s.lines) : 0, bad_until, t_comb / T * 1e3,
               t_demod / T * 1e3, t_decode / T * 1e3, more().c_str());
  return 0;
}
