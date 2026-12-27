// kepyur on top of fpvDROID's analog decoder (third_party/fpvDROID, as it is): what that has not, around its two halves.
// A trial (docs/DEVELOPMENT.md, "fpvDROID's decoder with ours on top").
//   ahead of demod()   10 MS/s brought up to the 20 it takes, the band cut where it is empty (dsp/seam.h)
//   between the two    with Weak signal boost: the ridge demodulator under where its carrier follower has a picture
//                      (dsp/ridge.h), clicks taken out (dsp/clicks.h)
//   beside them        ... a lock that a fade left in the wrong place (dsp/stuck_lock.h): its front end is made anew
// Two decoders in one program: fpvDROID's is namespace kp, and so is ours, which is built here as namespace kepyur.
#pragma once
#include <atomic>
#include <complex>
#include <cstdint>
#include <deque>
#include <memory>
#include <vector>

#include "video.h"  // fpvDROID's

namespace kepyur {

class Layered {
public:
  // What demod() hands to decode(): the module's block, and where in it what was lost on the way is missing (the ridge
  // and the clicks' repair hold the stream back, so not at its start).
  struct Block {
    kp::Demodulated d;
    size_t cut_at = 0;
    kp::StreamCut cut;
    std::shared_ptr<kp::FrontEnd> fe;  // whose block it is
  };

  static bool takes(double fs) { return fs == 40e6 || fs == 20e6 || fs == 10e6; }
  // boost: Weak signal boost. clock_hz: kp::DecoderOpts::clock_hz. p.follow_carrier is the boost's to say.
  Layered(double fs, double shift_hz, kp::FrameSink sink, bool boost, const kp::PictureOpts &p, double clock_hz = 0);
  ~Layered();

  // On two threads or one, as kp::FrontEnd's. cut: what is missing ahead of x.
  // shortcut: a bank with holes in it (Demodulated::holes) is not taken; when the radio is wired to this, delay them too
  void demod(const std::complex<float> *x, size_t n, Block &out, const kp::StreamCut &cut = {});
  void decode(const Block &b);
  void set_picture(const kp::PictureOpts &p) { _picture.store(p, std::memory_order_relaxed); }  // any thread

  // decode()'s thread. (frames, losses: over all the front ends there were)
  kp::DecoderStats stats() const;
  bool ridge() const;                                        // its output is going out
  int restarts() const { return _restarts.load(std::memory_order_relaxed); }  // front ends made anew

private:
  struct BringUp;    // 10 -> 20 MS/s
  struct WeakPath;   // the stream as the ridge reads it, how strong its carrier is, the hand-over
  struct Parts;      // the clicks, the stuck lock
  std::shared_ptr<kp::FrontEnd> make();
  kp::PictureOpts picture(bool follow) const;

  const double _fs, _shift, _clock;  // _fs: as the module is given it
  const bool _boost;
  kp::FrameSink _sink;
  std::atomic<kp::PictureOpts> _picture;
  // demod()'s side
  std::unique_ptr<BringUp> _up;
  std::unique_ptr<WeakPath> _weak;
  std::unique_ptr<Parts> _parts;
  std::shared_ptr<kp::FrontEnd> _fe;
  std::deque<std::pair<size_t, kp::StreamCut>> _cuts;  // on their way out, from the start of the next output
  std::deque<uint8_t> _marks;                          // Demodulated::noisy, likewise
  // decode()'s side
  std::shared_ptr<kp::FrontEnd> _now;
  uint64_t _frames = 0, _losses = 0;  // of the front ends before
  kp::Demodulated _part;
  // from decode() to demod()
  std::atomic<float> _period{0}, _width{0}, _centre{0};  // the line, samples (0: no lock); the channel filter
  std::atomic<bool> _young{true}, _stuck{false};         // no lock, or one of under 0.2 s; one beside the signal
  std::atomic<int> _restarts{0};
};

}  // namespace kepyur
