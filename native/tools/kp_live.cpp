// kp_live: kepyur's radio (scan / watch / stream test) on the desktop with the adapter plugged in; kp_sim is the
// same program against a recording played back as a tunable adapter (tools/sim_receiver.cpp).
//   kp_live --scan                          scan, then watch the best pilot
//   kp_live --survey                        the looping scan (Radio::survey: pass after pass, nothing watched)
//   ... --low-band-at S                     after S seconds, the looping scan goes over to the low band
//   kp_live --watch 5769                    watch one frequency (MHz), whether or not anything is there
//   kp_live --test 1 60                     stream test: rate_sel (1 = 40 MS/s, 2 = 20 MS/s), seconds
//   kp_live --idle                          open the adapter and stay idle (the stream runs, nothing tuned)
//   ... --antennas 2|best                   both of the adapter's antennas: combined, or the better one at a
//                                           time (default 1: antenna A)
//   ... --snapshots PREFIX                  each picture of a listed channel, as PREFIX-NAME-NUMBER.ppm
//   ... --stop-after S                      end the scan after S seconds (watch what it found, else idle)
//   ... --retune S MHZ                      after S seconds, watch MHZ instead
//   ... --rate 40|20|10|auto                the watch's sample rate, MS/s (default 20; auto: Radio::set_watch_rate)
//   ... --gain DB|auto                      fixed gain, or Auto (the default)
//   ... --record SECONDS PREFIX             save the first SECONDS of the watch as PREFIX.cs16 + .json (two
//                                           antennas: + PREFIX-b.cs16), then stop
//   ... --strips                            the watched picture in strips as it is decoded (Radio::set_strips);
//                                           --frames still writes whole pictures, each put together from its strips
//   ... --stabilize                         the watched picture steadied (Radio::set_stabilize: Settings' Stabilize)
//   ... --ridge                             a picture kept on a signal too weak for one (Radio::set_ridge: Settings'
//                                           Weak signal boost)
//   ... --narrow                            every stream at 10 MS/s, the scan too (Radio::set_narrow: the web's
//                                           multi-window mode)
//   ... --narrow-at S                       after S seconds, --narrow (a second web window opening)
//   ... --frames | ffplay -f rawvideo -pixel_format rgb0 -video_size 720x484 -framerate 60 -fflags nobuffer -i -
//                                           (PAL: 720x576)
// Status JSON goes to stderr once a second; on exit, `spectrum ` and the band picture's JSON (5630..5955 MHz).
#include <map>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include "log.h"
#include "radio.h"
#include "snapshot.h"

using namespace kp;
static std::atomic<bool> g_stop{false};

int main(int argc, char **argv) {
  std::string mode = "scan";
  double mhz = 5769, secs = 60, rec_secs = 0, stop_after = -1, retune_s = -1, retune_mhz = 0, low_band_at = -1, narrow_at = -1, gain = Radio::kGainAuto, rest_from = -1, rest_to = -1;
  std::string rec_prefix, snap_prefix;
  uint64_t snap_last = 0;
  int rate = 1, watch_rate = 2;
  Diversity diversity = Diversity::One;
  bool frames = false, strips = false, stabilize = false, ridge = false, undc = true, narrow = false;
  for (int i = 1; i < argc; i++) {
    const std::string k = argv[i];
    if (k == "--scan") mode = "scan";
    else if (k == "--survey") mode = "survey";
    else if (k == "--idle") mode = "idle";
    else if (k == "--narrow-at" && i + 1 < argc) narrow_at = std::atof(argv[++i]);
    else if (k == "--low-band-at" && i + 1 < argc) low_band_at = std::atof(argv[++i]);
    else if (k == "--gain" && i + 1 < argc) gain = std::string(argv[++i]) == "auto" ? Radio::kGainAuto : std::atof(argv[i]);
    else if (k == "--watch" && i + 1 < argc) { mode = "watch"; mhz = std::atof(argv[++i]); }
    else if (k == "--test" && i + 2 < argc) { mode = "test"; rate = std::atoi(argv[++i]); secs = std::atof(argv[++i]); }
    else if (k == "--rate" && i + 1 < argc) {
      const std::string r = argv[++i];
      watch_rate = r == "auto" ? kRateAuto : r == "40" ? 1 : r == "10" ? 3 : 2;
    }
    else if (k == "--snapshots" && i + 1 < argc) snap_prefix = argv[++i];
    else if (k == "--stop-after" && i + 1 < argc) stop_after = std::atof(argv[++i]);
    else if (k == "--retune" && i + 2 < argc) { retune_s = std::atof(argv[++i]); retune_mhz = std::atof(argv[++i]); }
    else if (k == "--rest" && i + 2 < argc) { rest_from = std::atof(argv[++i]); rest_to = std::atof(argv[++i]); }
    else if (k == "--frames") frames = true;
    else if (k == "--no-undc") undc = false;
    else if (k == "--strips") strips = true;
    else if (k == "--stabilize") stabilize = true;
    else if (k == "--ridge") ridge = true;
    else if (k == "--narrow") narrow = true;
    else if (k == "--antennas" && i + 1 < argc) {
      const std::string v = argv[++i];
      diversity = v == "best" ? Diversity::Best : v == "2" ? Diversity::Combine : Diversity::One;
    }
    else if (k == "--record" && i + 2 < argc) { rec_secs = std::atof(argv[++i]); rec_prefix = argv[++i]; }
    else if (k == "-v") set_log_debug(true);
    else {
      std::fprintf(stderr, "usage: kp_live [--scan [--stop-after SECONDS] | --survey [--low-band-at SECONDS] | --idle | --watch MHZ [--retune SECONDS MHZ] [--rest FROM TO (s)] | --test RATE_SEL SECONDS] "
                           "[--antennas 1|2|best] [--rate 40|20|10|auto] [--gain DB|auto] [--record SECONDS PREFIX] [--frames] [--strips] [--stabilize] [--ridge] [--narrow] [--narrow-at SECONDS] [--snapshots PREFIX] [-v]\n");
      return 2;
    }
  }
  std::signal(SIGINT, [](int) { g_stop = true; });
  std::signal(SIGTERM, [](int) { g_stop = true; });
  std::signal(SIGPIPE, [](int) { g_stop = true; });
  std::vector<uint8_t> pic;  // as a screen that draws only the lines a frame says are new (Frame::y0, y1)
  std::map<std::pair<int, int>, long> written;  // --frames: the pictures written, by size (said at the end)
  Radio radio([&](const Frame &f) {
    if (!frames || g_stop) return;
    const size_t rowb = static_cast<size_t>(f.width) * 4;
    pic.resize(rowb * f.height);
    std::memcpy(pic.data() + f.y0 * rowb, f.data + f.y0 * rowb, (f.y1 - f.y0) * rowb);
    if (f.y1 < f.height) return;  // (a picture's last strip, or all of it)
    std::fwrite(pic.data(), 1, pic.size(), stdout);
    std::fflush(stdout);
    written[{f.width, f.height}]++;
  });
  radio.set_narrow(narrow);
  try {
    radio.open(-1);
  } catch (const std::exception &e) {
    std::fprintf(stderr, "open failed: %s\n", e.what());
    return 1;
  }
  radio.set_diversity(diversity);
  radio.set_gain(gain);
  radio.set_watch_rate(watch_rate);
  radio.set_strips(strips);
  radio.set_stabilize(stabilize);
  radio.set_ridge(ridge);
  radio.set_blind_spot_repair(undc);
  if (rec_secs > 0) radio.record(rec_secs, rec_prefix);
  if (mode == "scan") radio.scan();
  else if (mode == "survey") radio.survey(false);
  else if (mode == "watch") radio.watch(mhz * 1e6);
  else if (mode == "test") radio.stream_test(rate, secs);
  const auto t0 = std::chrono::steady_clock::now();
  for (int tick = 1; !g_stop; tick++) {
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    if (stop_after >= 0 && std::chrono::steady_clock::now() - t0 > std::chrono::duration<double>(stop_after)) {
      radio.stop_scan();
      stop_after = -1;
    }
    if (retune_s >= 0 && std::chrono::steady_clock::now() - t0 > std::chrono::duration<double>(retune_s)) {
      radio.watch(retune_mhz * 1e6);
      retune_s = -1;
    }
    if (rest_from >= 0) {
      const double t = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
      radio.set_rest(t > rest_from && t < rest_to);
    }
    if (narrow_at >= 0 && std::chrono::steady_clock::now() - t0 > std::chrono::duration<double>(narrow_at)) {
      radio.set_narrow(true);
      narrow_at = -1;
    }
    if (low_band_at >= 0 && std::chrono::steady_clock::now() - t0 > std::chrono::duration<double>(low_band_at)) {
      radio.survey(true);
      low_band_at = -1;
    }
    if (tick % 10) continue;
    if (!snap_prefix.empty()) {
      uint64_t newest = snap_last;
      for (const Pilot &p : radio.pilots()) {
        if (p.pic_id <= snap_last) continue;
        newest = std::max(newest, p.pic_id);
        const auto px = radio.snapshot(p.pic_id);
        FILE *f = px.empty() ? nullptr : std::fopen((snap_prefix + "-" + p.name + "-" + std::to_string(p.pic_id) + ".ppm").c_str(), "wb");
        if (!f) continue;
        std::fprintf(f, "P6\n%d %d\n255\n", kSnapWidth, kSnapHeight);
        for (size_t i = 0; i < px.size(); i += 4) std::fwrite(&px[i], 1, 3, f);
        std::fclose(f);
      }
      snap_last = newest;
    }
    const std::string st = radio.status_json();
    std::fprintf(stderr, "%s\n", st.c_str());
    if (mode == "test" && st.find("\"done\":true") != std::string::npos) break;
    // a recording: stop once its .json is there (written last)
    if (rec_secs > 0)
      if (FILE *j = std::fopen((rec_prefix + ".json").c_str(), "r")) {
        std::fclose(j);
        break;
      }
    if (mode == "test" && std::chrono::steady_clock::now() - t0 > std::chrono::duration<double>(secs + 30)) break;
  }
  std::fprintf(stderr, "spectrum %s\n", radio.spectrum_json(5630e6, 5955e6).c_str());
  radio.close();
  for (const auto &[size, n] : written) std::fprintf(stderr, "pictures %dx%d %ld\n", size.first, size.second, n);
  return 0;
}
