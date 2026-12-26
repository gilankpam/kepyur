// The repair of a recording (dvr/repair.h) on pictures without a video around them, for scripts/dvr-score.sh:
//   kp_enhance IN.nv12 NOTES OUT.nv12 WIDTH HEIGHT        IN has the notes' fields, one picture each
// On a phone also the whole of it, as the app does it (scripts/phone.sh enhance):
//   kp_enhance DIR [--threads N] [--mbit N] [--kill-after S]         DIR/video.mp4 and DIR/notes to DIR/enhanced.mp4; goes on where
//                                                         an earlier run was killed
//   kp_enhance --pictures VIDEO [OUT.nv12]                each picture's time and checksum, and the pictures
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <thread>

#include "lost_fields.h"
#include "repair.h"

#ifdef __ANDROID__
#include <dlfcn.h>
#include <unistd.h>
#include <zlib.h>

#include <csignal>
#include <cstring>

#include "encoder_ndk.h"
#include "source_ndk.h"
#endif

using namespace kp;

#ifdef __ANDROID__
namespace {
using Clock = std::chrono::steady_clock;
double since(Clock::time_point t) { return std::chrono::duration<double>(Clock::now() - t).count(); }
double g_source = 0, g_start = 0, g_encoder = 0;  // seconds waited for each

struct TimedSource : FieldSource {
  std::unique_ptr<FieldSource> s;
  explicit TimedSource(std::unique_ptr<FieldSource> x) : s(std::move(x)) {}
  bool go_to(uint64_t pts) override { return s->go_to(pts); }
  bool next(std::vector<uint8_t> &nv12, uint64_t &pts) override {
    const auto t = Clock::now();
    const bool ok = s->next(nv12, pts);
    return g_source += since(t), ok;
  }
  std::string error() const override { return s->error(); }
};
struct TimedEncoder : VideoEncoder {
  std::unique_ptr<VideoEncoder> e = ndk_encoder();
  template <class F>
  static auto timed(double &sum, F f) {
    const auto t = Clock::now();
    const auto r = f();
    return sum += since(t), r;
  }
  bool start(int w, int h, int fps, int bits) override { return timed(g_start, [&] { return e->start(w, h, fps, bits); }); }
  bool put(const uint8_t *p, uint64_t pts) override { return timed(g_encoder, [&] { return e->put(p, pts); }); }
  bool take(Encoded &o, bool wait) override { return timed(g_encoder, [&] { return e->take(o, wait); }); }
  void end() override { e->end(); }
};

int pictures(const char *video, const char *out) {
  std::FILE *o = out ? std::fopen(out, "wb") : nullptr;
  int w, h;
  const auto s = ndk_source(open(video, O_RDONLY), w, h);
  std::vector<uint8_t> p;
  for (uint64_t pts; s->next(p, pts);) {
    std::printf("%llu %08lx\n", static_cast<unsigned long long>(pts), crc32(0, p.data(), static_cast<uInt>(p.size())));
    if (o) std::fwrite(p.data(), 1, p.size(), o);
  }
  if (o) std::fclose(o);
  if (!s->error().empty()) return std::fprintf(stderr, "kp_enhance: %s\n", s->error().c_str()), 1;
  return 0;
}

int enhance(const std::string &dir, int threads, int mbit, double kill_after) {
  if (kill_after > 0) std::thread([=] { std::this_thread::sleep_for(std::chrono::duration<double>(kill_after)), raise(SIGKILL); }).detach();
  const auto file = [&](const char *name, int flags) { return open((dir + "/" + name).c_str(), flags, 0600); };
  const int video = file("video.mp4", O_RDONLY), notes = file("notes", O_RDONLY), out = file("enhanced.mp4", O_RDWR | O_CREAT), index = file("enhanced.index", O_RDWR | O_CREAT);
  if (video < 0 || notes < 0 || out < 0 || index < 0) return std::perror(dir.c_str()), 1;
  int w, h;
  auto source = std::make_unique<TimedSource>(ndk_source(video, w, h));
  if (!w) return std::fprintf(stderr, "kp_enhance: %s\n", source->error().c_str()), 1;
  Enhance e(std::move(source), [] { return std::make_unique<TimedEncoder>(); }, {notes, out, index, dir + "/enhanced.state"}, shape_of(w, h, false), h == 576 ? 50 : 60, mbit * 1'000'000, threads);
  const auto t0 = Clock::now();
  Enhance::Step s;
  while ((s = e.piece()).what == Enhance::Step::kMore)
    std::fprintf(stderr, "%d of %d at %.2f s%s%s\n", s.done, s.pieces, since(t0), s.why.empty() ? "" : ", again: ", s.why.c_str());
  std::fprintf(stderr, "%s%s: %.1f s of video in %.2f s; waited %.2f for the decoder, %.2f for encoders to start, %.2f for the encoder\n",
               s.what == Enhance::Step::kDone ? "done" : "FAILED ", s.why.c_str(), s.seconds, since(t0), g_source, g_start, g_encoder);
  return s.what == Enhance::Step::kDone ? 0 : 1;
}
}  // namespace
#endif

int main(int argc, char **argv) {
#ifdef __ANDROID__
  // (a codec answers on the process's binder threads, which an app has and a program does not)
  if (void *lib = dlopen("libbinder_ndk.so", RTLD_NOW))
    if (auto *begin = reinterpret_cast<void (*)()>(dlsym(lib, "ABinderProcess_startThreadPool"))) begin();
  if (argc >= 3 && !std::strcmp(argv[1], "--pictures")) return pictures(argv[2], argc > 3 ? argv[3] : nullptr);
  if (argc == 2 || (argc > 2 && argv[2][0] == '-')) {
    int threads = 4, mbit = 8;
    double kill_after = 0;
    for (int i = 2; i + 1 < argc; i += 2) {
      if (!std::strcmp(argv[i], "--threads")) threads = std::atoi(argv[i + 1]);
      if (!std::strcmp(argv[i], "--mbit")) mbit = std::atoi(argv[i + 1]);
      if (!std::strcmp(argv[i], "--kill-after")) kill_after = std::atof(argv[i + 1]);
    }
    return enhance(argv[1], threads, mbit, kill_after);
  }
#endif
  if (argc != 6 || std::atoi(argv[4]) != 720) return std::fprintf(stderr, "kp_enhance IN.nv12 NOTES OUT.nv12 720 HEIGHT\n"), 2;
  const int height = std::atoi(argv[5]);
  std::FILE *in = std::fopen(argv[1], "rb"), *out = std::fopen(argv[3], "wb");
  const int notes_fd = open(argv[2], O_RDONLY);
  if (!in || !out || notes_fd < 0) return std::perror("kp_enhance"), 1;
  const NotesReader notes(notes_fd);
  const std::vector<bool> lost = lost_fields(notes);
  const size_t fields = notes.fields(), size = static_cast<size_t>(720 * height * 3 / 2);
  constexpr size_t kPiece = 50, kReach = Repair::kReach;

  Repair repair(height / 2, static_cast<int>(std::max(1u, std::thread::hardware_concurrency() / 4)));
  std::vector<RepairField> hand;  // fields [at, at + hand.size())
  size_t at = 0;
  std::vector<uint8_t> picture(size);
  const std::atomic<bool> stop = false;
  bool ok = fields > 0;
  const auto t0 = std::chrono::steady_clock::now();
  for (size_t first = 0; ok && first < fields; first += kPiece) {
    const size_t count = std::min(kPiece, fields - first), from = first - std::min(first, kReach), to = std::min(fields, first + count + kReach);
    hand.erase(hand.begin(), hand.begin() + static_cast<long>(from - at)), at = from;
    std::vector<StoredField> n;
    const size_t have = at + hand.size();
    ok = notes.read(have, to - have, n);
    for (size_t i = 0; ok && i < n.size(); i++) {
      ok = std::fread(picture.data(), 1, size, in) == size;
      hand.push_back(field_of(picture.data(), height, std::move(n[i])));
      hand.back().lost = lost[have + i];
    }
    ok = ok && repair.run(hand, first - at, count, [&](size_t, const uint8_t *i420) {
      picture_of(i420, height, picture.data());
      ok = std::fwrite(picture.data(), 1, size, out) == size && ok;
    }, stop);
  }
  ok = std::fclose(out) == 0 && ok;
  const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
  std::fprintf(stderr, "%s: %zu fields in %.2f s\n", ok ? "done" : "FAILED: the pictures or the notes are not whole", fields, s);
  return ok ? 0 : 1;
}
