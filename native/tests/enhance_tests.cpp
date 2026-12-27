// kp_enhance_tests: a recording's enhanced version made in pieces (dvr/enhance.h), with pictures made here, an "encoder"
// that writes down which picture it was given, and the app killed on the way. ctest: enhance.CASE.
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/wait.h>

#include <algorithm>
#include <chrono>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <string>
#include <thread>

#include "cases.h"
#include "decoder_tests.h"
#include "enhance.h"
#include "temp_file.h"

namespace {

using Clock = std::chrono::steady_clock;
double ms_since(Clock::time_point t) { return std::chrono::duration<double, std::milli>(Clock::now() - t).count(); }
constexpr int kW = 720;

uint64_t sum_of(const uint8_t *p, size_t n) {  // (FNV, over words)
  uint64_t h = 1469598103934665603ull, v;
  for (size_t i = 0; i + 8 <= n; i += 8) std::memcpy(&v, p + i, 8), h = (h ^ v) * 1099511628211ull, h ^= h >> 29;
  return h;
}

// A recording: what is in it is worked out when it is asked for.
struct Tape {
  int height = 2 * Repair::kLeastRows;  // (less than any camera's: the repair is quick)
  std::vector<uint64_t> pts;
  // 'g'ood: noted, and repaired; '0': noise alone; '-': no notes
  std::string kind;
  explicit Tape(size_t fields, char k = '-') : kind(fields, k) {
    for (size_t i = 0; i < fields; i++) pts.push_back(i * 1800);
  }
  void gap(size_t at, uint64_t ticks) {
    for (size_t i = at; i < pts.size(); i++) pts[i] += ticks;
  }
  std::vector<uint8_t> picture(size_t i) const {
    std::vector<uint8_t> p(static_cast<size_t>(kW * height * 3 / 2), 128);
    if (kind[i] != 'g') return std::memcpy(p.data(), &i, sizeof i), p;
    uint32_t r = static_cast<uint32_t>(i) * 2654435761u + 1;
    for (int y = 0; y < height; y++)
      for (int x = 0; x < kW; x++) {
        r ^= r << 13, r ^= r >> 17, r ^= r << 5;
        const int u = x - 2 * static_cast<int>(i % 97), v = y;
        p[static_cast<size_t>(y * kW + x)] = static_cast<uint8_t>(90 + ((u / 24 + v / 16) & 1) * 60 + static_cast<int>(r >> 27));
      }
    return p;
  }
  // The notes of all that have some; `extra`: fields noted that are not in the video.
  void note(int fd, const std::vector<uint64_t> &extra = {}) const {
    NotesWriter w(fd);
    const Look look;
    std::vector<RowNote> rows(static_cast<size_t>(height / 2));
    const auto add = [&](uint64_t at, size_t i, bool noise) {
      for (RowNote &r : rows) r.flags = noise ? RowNote::kDrawn : 15, std::fill_n(r.over, RowNote::kCells, static_cast<uint8_t>(noise ? 3 : 25));
      CHECK(w.add({static_cast<int>(i & 1), false, static_cast<double>(at) / 90000, &look, rows.data(), static_cast<int>(rows.size())}, at));
    };
    for (size_t i = 0; i < pts.size(); i++)
      if (kind[i] != '-') add(pts[i], i, kind[i] == '0');
    for (const uint64_t p : extra) add(p, 0, false);
    CHECK(w.flush());
  }
};

struct Log {
  std::vector<uint64_t> asked;  // the times that were gone to
  std::vector<uint64_t> read;
  std::string broken;
  size_t breaks_at = SIZE_MAX;  // a field
  std::atomic<int> *so_far = nullptr;  // fields read
};

class TapeSource : public FieldSource {
public:
  TapeSource(const Tape &t, Log &log) : _t(t), _log(log) {}
  bool go_to(uint64_t pts) override {
    _log.asked.push_back(pts);
    _at = static_cast<size_t>(std::lower_bound(_t.pts.begin(), _t.pts.end(), pts) - _t.pts.begin());
    return true;
  }
  bool next(std::vector<uint8_t> &nv12, uint64_t &pts) override {
    if (_at == _log.breaks_at) return _error = "the decoder broke", false;
    if (_at >= _t.pts.size()) return false;
    nv12 = _t.picture(_at), pts = _t.pts[_at++];
    _log.read.push_back(pts);
    if (_log.so_far) ++*_log.so_far;
    return true;
  }
  std::string error() const override { return _error; }

private:
  const Tape &_t;
  Log &_log;
  size_t _at = 0;
  std::string _error;
};

struct Bad {  // what is wrong with the encoder
  int broken_from = -1;  // a picture, counted over all the encoders made
  int broken_times = 0;
  bool dies = false;     // ... and takes the app with it
  bool freezes = false;  // ... after the app stood still
  uint8_t profile = 0x64;
  bool drops = false;    // leaves out its 100th
  size_t size = 40;
};

constexpr int kBits = 9'000'000;
class SumEncoder : public VideoEncoder {
public:
  SumEncoder(int height, Bad &bad) : _size(static_cast<size_t>(kW * height * 3 / 2)), _bad(bad) {}
  bool start(int, int, int, int bits) override { return bits == kBits; }
  bool put(const uint8_t *nv12, uint64_t pts) override {
    if (_bad.broken_from >= 0 && _n == _bad.broken_from && _bad.broken_times > 0) {
      if (_bad.dies) _exit(0);
      if (_bad.freezes) raise(SIGSTOP);
      return _bad.broken_times--, false;
    }
    if (_n == 0) _out.push_back({{0, 0, 0, 1, 0x67, _bad.profile, 1, 0x1e, 0xac, 0, 0, 0, 1, 0x68, 0xeb, 0xe3}, 0, false, true});
    Encoded e;
    e.data = {0, 0, 0, 1, static_cast<uint8_t>(_n ? 0x41 : 0x65)};
    char text[17];
    std::snprintf(text, sizeof text, "%016llx", static_cast<unsigned long long>(sum_of(nv12, _size)));
    e.data.insert(e.data.end(), text, text + 16), e.data.resize(5 + 16 + _bad.size, 'x');
    e.pts = pts / 9 * 9;  // (in microseconds inside a real one)
    if (e.pts + 2 < pts) e.pts = pts - 1;
    e.key = _n == 0;
    if (!(_bad.drops && _n == 100)) _out.push_back(e);
    return _n++, true;
  }
  bool take(Encoded &out, bool wait) override {
    if (_out.empty() || (!wait && _out.size() < 3)) return false;
    out = _out.front();
    _out.erase(_out.begin());
    return true;
  }
  void end() override {}

private:
  size_t _size;
  Bad &_bad;
  int _n = 0;
  std::vector<Encoded> _out;
};

struct Job {
  const Tape &tape;
  TempFile notes, mp4, index;
  char dir[32] = "/tmp/kp_enhance_XXXXXX";
  std::string state;
  Log log;
  Bad bad;
  bool crashed = true;
  explicit Job(const Tape &t, const std::vector<uint64_t> &extra = {}) : tape(t) {
    CHECK(mkdtemp(dir));
    state = std::string(dir) + "/enhanced.state";
    t.note(notes.fd, extra);
  }
  ~Job() {
    unlink(state.c_str()), unlink((state + ".new").c_str());
    CHECK(rmdir(dir) == 0);  // (nothing else is left there)
  }
  std::unique_ptr<Enhance> open() {
    return std::make_unique<Enhance>(std::make_unique<TapeSource>(tape, log), [this] { return std::make_unique<SumEncoder>(tape.height, bad); },
                                     Enhance::Files{notes.fd, mp4.fd, index.fd, state, crashed}, shape_of(kW, tape.height, false), 50, kBits, 4);
  }
  Bytes state_bytes() const {
    Bytes b(4096);
    const int fd = ::open(state.c_str(), O_RDONLY);
    const ssize_t n = fd < 0 ? 0 : read(fd, b.data(), b.size());
    if (fd >= 0) close(fd);
    return b.resize(static_cast<size_t>(std::max<ssize_t>(n, 0))), b;
  }
  void put_state(const Bytes &b) const {
    const int fd = ::open(state.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
    CHECK(fd >= 0 && write(fd, b.data(), b.size()) == static_cast<ssize_t>(b.size()));
    close(fd);
  }
  Bytes video() const { return mp4.read(0, mp4.size()); }
  // The pictures' times, and the sums of what was encoded, by the index.
  std::vector<uint64_t> times() const {
    std::vector<uint64_t> t;
    each([&](uint64_t pts, const Bytes &) { t.push_back(pts); });
    return t;
  }
  std::vector<std::string> sums() const {
    std::vector<std::string> t;
    each([&](uint64_t, const Bytes &b) { t.emplace_back(b.begin() + 5, b.begin() + 21); });
    return t;
  }
  void each(const std::function<void(uint64_t, const Bytes &)> &f) const {
    const Bytes x = index.read(0, index.size());
    size_t at = 32;  // (mp4.cpp: Header, the SPS and the PPS)
    uint32_t sps, pps, size;
    if (x.size() < at) return;
    std::memcpy(&sps, &x[24], 4), std::memcpy(&pps, &x[28], 4);
    uint64_t media = mp4.read(0, 4)[3] + 16u, pts;  // (behind ftyp and mdat's head)
    for (at += sps + pps; at + 12 <= x.size(); at += 12) {
      std::memcpy(&size, &x[at], 4), std::memcpy(&pts, &x[at + 4], 8);
      size &= 0x7fffffff;
      f(pts, mp4.read(media, size)), media += size;
    }
  }
};

Enhance::Step to_the_end(Enhance &e) {
  Enhance::Step s;
  for (int k = 0; k < 40; k++)
    if ((s = e.piece()).what != Enhance::Step::kMore) return s;
  CHECK(!"it goes on for ever");
  return s;
}
std::string sum_text(const std::vector<uint8_t> &p) {
  char text[17];
  std::snprintf(text, sizeof text, "%016llx", static_cast<unsigned long long>(sum_of(p.data(), p.size())));
  return text;
}

void frame_for_frame() {
  Tape t(1730);
  t.gap(300, 45000), t.gap(1200, 9 * 90000 + 7);
  for (size_t i = 480; i < 540; i++) t.kind[i] = 'g';
  Job j(t);
  auto e = j.open();
  for (int k = 1; k < 4; k++) {
    const auto s = e->piece();
    CHECK(s.what == Enhance::Step::kMore && s.done == k && s.why.empty());
  }
  const auto s = e->piece();
  CHECK(s.what == Enhance::Step::kDone && s.done == 4 && s.pieces == 4);
  CHECK(j.times() == t.pts);
  CHECK(std::fabs(s.seconds - (static_cast<double>(t.pts.back()) + 1800) / 90000) < 1e-6);
  const auto sums = j.sums();
  int same = 0;
  for (size_t i = 0; i < sums.size(); i++) same += sums[i] == sum_text(t.picture(i));
  CHECK(sums.size() == 1730 && same == 1730 - 60);  // (the noted ones are repaired, the others as they were)
  t.height = 316;
  Job low(t);
  CHECK(to_the_end(*low.open()).why == "a picture of another size");
  t.height = 320;
  // asked again, and by an app that did not hear that it was done
  const Bytes was = j.video();
  CHECK(e->piece().what == Enhance::Step::kDone && j.video() == was);
  CHECK(j.open()->piece().what == Enhance::Step::kDone && j.video() == was);
}

void a_whole_number_of_pieces() {
  for (const size_t n : {size_t{1}, size_t{500}, size_t{508}, size_t{1000}}) {
    const Tape t(n);
    Job j(t);
    auto e = j.open();
    const auto s = to_the_end(*e);
    CHECK(s.what == Enhance::Step::kDone && s.done == static_cast<int>((n + 499) / 500) && s.done == s.pieces && j.times() == t.pts);
  }
  const Tape none(0);
  Job j(none);
  CHECK(to_the_end(*j.open()).why == "no pictures");
}

Tape mixed() {  // three pieces, with repaired fields across both borders
  Tape t(1260);
  t.gap(700, 100000);
  for (const auto &[a, b] : {std::pair{470, 530}, {985, 1030}, {1230, 1260}}) std::fill(t.kind.begin() + a, t.kind.begin() + b, 'g');
  return t;
}

void killed_anywhere_it_comes_out_the_same() {
  const Tape t = mixed();
  Job whole(t);
  CHECK(to_the_end(*whole.open()).what == Enhance::Step::kDone);
  const Bytes want = whole.video();
  // Killed twice each: when it has read so many fields, and up to 40 ms later. Side by side in processes of their own.
  constexpr int kSide = 8;
  std::fflush(stdout);
  std::vector<pid_t> side;
  for (int k = 0; k < kSide; k++) {
    side.push_back(fork());
    if (side.back()) continue;
    g_failed = 0;
    Noise dice{static_cast<uint32_t>(5 + k)};
    auto *so_far = static_cast<std::atomic<int> *>(mmap(nullptr, 4096, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0));
    for (int run = 0; run < 5; run++) {
      Job j(t);
      j.log.so_far = so_far;
      for (int kills = 0; kills < 2; kills++) {
        *so_far = 0;
        const int fields = static_cast<int>((kills ? 300 : 1261) * dice.uniform());
        const double ms = 40 * dice.uniform();
        const pid_t app = fork();
        if (app == 0) to_the_end(*j.open()), _exit(0);
        int status = 0;
        while (*so_far < fields && waitpid(app, &status, WNOHANG) == 0) std::this_thread::sleep_for(std::chrono::microseconds(200));
        std::this_thread::sleep_for(std::chrono::duration<double, std::milli>(ms));
        kill(app, SIGKILL);
        waitpid(app, &status, 0);
      }
      CHECK(to_the_end(*j.open()).what == Enhance::Step::kDone);
      CHECK(j.video() == want);
    }
    _exit(g_failed ? 1 : 0);
  }
  for (const pid_t p : side) {
    int status = 0;
    waitpid(p, &status, 0);
    CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0);
  }
}

void a_kill_costs_one_piece() {
  const Tape t = mixed();
  Job j(t);
  {
    auto e = j.open();
    CHECK(e->piece().done == 1 && e->piece().done == 2);
    CHECK(j.log.asked.size() <= 1);  // (it goes on without going back)
    CHECK(j.log.read.size() == 1000 + Repair::kReach);
  }
  j.log = {};
  CHECK(j.open()->piece().what == Enhance::Step::kDone);
  CHECK(j.log.read.front() == t.pts[1000 - Repair::kReach] && j.log.read.back() == t.pts.back());
}

void half_a_state_file() {
  const Tape t(1100);
  Job whole(t);
  CHECK(to_the_end(*whole.open()).what == Enhance::Step::kDone);
  Job j(t);
  CHECK(j.open()->piece().done == 1);
  const Bytes good = j.state_bytes();
  CHECK(good.size() > 20 && good.size() < 200);
  for (size_t n = 0; n < good.size(); n += 3) {
    j.put_state({good.begin(), good.begin() + static_cast<long>(n)});
    CHECK(j.open()->piece().done == 1);  // (the first again)
  }
  for (size_t i = 0; i < good.size(); i += 5) {  // ... and a damaged one
    Bytes b = good;
    b[i] ^= 0x10;
    j.put_state(b);
    CHECK(j.open()->piece().done == 1);
  }
  // one that says more than there is: the video is another, empty one (Android removes a pending file after a week)
  j.put_state(good);
  j.mp4.put({});
  CHECK(to_the_end(*j.open()).what == Enhance::Step::kDone && j.video() == whole.video());
}

void other_parameters_start_over() {
  const Tape t(1100);
  Job whole(t);
  whole.bad.profile = 0x4d;
  CHECK(to_the_end(*whole.open()).what == Enhance::Step::kDone);
  Job j(t);
  CHECK(j.open()->piece().done == 1);
  j.bad.profile = 0x4d;  // (an update of the system)
  auto e = j.open();
  const auto s = e->piece();
  CHECK(s.what == Enhance::Step::kMore && s.done == 0);
  CHECK(to_the_end(*e).what == Enhance::Step::kDone && j.video() == whole.video());
  // one that has others every time does not go on for ever
  Job k(t);
  Enhance::Step last;
  auto f = k.open();
  for (int i = 0; i < 20 && (last = f->piece()).what == Enhance::Step::kMore; i++) k.bad.profile++;
  CHECK(last.what == Enhance::Step::kFailed);
}

void three_failures_give_up() {
  const Tape t(1600);
  Job j(t);
  j.bad.broken_from = 30;
  auto e = j.open();
  CHECK(e->piece().done == 1);
  const auto fails = [&](int times) {
    j.bad.broken_times = times;
    for (int k = 0; k < 2; k++) {
      const auto s = e->piece();
      CHECK(s.what == Enhance::Step::kMore && !s.why.empty());
    }
  };
  fails(2);
  CHECK(e->piece().done == 2);
  fails(2);  // (a finished piece makes up for those before it)
  e = j.open();
  j.bad.broken_times = 1;  // the third, after a new start
  auto s = e->piece();
  CHECK(s.what == Enhance::Step::kFailed && s.why.size() && s.done == 2);
  CHECK(e->piece().what == Enhance::Step::kFailed && j.open()->piece().what == Enhance::Step::kFailed);
}

void dies_in_its_second_piece(Job &j, int times) {
  CHECK(j.open()->piece().done == 1);
  j.bad = {.broken_from = 30, .broken_times = 1, .dies = true};
  for (int k = 0; k < times; k++) {
    std::fflush(stdout);
    const pid_t app = fork();
    if (app == 0) to_the_end(*j.open()), _exit(1);
    int status = 0;
    waitpid(app, &status, 0);
    CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0);
  }
}

void one_that_takes_the_app_with_it_is_given_up() {
  const Tape t(1100);
  Job j(t);
  dies_in_its_second_piece(j, 3);
  CHECK(j.open()->piece().what == Enhance::Step::kFailed);
}

void being_killed_does_not_count() {
  const Tape t(1100);
  Job j(t);
  j.crashed = false;  // (it was the system, each time)
  dies_in_its_second_piece(j, 5);
  j.bad = {.broken_from = 30, .broken_times = 2};
  const auto e = j.open();
  CHECK(e->piece().what == Enhance::Step::kMore && e->piece().what == Enhance::Step::kMore);  // (its own errors do)
  CHECK(e->piece().done == 2);
}

// A phone freezes an app that nobody sees, and the video chip may then have lost it.
void standing_still_does_not_count() {
  const Tape t(1100);
  Job whole(t), j(t);
  CHECK(to_the_end(*whole.open()).what == Enhance::Step::kDone);
  j.bad = {.broken_from = 30, .broken_times = 3, .freezes = true};
  std::fflush(stdout);
  const pid_t app = fork();
  if (app == 0) {
    int k = 0;
    while (k < 3 && j.open()->piece().what == Enhance::Step::kStopped) k++;
    _exit(k == 3 && to_the_end(*j.open()).what == Enhance::Step::kDone ? 0 : 1);
  }
  int status = 0, frozen = 0;
  while (waitpid(app, &status, WUNTRACED) == app && WIFSTOPPED(status)) {
    std::this_thread::sleep_for(std::chrono::milliseconds(2300));
    kill(app, SIGCONT), frozen++;
  }
  CHECK(frozen == 3 && WIFEXITED(status) && WEXITSTATUS(status) == 0);
  CHECK(j.video() == whole.video());
}

void a_recording_that_cannot_be_read() {
  const Tape t(1100);
  Job j(t);
  j.log.breaks_at = 700;
  const auto s = to_the_end(*j.open());
  CHECK(s.what == Enhance::Step::kFailed && s.done == 1 && s.why == "the decoder broke");
}

void a_picture_the_encoder_leaves_out() {
  const Tape t(600);
  Job j(t);
  j.bad.drops = true;
  const auto s = to_the_end(*j.open());
  CHECK(s.what == Enhance::Step::kFailed && s.why.find("left out") != std::string::npos);
}

void a_stop_is_no_failure() {
  const Tape t = mixed();
  Job whole(t);
  CHECK(to_the_end(*whole.open()).what == Enhance::Step::kDone);
  Job j(t);
  auto e = j.open();
  CHECK(e->piece().done == 1);
  const auto t0 = Clock::now();
  e->piece();
  const double takes = ms_since(t0);
  e = nullptr, j.log = {};
  // (all in the third piece)
  e = j.open();
  Noise dice{3};
  for (int k = 0; k < 10; k++) {
    std::thread other([&, wait = takes / 3 * dice.uniform()] {
      std::this_thread::sleep_for(std::chrono::duration<double, std::milli>(wait));
      e->stop();
    });
    const auto s = e->piece();
    other.join();
    CHECK(s.what == Enhance::Step::kStopped && s.done == 2);
    if (k == 5) e = j.open();
  }
  CHECK(to_the_end(*e).what == Enhance::Step::kDone && j.video() == whole.video());
}

void a_stop_before_it_begins_counts() {
  const Tape t(100);
  Job j(t);
  auto e = j.open();
  e->stop(), e->stop();
  CHECK(e->piece().what == Enhance::Step::kStopped && e->piece().what == Enhance::Step::kDone);
}

void stop_is_quick() {
  Tape t(500, 'g');
  t.height = 576;
  Job j(t);
  auto e = j.open();
  Noise dice{8};
  std::vector<double> took;
  for (int k = 0; k < 12; k++) {
    Clock::time_point at;
    std::thread other([&, wait = 300 * dice.uniform()] {
      std::this_thread::sleep_for(std::chrono::duration<double, std::milli>(wait));
      at = Clock::now(), e->stop();
    });
    CHECK(e->piece().what == Enhance::Step::kStopped);
    const auto back = Clock::now();
    other.join();
    took.push_back(std::chrono::duration<double, std::milli>(back - at).count());
  }
  std::sort(took.begin(), took.end());
  std::printf("back after %.0f ms in the middle, %.0f at most\n", took[6], took[11]);
  CHECK(took[6] < 100);  // (the middle one: the machine may have other work)
}

void static_is_passed_on() {
  Tape t(1100, 'g');
  std::fill(t.kind.begin() + 400, t.kind.begin() + 700, '0');
  std::fill(t.kind.begin() + 1000, t.kind.end(), '0');
  Job j(t);
  CHECK(to_the_end(*j.open()).what == Enhance::Step::kDone);
  CHECK(j.times() == t.pts);
  const auto sums = j.sums();
  CHECK(sums.size() == t.pts.size());
  int wrong = 0;
  for (size_t i = 0; i < sums.size(); i++) wrong += (sums[i] == sum_text(t.picture(i))) != (t.kind[i] == '0');
  CHECK(wrong <= 8);  // (up to two fields at each border)
}

void a_field_without_notes_or_a_note_without_its_field() {
  Tape t(560, 'g');
  std::fill(t.kind.begin() + 540, t.kind.end(), '-');  // (the tail of a killed recording)
  std::fill(t.kind.begin() + 200, t.kind.begin() + 203, '-');
  for (size_t i = 0; i < t.pts.size(); i++) t.pts[i] += i % 3;  // (the codec counts in microseconds)
  Job whole(t);
  CHECK(to_the_end(*whole.open()).what == Enhance::Step::kDone);
  CHECK(whole.times() == t.pts);
  const auto sums = whole.sums();
  int wrong = 0;
  for (size_t i = 0; i < sums.size(); i++) wrong += (sums[i] == sum_text(t.picture(i))) != (t.kind[i] == '-');
  CHECK(sums.size() == 560 && wrong == 0);
  // notes of fields that the video has not, in the middle and behind it, and times that are off by a tick or two
  Tape u = t;
  u.pts.erase(u.pts.begin() + 100, u.pts.begin() + 110), u.kind.erase(100, 10);
  Job j(u);
  j.notes.put({});
  lseek(j.notes.fd, 0, SEEK_SET);
  for (size_t i = 0; i < t.pts.size(); i++) t.pts[i] -= i % 3;
  t.note(j.notes.fd, {t.pts.back() + 9000, t.pts.back() + 10800});
  CHECK(to_the_end(*j.open()).what == Enhance::Step::kDone);
  CHECK(j.times() == u.pts);
  const auto s = j.sums();
  // (far from the ones left out: `picture` goes by the number, so only the times can be compared, and that they are repaired)
  CHECK(s.size() == u.pts.size() && s[300] != sum_text(u.picture(300)) && s[545] == sum_text(u.picture(545)));
  // no notes at all
  Job n(t);
  n.notes.put({});
  CHECK(to_the_end(*n.open()).what == Enhance::Step::kDone && n.times() == t.pts);
}

void no_room() {
  const Tape t(1600);
  Job whole(t);
  whole.bad.size = 1000;
  CHECK(to_the_end(*whole.open()).what == Enhance::Step::kDone);
  Job j(t);
  j.bad.size = 1000;
  auto e = j.open();
  CHECK(e->piece().done == 1);
  signal(SIGXFSZ, SIG_IGN);
  rlimit was;
  getrlimit(RLIMIT_FSIZE, &was);
  rlimit less = was;
  less.rlim_cur = 800 * 1000;  // (in the second piece)
  setrlimit(RLIMIT_FSIZE, &less);
  for (int k = 0; k < 5; k++) {  // (however often: it is no failure of the piece)
    const auto s = e->piece();
    CHECK(s.what == Enhance::Step::kFailed && s.why == "full" && s.done == 1);
  }
  CHECK(j.mp4.size() < 600 * 1000);  // (what was half done takes no room)
  setrlimit(RLIMIT_FSIZE, &was);
  CHECK(to_the_end(*e).what == Enhance::Step::kDone && j.video() == whole.video());
}

constexpr TestCase kCases[] = {
    KP_CASE(frame_for_frame), KP_CASE(a_whole_number_of_pieces), KP_CASE(killed_anywhere_it_comes_out_the_same), KP_CASE(a_kill_costs_one_piece),
    KP_CASE(half_a_state_file), KP_CASE(other_parameters_start_over), KP_CASE(three_failures_give_up),
    KP_CASE(one_that_takes_the_app_with_it_is_given_up), KP_CASE(being_killed_does_not_count), KP_CASE(standing_still_does_not_count),
    KP_CASE(a_recording_that_cannot_be_read), KP_CASE(a_picture_the_encoder_leaves_out),
    KP_CASE(a_stop_is_no_failure), KP_CASE(a_stop_before_it_begins_counts), KP_CASE(stop_is_quick), KP_CASE(static_is_passed_on),
    KP_CASE(a_field_without_notes_or_a_note_without_its_field), KP_CASE(no_room),
};
}  // namespace

int main(int argc, char **argv) {
  run_cases(kCases, argc, argv);
  std::printf("%d checks, %d failed\n", g_checks, g_failed);
  return g_failed ? 1 : 0;
}
