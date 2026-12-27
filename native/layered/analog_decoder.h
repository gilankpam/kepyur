// kepyur's analog decoder: fpvDROID's (third_party/fpvDROID, with layered/patches on it), and what that has not, around
// its two halves (docs/DEVELOPMENT.md, "The analog decoder").
//   ahead of demod()   10 MS/s brought up to the 20 it takes, the band cut where it is empty (dsp/seam.h)
//   between the two    with Weak signal boost, which is fpvDROID's (its carrier follower): clicks taken out (dsp/clicks.h)
//   beside them        what the decoder knows of each field, as a recording wants it (dsp/field_notes.h), and with the
//                      boost a lock that a fade left in the wrong place (dsp/stuck_lock.h): its front end is made anew
// fpvDROID's code is namespace kp as ours is, and is built here as namespace fpvdroid (module.cmake). Nothing of it shows
// in this header.
#pragma once
#include <complex>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "video.h"

namespace kp {

// What of the stream is missing ahead of a block.
struct Missing {
  double seconds = 0;
  bool gap = false;  // a hole of no known length: the stream was started again
  // The block this one followed is lost as well: so many seconds of it, `before` being what was missing ahead of it.
  void lose(const Missing &before, double span) {
    seconds += before.seconds + span;
    gap |= before.gap;
  }
};

class AnalogDecoder {
public:
  struct Opts {
    bool boost = false;    // Weak signal boost (what of it is the picture's is PictureOpts': hold_torn, noise_filter)
    double centre_hz = 0;  // where the adapter is tuned (0: not known): the line its clock leaves in one antenna's stream is by that
    bool half_floats = true;  // 16-bit floats on an arm64 core that has them (DecoderOpts::half_floats)
  };
  // What demod() hands to decode(), which may be on another thread. (Give it back to demod() for its storage.)
  struct Block {
    std::vector<float> d;        // the discriminator's output, MHz, kDecoderFs a second
    std::vector<uint8_t> noisy;  // for every 32 of d: noise more than signal (empty: not known)
    // what was missing ahead of a block is missing here in d (with the boost the stream is held back, so not at its start)
    size_t cut_at = 0;
    Missing cut;
    BlockReadings readings;      // for the notes, of d
    double t_end = 0;            // for whoever knows it: when the adapter took the last sample (steady clock, s)
    std::shared_ptr<void> of;    // the front end whose block it is
  };

  static bool takes(double fs) { return fs == 40e6 || fs == 20e6 || fs == 10e6; }
  // shift_hz: the carrier's offset from the stream's middle. The sink runs on decode()'s thread.
  AnalogDecoder(double fs, double shift_hz, FrameSink sink, const Opts &o, const PictureOpts &p = {});
  ~AnalogDecoder();

  // The two halves, each on one thread. x: in ADC steps. ahead: missing ahead of x. combined: the antennas are, and the
  // adapter's own lines (its DC, its clock) taken off each of them already.
  void demod(const cf *x, size_t n, Block &out, const Missing &ahead = {}, bool combined = false);
  // The same of combined samples in 16-bit floats (their bits), every I and every Q: only where takes_halves() says so.
  void demod_halves(const uint16_t *r, const uint16_t *q, size_t n, Block &out, const Missing &ahead = {});
  bool takes_halves() const;  // demod()'s thread
  // ahead: missing ahead of b beside what demod() was told: whole blocks dropped between the two
  void decode(Block &b, const Missing &ahead = {});
  void feed(const cf *x, size_t n);  // both

  void set_picture(const PictureOpts &p);  // any thread; within a line of video (notes, strips: the next field)
  DecoderStats stats() const;  // decode()'s thread. frames, losses: over all the front ends there were
  int restarts() const;        // any thread: front ends made anew
  // Any thread: where the carrier goes, MHz from where it was said to be, the lowest and the highest place it rests at;
  // none: no carrier stands out.
  std::optional<std::pair<double, double>> span() const;

private:
  struct Impl;
  std::unique_ptr<Impl> _i;
};

}  // namespace kp
