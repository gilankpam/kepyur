// The enhanced version of a recording, in pieces. See enhance.h.
#include "enhance.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <zlib.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <deque>
#include <future>
#include <mutex>
#include <thread>

#include "file_io.h"
#include "log.h"
#include "lost_fields.h"

namespace kp {

namespace {

constexpr size_t kReach = Repair::kReach;
// Fields repaired in one go, while the ones after them are decoded and the ones before them encoded: a phone's cores and
// its video chip work side by side (a minute of PAL took 68 s in turns, see DEVELOPMENT.md). In memory: 30 fields with the
// kReach either side, 12 that are read and 24 pictures that are written, 35 MB.
constexpr size_t kBatch = 12;
constexpr uint64_t kSame = 2;  // ticks: two times of one field may be so far apart, the codecs count in microseconds

// How far it is, on the disk. (Little-endian, as every machine it is for.)
struct State {
  char magic[4] = {'K', 'P', 'E', 'N'};
  uint32_t repair = Repair::kVersion;
  uint32_t done = 0;      // pieces
  uint32_t pictures = 0;
  uint32_t tries = 0;     // ... at the next piece
  uint32_t again = 0;     // 1: begun anew, for an encoder that changed
  uint64_t mp4 = 0, index = 0;  // bytes that are good
  uint64_t last = 0, from = 0;  // the times of the last picture made, and of the first that the next one looks at
  uint32_t begun = 0, crc = 0;  // 1: a piece is being made, or the app ended over it
  uint32_t sum() const { return static_cast<uint32_t>(crc32(0, reinterpret_cast<const Bytef *>(this), offsetof(State, crc))); }
};
static_assert(sizeof(State) == 64);

uint64_t size_of(int fd) {
  struct stat s;
  return fstat(fd, &s) == 0 ? static_cast<uint64_t>(s.st_size) : 0;
}

// Did the app stand still for a while? A phone freezes one that nobody sees, or sleeps, and what the video chip said meanwhile
// can be lost: it then waits for good (a vivo V2413, one freeze in three). Its own thread: an encoder that hangs is no standstill.
class Standstill {
public:
  Standstill() : _at(now()), _watch([this] {
    std::unique_lock<std::mutex> l(_m);
    while (!_cv.wait_for(l, std::chrono::milliseconds(250), [this] { return _end; })) look();
  }) {}
  ~Standstill() {
    { std::lock_guard<std::mutex> l(_m); _end = true; }
    _cv.notify_one(), _watch.join();
  }
  bool seen() {
    std::lock_guard<std::mutex> l(_m);
    return look(), _seen;
  }

private:
  static double now() {
    timespec t;
    clock_gettime(CLOCK_BOOTTIME, &t);  // (goes on while the phone sleeps)
    return static_cast<double>(t.tv_sec) + 1e-9 * static_cast<double>(t.tv_nsec);
  }
  void look() {
    const double t = now();
    _seen |= t - _at > 2, _at = t;
  }
  std::mutex _m;
  std::condition_variable _cv;
  bool _end = false, _seen = false;
  double _at;
  std::thread _watch;
};

}  // namespace

struct Enhance::Work {
  const std::unique_ptr<FieldSource> source;
  const MakeEncoder make_encoder;
  const Files files;
  const VideoShape shape;
  const int fps, bits, threads;
  const NotesReader notes;
  std::atomic<bool> stop = false;

  State at;                // as on the disk
  bool opened = false;
  std::vector<bool> lost;  // which of the fields from the lost_at-th on are static
  size_t lost_at = 0;
  bool placed = false;     // the source, the files and what follows are where `at` says
  std::unique_ptr<Mp4Writer> mp4;
  std::unique_ptr<Repair> repair;
  std::vector<RepairField> hand;             // the fields around the ones in work
  std::vector<std::vector<uint8_t>> as_was;  // the pictures of those that are not repaired
  std::vector<RepairField> ahead;            // the fields after them, and their pictures
  std::vector<std::vector<uint8_t>> ahead_was;
  size_t written = 0;      // of the hand: these are made
  bool ended = false;      // the source has no more
  std::vector<StoredField> chunk;  // the notes at hand, and which they are
  size_t chunk_at = 0, note = 0;

  // of the piece in work
  std::mutex m;
  std::string why;         // what went wrong
  bool full = false;       // ... and that was for want of room
  bool changed = false;    // the encoder has other parameters than the file
  bool config = false;
  std::deque<uint64_t> due;  // the times of what the encoder has

  Work(std::unique_ptr<FieldSource> s, MakeEncoder m, Files f, VideoShape v, int rate, int b, int n)
      : source(std::move(s)), make_encoder(std::move(m)), files(std::move(f)), shape(v), fps(rate), bits(b), threads(n), notes(files.notes_fd) {}

  bool fail(const std::string &what, bool room = false) {
    std::lock_guard<std::mutex> l(m);
    if (why.empty()) why = what, full = room;
    return false;
  }
  bool failed_here() { return fail(std::strerror(errno), is_full(errno)); }

  void open() {
    opened = true;
    State s;
    const State ours;
    const int fd = ::open(files.state_path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) return;
    if (read(fd, &s, sizeof s) == sizeof s && !std::memcmp(s.magic, ours.magic, 4) && s.repair == ours.repair && s.crc == s.sum() &&
        s.mp4 <= size_of(files.mp4_fd) && s.index <= size_of(files.index_fd))
      at = s;
    close(fd);
    if (at.begun && !files.crashed && at.tries) at.tries--;
    at.begun = 0;
  }

  // The old one stays until the new one is on the disk.
  bool save(State s) {
    s.crc = s.sum();
    const std::string next = files.state_path + ".new";
    const int fd = ::open(next.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (fd < 0) return failed_here();
    errno = 0;
    const bool ok = (write(fd, &s, sizeof s) == sizeof s && fsync(fd) == 0) || failed_here();
    close(fd);
    if (ok && rename(next.c_str(), files.state_path.c_str()) == 0) return at = s, true;
    if (ok) failed_here();
    unlink(next.c_str());
    return false;
  }

  bool place() {
    if (shape.width != 720 || shape.height / 2 < Repair::kLeastRows) return fail("a picture of another size");
    mp4 = std::make_unique<Mp4Writer>(files.mp4_fd, files.index_fd, shape);
    if (!mp4->resume(at.mp4, at.index)) return fail(mp4->error(), mp4->full());
    repair = std::make_unique<Repair>(shape.height / 2, threads);
    hand.clear(), as_was.clear(), ahead.clear(), ahead_was.clear(), chunk.clear();
    written = 0, ended = false;
    note = 0;
    while (note + NotesWriter::kChunk < notes.fields() && notes.pts(note + NotesWriter::kChunk) <= at.from) note += NotesWriter::kChunk;
    if (!source->go_to(at.from)) return fail(source->error());
    return placed = true;
  }

  bool is_lost(size_t n) {  // the field with the n-th notes
    if (n < lost_at || n >= lost_at + lost.size()) lost_at = n, lost = lost_fields(notes, n, kPiece, &stop);
    return n - lost_at < lost.size() && lost[n - lost_at];
  }

  // The number of the notes of the field at `pts`; -1: it has none. The fields come in order.
  int64_t noted(uint64_t pts) {
    for (; note < notes.fields(); note++) {
      if (note < chunk_at || note >= chunk_at + chunk.size()) {
        const size_t n = std::min(NotesWriter::kChunk, notes.fields() - note);
        chunk_at = note;
        if (!notes.read(note, n, chunk)) chunk.assign(n, {});  // (damaged: of a time that is no field's, and no rows)
      }
      const StoredField &f = chunk[note - chunk_at];
      if (f.rows.empty() || f.pts + kSame < pts) continue;
      return f.pts <= pts + kSame ? static_cast<int64_t>(note++) : -1;
    }
    return -1;
  }

  bool read_one() {
    std::vector<uint8_t> nv12;
    uint64_t pts = 0;
    if (!source->next(nv12, pts)) {
      ended = true;
      return source->error().empty() || fail(source->error());
    }
    if (nv12.size() != static_cast<size_t>(shape.width * shape.height * 3 / 2)) return fail("a picture of another size");
    const int64_t n = noted(pts);
    StoredField f;
    if (n >= 0) f = std::move(chunk[static_cast<size_t>(n) - chunk_at]);
    const bool repaired = f.rows.size() == static_cast<size_t>(shape.height / 2) && !is_lost(static_cast<size_t>(n));
    if (stop) return false;  // (then it is not known)
    f.pts = pts;
    ahead.push_back(field_of(nv12.data(), shape.height, std::move(f)));
    ahead.back().lost = !repaired;
    ahead_was.push_back(repaired ? std::vector<uint8_t>{} : std::move(nv12));
    return true;
  }
  bool read_ahead(size_t fields) {
    for (size_t k = 0; k < fields && !ended; k++)
      if (stop || !read_one()) return false;
    return true;
  }
  void take_in() {
    for (size_t i = 0; i < ahead.size(); i++) {
      hand.push_back(std::move(ahead[i])), as_was.push_back(std::move(ahead_was[i]));
      if (at.done && hand.back().notes.pts <= at.last) written = hand.size();
    }
    ahead.clear(), ahead_was.clear();
  }

  bool write_ready(VideoEncoder &encoder, bool wait) {
    for (Encoded e; encoder.take(e, wait);) {
      if (e.config) {
        const auto sps = unit_of(e.data, 7), pps = unit_of(e.data, 8);
        config = true;
        if (mp4->bytes() == 0 ? !mp4->begin(sps, pps) : !mp4->begins_with(sps, pps)) {
          changed = mp4->error().empty();
          return fail(changed ? "the encoder changed" : mp4->error(), mp4->full());
        }
        continue;
      }
      if (!config) return fail("the encoder gave no parameters");
      if (due.empty() || e.pts > due.front() + kSame || e.pts + kSame < due.front()) return fail("the encoder left out a picture");
      if (!mp4->add(e.data, due.front(), e.key)) return fail(mp4->error(), mp4->full());
      due.pop_front();
    }
    return true;
  }

  struct Picture {
    uint64_t pts;
    std::vector<uint8_t> nv12;
  };
  bool encode(VideoEncoder &encoder, const std::vector<Picture> &pictures) {
    for (const Picture &p : pictures) {
      if (stop) return false;
      due.push_back(p.pts);
      if (!encoder.put(p.nv12.data(), p.pts)) return fail("the video encoder failed");
      if (!write_ready(encoder, false)) return false;
    }
    return true;
  }

  // The next kPiece pictures, or what is left. false: stopped, or `why`.
  bool make(State &next, bool &last) {
    if (!placed && !place()) return false;
    std::unique_ptr<VideoEncoder> encoder;
    Pictures pictures;  // (a piece knows nothing of the one before: made again it is the same)
    std::vector<Picture> fresh, before;  // repaired just now; and the ones that are being encoded
    config = false, due.clear();
    size_t made = 0;
    for (;;) {
      while (!ended && hand.size() < written + std::min(kBatch, kPiece - made) + kReach) {
        if (!read_ahead(written + std::min(kBatch, kPiece - made) + kReach - hand.size())) return false;
        take_in();
      }
      const size_t count = std::min({kBatch, kPiece - made, hand.size() - written});
      if (!count) break;
      if (!encoder) {
        encoder = make_encoder();
        if (!encoder || !encoder->start(shape.width, shape.height, fps, bits)) return fail("the video encoder did not start");
      }
      std::swap(fresh, before);
      fresh.resize(count);
      bool whole;
      {
        // (both are waited for where this block ends)
        const auto reading = std::async(std::launch::async, [&] { return read_ahead(std::min(kBatch, kPiece - made - count)); });
        const auto writing = std::async(std::launch::async, [&] { return encode(*encoder, before); });
        whole = repair->run(hand, written, count, [&](size_t i, const uint8_t *i420) {
          Picture &p = fresh[i - written];
          p.pts = hand[i].notes.pts;
          if (hand[i].lost) return p.nv12.swap(as_was[i]);
          p.nv12.resize(static_cast<size_t>(shape.width * shape.height * 3 / 2));
          pictures.picture_of(i420, shape.height, hand[i].notes.parity, p.nv12.data());
        }, stop);
      }
      if (!whole || !why.empty()) return false;
      take_in();
      written += count, made += count;
      const auto old = static_cast<std::ptrdiff_t>(written - std::min(written, kReach));
      hand.erase(hand.begin(), hand.begin() + old), as_was.erase(as_was.begin(), as_was.begin() + old);
      written -= static_cast<size_t>(old);
      if (made == kPiece) break;
    }
    if (encoder && !encode(*encoder, fresh)) return false;
    if (encoder) {
      encoder->end();
      if (!write_ready(*encoder, true)) return false;
      if (!due.empty()) return fail("the encoder left out a picture");
      if (fdatasync(files.mp4_fd) || fdatasync(files.index_fd)) return failed_here();
      next.done++, next.pictures += static_cast<uint32_t>(made);
      next.mp4 = mp4->bytes(), next.index = mp4->index_bytes();
      next.last = hand[written - 1].notes.pts, next.from = hand[written - std::min(written, kReach)].notes.pts;
    }
    if (!next.pictures) return fail("no pictures");
    last = ended && written == hand.size();
    return true;
  }

  Step piece() {
    using enum Step::What;
    if (!opened) open();
    const State was = at;
    Step s{kFailed, static_cast<int>(was.done), 0, 0, ""};
    const auto told = [&](Step::What what) {
      s.what = what, s.done = static_cast<int>(at.done), s.why = why;
      s.pieces = std::max(static_cast<int>((notes.fields() + kPiece - 1) / kPiece), s.done + (what != kDone));
      if (what == kDone) s.pieces = s.done;
      return s;
    };
    why.clear(), full = changed = false;
    if (stop.exchange(false)) return told(kStopped);
    if (was.tries >= kTries) return why = "it was tried " + std::to_string(kTries) + " times", told(kFailed);
    // (counted before it begins: a piece that takes the app with it counts too)
    State next = was;
    next.tries++, next.begun = 1;
    Standstill still;
    bool last = false, ok = save(next);
    if (ok && make(next, last)) {
      next.tries = 0, next.begun = 0;
      ok = save(next);
      if (ok && !last) return told(kMore);
      if (ok) {
        placed = false;  // (the file has its end now)
        errno = 0;
        const Finished f = finish_mp4(files.mp4_fd, files.index_fd);
        s.seconds = f.seconds;
        if (f.ok && f.samples == static_cast<int>(at.pictures)) return told(kDone);
        fail(errno ? std::strerror(errno) : "the video is not whole", is_full(errno));
        next = at, next.tries = was.tries + 1;
      }
    }
    // What was half done takes no more room, and what was no fault of the piece's does not count.
    placed = false;
    const bool stood = !why.empty() && !full && !changed && still.seen();
    if (stood) KP_LOGI("enhancing: %s, after the app stood still", why.c_str());
    const bool stopped = why.empty() || stood || (stop && !full && !changed);
    next = at, next.tries = was.tries + 1, next.begun = 0;
    if (stopped || full) next.tries = was.tries;
    if (changed) {
      next = State{};
      if (was.again) next = was, next.tries = kTries;
      next.again = 1;
    }
    if (ftruncate(files.mp4_fd, static_cast<off_t>(next.mp4)) || ftruncate(files.index_fd, static_cast<off_t>(next.index))) failed_here();
    const std::string first = why;
    save(next), at = next;  // (if it cannot be saved, on the disk it counts as one more try)
    why = first;
    if (stopped) return stop = false, why.clear(), told(kStopped);
    if (full) return why = "full", told(kFailed);
    return told(at.tries >= kTries ? kFailed : kMore);
  }
};

Enhance::Enhance(std::unique_ptr<FieldSource> source, MakeEncoder encoder, Files files, VideoShape shape, int fps, int bits, int threads)
    : _w(std::make_unique<Work>(std::move(source), std::move(encoder), std::move(files), shape, fps, bits, threads)) {}
Enhance::~Enhance() = default;
Enhance::Step Enhance::piece() { return _w->piece(); }
void Enhance::stop() { _w->stop = true; }

}  // namespace kp
