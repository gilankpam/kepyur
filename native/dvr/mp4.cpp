// A recording's video file. See mp4.h.
#include "mp4.h"

#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <numeric>
#include <vector>

namespace kp {

namespace {

// The index: this, the SPS, the PPS, and then a Sample for each picture. (Little-endian, as every machine it is for.)
struct Header {
  char magic[4] = {'K', 'P', 'I', 'X'};
  uint32_t version = 1;
  int32_t width = 0, height = 0, par_w = 0, par_h = 0;
  uint32_t sps = 0, pps = 0;
};
struct __attribute__((packed)) Sample {
  uint32_t size;  // its bytes in the video; the top bit: a key picture
  uint64_t pts;
};
constexpr uint32_t kKey = 0x80000000u;

// A box being made, big-endian.
struct Box {
  std::vector<uint8_t> b;
  void n(uint64_t v, int bytes) {
    for (int s = 8 * (bytes - 1); s >= 0; s -= 8) b.push_back(static_cast<uint8_t>(v >> s));
  }
  void u8(uint32_t v) { n(v, 1); }
  void u16(uint32_t v) { n(v, 2); }
  void u32(uint32_t v) { n(v, 4); }
  void u64(uint64_t v) { n(v, 8); }
  void zeros(size_t k) { b.insert(b.end(), k, 0); }
  void text(const char *t) { b.insert(b.end(), t, t + 4); }
  template <class Fill>
  void box(const char *type, Fill fill) {
    const size_t at = b.size();
    u32(0), text(type);
    fill();
    const uint32_t size = static_cast<uint32_t>(b.size() - at);
    for (int i = 0; i < 4; i++) b[at + static_cast<size_t>(i)] = static_cast<uint8_t>(size >> (24 - 8 * i));
  }
  void matrix() {
    for (const uint32_t v : {0x10000u, 0u, 0u, 0u, 0x10000u, 0u, 0u, 0u, 0x40000000u}) u32(v);
  }
};

std::vector<uint8_t> beginning(uint64_t media) {  // ftyp, and mdat's head, for so many bytes of pictures
  Box o;
  o.box("ftyp", [&] { o.text("isom"), o.u32(0x200), o.text("isom"), o.text("iso2"), o.text("avc1"), o.text("mp41"); });
  o.u32(1), o.text("mdat"), o.u64(16 + media);
  return o.b;
}

bool write_at(int fd, const std::vector<uint8_t> &b, uint64_t at) {
  for (size_t done = 0; done < b.size();) {
    const ssize_t n = pwrite(fd, b.data() + done, b.size() - done, static_cast<off_t>(at + done));
    if (n < 0 && errno == EINTR) continue;
    if (n <= 0) return false;
    done += static_cast<size_t>(n);
  }
  return true;
}

size_t read_at(int fd, void *p, size_t n, uint64_t at) {
  size_t done = 0;
  while (done < n) {
    const ssize_t k = pread(fd, static_cast<char *>(p) + done, n - done, static_cast<off_t>(at + done));
    if (k < 0 && errno == EINTR) continue;
    if (k <= 0) break;
    done += static_cast<size_t>(k);
  }
  return done;
}

// Are the bytes of a picture there? Its units' lengths lead from one to the next and end where it ends. (After a dead
// battery the index can know of pictures whose bytes never got to the disk; they read as zeros.)
bool is_there(int fd, uint64_t at, uint64_t size) {
  const uint64_t end = at + size;
  while (at < end) {
    uint8_t h[4];
    if (end - at < 5 || read_at(fd, h, 4, at) != 4) return false;
    const uint32_t len = static_cast<uint32_t>(h[0]) << 24 | static_cast<uint32_t>(h[1]) << 16 | static_cast<uint32_t>(h[2]) << 8 | h[3];
    if (len == 0) return false;
    at += 4 + uint64_t{len};
  }
  return at == end;
}

std::vector<uint8_t> moov(const Header &h, const std::vector<uint8_t> &sps, const std::vector<uint8_t> &pps,
                          const std::vector<Sample> &s, const std::vector<uint32_t> &dur, uint64_t media_at) {
  const uint64_t all = std::accumulate(dur.begin(), dur.end(), uint64_t{0});
  const uint32_t count = static_cast<uint32_t>(s.size());
  Box o;
  o.box("moov", [&] {
    o.box("mvhd", [&] {
      o.u32(1u << 24), o.u64(0), o.u64(0), o.u32(kClock), o.u64(all);
      o.u32(0x10000), o.u16(0x100), o.zeros(10), o.matrix(), o.zeros(24), o.u32(2);
    });
    o.box("trak", [&] {
      o.box("tkhd", [&] {
        o.u32(1u << 24 | 3), o.u64(0), o.u64(0), o.u32(1), o.u32(0), o.u64(all);
        o.zeros(16), o.matrix();
        o.u32(static_cast<uint32_t>((static_cast<uint64_t>(h.width) * static_cast<uint64_t>(h.par_w) << 16) / static_cast<uint64_t>(h.par_h)));
        o.u32(static_cast<uint32_t>(h.height) << 16);
      });
      o.box("mdia", [&] {
        o.box("mdhd", [&] { o.u32(1u << 24), o.u64(0), o.u64(0), o.u32(kClock), o.u64(all), o.u16(0x55c4), o.u16(0); });
        o.box("hdlr", [&] { o.u32(0), o.u32(0), o.text("vide"), o.zeros(12), o.text("Vide"), o.text("o\0\0"); });
        o.box("minf", [&] {
          o.box("vmhd", [&] { o.u32(1), o.zeros(8); });
          o.box("dinf", [&] { o.box("dref", [&] { o.u32(0), o.u32(1), o.box("url ", [&] { o.u32(1); }); }); });
          o.box("stbl", [&] {
            o.box("stsd", [&] {
              o.u32(0), o.u32(1);
              o.box("avc1", [&] {
                o.zeros(6), o.u16(1), o.zeros(16), o.u16(static_cast<uint32_t>(h.width)), o.u16(static_cast<uint32_t>(h.height));
                o.u32(0x480000), o.u32(0x480000), o.u32(0), o.u16(1), o.zeros(32), o.u16(24), o.u16(0xffff);
                o.box("avcC", [&] {
                  o.u8(1), o.u8(sps[1]), o.u8(sps[2]), o.u8(sps[3]), o.u8(0xff);
                  o.u8(0xe1), o.u16(static_cast<uint32_t>(sps.size())), o.b.insert(o.b.end(), sps.begin(), sps.end());
                  o.u8(1), o.u16(static_cast<uint32_t>(pps.size())), o.b.insert(o.b.end(), pps.begin(), pps.end());
                  if (sps[1] == 100) o.u8(0xfd), o.u8(0xf8), o.u8(0xf8), o.u8(0);  // (High: 4:2:0, 8 bits)
                });
                // BT.601, 16 to 235
                o.box("colr", [&] { o.text("nclx"), o.u16(h.height == 576 ? 5 : 6), o.u16(6), o.u16(6), o.u8(0); });
                o.box("pasp", [&] { o.u32(static_cast<uint32_t>(h.par_w)), o.u32(static_cast<uint32_t>(h.par_h)); });
              });
            });
            o.box("stts", [&] {
              std::vector<std::pair<uint32_t, uint32_t>> runs;
              for (const uint32_t d : dur)
                if (!runs.empty() && runs.back().second == d) runs.back().first++;
                else runs.push_back({1, d});
              o.u32(0), o.u32(static_cast<uint32_t>(runs.size()));
              for (const auto &[n, d] : runs) o.u32(n), o.u32(d);
            });
            o.box("stss", [&] {
              o.u32(0), o.u32(static_cast<uint32_t>(std::count_if(s.begin(), s.end(), [](const Sample &x) { return x.size & kKey; })));
              for (uint32_t i = 0; i < count; i++)
                if (s[i].size & kKey) o.u32(i + 1);
            });
            o.box("stsc", [&] { o.u32(0), o.u32(1), o.u32(1), o.u32(1), o.u32(1); });
            o.box("stsz", [&] {
              o.u32(0), o.u32(0), o.u32(count);
              for (const Sample &x : s) o.u32(x.size & ~kKey);
            });
            o.box("co64", [&] {
              o.u32(0), o.u32(count);
              uint64_t at = media_at;
              for (const Sample &x : s) o.u64(at), at += x.size & ~kKey;
            });
          });
        });
      });
    });
  });
  return o.b;
}

}  // namespace

VideoShape shape_of(int width, int height, bool wide) {
  const int64_t w = int64_t{wide ? 16 : 4} * height, h = int64_t{wide ? 9 : 3} * width, d = std::gcd(w, h);
  return {width, height, static_cast<int>(w / d), static_cast<int>(h / d)};
}

std::span<const uint8_t> unit_of(std::span<const uint8_t> x, int type) {
  for (size_t i = 0; i + 3 < x.size(); i++) {
    if (x[i] || x[i + 1] || x[i + 2] != 1 || (x[i + 3] & 31) != type) continue;
    const size_t from = i + 3;
    size_t to = from;
    while (to < x.size() && !(to + 3 <= x.size() && !x[to] && !x[to + 1] && x[to + 2] <= 1)) to++;
    return {x.data() + from, to - from};
  }
  return {};
}

namespace {
std::vector<uint8_t> head_of(const VideoShape &shape, std::span<const uint8_t> sps, std::span<const uint8_t> pps) {  // the index's
  Header h;
  h.width = shape.width, h.height = shape.height, h.par_w = shape.par_w, h.par_h = shape.par_h;
  h.sps = static_cast<uint32_t>(sps.size()), h.pps = static_cast<uint32_t>(pps.size());
  std::vector<uint8_t> b(sizeof h);
  std::memcpy(b.data(), &h, sizeof h);
  b.insert(b.end(), sps.begin(), sps.end()), b.insert(b.end(), pps.begin(), pps.end());
  return b;
}
}  // namespace

bool Mp4Writer::resume(uint64_t mp4_bytes, uint64_t index_bytes) {
  const auto cut = [&](int fd, uint64_t size) {
    const off_t end = lseek(fd, 0, SEEK_END);
    if (end >= 0 && static_cast<uint64_t>(end) < size) return _error = "less is there than was written", false;
    if (end >= 0 && ftruncate(fd, static_cast<off_t>(size)) == 0 && lseek(fd, 0, SEEK_END) >= 0) return true;
    return _error = std::strerror(errno), false;
  };
  _bytes = mp4_bytes, _index_bytes = index_bytes;
  return cut(_mp4, mp4_bytes) && cut(_index, index_bytes);
}

bool Mp4Writer::begins_with(std::span<const uint8_t> sps, std::span<const uint8_t> pps) const {
  const std::vector<uint8_t> want = head_of(_shape, sps, pps);
  std::vector<uint8_t> is(want.size());
  return read_at(_index, is.data(), is.size(), 0) == is.size() && is == want;
}

bool Mp4Writer::write_all(int fd, const void *p, size_t n) {
  if (!_error.empty()) return false;
  for (size_t done = 0; done < n;) {
    const ssize_t k = write(fd, static_cast<const char *>(p) + done, n - done);
    if (k < 0 && errno == EINTR) continue;
    if (k <= 0) {
      _full = k < 0 && (errno == ENOSPC || errno == EDQUOT || errno == EFBIG);
      _error = k < 0 ? std::strerror(errno) : "nothing written";
      return false;
    }
    done += static_cast<size_t>(k);
  }
  return true;
}

bool Mp4Writer::begin(std::span<const uint8_t> sps, std::span<const uint8_t> pps) {
  if (sps.size() < 4 || pps.empty()) {
    _error = "the encoder gave no parameters";
    return false;
  }
  const std::vector<uint8_t> front = beginning(0), head = head_of(_shape, sps, pps);
  _bytes = front.size(), _index_bytes = head.size();
  return write_all(_mp4, front.data(), front.size()) && write_all(_index, head.data(), head.size());
}

bool Mp4Writer::add(std::span<const uint8_t> x, uint64_t pts90k, bool key) {
  // start codes out, lengths in
  std::vector<uint8_t> b;
  b.reserve(x.size() + 16);
  const auto start = [&](size_t i) { return i + 3 <= x.size() && x[i] == 0 && x[i + 1] == 0 && x[i + 2] == 1; };
  size_t i = 0;
  while (i < x.size() && !start(i)) i++;
  while (i < x.size()) {
    const size_t from = i + 3;
    size_t to = from;
    while (to < x.size() && !start(to)) {
      const void *next = std::memchr(x.data() + to + 1, 0, x.size() - to - 1);
      to = next ? static_cast<size_t>(static_cast<const uint8_t *>(next) - x.data()) : x.size();
    }
    i = to;
    size_t end = to;
    while (end > from && x[end - 1] == 0) end--;  // (a start code of four bytes begins with one more; a unit never ends in 0)
    if (end == from) continue;
    const int type = x[from] & 31;
    if (type == 7 || type == 8) continue;  // (the parameters are the file's)
    const uint32_t len = static_cast<uint32_t>(end - from);
    for (int s = 24; s >= 0; s -= 8) b.push_back(static_cast<uint8_t>(len >> s));
    b.insert(b.end(), x.begin() + static_cast<long>(from), x.begin() + static_cast<long>(end));
  }
  if (b.empty()) return _error.empty();
  const Sample s{static_cast<uint32_t>(b.size()) | (key ? kKey : 0), pts90k};
  if (!write_all(_mp4, b.data(), b.size()) || !write_all(_index, &s, sizeof s)) return false;
  _bytes += b.size(), _index_bytes += sizeof s;
  return true;
}

Finished finish_mp4(int mp4_fd, int index_fd) {
  Finished f;
  Header h;
  const Header ours;
  if (read_at(index_fd, &h, sizeof h, 0) != sizeof h || std::memcmp(h.magic, ours.magic, 4) || h.version != ours.version) return f;
  if (h.sps < 4 || h.sps > 4096 || h.pps < 1 || h.pps > 4096 || h.width <= 0 || h.height <= 0 || h.par_w <= 0 || h.par_h <= 0) return f;
  std::vector<uint8_t> sps(h.sps), pps(h.pps);
  uint64_t at = sizeof h;
  if (read_at(index_fd, sps.data(), sps.size(), at) != sps.size()) return f;
  at += sps.size();
  if (read_at(index_fd, pps.data(), pps.size(), at) != pps.size()) return f;
  at += pps.size();
  const off_t index_end = lseek(index_fd, 0, SEEK_END), video_end = lseek(mp4_fd, 0, SEEK_END);
  if (index_end < static_cast<off_t>(at) || video_end < 0) return f;
  std::vector<Sample> s((static_cast<uint64_t>(index_end) - at) / sizeof(Sample));
  s.resize(read_at(index_fd, s.data(), s.size() * sizeof(Sample), at) / sizeof(Sample));

  const uint64_t media_at = beginning(0).size();
  uint64_t end = media_at;
  size_t whole = 0;
  // Each picture's own bytes are looked for in the last half minute only: the recorder has what is older on the disk (it
  // syncs every 2 s), and to read a long video through again takes many seconds.
  const uint64_t old = s.empty() || s.back().pts < 30 * kClock ? 0 : s.back().pts - 30 * kClock;
  for (; whole < s.size(); whole++) {
    const uint64_t size = s[whole].size & ~kKey;
    if (size == 0 || end + size > static_cast<uint64_t>(video_end) || (whole && s[whole].pts <= s[whole - 1].pts) ||
        (s[whole].pts >= old && !is_there(mp4_fd, end, size)))
      break;
    end += size;
  }
  s.resize(whole);
  f.samples = static_cast<int>(whole);
  if (s.empty()) return f;
  std::vector<uint32_t> dur(whole, kClock / 50);
  for (size_t i = 0; i + 1 < whole; i++) dur[i] = static_cast<uint32_t>(std::min<uint64_t>(s[i + 1].pts - s[i].pts, UINT32_MAX));
  if (whole > 1) dur[whole - 1] = dur[whole - 2];
  f.seconds = static_cast<double>(std::accumulate(dur.begin(), dur.end(), uint64_t{0})) / kClock;
  // (the moov first and mdat's size last: until that is there the file is as unfinished as it was. A disk so full that the
  // moov does not fit has room again once the user has made some: finished at the next start.)
  f.ok = ftruncate(mp4_fd, static_cast<off_t>(end)) == 0 && write_at(mp4_fd, moov(h, sps, pps, s, dur, media_at), end) &&
         write_at(mp4_fd, beginning(end - media_at), 0) && fsync(mp4_fd) == 0;
  return f;
}

double finish_killed(int mp4_fd, int index_fd) {
  if (index_fd < 0) return lseek(mp4_fd, 0, SEEK_END) == 0 ? 0 : -1;
  const Finished f = finish_mp4(mp4_fd, index_fd);
  return f.ok ? f.seconds : f.samples ? -1 : 0;
}

}  // namespace kp
