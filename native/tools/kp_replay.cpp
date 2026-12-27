// kp_replay: run kepyur's scanner DSP and video decoder over a recording (.cs16 + .json from wsdr_probe,
// or .sigmf-data + .sigmf-meta) and print lock numbers. The bench for lock robustness.
//
//   kp_replay REC.cs16 [--offset HZ] [--start S] [--seconds S] [--cnr DB] [--dip S:LONG] [--boost] [--frames] [--stabilize] [-v]
//       The decoder the apps have (layered/analog_decoder.h). --boost: with Weak signal boost, as the app has it on
//       (with --undc). --old: the decoder before that one, kepyur's own (dsp/video.h), to compare.
//       --hold-torn, --noise-filter: these two of the boost's picture switches alone (PictureOpts).
//       --brightness N, --contrast N, --saturation N: the picture adjusted, -100 to 100 each (PictureOpts::look).
//       --no-half: 32-bit floats throughout, on a core that has 16-bit ones.
//       --dip: from S seconds on, for LONG of them, the signal 26 dB down, in noise 15 dB under what it was: a fade.
//   kp_replay REC.cs16 --b REC-b.cs16 [--only-b] [--select] [--skew N]
//       the second antenna's recording beside it (kepyur's own two-antenna recordings): both are combined
//       (dsp/combine.h) and decoded. --undc (with or without --b): the adapter's DC filter undone first
//       (dsp/dc_restore.h), as the radio does on a watch. --only-b: antenna B alone, to compare. --select: the cleaner antenna alone
//       instead of the two combined (Diversity: Best). --skew: samples B leads A, instead of the built-in value;
//       what the recording itself shows is printed first.
//   kp_replay REC.cs16 --record DIR [--mbit N]   (on a phone or a Quest: scripts/phone.sh dvr)
//       recorded as the app does (dvr/recorder.h), in real time: DIR/video.mp4, index and notes. --finish DIR: one
//       that was killed, made whole. On a PC, which has no such encoder: DIR/raw.nv12, the pictures as they would go into
//       it, the notes, and DIR/fields, a line a field: its time in the recording, its time in the take, which of the two.
//   kp_replay REC.cs16 --cnr DB --fade HZ K SEED ...
//       the signal through a channel that fades (Rician, K: how much of it is steady; HZ: how fast it changes), each
//       antenna its own, --cnr its mean: what a flight behind trees does, with the clean take there to compare with.
//   kp_replay REC.cs16 --frames | ffplay -f rawvideo -pixel_format rgb0 -video_size 720x484 -i -
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "../radio/picture_grade.h"
#include "analog_decoder.h"
#include "combine.h"
#include "dc_restore.h"
#include "log.h"
#include "spectrum.h"
#include "stabilize.h"
#include "video.h"
#if defined(__ANDROID__)
#include <dlfcn.h>
#include <fcntl.h>
#include <sys/resource.h>
#include <unistd.h>

#include <thread>

#include "encoder_ndk.h"
#else
#include <fcntl.h>
#include <unistd.h>

#include "notes_file.h"
#include "recorder.h"
#endif

using namespace kp;

#if defined(__ANDROID__)
// --record
struct Recording {
  int fd[3];
  std::unique_ptr<Recorder> recorder;
  std::vector<double> push_ms;
  std::chrono::steady_clock::time_point t0 = std::chrono::steady_clock::now();
  double late = 0;
  static int file(const std::string &dir, const char *name, bool fresh) {
    return open((dir + "/" + name).c_str(), O_RDWR | O_CREAT | (fresh ? O_TRUNC : 0), 0644);
  }
  Recording(const std::string &dir, int mbit) : fd{file(dir, "video.mp4", true), file(dir, "index", true), file(dir, "notes", true)} {
    // (a codec answers on the process's binder threads, which an app has and a program does not)
    if (void *lib = dlopen("libbinder_ndk.so", RTLD_NOW))
      if (auto *begin = reinterpret_cast<void (*)()>(dlsym(lib, "ABinderProcess_startThreadPool"))) begin();
    recorder = std::make_unique<Recorder>(ndk_encoder(), fd[0], fd[1], fd[2], RecordOpts{.mbit = mbit});
  }
  void push(const Frame &f) {
    const auto t = std::chrono::steady_clock::now();
    recorder->push(f);
    if (f.finished()) push_ms.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count());
  }
  void pace(double at_s) {  // as fast as it would come off the air
    const double ahead = at_s - std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    late = std::max(late, -ahead);
    if (ahead > 0) std::this_thread::sleep_for(std::chrono::duration<double>(ahead));
  }
  void report() {
    const RecordStatus s = recorder->stop();
    rusage all, own;
    getrusage(RUSAGE_SELF, &all), getrusage(RUSAGE_THREAD, &own);
    const auto cpu = [](const rusage &r) { return static_cast<double>(r.ru_utime.tv_sec + r.ru_stime.tv_sec) + static_cast<double>(r.ru_utime.tv_usec + r.ru_stime.tv_usec) / 1e6; };
    std::sort(push_ms.begin(), push_ms.end());
    const auto at = [&](double q) { return push_ms.empty() ? 0 : push_ms[static_cast<size_t>(q * static_cast<double>(push_ms.size() - 1))]; };
    std::fprintf(stderr, "recorded: %.2f s, %d fields, %d dropped, end \"%s\"; video %.2f MB, notes %.2f MB; push %.2f ms, 99%% %.2f, worst %.2f; "
                 "the recorder's threads %.1f %% of a core; the replay up to %.0f ms late\n", s.seconds, s.fields, s.dropped, s.end.c_str(),
                 static_cast<double>(lseek(fd[0], 0, SEEK_END)) / 1e6, static_cast<double>(lseek(fd[2], 0, SEEK_END)) / 1e6, at(0.5), at(0.99), at(1),
                 100 * (cpu(all) - cpu(own)) / std::max(0.1, s.seconds), 1e3 * late);
  }
};
#else
struct Recording {
  int notes_fd;
  std::FILE *raw, *fields;
  NotesWriter notes;
  std::vector<uint8_t> nv12;
  double at0 = NAN;
  static std::FILE *file(const std::string &path) {
    std::FILE *f = std::fopen(path.c_str(), "wb");
    if (!f) std::perror(path.c_str()), std::exit(1);
    return f;
  }
  explicit Recording(const std::string &dir)
      : notes_fd(open((dir + "/notes").c_str(), O_RDWR | O_CREAT | O_TRUNC, 0644)), raw(file(dir + "/raw.nv12")), fields(file(dir + "/fields")), notes(notes_fd) {}
  ~Recording() { notes.flush(), close(notes_fd), std::fclose(raw), std::fclose(fields); }
  void push(const Frame &f) {
    if (!f.finished() || !f.notes) return;
    nv12.resize(static_cast<size_t>(f.width) * static_cast<size_t>(f.height) * 3 / 2);
    to_nv12(f.data, f.width, f.height, nv12.data());
    std::fwrite(nv12.data(), 1, nv12.size(), raw);
    if (std::isnan(at0)) at0 = f.notes->at_s;
    const uint64_t pts = static_cast<uint64_t>(std::llround((f.notes->at_s - at0) * kClock));
    notes.add(*f.notes, pts);
    std::fprintf(fields, "%llu %.6f %d\n", static_cast<unsigned long long>(pts), f.notes->at_s, f.notes->parity);
  }
};
#endif

static double json_number(const std::string &txt, const char *key) {
  const auto p = txt.find(std::string("\"") + key + "\"");
  if (p == std::string::npos) return NAN;
  const auto c = txt.find(':', p + std::strlen(key) + 2);  // after the key (sigmf keys contain ':')
  return std::atof(txt.c_str() + c + 1);
}

// One of the picture's three values off the command line (clamped: an int8_t would wrap).
static int8_t percent(const char *text) { return static_cast<int8_t>(std::clamp(std::atoi(text), -100, 100)); }

// The rows in a brightness that is not theirs: two of a row's three thirds more than 30 of 255 off the middle of the five
// pictures around it (a level the decoder has wrong shows as a band; the lines locked say nothing of it).
struct WrongRows {
  std::vector<std::vector<std::array<int, 3>>> last;  // the last five pictures' rows
  size_t rows = 0, wrong = 0;
  void add(const uint8_t *px, int w, int h) {
    std::vector<std::array<int, 3>> p(static_cast<size_t>(h));
    for (size_t y = 0; y < p.size(); y++)
      for (int t = 0; t < 3; t++) {
        int sum = 0, n = 0;
        for (int x = w * (1 + 10 * t) / 32; x < w * (11 + 10 * t) / 32; x += 4, n++) {
          const uint8_t *c = px + 4 * (y * static_cast<size_t>(w) + static_cast<size_t>(x));
          sum += (77 * c[0] + 150 * c[1] + 29 * c[2]) >> 8;
        }
        p[y][static_cast<size_t>(t)] = sum / n;
      }
    if (!last.empty() && last[0].size() != p.size()) last.clear();
    last.push_back(std::move(p));
    if (last.size() < 5) return;
    for (size_t y = 0; y < last[2].size(); y++, rows++) {
      int off = 0;
      for (size_t t = 0; t < 3; t++) {
        int v[5];
        for (size_t k = 0; k < 5; k++) v[k] = last[k][y][t];
        std::nth_element(v, v + 2, v + 5);
        off += std::abs(last[2][y][t] - v[2]) > 30;
      }
      wrong += off >= 2;
    }
    last.erase(last.begin());
  }
};

int main(int argc, char **argv) {
  std::string file, file_b;
  std::string record;
#if defined(__ANDROID__)
  int mbit = 8;
#endif
  double fade_hz = 0, fade_k = 2;
  unsigned fade_seed = 1;
  double offset = NAN, start = 0, seconds = 0, cnr = NAN, fs = 40e6, mix = 0;
  double dip_at = 0, dip_long = 0;
  bool boost = false, old = false, half_floats = true;
  bool frames = false, as20 = false, stabilize = false, only_b = false, select = false, undc = false;
  PictureOpts pic;
  int skew = -1;
  int burst = 0, burst_keep = 1, burst_seed = 1;
  std::string burst_as;
  for (int i = 1; i < argc; i++) {
    const std::string k = argv[i];
    auto v = [&] { return i + 1 < argc ? argv[++i] : (std::fprintf(stderr, "missing value\n"), std::exit(2), ""); };
    if (k == "--offset") offset = std::atof(v());
    else if (k == "--start") start = std::atof(v());
    else if (k == "--seconds") seconds = std::atof(v());
    else if (k == "--cnr") cnr = std::atof(v());
    else if (k == "--fs") fs = std::atof(v());
    else if (k == "--mix") mix = std::atof(v());
    else if (k == "--as20") as20 = true;  // emulate the adapter at 20 MS/s: ~18.4 MHz filter, decimate by 2  // shift the recording by HZ (scanner edge tests)
    else if (k == "--frames") frames = true;
    else if (k == "--stabilize") stabilize = true;  // the picture steadied (dsp/stabilize.h), as Settings' Stabilize
    else if (k == "--boost") boost = pic.hold_torn = pic.noise_filter = true;
    else if (k == "--old") old = true;
    else if (k == "--dip") {
      if (std::sscanf(v(), "%lf:%lf", &dip_at, &dip_long) != 2) return std::fprintf(stderr, "--dip S:LONG\n"), 2;
    }
    else if (k == "--hold-torn") pic.hold_torn = true;  // Hold torn lines (dsp/torn_lines.h)
    else if (k == "--noise-filter") pic.noise_filter = true;  // Noise filter (dsp/noise_filter.h)
    else if (k == "--notes") pic.notes = true;  // what the decoder knows of each part of a field (dsp/field_notes.h)
    else if (k == "--fade") fade_hz = std::atof(v()), fade_k = std::atof(v()), fade_seed = static_cast<unsigned>(std::atoi(v()));
    else if (k == "--record") record = v(), pic.notes = true;
#if defined(__ANDROID__)
    else if (k == "--mbit") mbit = std::atoi(v());
    else if (k == "--finish") {
      const std::string dir = v();
      const Finished r = finish_mp4(Recording::file(dir, "video.mp4", false), Recording::file(dir, "index", false));
      std::fprintf(stderr, "finished: %s, %.2f s, %d fields\n", r.ok ? "ok" : "nothing", r.seconds, r.samples);
      return r.ok ? 0 : 1;
    }
#endif
    else if (k == "--brightness") pic.brightness = percent(v());
    else if (k == "--contrast") pic.contrast = percent(v());
    else if (k == "--saturation") pic.saturation = percent(v());
    else if (k == "--no-half") half_floats = false;  // 32-bit floats throughout
    // banks of 8192 samples lost, BURST of them with KEEP kept after each, once a second at a place by SEED: cut out,
    // as zeros (gaps the radio filled in, to 2026-12), or cut out and the decoder told (Missing)
    else if (k == "--burst") burst = std::atoi(v()), burst_keep = std::atoi(v()), burst_seed = std::atoi(v()), burst_as = v();
    else if (k == "--b") file_b = v();
    else if (k == "--only-b") only_b = true;
    else if (k == "--select") select = true;
    else if (k == "--undc") undc = true;  // the adapter's DC filter undone ahead of the combiner, as the radio does
    else if (k == "--skew") skew = std::atoi(v());
    else if (k == "-v") set_log_debug(true);
    else if (k[0] != '-') file = k;
    else {
      std::fprintf(stderr, "usage: kp_replay REC.cs16 [--offset HZ] [--start S] [--seconds S] [--cnr DB] [--dip S:LONG] [--boost] [--old] [--frames] [-v]\n"
                           "       [--brightness N] [--contrast N] [--saturation N]\n");
      return 2;
    }
  }
  if (file.empty()) return 2;
  double centre = NAN;
  {
    const auto dot = file.rfind('.');
    const std::string base = file.substr(0, dot), ext = file.substr(dot);
    std::ifstream m(ext == ".sigmf-data" ? base + ".sigmf-meta" : base + ".json");
    if (m) {
      const std::string txt((std::istreambuf_iterator<char>(m)), {});
      double r = json_number(txt, ext == ".sigmf-data" ? "core:sample_rate" : "sample_rate");
      if (!std::isnan(r)) fs = r;
      if (ext == ".sigmf-data") centre = json_number(txt, "core:frequency");
      else if (!std::isnan(json_number(txt, "centre_hz"))) {
        centre = json_number(txt, "centre_hz");  // kepyur's own recordings
      } else {
        const double ch = json_number(txt, "channel") + (fs >= 40e6 ? 2 : 0);  // primary -> centre at BW40
        centre = (5000 + 5 * ch) * 1e6;
      }
    }
  }
  FILE *f = std::fopen(file.c_str(), "rb");
  if (!f) {
    std::perror(file.c_str());
    return 1;
  }
  FILE *fb = nullptr;  // antenna B: the same layout, sample for sample
  if (!file_b.empty() && !(fb = std::fopen(file_b.c_str(), "rb"))) {
    std::perror(file_b.c_str());
    return 1;
  }
  const auto seek = [&](long byte) {
    std::fseek(f, byte, SEEK_SET);
    if (fb) std::fseek(fb, byte, SEEK_SET);
  };
  seek(static_cast<long>(start * fs) * 4);
  const size_t total = seconds > 0 ? static_cast<size_t>(seconds * fs) : SIZE_MAX;

  std::vector<int16_t> raw(2 * 65536), raw_b(2 * 65536);
  std::vector<cf> x(65536), xb(65536);
  double mix_ph = 0;
  auto read_block = [&](size_t want) -> size_t {
    size_t n = std::fread(raw.data(), 4, std::min<size_t>(want, 65536), f);
    if (fb) n = std::min(n, std::fread(raw_b.data(), 4, n, fb));  // (a B that ends early ends the replay)
    for (size_t i = 0; i < n; i++) x[i] = cf(raw[2 * i] / 16.f, raw[2 * i + 1] / 16.f);
    if (fb)
      for (size_t i = 0; i < n; i++) xb[i] = cf(raw_b[2 * i] / 16.f, raw_b[2 * i + 1] / 16.f);
    if (mix != 0)
      for (size_t i = 0; i < n; i++) {
        const cf rot(static_cast<float>(std::cos(mix_ph)), static_cast<float>(std::sin(mix_ph)));
        x[i] *= rot;
        xb[i] *= rot;
        mix_ph = std::fmod(mix_ph + 2 * M_PI * mix / fs, 2 * M_PI);
      }
    return n;
  };

  // ---- scanner view of the first 25 ms: humps + sync check ----
  {
    const long pos = std::ftell(f);
    const size_t want = static_cast<size_t>(0.1 * fs);
    std::vector<cf> buf, buf_b;
    while (buf.size() < want) {
      const size_t n = read_block(want - buf.size());
      if (!n) break;
      buf.insert(buf.end(), x.begin(), x.begin() + n);
      if (fb) buf_b.insert(buf_b.end(), xb.begin(), xb.begin() + n);
    }
    if (fb && buf.size() > 4096) {
      // where the two antennas line up: A against B at each lag (B leads A by `lag` samples), DC out of both
      const size_t n = std::min<size_t>(buf.size(), 1 << 19);
      std::complex<double> ma{}, mb{};
      for (size_t i = 0; i < n; i++) ma += buf[i], mb += buf_b[i];
      ma /= double(n), mb /= double(n);
      const int lo = -4, hi = 16;
      std::vector<double> c(hi - lo + 1);
      int best = 0;
      for (int lag = lo; lag <= hi; lag++) {
        std::complex<double> acc{};
        for (size_t i = hi; i + hi < n; i++)
          acc += (std::complex<double>(buf[i]) - ma) * std::conj(std::complex<double>(buf_b[i - lag]) - mb);
        c[lag - lo] = std::abs(acc);
        if (c[lag - lo] > c[best - lo]) best = lag;
      }
      double frac = best;
      if (best > lo && best < hi) {  // the peak of the parabola through the three largest
        const double l = c[best - 1 - lo], m = c[best - lo], r = c[best + 1 - lo];
        frac += 0.5 * (l - r) / (l - 2 * m + r);
      }
      std::fprintf(stderr, "antennas: B leads A by %.1f samples = %.0f ns in this recording (built in: %.0f ns)\n", frac,
                   frac / fs * 1e9, Combiner::kLeadNs);
    }
    Psd psd(1024);
    psd.add(buf.data(), std::min(buf.size(), static_cast<size_t>(0.025 * fs)));
    const auto humps = find_humps(psd.db(), fs, 0.42 * fs);
    std::fprintf(stderr, "scan: %zu hump(s) in +-%.0f MHz around %.1f MHz\n", humps.size(), 0.42 * fs / 1e6, centre / 1e6);
    for (const auto &h : humps) {
      const auto vc = check_video(buf.data(), buf.size(), fs, h.offset_hz);
      const double mhz = (centre + h.offset_hz - mix) / 1e6;  // --mix moves the signal, not the centre
      const auto *ch = nearest_channel(mhz);
      std::fprintf(stderr, "  %+.2f MHz (%.1f MHz %s) width %.1f MHz snr %.1f dB -> %s %s lock %.2f dev %.1f MHz\n",
                   h.offset_hz / 1e6, mhz, ch ? ch->name : "--", h.width_hz / 1e6, h.snr_db,
                   vc.video ? "VIDEO" : "no video", vc.std_name, vc.lock, vc.dev_mhz);
      if (std::isnan(offset) && vc.video) offset = h.offset_hz;
    }
    seek(pos);
  }
  if (std::isnan(offset)) {
    std::fprintf(stderr, "no video found; pass --offset\n");
    offset = -1e6;
  }

  // ---- decode ----
  // --as20: a 63-tap low-pass at 9.2 MHz (the chip's BW20 filter is ~18.4 MHz at -3 dB), then every other
  // sample; in place
  std::vector<float> h20(63);
  std::vector<cf> hist20(62, cf{});
  for (int i = 0; i < 63; i++) {
    const double k = i - 31, w = 0.42 - 0.5 * std::cos(2 * M_PI * i / 62) + 0.08 * std::cos(4 * M_PI * i / 62);
    h20[i] = static_cast<float>((k == 0 ? 2 * 9.2e6 / 40e6 : std::sin(2 * M_PI * 9.2e6 / 40e6 * k) / (M_PI * k)) * w);
  }
  int ph20 = 0, ph20_b = 0;
  std::vector<cf> hist20_b(62, cf{});
  auto dec20 = [&](cf *xs, size_t n, std::vector<cf> &hist20, int &ph20) -> size_t {
    std::vector<cf> w(hist20);
    w.insert(w.end(), xs, xs + n);
    size_t o = 0;
    for (size_t i = 62; i < w.size(); i++) {
      if ((ph20++ & 1) == 0) {
        cf acc{};
        for (int t = 0; t < 63; t++) acc += w[i - t] * h20[t];
        xs[o++] = acc;
      }
    }
    hist20.assign(w.end() - 62, w.end());
    return o;
  };
  const double fs_dec = as20 ? fs / 2 : fs;
  int fw = 0, fh = 0;
  WrongRows bright;
  double bright_s = 0;
  Stabilizer steady;
  double steady_s = 0;
  int steady_n = 0, steady_none = 0;
  float steady_px = 0, steady_roll = 0;  // the largest corrections
  if (fs_dec != 10e6 && fs_dec != 20e6 && fs_dec != 40e6) {  // (the decoder works at 20 MS/s: FrontEnd)
    std::fprintf(stderr, "%.3f MS/s: only 10, 20 and 40 are decoded\n", fs_dec / 1e6);
    return 1;
  }
  std::unique_ptr<Recording> recording;
#if defined(__ANDROID__)
  if (!record.empty()) recording = std::make_unique<Recording>(record, mbit);
#else
  if (!record.empty()) recording = std::make_unique<Recording>(record);
#endif
  const auto on_frame = [&](const Frame &fr) {
    if (recording) recording->push(fr);
    fw = fr.width;
    fh = fr.height;
    const auto tw = std::chrono::steady_clock::now();
    if (fr.finished()) bright.add(fr.data, fr.width, fr.height);
    bright_s += std::chrono::duration<double>(std::chrono::steady_clock::now() - tw).count();
    const uint8_t *px = fr.data;
    if (stabilize) {
      const auto t0 = std::chrono::steady_clock::now();
      px = steady.step(fr.data, fr.width, fr.height, false, static_cast<float>((fr.std->field_lines + 0.5) * fr.std->T_us * 1e-6));
      steady_s += std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
      steady_n++, steady_none += !steady.found();
      const Stabilizer::Motion c = steady.correction();
      steady_px = std::max({steady_px, std::fabs(c.x), std::fabs(c.y)}), steady_roll = std::max(steady_roll, std::fabs(c.roll));
    }
    if (frames) std::fwrite(px, 1, static_cast<size_t>(fr.width) * fr.height * 4, stdout);
  };
  // Either decoder: the two halves, on blocks of n samples (in 16-bit floats: every I, then every Q), so many seconds
  // of the stream missing ahead.
  std::function<void(size_t n, const cf *x, const uint16_t *half, double missing)> demod;
  std::function<void()> decode;
  std::function<DecoderStats()> stats;
  [[maybe_unused]] bool takes_halves = false;  // (arm64)
  const bool both = fb && !only_b;
  std::unique_ptr<AnalogDecoder> now;
  AnalogDecoder::Block block;
  std::unique_ptr<FrontEnd> before;
  std::vector<float> dbuf;
  std::vector<uint8_t> noisy;
  if (old) {
    DecoderOpts o;
    o.ridge = o.clicks = boost, o.follow_carrier = boost && fs_dec >= 20e6, o.half_floats = half_floats;
    before = std::make_unique<FrontEnd>(fs_dec, offset, on_frame, o, pic);
    takes_halves = before->takes_halves();
    demod = [&](size_t n, const cf *xs, const uint16_t *half, double missing) {
      if (missing > 0) before->missing(missing);
      if (half) before->demod_halves(half, half + n, n, dbuf, &noisy);
      else before->demod(xs, n, dbuf, &noisy);
    };
    decode = [&] {
      before->cut_at(before->cuts());
      before->read(before->readings());
      before->decode(dbuf, 0, noisy.empty() ? nullptr : noisy.data(), before->hole());
    };
    stats = [&] { return before->stats(); };
  } else {
    now = std::make_unique<AnalogDecoder>(fs_dec, offset, on_frame, AnalogDecoder::Opts{boost, std::isnan(centre) ? 0 : centre, half_floats}, pic);
    takes_halves = now->takes_halves();
    demod = [&](size_t n, const cf *xs, const uint16_t *half, double missing) {
      if (half) now->demod_halves(half, half + n, n, block, {.seconds = missing});
      else now->demod(xs, n, block, {.seconds = missing});
    };
    decode = [&] { now->decode(block); };
    stats = [&] { return now->stats(); };
  }
  std::mt19937 rng(1);
  std::normal_distribution<float> nd(0.f, 1.f);
  float noise_sd = 0, dip_sd = 0;
  if (!std::isnan(cnr) || dip_long > 0) {  // add white noise for this carrier-to-noise ratio in an 18 MHz video channel
    double p = 0;
    const size_t n = read_block(1 << 16);
    for (size_t i = 0; i < n; i++) p += std::norm(x[i]);
    p /= std::max<size_t>(1, n);
    // p is ~all signal (the recordings are ~30 dB above the floor); noise spreads over the whole fs
    const auto sd_at = [&](double db) { return static_cast<float>(std::sqrt(p / std::pow(10, db / 10) * (fs / 18e6) / 2)); };
    if (!std::isnan(cnr)) noise_sd = sd_at(cnr);
    dip_sd = sd_at(15);
    seek(static_cast<long>(start * fs) * 4);
    std::fprintf(stderr, "adding noise: sd %.1f per component (input power %.1f)\n", noise_sd, p);
  }
  // (Clarke's model: twelve waves from as many directions, and the steady part)
  std::vector<std::array<double, 2>> waves[2];
  {
    std::mt19937 r(fade_seed);
    std::uniform_real_distribution<double> turn(0, 2 * M_PI);
    for (auto &w : waves)
      for (int i = 0; i < 12; i++) {
        const double hz = fade_hz * std::cos(turn(r));
        w.push_back({hz, turn(r)});
      }
  }
  const auto fade = [&](size_t antenna, double t) {
    std::complex<double> g(std::sqrt(fade_k / (fade_k + 1)), 0);
    for (const auto &w : waves[antenna]) g += std::polar(std::sqrt(1 / (12 * (fade_k + 1))), 2 * M_PI * w[0] * t + w[1]);
    return g;
  };
  Combiner combiner(skew >= 0 ? skew : Combiner::skew_for(fs_dec), select, fs_dec, offset);
  DcRestore dc(fs), dc_b(fs);
  // The antennas combined into 16-bit floats and demodulated from them where the radio would (Radio::watch_analog;
  // --no-half: never): x16, the ADC's integers again, which is not timed (the radio has them from the bank's words)
  std::vector<int16_t> x16[4];
  std::vector<uint16_t> h16;
  size_t n_half = 0;
  double t_demod = 0, t_decode = 0, t_combine = 0;
  size_t done = 0, next_report = static_cast<size_t>(fs);
  uint64_t last_frames = 0, last_drawn = 0, last_torn = 0;
  const auto t0 = std::chrono::steady_clock::now();
  std::mt19937 burst_rng(burst_seed);
  double burst_at = 0.5 + 0.1 * (burst_rng() % 1000) / 1000, hole = 0;
  int burst_i = 0;
  double poor_until = 0;  // when the lock was last poor
  PictureGrade grade(kPoorSyncSnr, kOkSyncSnr);  // as Radio::decode_analog_loop has them
  TornGrade torn;
  int graded = 0, graded_poor = 0;
  while (done < total) {
    const size_t n = read_block(std::min<size_t>(8192, total - done));  // (a bank, as the radio has them: the combiner goes by the block)
    if (!n) break;
    if (burst && done / fs >= burst_at) {
      const bool gone = burst_i % (burst_keep + 1) == 0;
      if (++burst_i >= burst * (burst_keep + 1)) burst_i = 0, burst_at = std::floor(burst_at) + 1.5 + 0.1 * (burst_rng() % 1000) / 1000;
      if (gone && burst_as == "zero") {
        std::fill(x.begin(), x.begin() + n, cf{}), std::fill(xb.begin(), xb.begin() + n, cf{});
      } else if (gone) {
        done += n, hole += n / fs;
        continue;
      }
    }
    for (size_t a = 0; fade_hz > 0 && a < (fb ? 2 : 1); a++) {
      const std::complex<double> from = fade(a, static_cast<double>(done) / fs), to = fade(a, static_cast<double>(done + n) / fs);
      for (size_t i = 0; i < n; i++) (a ? xb : x)[i] *= cf(from + (to - from) * (static_cast<double>(i) / static_cast<double>(n)));
    }
    const bool dip = dip_long > 0 && done / fs >= dip_at && done / fs < dip_at + dip_long;
    const float sd = dip ? dip_sd : noise_sd;
    for (std::vector<cf> *to : {&x, &xb}) {  // (each its own noise: what two antennas are for)
      if (to == &xb && !fb) break;
      for (size_t i = 0; dip && i < n; i++) (*to)[i] *= 0.05f;
      for (size_t i = 0; sd > 0 && i < n; i++) (*to)[i] += cf(sd * nd(rng), sd * nd(rng));
    }
    if (undc) {
      dc.run(x.data(), n);
      if (fb) dc_b.run(xb.data(), n);
    }
    if (only_b) std::copy(xb.begin(), xb.begin() + n, x.begin());
    size_t nn = n;
    if (as20) {
      nn = dec20(x.data(), n, hist20, ph20);
      if (both) dec20(xb.data(), n, hist20_b, ph20_b);
    }
    bool half = false;
#if defined(__aarch64__)
    half = both && !undc && !as20 && sd == 0 && mix == 0 && fs_dec >= 40e6 && takes_halves && combiner.halves(nn);
    if (half) {
      for (int t = 0; t < 4; t++) {
        x16[t].resize(nn);
        const cf *from = t < 2 ? x.data() : xb.data();
        for (size_t i = 0; i < nn; i++) x16[t][i] = static_cast<int16_t>(t % 2 ? from[i].imag() : from[i].real());
      }
      h16.resize(2 * nn + 16);
    }
#endif
    const auto tc = std::chrono::steady_clock::now();
#if defined(__aarch64__)
    if (half) {
      const int16_t *const p[4] = {x16[0].data(), x16[1].data(), x16[2].data(), x16[3].data()};
      combiner.process(p, nn, h16.data(), h16.data() + nn);
      n_half += nn;
    } else
#endif
    if (both) combiner.process(x.data(), xb.data(), nn);
    const auto ta = std::chrono::steady_clock::now();
    t_combine += std::chrono::duration<double>(ta - tc).count();
    demod(nn, x.data(), half ? h16.data() : nullptr, burst_as == "told" ? hole : 0);
    hole = 0;
    const auto tb = std::chrono::steady_clock::now();
    decode();
    t_demod += std::chrono::duration<double>(tb - ta).count();
    t_decode += std::chrono::duration<double>(std::chrono::steady_clock::now() - tb).count();
    done += n;
    {
      const auto s = stats();
      const auto ms = static_cast<int64_t>(static_cast<double>(done) / fs * 1e3);
      if (s.acquiring || s.lock_recent < 0.8f) poor_until = static_cast<double>(done) / fs;
      if (ms / 100 > graded) {
        if (s.sync_snr > 0) grade.add(s.sync_snr, 1, ms);
        torn.add(s.rows_torn, s.rows_drawn, s.acquisitions, ms);
        graded++, graded_poor += grade.poor() || torn.poor();
      }
    }
#if defined(__ANDROID__)
    if (recording) recording->pace(static_cast<double>(done) / fs);
#endif
    if (done >= next_report) {
      next_report += static_cast<size_t>(fs);
      const auto s = stats();
      std::fprintf(stderr, "t=%5.1fs %s %s lock(recent) %.2f lines %llu/%llu fields %llu frames +%llu acq %llu lost %llu tip %.2f blank %.2f sync snr %.1f torn %.0f%% filter %.0f MHz%s colour %s (burst err %.2f)\n",
                   done / fs, s.acquiring ? "ACQ " : "LOCK", s.std_name, s.lock_recent, (unsigned long long)s.lines_locked,
                   (unsigned long long)s.lines, (unsigned long long)s.fields, (unsigned long long)(s.frames - last_frames),
                   (unsigned long long)s.acquisitions, (unsigned long long)s.losses, s.tip, s.blank, s.sync_snr,
                   100.0 * (s.rows_torn - last_torn) / std::max<uint64_t>(1, s.rows_drawn - last_drawn), s.filter_mhz,
                   s.holding ? " held" : "", s.colour ? "on" : "off", s.burst_err);
      if (both) std::fprintf(stderr, "         antennas: a %.1f dB, b %.1f dB\n", combiner.snr_db(0), combiner.snr_db(1));
      last_frames = s.frames, last_drawn = s.rows_drawn, last_torn = s.rows_torn;
    }
  }
#if defined(__ANDROID__)
  if (recording) recording->report();
#endif
  const double dt = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
  const auto s = stats();
  std::fprintf(stderr, "done: %.2f s of IQ in %.2f s (%.1fx realtime), offset %+.3f MHz, frames %llu (%dx%d), "
               "acquisitions %llu, losses %llu, re-phases %llu, level jumps %llu, fields coasted %llu put right %llu, holds %llu, "
               "filter changes %llu, lines locked %.1f%%, rows in a wrong brightness %.2f%%, graded poor %.0f%%, lock last poor at %.2f s\n",
               done / fs, dt, done / fs / dt, offset / 1e6, (unsigned long long)s.frames, fw, fh,
               (unsigned long long)s.acquisitions, (unsigned long long)s.losses, (unsigned long long)s.rephases,
               (unsigned long long)s.level_jumps, (unsigned long long)s.fields_coasted, (unsigned long long)s.starts_put_right,
               (unsigned long long)s.holds, (unsigned long long)s.filter_changes,
               s.lines ? 100.0 * s.lines_locked / s.lines : 0.0, bright.rows ? 100.0 * bright.wrong / bright.rows : 0.0, 100.0 * graded_poor / std::max(1, graded), poor_until);
  if (both && select) std::fprintf(stderr, "select: %lu switches (%.0f a second)\n", combiner.switches(), combiner.switches() / (done / fs));
  if (stabilize && steady_n)
    std::fprintf(stderr, "stabilize: %.2f ms a field, %d of %d fields with nothing to measure, corrections up to %.1f px and %.2f degrees\n",
                 1e3 * steady_s / steady_n, steady_none, steady_n, steady_px, steady_roll * 180 / M_PI);
  if (n_half) std::fprintf(stderr, "combined into 16-bit floats: %.0f %% of the samples\n", 100.0 * n_half / done);
  std::fprintf(stderr, "cpu per second of IQ: combine %.0f ms, demod %.0f ms, decode %.0f ms\n",
               t_combine / (done / fs) * 1e3, t_demod / (done / fs) * 1e3, (t_decode - bright_s) / (done / fs) * 1e3);
  return 0;
}
