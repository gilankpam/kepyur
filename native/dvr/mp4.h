// A recording's video file: H.264 in an MP4, written as it comes, that can be finished after the app was killed.
//
// The pictures go straight into the file (ftyp, one mdat). What a player needs to find them, the moov box, can only be
// made at the end, so until then each picture's size and time are in a small file beside it, the index; finishing makes
// the moov out of that, whether the recording ended well or its app was killed. (Not a fragmented MP4, which needs no
// finishing: many players and galleries show no length for those, or cannot seek.)
#pragma once
#include <cstdint>
#include <span>
#include <string>

namespace kp {

struct VideoShape {
  int width, height;
  int par_w, par_h;  // a pixel's shape
};
// Of the decoder's picture (720 x 576 PAL, 720 x 484 NTSC), shown 4:3, or 16:9 with `wide`.
VideoShape shape_of(int width, int height, bool wide);

constexpr int kClock = 90000;  // the ticks of a second that times are in

// The first unit of a type in what an encoder gave (Annex B), without its start code; empty: there is none.
std::span<const uint8_t> unit_of(std::span<const uint8_t> annexb, int type);

class Mp4Writer {
public:
  // Both files empty, open for reading too, and the caller's to close. finish_mp4() makes the file whole.
  Mp4Writer(int mp4_fd, int index_fd, VideoShape shape) : _mp4(mp4_fd), _index(index_fd), _shape(shape) {}
  // sps, pps: without start codes.
  bool begin(std::span<const uint8_t> sps, std::span<const uint8_t> pps);
  // A picture, its units behind start codes (Annex B). false: it could not be written, or is not later than the one
  // before, or there was no begin(); and none after it will be (error()). What came before is safe.
  bool add(std::span<const uint8_t> annexb, uint64_t pts90k, bool key);
  // Instead of begin(): goes on with files of which so much is good; the rest is cut off.
  bool resume(uint64_t mp4_bytes, uint64_t index_bytes);
  // Does the file have these parameters, and this shape? (All its pictures share them.)
  bool begins_with(std::span<const uint8_t> sps, std::span<const uint8_t> pps) const;
  uint64_t bytes() const { return _bytes; }  // written to the video so far
  uint64_t index_bytes() const { return _index_bytes; }
  const std::string &error() const { return _error; }
  bool full() const { return _full; }  // ... and that was for want of room

private:
  bool put(int fd, const void *p, size_t n);
  int _mp4, _index;
  VideoShape _shape;
  uint64_t _bytes = 0, _index_bytes = 0;
  int64_t _last = -1;  // the last picture's time (after resume(): of those since)
  std::string _error;
  bool _full = false;
};

struct Finished {
  bool ok = false;  // there is a video
  double seconds = 0;
  int samples = 0;
};
// Makes a file whole from what is on disk: every picture that is all there. Of a finished file: the same again.
Finished finish_mp4(int mp4_fd, int index_fd);
// The same for one whose app was killed: its seconds; 0: there is nothing of it to keep; -1: there may be, but it could not
// be made whole now. index_fd < 0: the index could not be opened.
double finish_killed(int mp4_fd, int index_fd);

}  // namespace kp
