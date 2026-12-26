// A recording's notes on disk. See notes_file.h.
//
// The file: Head, then chunks, each a ChunkHead and its data: the fields' own values, then each of the rows' values for all
// rows of all fields together, through zlib: its run-length mode, which on these is smaller than its usual one at the
// same speed (and a tenth of the work of its better levels). Little-endian, as every machine it is for.
#include "notes_file.h"

#include <unistd.h>
#include <zlib.h>

#include <algorithm>
#include <bit>
#include <cerrno>
#include <cmath>
#include <cstddef>
#include <cstring>

namespace kp {

namespace {

struct Head {
  char magic[4] = {'K', 'P', 'N', 'T'};
  uint32_t version = 1, rows = 0;
};
struct __attribute__((packed)) ChunkHead {
  uint32_t fields, bytes, crc;  // the data's
  uint64_t pts;                 // the first field's
  uint32_t own_crc;             // of what is above
};
struct __attribute__((packed)) FieldHead {
  uint64_t pts;
  double at_s;
  float gain, offset, colour;
  uint8_t parity, mends;
};
constexpr size_t kRow = 2 + 2 * RowNote::kCells + 3 * 2;  // bytes, before zlib

// Where each value of the rows lies in the data, `all` rows
struct Columns {
  uint8_t *flags, *run, *over, *dots, *words[3];  // (words: the low bytes, then the high ones)
  Columns(uint8_t *p, size_t all)
      : flags(p), run(p + all), over(run + all), dots(over + RowNote::kCells * all),
        words{dots + RowNote::kCells * all, dots + (RowNote::kCells + 2) * all, dots + (RowNote::kCells + 4) * all} {}
};

uint8_t to_2_dB(uint8_t v) { return v == RowNote::kUnknown || v == RowNote::kGood ? v : static_cast<uint8_t>(((v - 1) | 1) + 1); }
uint16_t of_level(float mhz) { return static_cast<uint16_t>(static_cast<int16_t>(std::lround(std::clamp(mhz, -127.f, 127.f) * 256))); }
float level(uint16_t w) { return static_cast<float>(static_cast<int16_t>(w)) / 256; }
// (a float's upper half: its sign, its exponent and 7 bits)
uint16_t of_noise(float v) { return static_cast<uint16_t>((std::bit_cast<uint32_t>(v) + 0x8000) >> 16); }
float noise(uint16_t w) { return std::bit_cast<float>(static_cast<uint32_t>(w) << 16); }

uint32_t crc(const void *p, size_t n) { return static_cast<uint32_t>(crc32(0, static_cast<const Bytef *>(p), static_cast<uInt>(n))); }
uint32_t own_crc(const ChunkHead &h) { return crc(&h, offsetof(ChunkHead, own_crc)); }

bool write_all(int fd, const void *p, size_t n) {
  for (size_t done = 0; done < n;) {
    const ssize_t k = write(fd, static_cast<const char *>(p) + done, n - done);
    if (k < 0 && errno == EINTR) continue;
    if (k <= 0) return false;
    done += static_cast<size_t>(k);
  }
  return true;
}
bool read_all(int fd, void *p, size_t n, uint64_t at) {
  for (size_t done = 0; done < n;) {
    const ssize_t k = pread(fd, static_cast<char *>(p) + done, n - done, static_cast<off_t>(at + done));
    if (k < 0 && errno == EINTR) continue;
    if (k <= 0) return false;
    done += static_cast<size_t>(k);
  }
  return true;
}

}  // namespace

bool NotesWriter::add(const FieldNotes &n, uint64_t pts90k) {
  const size_t rows = static_cast<size_t>(n.count);
  if (_failed || !rows || (_rows && rows != _rows)) return false;
  if (!_rows) {
    Head h;
    h.rows = static_cast<uint32_t>(rows);
    if (!write_all(_fd, &h, sizeof h)) return _failed = true, false;
    _rows = rows, _bytes = sizeof h;
  }
  _wait.push_back({pts90k, n.parity, n.mends, n.at_s, *n.look, std::vector<RowNote>(n.rows, n.rows + rows)});
  return _wait.size() < kChunk || flush();
}

bool NotesWriter::flush() {
  if (_failed) return false;
  if (_wait.empty()) return true;
  const size_t all = _wait.size() * _rows;
  std::vector<uint8_t> raw(_wait.size() * sizeof(FieldHead) + all * kRow);
  uint8_t *p = raw.data();
  for (const StoredField &f : _wait) {
    const FieldHead h{f.pts, f.at_s, f.look.gain, f.look.offset, f.look.colour, static_cast<uint8_t>(f.parity), f.mends};
    std::memcpy(p, &h, sizeof h), p += sizeof h;
  }
  const Columns c(p, all);
  size_t i = 0;
  for (const StoredField &f : _wait)
    for (const RowNote &r : f.rows) {
      c.flags[i] = r.flags, c.run[i] = r.torn_run;
      std::transform(r.over, r.over + RowNote::kCells, c.over + i * RowNote::kCells, to_2_dB);
      std::copy_n(r.dots, RowNote::kCells, c.dots + i * RowNote::kCells);
      const uint16_t w[3] = {of_level(r.tip), of_level(r.blank), of_noise(r.colour_noise)};
      for (int k = 0; k < 3; k++) c.words[k][i] = static_cast<uint8_t>(w[k]), c.words[k][all + i] = static_cast<uint8_t>(w[k] >> 8);
      i++;
    }
  z_stream z{};
  if (deflateInit2(&z, 1, Z_DEFLATED, 15, 8, Z_RLE) != Z_OK) return _failed = true, false;
  std::vector<uint8_t> out(sizeof(ChunkHead) + deflateBound(&z, static_cast<uLong>(raw.size())));
  z.next_in = raw.data(), z.avail_in = static_cast<uInt>(raw.size());
  z.next_out = out.data() + sizeof(ChunkHead), z.avail_out = static_cast<uInt>(out.size() - sizeof(ChunkHead));
  const bool whole = deflate(&z, Z_FINISH) == Z_STREAM_END;
  const size_t n = z.total_out;
  deflateEnd(&z);
  if (!whole) return _failed = true, false;
  ChunkHead h{static_cast<uint32_t>(_wait.size()), static_cast<uint32_t>(n), crc(out.data() + sizeof h, n), _wait[0].pts, 0};
  h.own_crc = own_crc(h);
  std::memcpy(out.data(), &h, sizeof h);
  out.resize(sizeof h + n);
  _wait.clear();
  if (!write_all(_fd, out.data(), out.size())) return _failed = true, false;
  _bytes += out.size();
  return true;
}

NotesReader::NotesReader(int fd) : _fd(fd) {
  Head h;
  const Head ours;
  const off_t end = lseek(fd, 0, SEEK_END);
  if (end < 0 || !read_all(fd, &h, sizeof h, 0) || std::memcmp(h.magic, ours.magic, 4) || h.version != ours.version || !h.rows || h.rows > 1000) return;
  _rows = h.rows;
  uint64_t at = sizeof h;
  // (a damaged ChunkHead ends it: where the next one is, only it says)
  for (ChunkHead c; read_all(fd, &c, sizeof c, at) && c.own_crc == own_crc(c) && c.fields && c.fields <= NotesWriter::kChunk;) {
    at += sizeof c;
    if (at + c.bytes > static_cast<uint64_t>(end)) break;
    _chunks.push_back({at, c.pts, c.bytes, c.crc, _fields, c.fields});
    _fields += c.fields, at += c.bytes;
  }
}

uint64_t NotesReader::pts(size_t field) const {
  for (const Chunk &c : _chunks)
    if (field < c.first + c.fields) return c.pts;
  return 0;
}

bool NotesReader::open_chunk(const Chunk &c, std::vector<StoredField> &out) const {
  std::vector<uint8_t> z(c.bytes);
  if (!read_all(_fd, z.data(), z.size(), c.at) || crc(z.data(), z.size()) != c.crc) return false;
  const size_t all = c.fields * _rows;
  std::vector<uint8_t> raw(c.fields * sizeof(FieldHead) + all * kRow);
  uLongf n = static_cast<uLongf>(raw.size());
  if (uncompress(raw.data(), &n, z.data(), static_cast<uLong>(z.size())) != Z_OK || n != raw.size()) return false;
  const Columns col(raw.data() + c.fields * sizeof(FieldHead), all);
  size_t at = 0;
  out.clear();
  for (size_t i = 0; i < c.fields; i++) {
    FieldHead h;
    std::memcpy(&h, raw.data() + i * sizeof h, sizeof h);
    StoredField f{h.pts, h.parity, h.mends != 0, h.at_s, {h.gain, h.offset, h.colour}, std::vector<RowNote>(_rows)};
    for (RowNote &r : f.rows) {
      r.flags = col.flags[at], r.torn_run = col.run[at];
      std::copy_n(col.over + at * RowNote::kCells, RowNote::kCells, r.over);
      std::copy_n(col.dots + at * RowNote::kCells, RowNote::kCells, r.dots);
      uint16_t w[3];
      for (int k = 0; k < 3; k++) w[k] = static_cast<uint16_t>(col.words[k][at] | col.words[k][all + at] << 8);
      r.tip = level(w[0]), r.blank = level(w[1]), r.colour_noise = noise(w[2]);
      at++;
    }
    out.push_back(std::move(f));
  }
  return true;
}

bool NotesReader::read(size_t first, size_t count, std::vector<StoredField> &out) const {
  out.clear();
  if (first > _fields || count > _fields - first) return false;
  std::vector<StoredField> chunk;
  for (const Chunk &c : _chunks) {
    if (c.first + c.fields <= first || c.first >= first + count) continue;
    if (!open_chunk(c, chunk)) return false;
    for (size_t i = 0; i < chunk.size(); i++)
      if (c.first + i >= first && c.first + i < first + count) out.push_back(std::move(chunk[i]));
  }
  return true;
}

}  // namespace kp
