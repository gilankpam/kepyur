// kepyur: what an analog video decoder gives and takes: its pictures, its counts, the picture switches. The decoder is
// AnalogDecoder (layered/analog_decoder.h).
#pragma once
#include <algorithm>
#include <atomic>
#include <complex>
#include <cstdint>
#include <functional>

#include "field_notes.h"
#include "video_std.h"

namespace kp {

using cf = std::complex<float>;

// When the lines of a picture, or of a part of one, were taken: for telling how old they are on screen. On the
// steady clock, in seconds: when the adapter took the sample that was the decoder's newest as a line was drawn,
// reckoned from the time given with each block (AnalogDecoder::Block::t_end). 0: not known (no time was given, or none of the
// lines is drawn). first: the first line drawn of those in the part, last: the last.
struct LineTimes {
  double t_first = 0, t_last = 0;
};

// The picture, 4 bytes per pixel (R, G, B, 0xff), with its lines [y0, y1) new since the frame before. Valid only
// during the callback.
// Normally every frame is a finished picture with all of its lines new: [0, height). With low latency
// (PictureOpts::strips) a field goes out as several frames instead, each as soon as its lines are drawn: in order
// down the picture without gaps or overlaps, from line 0 to the bottom. The one that reaches the bottom finishes
// the picture (finished()); until then the lines from y1 down are still the picture before's.
struct Frame {
  const uint8_t *data;  // the whole picture, line 0 first
  int width, height;    // kPictureWidth x PictureWindow::frame_lines(): 720 x 484 (NTSC) / 720 x 576 (PAL)
  const VideoStd *std;  // the analog standard
  int y0 = 0, y1 = height;  // the lines that are new with this frame (unless said: all of them) ...
  LineTimes times{};    // ... and when they were taken
  const FieldNotes *notes = nullptr;  // of the field, all there once finished() (null: PictureOpts::notes is off)
  bool finished() const { return y1 >= height; }
};
using FrameSink = std::function<void(const Frame &)>;


struct DecoderStats {
  bool acquiring = true;
  float sign = 1, tip = 0, blank = 0;     // levels in MHz of discriminator output
  uint64_t lines = 0, lines_locked = 0;   // since the last acquisition
  uint64_t fields = 0, frames = 0;        // since construction
  uint64_t acquisitions = 0, losses = 0;  // successful acquisitions, lock losses
  // (lock_recent below counts lines that found their own hsync: while the grid is held, see holding, few do)
  uint64_t rephases = 0;                  // line grid moved onto a jumped signal without re-acquiring
  uint64_t level_jumps = 0;               // sync levels moved onto a signal that jumped up or down, likewise
  uint64_t fields_coasted = 0;            // fields begun by the flywheel, their vertical sync not found ...
  uint64_t starts_put_right = 0;          // ... and field starts found a line or two off, begun where it said
  double line_us = 0;                     // tracked line period
  float lock_recent = 0;                  // locked fraction over the last ~2 fields
  bool colour = false;                    // colour is being decoded (burst present and steady)
  float burst_err = 0;                    // mean burst phase error (rad)
  const char *std_name = "?";
  bool holding = false;                   // the signal is weak: the grid is held by the fold of the lines ...
  uint64_t holds = 0;                     // ... and how often that has begun
  // How clean the sync is: its depth over its noise, in the sync path (0: not known).
  float sync_snr = 0;
  float filter_mhz = 0;                   // the front end's channel filter: how wide (0: out) ...
  float filter_centre = 0;                // ... its middle as the samples now coming went through it (MHz) ...
  uint64_t filter_changes = 0;            // ... and how often it has come in, gone out or been retuned
  // The picture's rows: drawn, those of them that were torn, and shown as they were a frame ago
  // instead (PictureOpts::hold_torn)
  uint64_t rows_drawn = 0, rows_torn = 0, rows_held = 0;
};

// The picture's brightness, contrast and saturation as the drawers take them (PictureOpts::look), where a line becomes
// pixels: Y' = gain Y + offset, U' = colour U, V' = colour V, in black-to-white units, and then the cut to 0..255.
struct Look {
  float gain = 1, offset = 0, colour = 1;
};

// The picture switches: one value, given to a decoder when it is made and changed with set_picture(). A new set takes
// effect within a line of video, without rebuilding the decoder, and none of the switches holds the picture back.
// Four bytes, so that a set is stored and read whole (std::atomic<PictureOpts>).
struct PictureOpts {
  // Low latency: each field goes out in strips of ~2 ms (Frame::y0, y1), each as soon as its lines are drawn, instead of as
  // one frame once the field has ended: the top of the picture reaches the screen a field earlier. Takes effect at the next
  // field. Only for a sink that takes a picture in parts (one that wants whole pictures would have to wait for
  // Frame::finished()). From the Play RX fork's line sink (github.com/scerstt/PlayRX).
  bool strips : 1 = false;
  // Hold torn lines (fpvDROID's): a line torn by a short burst of interference, with noise in its
  // blanking and across a stretch of its picture, is shown as it was a frame ago, two frames in a row at most, while
  // such lines are rare: a weak signal's noise is shown as it is. A line that is noise from end to end (a dropout) is
  // held the same way, however many there are.
  bool hold_torn : 1 = false;
  // Noise filter (fpvDROID's): a signal's noise taken out of the level
  // parts of the picture, its colour speckle and its grain, by how noisy the bursts say the colour is. Edges and texture stay. Little is done to a clean signal, and nothing to a picture without
  // colour (the bursts tell the noise).
  bool noise_filter : 1 = false;
  // Each field comes with what the decoder knows of its parts (Frame::notes, field_notes.h). The picture is the same.
  // Takes effect at the next field.
  bool notes : 1 = false;
  // Brightness, contrast, saturation: -100 to 100 each (what is outside counts as the nearer end), 0: the picture as it
  // was sent. Brightness moves it up or down, by half of black to white at the ends. Contrast is the picture times 0
  // to 2, about black, which stays where it is; the colour with it, so that it looks no more or less coloured.
  // Saturation is the colour times 0 (none) to 2. They act on what is drawn alone, ahead of the cut to white: less
  // contrast shows what was brighter than that. Nothing the decoder measures goes by them.
  int8_t brightness = 0, contrast = 0, saturation = 0;
  constexpr Look look() const {
    const auto share = [](int v) { return static_cast<float>(std::clamp(v, -100, 100)) / 100; };
    const float gain = 1 + share(contrast);
    return {gain, share(brightness) / 2, gain * (1 + share(saturation))};
  }
};
static_assert(sizeof(PictureOpts) == 4 && std::atomic<PictureOpts>::is_always_lock_free);

}  // namespace kp
