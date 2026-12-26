// A recording being made. See recorder.h.
#include "recorder.h"

#include <sys/statvfs.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cmath>

namespace kp {

namespace {
double now_s() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

// A unit of `type` out of Annex B, without its start code.
std::span<const uint8_t> unit(const std::vector<uint8_t> &x, int type) {
  for (size_t i = 0; i + 3 < x.size(); i++) {
    if (x[i] || x[i + 1] || x[i + 2] != 1 || (x[i + 3] & 31) != type) continue;
    const size_t from = i + 3;
    size_t to = from;
    while (to < x.size() && !(to + 3 <= x.size() && !x[to] && !x[to + 1] && x[to + 2] <= 1)) to++;
    return {x.data() + from, to - from};
  }
  return {};
}
}  // namespace

uint64_t FieldClock::pts90k(double at_s, double wall_s) {
  if (!_begun) _begun = true, _wall0 = wall_s, _shift = -at_s;
  const double wall = wall_s - _wall0;
  double t = at_s + _shift, behind = wall - t;
  const auto catch_up = [&](double by) { _shift += by, t += by, behind -= by, _seen = 0; };
  if (at_s <= _at) catch_up(behind);         // a new decoder
  else if (behind > kLost) catch_up(behind);  // (no stall is so long: the queues ahead hold less)
  // Less than that may be a stall, whose fields all come in the end. What no field of half a second was free of was lost.
  _behind = _seen++ ? std::min(_behind, behind) : behind;
  if (_seen == kSeen) catch_up(_behind > kBehind ? _behind : 0);
  _at = at_s;
  const auto pts = static_cast<uint64_t>(std::max(0.0, std::round(t * kClock)));
  return _last = _any ? std::max(pts, _last + kClock / 100) : (_any = true, pts);
}

void to_nv12(const uint8_t *rgba, int width, int height, uint8_t *nv12) {
  for (int y = 0; y < height; y++) {
    const uint8_t *in = rgba + static_cast<size_t>(y) * static_cast<size_t>(width) * 4;
    uint8_t *out = nv12 + static_cast<size_t>(y) * static_cast<size_t>(width);
    for (int x = 0; x < width; x++) out[x] = static_cast<uint8_t>(((66 * in[4 * x] + 129 * in[4 * x + 1] + 25 * in[4 * x + 2] + 128) >> 8) + 16);
  }
  for (int y = 0; y < height; y += 2) {
    const uint8_t *a = rgba + static_cast<size_t>(y) * static_cast<size_t>(width) * 4, *b = a + static_cast<size_t>(width) * 4;
    uint8_t *out = nv12 + static_cast<size_t>(height + y / 2) * static_cast<size_t>(width);
    for (int x = 0; x < width / 2; x++) {  // of four pixels
      const int r = a[8 * x] + a[8 * x + 4] + b[8 * x] + b[8 * x + 4], g = a[8 * x + 1] + a[8 * x + 5] + b[8 * x + 1] + b[8 * x + 5],
                l = a[8 * x + 2] + a[8 * x + 6] + b[8 * x + 2] + b[8 * x + 6];
      out[2 * x] = static_cast<uint8_t>(((-38 * r - 74 * g + 112 * l + 512) >> 10) + 128);
      out[2 * x + 1] = static_cast<uint8_t>(((112 * r - 94 * g - 18 * l + 512) >> 10) + 128);
    }
  }
}

Recorder::Recorder(std::unique_ptr<VideoEncoder> encoder, int mp4_fd, int index_fd, int notes_fd, RecordOpts opts)
    : _encoder(std::move(encoder)), _mp4_fd(mp4_fd), _index_fd(index_fd), _notes_fd(notes_fd), _opts(opts), _notes(notes_fd) {
  _status.on = true;
  _writer = std::thread([this] { run(); });
  _watcher = std::thread([this] { watch(); });
}

Recorder::~Recorder() { stop(); }

void Recorder::push(const Frame &f) {
  if (!f.finished() || !f.notes) return;
  Field x;
  {
    std::lock_guard<std::mutex> l(_m);
    if (!_status.on) return;
    if (!_std) _std = f.std, _width = f.width, _height = f.height, _cv.notify_all();
    if (f.std != _std) {
      _status.on = false, _status.end = "format", _status.seconds = _began ? now_s() - _began : 0;
      return;
    }
    if (!_ready) return;
    if (!_began) _began = now_s();
    if (_queue.size() >= kQueue) {
      _status.dropped++;
      return;
    }
    if (!_pool.empty()) x = std::move(_pool.back()), _pool.pop_back();
  }
  x.pts = _clock.pts90k(f.notes->at_s, now_s());
  x.rgba.assign(f.data, f.data + static_cast<size_t>(f.width) * static_cast<size_t>(f.height) * 4);
  x.rows.assign(f.notes->rows, f.notes->rows + f.notes->count);
  x.notes = *f.notes, x.look = *f.notes->look;
  std::lock_guard<std::mutex> l(_m);
  if (!_status.on) return;
  _status.fields++;
  _queue.push_back(std::move(x));
  _cv.notify_all();
}

void Recorder::end_with(const std::string &why) {
  std::lock_guard<std::mutex> l(_m);
  if (!_status.on) return;
  _status.on = false, _status.end = why, _status.seconds = _began ? now_s() - _began : 0;
}

bool Recorder::write_ready(bool wait) {
  for (Encoded e; _encoder->take(e, wait);) {
    if (e.config) {
      if (_mp4->bytes() == 0 && !_mp4->begin(unit(e.data, 7), unit(e.data, 8))) return false;
    } else if (!_mp4->add(e.data, e.pts, e.key)) {
      return false;
    }
  }
  return true;
}

// The encoder, once the first field has said for what. A phone's takes half a second, and the fields of that time are not
// recorded: with the first of them kept, each video would begin with half a second of a still picture.
bool Recorder::start() {
  std::unique_lock<std::mutex> l(_m);
  _cv.wait(l, [&] { return _stop || _std; });
  if (_stop) return false;
  const int fps = static_cast<int>(std::lround(1e6 / ((_std->field_lines + 0.5) * _std->T_us)));
  l.unlock();
  if (!_encoder->start(_width, _height, fps, _opts.mbit * 1'000'000)) return end_with("the video encoder did not start"), false;
  _mp4 = std::make_unique<Mp4Writer>(_mp4_fd, _index_fd, shape_of(_width, _height, _opts.wide));
  l.lock();
  return _ready = true;
}

bool Recorder::encode(const Field &f, std::vector<uint8_t> &nv12) {
  nv12.resize(static_cast<size_t>(_width) * static_cast<size_t>(_height) * 3 / 2);
  to_nv12(f.rgba.data(), _width, _height, nv12.data());
  if (!_encoder->put(nv12.data(), f.pts)) return end_with("the video encoder failed"), false;
  FieldNotes n = f.notes;
  n.look = &f.look, n.rows = f.rows.data();
  _notes.add(n, f.pts);  // (without them the video is still one)
  if (!write_ready(false)) return end_with(_mp4->full() ? "full" : _mp4->error()), false;
  return true;
}

void Recorder::run() {
  std::vector<uint8_t> nv12;
  bool good = start();
  for (;;) {
    Field f;
    {
      std::unique_lock<std::mutex> l(_m);
      _cv.wait(l, [&] { return _stop || !_queue.empty(); });
      if (_queue.empty()) break;
      f = std::move(_queue.front());
      _queue.pop_front();
    }
    if (good) good = encode(f, nv12);
    std::lock_guard<std::mutex> l(_m);
    if (_pool.size() < kPool) _pool.push_back(std::move(f));
  }
  if (_mp4) {
    _encoder->end();
    if (good && !write_ready(true)) end_with(_mp4->full() ? "full" : _mp4->error());
    _notes.flush();
  }
}

void Recorder::watch() {
  std::unique_lock<std::mutex> l(_m);
  while (!_stop) {
    l.unlock();
    // (on a thread of its own: it can take a second. The video ahead of its index, which says what is there of it.)
    fdatasync(_mp4_fd), fdatasync(_index_fd), fdatasync(_notes_fd);
    struct statvfs s;
    if (fstatvfs(_mp4_fd, &s) == 0 && static_cast<uint64_t>(s.f_bavail) * s.f_frsize < _opts.least_free) end_with("full");
    l.lock();
    _cv.wait_for(l, std::chrono::seconds(2), [&] { return _stop; });
  }
}

RecordStatus Recorder::status() const {
  std::lock_guard<std::mutex> l(_m);
  RecordStatus s = _status;
  if (s.on && _began) s.seconds = now_s() - _began;
  return s;
}

RecordStatus Recorder::stop() {
  {
    std::lock_guard<std::mutex> l(_m);
    if (_stop) return _status;
    _stop = true, _status.on = false;
    _cv.notify_all();
  }
  _writer.join(), _watcher.join();
  const Finished f = finish_mp4(_mp4_fd, _index_fd);
  std::lock_guard<std::mutex> l(_m);
  _status.seconds = f.ok ? f.seconds : f.samples ? -1 : 0;
  if (!f.ok && f.samples && _status.end.empty()) _status.end = "the video could not be finished";
  return _status;
}

}  // namespace kp
