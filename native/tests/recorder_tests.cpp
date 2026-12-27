// kp_recorder_tests: a recording being made (dvr/recorder.h), with an encoder that is none: a "picture" of it is the time
// and a few of the frame's bytes. ctest: recorder.CASE.
#include <sys/resource.h>

#include <atomic>
#include <chrono>
#include <csignal>
#include <cstring>
#include <mutex>

#include "cases.h"
#include "decoder_tests.h"
#include "mp4.h"
#include "recorder.h"
#include "temp_file.h"

namespace {

using Clock = std::chrono::steady_clock;
double now() { return std::chrono::duration<double>(Clock::now().time_since_epoch()).count(); }
void sleep_ms(double ms) { std::this_thread::sleep_for(std::chrono::duration<double, std::milli>(ms)); }

struct Log {  // what the encoder was given
  std::mutex m;
  std::vector<uint64_t> pts;
  std::vector<Bytes> pictures;
  int width = 0, height = 0, fps = 0, bits = 0;
};

class FakeEncoder : public VideoEncoder {
public:
  FakeEncoder(Log &log, double put_ms = 0, bool starts = true, size_t size = 100) : _log(log), _ms(put_ms), _starts(starts), _size(size) {}
  bool start(int w, int h, int fps, int bits) override {
    if (_starts_ms > 0) sleep_ms(_starts_ms);
    _log.width = w, _log.height = h, _log.fps = fps, _log.bits = bits;
    return _starts;
  }
  bool put(const uint8_t *nv12, uint64_t pts) override {
    if (_ms > 0) sleep_ms(_ms);
    std::lock_guard<std::mutex> l(_log.m);
    if (_log.pts.empty() && !_no_parameters) _out.push_back({{0, 0, 0, 1, 0x67, 0x64, 0, 0x1e, 0xac, 0, 0, 0, 1, 0x68, 0xeb, 0xe3}, 0, false, true});
    _log.pts.push_back(pts);
    _log.pictures.emplace_back(nv12, nv12 + _log.width * _log.height * 3 / 2);
    Encoded e;
    e.data = {0, 0, 0, 1, 0x65}, e.data.resize(_size, 7), e.pts = pts, e.key = true;
    _out.push_back(e);
    if (_swaps && _log.pts.size() == 20) std::swap(_out[_out.size() - 1], _out[_out.size() - 2]);
    return true;
  }
  bool take(Encoded &out, bool wait) override {
    // (as a real one: some pictures behind until the end)
    if (_out.empty() || (!wait && _out.size() < 3)) return false;
    out = _out.front();
    _out.erase(_out.begin());
    return true;
  }
  void end() override {}

private:
  Log &_log;
  double _ms;

public:
  double _starts_ms = 0;
  bool _no_parameters = false, _swaps = false;  // (the 19th and the 20th picture come the other way round)

private:
  bool _starts;
  size_t _size;
  std::vector<Encoded> _out;
};

// Fields as the decoder gives them.
struct Source {
  const VideoStd &std;
  std::vector<uint8_t> picture;
  std::vector<RowNote> rows;
  Look look;
  FieldNotes notes{0, true, 0, &look, nullptr, 0};
  double at = 0;
  explicit Source(const VideoStd &s) : std(s), picture(static_cast<size_t>(720 * s.window.frame_lines() * 4), 40), rows(static_cast<size_t>(s.window.lines)) {}
  double field_s() const { return (std.field_lines + 0.5) * std.T_us * 1e-6; }
  Frame next() {
    at += field_s();
    notes = {1 - notes.parity, true, at, &look, rows.data(), std.window.lines};
    picture[0]++, rows[0].dots[0]++;
    return {picture.data(), 720, std.window.frame_lines(), &std, 0, std.window.frame_lines(), {}, &notes};
  }
};

struct Files {
  TempFile mp4, index, notes;
  std::unique_ptr<Recorder> recorder(std::unique_ptr<VideoEncoder> e, RecordOpts o = {}) {
    if (o.least_free == RecordOpts{}.least_free) o.least_free = 1;
    return std::make_unique<Recorder>(std::move(e), mp4.fd, index.fd, notes.fd, o);
  }
  std::vector<uint64_t> noted() {
    const NotesReader r(notes.fd);
    std::vector<StoredField> f;
    CHECK(r.read(0, r.fields(), f));
    std::vector<uint64_t> pts;
    for (const StoredField &x : f) pts.push_back(x.pts);
    return pts;
  }
};
// The first field only tells the recorder what to start its encoder for.
void begin(Recorder &r, Source &s) {
  r.push(s.next());
  for (int k = 0; k < 5000 && r.status().on && r.status().seconds == 0; k++) sleep_ms(1);
}
// n fields, none before the recorder has encoded the one ahead of it (or has ended), however slow the machine.
void push(Recorder &r, Source &s, Log &log, int n) {
  for (int i = 0; i < n; i++) {
    r.push(s.next());
    for (int k = 0; k < 5000 && r.status().on; k++, sleep_ms(1)) {
      std::lock_guard<std::mutex> l(log.m);
      if (static_cast<int>(log.pts.size()) >= r.status().fields) break;
    }
  }
}

void every_field_once() {
  Files f;
  Log log;
  Source s(kPal);
  auto r = f.recorder(std::make_unique<FakeEncoder>(log), {.mbit = 5});
  begin(*r, s);
  push(*r, s, log, 100);
  CHECK(r->status().on && r->status().fields == 100);
  const RecordStatus e = r->stop();
  CHECK(!e.on && e.dropped == 0 && e.end.empty() && e.fields == 100);
  CHECK(log.width == 720 && log.height == 576 && log.fps == 50 && log.bits == 5'000'000);
  CHECK(log.pts.size() == 100 && log.pts[0] == 0 && f.noted() == log.pts);
  // a field's 20 ms apart (nearly all: a machine that is slower than that has gaps, to the clock)
  int apart = 0;
  for (size_t i = 1; i < log.pts.size(); i++) apart += std::llabs(static_cast<long long>(log.pts[i] - log.pts[i - 1]) - 1800) <= 1;
  CHECK(apart >= 90);
  CHECK(std::fabs(e.seconds - static_cast<double>(2 * log.pts[99] - log.pts[98]) / kClock) < 0.001);
  CHECK(finish_mp4(f.mp4.fd, f.index.fd).samples == 100);
  CHECK(r->stop().seconds == e.seconds);  // (again: the same)
}
// A phone's encoder takes half a second to start: the recording begins when it has, with no gap and nothing counted as lost.
void a_slow_start_is_no_gap() {
  Files f;
  Log log;
  Source s(kPal);
  auto e = std::make_unique<FakeEncoder>(log);
  e->_starts_ms = 300;
  auto r = f.recorder(std::move(e));
  for (int i = 0; i < 25; i++) r->push(s.next()), sleep_ms(20);
  const RecordStatus x = r->stop();
  CHECK(x.dropped == 0 && x.fields >= 3 && x.fields <= 11 && log.pts.size() == static_cast<size_t>(x.fields) && log.pts[0] == 0);
  CHECK(log.pts.size() < 2 || log.pts[1] <= 2 * 1800);
}
void strips_make_one_field() {
  Files f, g;
  Log whole, strips;
  Source s(kNtsc), t(kNtsc);
  auto a = f.recorder(std::make_unique<FakeEncoder>(whole)), b = g.recorder(std::make_unique<FakeEncoder>(strips));
  begin(*a, s), begin(*b, t);
  for (int i = 0; i < 20; i++) {
    for (size_t k = 0; k < s.picture.size(); k += 3) s.picture[k] = t.picture[k] = static_cast<uint8_t>(k * 7 + static_cast<size_t>(i) * 31);
    a->push(s.next());
    const Frame all = t.next();
    for (int y = 0; y < all.height; y += 64) {
      Frame part = all;
      part.y0 = y, part.y1 = std::min(all.height, y + 64);
      if (!part.finished()) part.notes = nullptr;
      b->push(part);
    }
    for (int k = 0; k < 5000; k++, sleep_ms(1)) {
      std::scoped_lock l(whole.m, strips.m);
      if (whole.pts.size() > static_cast<size_t>(i) && strips.pts.size() > static_cast<size_t>(i)) break;
    }
  }
  a->stop(), b->stop();
  CHECK(strips.pts.size() == 20 && strips.pictures == whole.pictures && whole.fps == 60 && whole.height == 484);
}
// A field is not the one before with something of the next in it: push() is given the decoder's own picture, which goes on
// changing.
void a_copy_is_taken() {
  Files f;
  Log log;
  Source s(kPal);
  auto r = f.recorder(std::make_unique<FakeEncoder>(log, 5));
  begin(*r, s);
  for (int i = 0; i < 6; i++) {
    std::fill(s.picture.begin(), s.picture.end(), static_cast<uint8_t>(20 + 30 * i));
    r->push(s.next());
  }
  std::fill(s.picture.begin(), s.picture.end(), uint8_t{255});
  r->stop();
  CHECK(log.pictures.size() == 6);
  for (size_t i = 0; i < log.pictures.size(); i++) CHECK(std::abs(log.pictures[i][5000] - (16 + (20 + 30 * static_cast<int>(i)) * 219 / 255)) <= 1);
}

// The clock, by itself: fields come 20 ms apart by the decoder, with a wall clock that is late by up to 30 ms.
struct Times {
  FieldClock c;
  double at = 5, wall = 1000;
  std::vector<uint64_t> pts;
  void go(int n, bool counted = true) {
    for (int i = 0; i < n; i++) {
      if (counted) at += 0.02;
      wall += 0.02;
      if (counted) pts.push_back(c.pts90k(at, wall + 0.03 * ((i * 7) % 10) / 10));
    }
  }
  bool forward() const { return std::adjacent_find(pts.begin(), pts.end(), [](uint64_t a, uint64_t b) { return b <= a; }) == pts.end(); }
};
void ten_seconds_without_a_picture() {
  // the decoder ran on and counted them ...
  Times t;
  t.go(50), t.at += 10, t.wall += 10, t.go(50);
  CHECK(t.forward() && t.pts[50] - t.pts[49] == 1800 + 900000);
  // ... or it did not
  Times u;
  u.go(50), u.wall += 10, u.go(50);
  const double gap = static_cast<double>(u.pts[50] - u.pts[49]) / 90000;
  CHECK(u.forward() && std::fabs(gap - 10.02) < 0.04 && u.pts[99] - u.pts[51] == 48 * 1800);
}
void a_little_lost_again_and_again() {  // 3 fields in each half second, never enough at once to be seen at once
  Times t;
  for (int i = 0; i < 20; i++) t.go(22), t.go(3, false);
  const double off = static_cast<double>(t.pts.back()) / 90000 - (t.wall - 1000.02 - 0.06);
  CHECK(t.forward() && std::fabs(off) < 0.15);
}
void a_stall_changes_nothing() {  // 200 ms in which nothing was decoded, and then all of it at once
  Times t;
  t.go(50);
  for (int i = 0; i < 10; i++) t.at += 0.02, t.pts.push_back(t.c.pts90k(t.at, t.wall + 0.2 + i * 0.001));
  t.wall += 0.2, t.go(50);
  for (size_t i = 1; i < t.pts.size(); i++) CHECK(t.pts[i] - t.pts[i - 1] == 1800);
}
void a_new_decoder_starts_at_zero() {
  Times t;
  t.go(50), t.at = 0.1, t.wall += 0.7, t.go(50);
  CHECK(t.forward() && std::fabs(static_cast<double>(t.pts[50] - t.pts[49]) / 90000 - 0.72) < 0.04 && t.pts[99] - t.pts[50] == 49 * 1800);
}

void a_slow_encoder_drops() {
  Files f;
  Log log;
  Source s(kPal);
  auto r = f.recorder(std::make_unique<FakeEncoder>(log, 40));
  std::vector<double> took;
  begin(*r, s);
  for (int i = 0; i < 100; i++) {
    const Frame x = s.next();
    const double t = now();
    r->push(x);
    took.push_back(now() - t);
    sleep_ms(10);
  }
  std::sort(took.begin(), took.end());
  const RecordStatus e = r->stop();
  const bool ok = took[50] < 0.01 && e.dropped > 10;  // (the encoder takes 40; the middle one, the machine may have other work)
  CHECK(ok);
  if (shown(ok)) std::fprintf(stderr, "  push() %.2f ms in the middle, %.2f ms at worst; %d of 100 dropped\n", 1e3 * took[50], 1e3 * took[99], e.dropped);
  CHECK(e.fields + e.dropped == 100 && static_cast<int>(log.pts.size()) == e.fields && f.noted() == log.pts && e.end.empty());
}
void pal_then_ntsc() {
  Files f;
  Log log;
  Source p(kPal), n(kNtsc);
  auto r = f.recorder(std::make_unique<FakeEncoder>(log));
  begin(*r, p), push(*r, p, log, 20), push(*r, n, log, 5);
  CHECK(!r->status().on && r->status().end == "format");
  push(*r, p, log, 5);  // (it does not go on)
  const RecordStatus e = r->stop();
  CHECK(e.end == "format" && e.fields == 20 && log.pts.size() == 20 && finish_mp4(f.mp4.fd, f.index.fd).samples == 20);
}
// The disk full in the middle of a picture (a limit on the file's size stands for it). What there was before is kept.
void the_disk_fills() {
  std::signal(SIGXFSZ, SIG_IGN);
  rlimit was;
  getrlimit(RLIMIT_FSIZE, &was);
  Files f;
  Log log;
  Source s(kPal);
  auto r = f.recorder(std::make_unique<FakeEncoder>(log, 0, true, 100'000));
  const rlimit small{29 * 100'000 + 5'000, was.rlim_max};
  setrlimit(RLIMIT_FSIZE, &small);
  begin(*r, s);
  push(*r, s, log, 60);
  const RecordStatus m = r->status();
  CHECK(!m.on && m.end == "full");
  setrlimit(RLIMIT_FSIZE, &was);
  const RecordStatus e = r->stop();
  CHECK(e.end == "full" && std::fabs(e.seconds - 29 * 0.02) < 0.001 && finish_mp4(f.mp4.fd, f.index.fd).samples == 29);
}
// ... and still full when it is to be finished: that is said, and it can be done later. (The app removes an empty one.)
void still_full_at_the_end() {
  std::signal(SIGXFSZ, SIG_IGN);
  rlimit was;
  getrlimit(RLIMIT_FSIZE, &was);
  Files f;
  Log log;
  Source s(kPal);
  auto r = f.recorder(std::make_unique<FakeEncoder>(log, 0, true, 100'000));
  const rlimit small{10 * 100'000 + 200, was.rlim_max};
  setrlimit(RLIMIT_FSIZE, &small);
  begin(*r, s);
  push(*r, s, log, 60);
  const RecordStatus e = r->stop();
  setrlimit(RLIMIT_FSIZE, &was);
  CHECK(e.end == "full" && e.seconds < 0 && finish_mp4(f.mp4.fd, f.index.fd).samples == 10);
}
void little_room_ends_it() {
  Files f;
  Log log;
  Source s(kPal);
  auto r = f.recorder(std::make_unique<FakeEncoder>(log), {.least_free = uint64_t{1} << 62});
  begin(*r, s);
  push(*r, s, log, 50);
  for (int k = 0; k < 5000 && r->status().on; k++) sleep_ms(1);
  CHECK(!r->status().on && r->status().end == "full" && r->stop().end == "full");
}
void an_encoder_that_does_not_start() {
  Files f;
  Log log;
  Source s(kPal);
  auto r = f.recorder(std::make_unique<FakeEncoder>(log, 0, false));
  begin(*r, s);
  push(*r, s, log, 10);
  CHECK(!r->status().on && r->status().end.find("encoder") != std::string::npos && r->stop().seconds == 0);
}
// An encoder whose pictures make no video ends the recording while the pilot can see it, not after the flight.
void an_encoder_that_is_no_good_is_said_at_once() {
  for (const bool swaps : {false, true}) {
    Files f;
    Log log;
    Source s(kPal);
    auto e = std::make_unique<FakeEncoder>(log);
    e->_no_parameters = !swaps, e->_swaps = swaps;
    auto r = f.recorder(std::move(e));
    for (int i = 0; i < 40 && r->status().on; i++) r->push(s.next()), sleep_ms(20);
    const RecordStatus x = r->status();
    CHECK(!x.on && x.end.find(swaps ? "order" : "parameters") != std::string::npos && x.fields < 40);
    CHECK((r->stop().seconds > 0) == swaps && finish_mp4(f.mp4.fd, f.index.fd).samples == (swaps ? 19 : 0));
  }
}
void stopped_at_once() {
  Files f;
  Log log;
  CHECK(f.recorder(std::make_unique<FakeEncoder>(log))->stop().seconds == 0 && f.mp4.size() == 0);
  Files g;
  { auto r = g.recorder(std::make_unique<FakeEncoder>(log)); }  // (nor by going away)
  Files h;
  Source s(kPal);
  { auto r = h.recorder(std::make_unique<FakeEncoder>(log)); begin(*r, s), push(*r, s, log, 10); }
  CHECK(finish_mp4(h.mp4.fd, h.index.fd).samples == 10);
}
void frames_without_notes_are_not_recorded() {
  Files f;
  Log log;
  Source s(kPal);
  auto r = f.recorder(std::make_unique<FakeEncoder>(log));
  Frame x = s.next();
  x.notes = nullptr;
  r->push(x);
  CHECK(r->status().seconds == 0);
  begin(*r, s);
  push(*r, s, log, 3);
  CHECK(r->stop().fields == 3 && log.pts.size() == 3 && log.pts[0] == 0);
}
void colours() {
  const struct { uint8_t r, g, b; int y, u, v; } want[] = {  // BT.601, 16 to 235
      {255, 255, 255, 235, 128, 128}, {0, 0, 0, 16, 128, 128}, {255, 0, 0, 81, 90, 240}, {0, 255, 0, 145, 54, 34}, {0, 0, 255, 41, 240, 110}, {128, 128, 128, 126, 128, 128}};
  for (const auto &c : want) {
    std::vector<uint8_t> in(16 * 4 * 4), out(16 * 4 * 3 / 2);
    for (size_t i = 0; i < in.size(); i += 4) in[i] = c.r, in[i + 1] = c.g, in[i + 2] = c.b, in[i + 3] = 255;
    to_nv12(in.data(), 16, 4, out.data());
    for (size_t i = 0; i < 64; i++) CHECK(std::abs(out[i] - c.y) <= 1);
    for (size_t i = 64; i < 96; i += 2) CHECK(std::abs(out[i] - c.u) <= 1 && std::abs(out[i + 1] - c.v) <= 1);
  }
}

constexpr TestCase kCases[] = {
    KP_CASE(every_field_once), KP_CASE(a_slow_start_is_no_gap), KP_CASE(strips_make_one_field), KP_CASE(a_copy_is_taken), KP_CASE(ten_seconds_without_a_picture),
    KP_CASE(a_little_lost_again_and_again), KP_CASE(a_stall_changes_nothing), KP_CASE(a_new_decoder_starts_at_zero),
    KP_CASE(a_slow_encoder_drops), KP_CASE(pal_then_ntsc), KP_CASE(the_disk_fills), KP_CASE(still_full_at_the_end), KP_CASE(little_room_ends_it),
    KP_CASE(an_encoder_that_does_not_start), KP_CASE(an_encoder_that_is_no_good_is_said_at_once), KP_CASE(stopped_at_once), KP_CASE(frames_without_notes_are_not_recorded), KP_CASE(colours),
};
}  // namespace

int main(int argc, char **argv) {
  run_cases(kCases, argc, argv);
  std::printf("%d checks, %d failed\n", g_checks, g_failed);
  return g_failed ? 1 : 0;
}
