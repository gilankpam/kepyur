// The enhanced version of a recording: its pictures repaired (repair.h) and written to a video of their own, one for one,
// at the same times. In pieces of about ten seconds: whatever ends the app, a phone's system or a flat battery, no more
// than the piece in hand is made again, and the video comes out as if nothing had happened, to the last byte.
//
// The video grows in place, as a recording does (mp4.h). When a piece is on the disk a small state file says so; going on
// cuts the video back to what that says. Each piece has an encoder of its own, so that it does not depend on what was
// made before it in the same run.
//
// A picture that cannot be repaired is written as it was recorded: static (lost_fields.h), and one without notes.
#pragma once
#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "mp4.h"
#include "notes_file.h"
#include "recorder.h"
#include "repair.h"

namespace kp {

class FieldSource {  // a recording's pictures, in order
public:
  virtual ~FieldSource() = default;
  virtual bool go_to(uint64_t pts90k) = 0;  // the next one is the first at or after it
  virtual bool next(std::vector<uint8_t> &nv12, uint64_t &pts90k) = 0;  // false: no more, or error()
  virtual std::string error() const = 0;
};

class Enhance {
public:
  static constexpr size_t kPiece = 500;  // fields: 10 s of PAL, 8.3 s of NTSC
  static constexpr int kTries = 3;       // a piece that ended so often in an error, or with the app crashing, is given up
  struct Files {  // the enhanced video's; empty the first time. The caller's to close; the state is a file of its own.
    int notes_fd, mp4_fd, index_fd;
    std::string state_path;
    bool crashed = true;  // how the app ended last: by a fault of its own, not killed by the system or the user
  };
  struct Step {
    enum What { kMore, kDone, kStopped, kFailed } what = kFailed;  // kMore: call again
    int done = 0, pieces = 0;  // pieces: as far as is known
    double seconds = 0;        // kDone: the video's length
    std::string why;           // kFailed: "full", or an error; kMore: the error that the piece is tried again after
  };
  using MakeEncoder = std::function<std::unique_ptr<VideoEncoder>()>;
  // bits: a second's. (At 6 Mbit a well received, sharp picture came out 1.6 dB worse than its recording at 8, at 8 1.2 dB, at
  // 12 0.7 dB; but then a noisy one is nearly twice its recording's size. A vivo V2413's encoder, 3 takes.)
  Enhance(std::unique_ptr<FieldSource>, MakeEncoder, Files, VideoShape, int fps, int bits, int threads);
  ~Enhance();
  Step piece();  // makes the next one; blocks. kDone: the file is whole
  void stop();   // from any thread: the piece in hand, or the next one, comes back within a field, with kStopped
                 // (piece() says so too when it came to nothing because the app was frozen: open it anew)
private:
  struct Work;
  std::unique_ptr<Work> _w;
};

}  // namespace kp
