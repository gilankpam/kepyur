// A recording's notes on disk: what the decoder knew of each part of each field (dsp/field_notes.h), beside the video,
// for the repair. In chunks of about a second, each by itself: a file cut short is good up to its last whole chunk, and
// the repair can go on from the middle.
//
// Kept to what it is good for: the readings to 2 dB (they are no better), the levels to 1/256 MHz, the colour's noise to
// 1 %. As they are they would be twice the size. Measured, a minute: a good picture 1 to 3 MB, the weakest takes 9 to 14.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "field_notes.h"
#include "video.h"

namespace kp {

struct StoredField {
  uint64_t pts = 0;  // the video's clock (mp4.h)
  int parity = 0;
  bool mends = false;
  double at_s = 0;
  Look look;
  std::vector<RowNote> rows;
};

class NotesWriter {
public:
  static constexpr size_t kChunk = 50;  // fields
  explicit NotesWriter(int fd) : _fd(fd) {}  // (empty, and the caller's to close)
  // false: it could not be written, and none after it will be; or it has not as many rows as the first.
  bool add(const FieldNotes &, uint64_t pts90k);
  bool flush();  // the fields that wait for their chunk to fill: at the end
  uint64_t bytes() const { return _bytes; }

private:
  int _fd;
  size_t _rows = 0;
  bool _failed = false;
  uint64_t _bytes = 0;
  std::vector<StoredField> _wait;
};

class NotesReader {
public:
  explicit NotesReader(int fd);
  size_t fields() const { return _fields; }  // 0: not notes, or of another version
  uint64_t pts(size_t field) const;  // of the first in its chunk
  // Of `count` fields from `first` on. false: not all of them are there, or a chunk they are in is damaged.
  bool read(size_t first, size_t count, std::vector<StoredField> &out) const;

private:
  struct Chunk {
    uint64_t at, pts;  // its data in the file; its first field's time
    uint32_t bytes, crc;
    size_t first, fields;
  };
  bool open_chunk(const Chunk &, std::vector<StoredField> &) const;
  int _fd;
  size_t _rows = 0, _fields = 0;
  std::vector<Chunk> _chunks;
};

}  // namespace kp
