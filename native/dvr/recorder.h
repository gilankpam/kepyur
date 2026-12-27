// A recording being made: the picture as the pilot sees it, a frame a field, through a video encoder into an MP4, and the
// decoder's notes beside it for the repair after the flight.
//
// The pilot comes first: push() is on the decode thread and only hands a copy over; when the encoder cannot keep up it is
// the recording that loses a field.
#pragma once
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "mp4.h"
#include "notes_file.h"
#include "video.h"

namespace kp {

struct Encoded {
  std::vector<uint8_t> data;  // Annex B
  uint64_t pts = 0;           // as given to put()
  bool key = false, config = false;  // config: no picture, the SPS and the PPS
};

// The phone's (encoder_ndk.h) or a test's. One thread.
class VideoEncoder {
public:
  virtual ~VideoEncoder() = default;
  virtual bool start(int width, int height, int fps, int bits_a_second) = 0;
  virtual bool put(const uint8_t *nv12, uint64_t pts90k) = 0;  // width x height, BT.601, 16 to 235. false: it is broken
  virtual bool take(Encoded &out, bool wait) = 0;  // false: nothing now; after end(), with wait: nothing more
  virtual void end() = 0;  // no more put()
};

struct RecordOpts {
  int mbit = 8;
  bool wide = false;  // shown 16:9
  uint64_t least_free = 500'000'000;  // bytes: with less room on the disk it ends
};

struct RecordStatus {
  bool on = false;     // it takes fields
  double seconds = 0;  // since its first field, 0 while the encoder starts; once stopped: the video's length, or -1:
                       // there is one, but it could not be made whole (no room): finish_mp4() later
  int fields = 0, dropped = 0;
  std::string end;     // why it ended by itself: "format" (PAL to NTSC or back), "full", or an error
};

// A field's time in the video. The decoder's own count of samples is the steady one; the wall clock says how long a gap
// was that the decoder did not count: a new decoder, whose count begins again, and samples that were lost.
class FieldClock {
public:
  uint64_t pts90k(double at_s, double wall_s);  // each later than the one before; the first is 0

private:
  static constexpr int kSeen = 25;  // fields
  static constexpr double kLost = 0.5, kBehind = 0.1;  // s
  bool _begun = false, _any = false;
  double _wall0 = 0, _shift = 0, _at = 0, _behind = 0;
  int _seen = 0;
  uint64_t _last = 0;
};

// width x height, 4 bytes a pixel, both even, to NV12: BT.601, 16 to 235.
void to_nv12(const uint8_t *rgba, int width, int height, uint8_t *nv12);

class Recorder {
public:
  // The files: empty, open for reading too, and the caller's to close, after stop().
  Recorder(std::unique_ptr<VideoEncoder>, int mp4_fd, int index_fd, int notes_fd, RecordOpts = {});
  ~Recorder();  // (stop())
  // Each frame the decoder gives, strips too; those with notes are recorded, once they are finished.
  void push(const Frame &);
  RecordStatus status() const;
  RecordStatus stop();  // what waits is written, and the file made whole

private:
  struct Field {
    std::vector<uint8_t> rgba;
    std::vector<RowNote> rows;
    FieldNotes notes;
    Look look;
    uint64_t pts;
  };
  // fields: 0.7 s of NTSC, and 65 MB when it is full. A phone's encoder is done with one in 5 ms, but now and then it is
  // held up: 80 to 90 ms in one run of six, and once in 17 for long enough to lose 29 fields with 8 waiting here
  // (a Dimensity 9400, screen off, no picture on it).
  static constexpr size_t kQueue = 40;
  static constexpr size_t kPool = 4;  // ... of which so many buffers are kept
  void run();    // _writer: converts, encodes, writes
  void watch();  // _watcher: every 2 s what is written goes to the disk, and is there room left?
  bool start();
  bool encode(const Field &, std::vector<uint8_t> &nv12);
  bool write_ready(bool wait);
  void end_with(const std::string &why);

  std::unique_ptr<VideoEncoder> _encoder;
  const int _mp4_fd, _index_fd, _notes_fd;
  const RecordOpts _opts;
  std::unique_ptr<Mp4Writer> _mp4;  // the writer thread's, from the first field on
  NotesWriter _notes;               // the writer thread's
  FieldClock _clock;  // push()'s

  mutable std::mutex _m;
  std::condition_variable _cv;
  std::deque<Field> _queue;
  std::vector<Field> _pool;
  const VideoStd *_std = nullptr;  // of the first field that came, which the encoder is started for ...
  int _width = 0, _height = 0;     // ... and its size
  bool _ready = false;             // the encoder has started: fields are taken
  double _began = 0;               // when the first of them came
  RecordStatus _status;
  bool _stop = false;
  std::thread _writer, _watcher;
};

}  // namespace kp
