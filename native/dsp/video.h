// kepyur: analog FPV video decoder (FM composite -> RGBX frames). Shared by the app and the desktop
// tools. Grown from vtx-spike/viewer/vtxview.cpp; the weak-signal work (hold, flywheel, coast, channel filter, level
// following) and the split into modules are fpvDROID's (github.com/Auburn/fpvDROID, GPL-2.0), a fork of kepyur.
//
//   FrontEnd fe(fs_in, shift_hz, on_frame);   // fs_in 40e6 (halfband to 20 MS/s) or 20e6
//   for (each IQ sample) fe.feed(x);
//
// Single-threaded: feed() and every callback run on the caller's thread.
#pragma once
#include <algorithm>
#include <atomic>
#include <deque>
#include <complex>
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

#include "carrier_span.h"
#include "history.h"
#include "field_notes.h"
#include "video_std.h"

namespace kp {

using cf = std::complex<float>;

// When the lines of a picture, or of a part of one, were taken: for telling how old they are on screen. On the
// steady clock, in seconds: when the adapter took the sample that was the decoder's newest as a line was drawn,
// reckoned from the time given with each block (FrontEnd::decode). 0: not known (no time was given, or none of the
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
  // Where the line grid is, for the bench (kp_replay --grid): the start of the line in hand and of the field in
  // hand, in samples of discriminator output since the decoder was made (-1: none), and which field that is.
  double grid = -1, field0 = -1;
  int field = -1;
  bool holding = false;                   // the signal is weak: the grid is held by the fold of the lines ...
  uint64_t holds = 0;                     // ... and how often that has begun
  // How clean the sync is: its depth over its noise, in the sync path (sync_noise.h; 0: not known). And the sync
  // depth of better times (MHz; 0: none yet), which a weak signal does not show (its levels shrink together).
  float sync_snr = 0, depth_ref = 0;
  bool ridge = false;                     // the ridge demodulator's output is going to the decoder (ridge.h) ...
  float ridge_peak = 0;                   // ... and its measure of the signal: the strongest bin over the noise
  float carrier_db = 0;                   // the carrier over the noise in 10 MHz as the hand-over to the ridge has it
  float filter_mhz = 0;                   // the front end's channel filter: how wide (0: out) ...
  float filter_centre = 0;                // ... its middle as the samples now coming went through it (MHz) ...
  float filter_levels = 0, filter_spectrum = 0;  // ... the width each rule last asked for (ChannelFilter::by_levels) ...
  uint64_t filter_changes = 0;            // ... and how often it has come in, gone out or been retuned
  // The picture's rows (torn_lines.h): drawn, those of them that were torn, and shown as they were a frame ago
  // instead (PictureOpts::hold_torn)
  uint64_t rows_drawn = 0, rows_torn = 0, rows_held = 0;
};

struct DecoderOpts {
  bool fields = true;          // true: every field, line-doubled (60/50 Hz, no combing); false: woven frames
  int std_force = 0;           // 0 auto, 1 NTSC, 2 PAL
  bool force_invert = false;   // only try sync at the high-frequency end
  bool colour = true;          // decode colour (falls back to grey when there is no usable burst)
  // Three things the decoder does to keep its picture, each of which the bench and the tests can turn off to see
  // what the others do by themselves (kp_replay --no-levels, --no-flywheel, --no-hold):
  bool follow_levels = true;   // the sync levels follow a signal that jumps up or down, or slides (sync_levels.h)
  bool flywheel = true;        // a field begins where the fields before say, when its vertical sync is not found
  // The line grid is held through a signal too weak for its lines' hsyncs to be found, by the fold of many
  // lines; such a signal's fields are found by what their half lines are, and it is acquired by that fold.
  bool hold = true;
  // ... and through a dropout, with nothing of the hsync left even in that fold, the lines and the fields run on
  // as they were, and nothing found in the noise moves either: for as long as the lock had lasted, coast_s
  // seconds at most, before it is given up and looked for again. A signal back inside that time has its picture
  // back at once, in its place; one that is not leaves snow on the screen for that long, as an analogue receiver
  // does. Off: the lock is given up after half a second without the pulse. (It is part of the hold.)
  bool coast = true;
  double coast_s = 5.0;
  // A channel filter ahead of the discriminator while the sync is noisy (channel_filter.h): less of the noise
  // reaches it, and a weak signal's picture has fewer sparkles and less snow. (It goes by the hold's measure of
  // the sync's noise: without the hold there is no filter either.)
  bool channel_filter = true;
  // The filter takes more of a colour at some brightnesses than at others, and that is given back when the line is
  // drawn (filter_colour.h). Off: the colour as the filter leaves it.
  bool filter_colour = true;
  // For the bench (kp_replay --filter-in): the channel filter in whatever the sync's noise, to see what it does to
  // a clean picture.
  bool channel_filter_in = false;
  // The ridge demodulator in place of the discriminator while the signal is weak (ridge.h): the room where there was
  // snow, as a soft picture without colour. With it the stream reaches the decoder 0.17 ms later, always. (It looks
  // only while the channel filter is in.)
  bool ridge = false;
  // Weak signal recovery (carrier_track.h, fpvDROID's): while the channel filter is in, the carrier is followed by
  // what the lines before say of it, ahead of the discriminator, through a filter the narrower the weaker the signal.
  // Keeps the colour. With it the stream reaches the decoder 23 samples later, always. With the ridge as well, the
  // ridge is in by the follower's reading of the carrier, under where the follower has a picture and over where
  // there is no signal at all (FrontEnd::hand_over, demod.cpp).
  bool follow_carrier = false;
  // Clicks taken out of the discriminator's output (clicks.h): a weak signal's black dots in bright parts of the
  // picture, and white ones in dark. With it the stream reaches the decoder a line later, always.
  bool clicks = false;
  // On an arm64 core with ARMv8.2's 16-bit float arithmetic (half.h: a Quest, most phones since 2018), fpvDROID's
  // filters in 16-bit floats, eight to a register where 32-bit ones are four: the channel filter and the carrier
  // follower's, at 40 MS/s the mixer, the halfband and the discriminator (not with the ridge without the follower),
  // and the comb filter's passes over a line with the noise filter's (line_separator.h). Off (kp_replay --no-half):
  // 32-bit throughout, to compare. Every other machine is 32-bit anyway.
  bool half_floats = true;
};

// The picture's brightness, contrast and saturation as the drawers take them (PictureOpts::look), where a line becomes
// pixels: Y' = gain Y + offset, U' = colour U, V' = colour V, in black-to-white units, and then the cut to 0..255.
struct Look {
  float gain = 1, offset = 0, colour = 1;
};

// The picture switches: one value, given to a FrontEnd when it is made and changed with set_picture(). A new set
// takes effect within a line of video, without rebuilding the decoder (but the comb filter: as the FrontEnd was
// made), and none of the switches holds the picture back (no added delay). All off by default but the comb filter. Smooth lines is from Play RX (github.com/scerstt/PlayRX,
// GPL-2.0), where it was tuned on RTL8812BU adapters.
// Four bytes, so that a set is stored and read whole (std::atomic<PictureOpts>).
struct PictureOpts {
  // Comb filter: how colour is kept out of the picture's brightness.
  //  on:  the whole-line separator (line_separator.h): one 3-line comb for brightness and colour. The fine
  //       detail is kept, with no rainbow fringes on it or on OSD text. Each line is drawn one line late
  //       (NTSC: combed with the lines next to it) or two (PAL: with the lines two away).
  //  off: a 3 MHz low-pass and a notch at the subcarrier (picture_filters.h, line_draw.h): softer, with
  //       fringes, for less of the decoder's time (on a Pixel 8 Pro an eighth less on a clean signal, a
  //       fifth less on a weak one).
  bool comb : 1 = true;  // on in the app (no setting); off only in tests
  // Smooth lines (DecoderOpts::fields). A field is every other line of the picture; shown with each line twice
  // it has stair-stepped edges, and the two fields sit half a line apart, so the picture shimmers up and down.
  // On: each field's lines go in their own place and the lines between are interpolated along edges (edge-based
  // line averaging), as each field ends.
  bool smooth_lines : 1 = false;
  // Low latency (DecoderOpts::fields): each field goes out in strips, frames with about kStripRows of its lines new
  // (Frame::y0, y1), each as soon as those are drawn, instead of as one frame once the field has ended: the top of
  // the picture reaches the screen a field earlier. With smooth lines the line below the newest one waits for the
  // next strip. Takes effect at the next field. Only for a sink that takes a picture in parts (one that wants whole
  // pictures would have to wait for Frame::finished()).
  // From the Play RX fork's line sink (github.com/scerstt/PlayRX).
  bool strips : 1 = false;
  // Hold torn lines (torn_lines.h, fpvDROID's): a line torn by a short burst of interference, with noise in its
  // blanking and across a stretch of its picture, is shown as it was a frame ago, two frames in a row at most, while
  // such lines are rare: a weak signal's noise is shown as it is. A line that is noise from end to end (a dropout) is
  // held the same way, however many there are.
  bool hold_torn : 1 = false;
  // Noise filter (noise_filter.h, fpvDROID's; with the comb filter only): a signal's noise taken out of the level
  // parts of the picture, its colour speckle and its grain, by how noisy the bursts say the colour is
  // (BurstLock::noise). Edges and texture stay. Little is done to a clean signal, and nothing to a picture without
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

// Low latency: how many field lines a strip (PictureOpts::strips) holds: ~2 ms of picture, 8 strips a field NTSC,
// 9 PAL.
constexpr int kStripRows = 32;

// A hole in a block of discriminator output (FrontEnd::hole): the stream goes on after it from sample `at` on, and
// `seconds` of it are missing there (0: no hole).
struct Hole {
  size_t at = 0;
  double seconds = 0;
};

class Decoder;
class ChannelFilter;
class Ridge;
class CarrierTrack;
class Clicks;
class CarrierReading;
class Seam;
class StuckLock;

// IQ (at fs_in) -> [halfband x2 when fs_in < 20e6] -> DC removal -> NCO -> [halfband /2 when fs_in >= 40e6] ->
// [channel filter, while the sync is noisy] -> FM discriminator -> Decoder. The decoder runs at 20 MS/s either way: the
// 10 MS/s stream (the adapter's 10 MHz channel) is brought up first, before the mixer, which at 10 MS/s would fold
// what lies beyond 5 MHz of the carrier onto its other side, and the discriminator would wrap at 5 MHz.
class FrontEnd {
public:
  FrontEnd(double fs_in, double shift_hz, FrameSink sink, const DecoderOpts &o = {}, const PictureOpts &p = {});
  ~FrontEnd();
  double shift() const { return _shift; }  // carrier offset from the stream centre (Hz) brought to 0
  // Any thread. decode() takes the new set at the next line of video.
  void set_picture(const PictureOpts &p) { _picture.store(p, std::memory_order_relaxed); }
  void feed(const cf *x, size_t n);  // demod + decode
  // The two halves, for running them on two threads: demod() -> discriminator output (MHz at fs_demod),
  // decode() -> frames. Each half is single-threaded.
  // t_end: when the adapter took the last sample of d (steady clock, s; 0: not known), for the frames' LineTimes.
  // noisy (null: not wanted): filled with decode()'s marks of out where the carrier follower has them, else emptied.
  void demod(const cf *x, size_t n, std::vector<float> &out, std::vector<uint8_t> *noisy = nullptr);
  // The same of a stream in 16-bit floats (their bits: every I at r, every Q at q; in ADC steps, as
  // Combiner::process makes it of the ADC's integers): only where takes_halves() says so (fpvDROID's IqBlock).
  void demod_halves(const uint16_t *r, const uint16_t *q, size_t n, std::vector<float> &out,
                    std::vector<uint8_t> *noisy = nullptr);
  bool takes_halves() const { return _half_demod != nullptr; }
  // noisy: of every 32 of d (TornLines::kMark), whether they are noise more than signal (null: not known).
  // hole: hole() as of the demod() that made d.
  void decode(const std::vector<float> &d, double t_end = 0, const uint8_t *noisy = nullptr, Hole hole = {});
  // For the notes (PictureOpts::notes): what the last demod() found besides its output. It goes with the block to
  // decode()'s side: read(), ahead of its decode(). Without it the notes say "not known".
  const BlockReadings &readings() const { return _readings; }
  void read(const BlockReadings &r) { _read = &r; }  // (r lives until that decode() is done)
  // A hole in the stream, so many seconds of it missing. Ahead of demod(): missing(), ahead of the demod() of the block
  // after it. The ridge and the clicks' repair hold the stream back, so it comes out in that block's output or a later
  // one's: hole(), which goes with each block to decode(). Between the two halves, where whole outputs of demod() were
  // dropped: lost(), decode()'s side, ahead of the decode() of the one after them.
  void missing(double seconds);
  Hole hole() const { return _hole; }
  void lost(double seconds);
  // At 10 MS/s the front end finds where to cut the band (seam.h), and a move of the cut through the signal makes a lock
  // from before it worthless. cuts(): demod()'s side, how many such moves lie ahead of the end of its last block. That goes
  // with the block to decode()'s side, cut_at(), ahead of its decode(): blocks from before the move may still wait there.
  unsigned cuts() const { return _cuts; }
  void cut_at(unsigned cuts);
  DecoderStats stats() const;
  double fs_demod() const { return _fs_out; }
  // Where the video's energy lies, MHz from the carrier, as the stream's spectrum shows it (ChannelFilter::span;
  // not found without the channel filter). Any thread.
  CarrierSpan::Span span() const;

private:
  double _fs_in, _fs_out, _shift = 0;
  double _fs_mix;                  // the mixer's rate: fs_in, or twice it when brought up
  bool _decimate, _interpolate;
  static constexpr int kHb = 23;   // halfband taps
  static constexpr int kTab = 4096;  // mixer table / chunk length
  float _h[kHb];
  std::vector<float> _tr, _ti;     // step^i, i < kTab
  cf _stepN{1, 0}, _rot{1, 0}, _dc{}, _prev{1, 0};
  std::vector<float> _wr, _wi;     // mixed samples with kHb-1 of history in front (and one to spare)
  std::vector<float> _er, _ei;     // the halfband's input at the even places of its windows; _cr, _ci: the odd
  std::vector<float> _cr, _ci;
  std::vector<float> _yr, _yi;     // decimated, with room in front for the channel filter's history
  int _phase = 0;                  // start of the next halfband window in the next chunk (0 or 1)
  std::vector<float> _uxr, _uxi;   // bringing up: the input (I, Q) with kHb / 2 of history in front ...
  std::vector<float> _umr, _umi;   // ... the samples between, and the output
  std::vector<cf> _up;
  void bring_up(const cf *x, size_t n);
  Seam *_seam = nullptr;           // where the 10 MS/s band is cut (seam.h); null: not brought up
  unsigned _cuts = 0, _cuts_seen = 0;  // demod()'s side: cuts(); decode()'s: the last cut_at()
  std::deque<Hole> _holes;         // demod()'s side: the holes on their way out, from the start of its next output ...
  Hole _hole;                      // ... and hole()
  std::vector<float> _dbuf;
  std::atomic<PictureOpts> _picture;  // set_picture(): read by the decoder at each line
  // The carrier's offset from the stream centre (Hz), to bring to 0: the constructor's, for the front end's life (the
  // channel filter knows by it where the adapter's DC lies).
  void set_shift(double shift_hz);
  void tune(double hz);
  Decoder *_dec;
  Ridge *_ridge = nullptr;         // the ridge demodulator (ridge.h); null: none (DecoderOpts::ridge)
  std::unique_ptr<Clicks> _clicks;  // clicks taken out (clicks.h); null: not (DecoderOpts::clicks)
  void hand_over(const float *r, const float *q, float *d, int n, float centre, bool look);
  // The carrier followed, behind the channel filter (DecoderOpts::follow_carrier; null: not); that filter's output
  // with the samples before it in front, which the follower reads back over and the discriminator reads as late;
  // the decoder's line period (decode()'s, 0: it has none), and the one the demod() in hand follows by (0: it does not)
  CarrierTrack *_track = nullptr;
  // At 40 MS/s on a core with 16-bit floats (DecoderOpts::half_floats; not with the ridge without the follower): demod()'s mixer,
  // halfband, channel filter and discriminator in them (half_demod.h, fpvDROID's). Null: in 32-bit floats.
  class HalfDemod;
  HalfDemod *_half_demod = nullptr;
  void demod_any(const cf *x, const uint16_t *hr, const uint16_t *hq, size_t n, std::vector<float> &out,
                 std::vector<uint8_t> *noisy);
  static constexpr int kPast = 64;
  WithHistory<float, kPast> _past_r, _past_q;
  std::atomic<float> _period{0};
  float _follow = 0;
  std::vector<uint8_t> _noisy;  // feed()'s
  // The notes' readings: demod()'s side (_reading: only while they are on), and decode()'s
  std::unique_ptr<CarrierReading> _reading;
  BlockReadings _readings;
  const BlockReadings *_read = nullptr;
  std::deque<uint8_t> _late_over;
  void read_carrier(const float *yr, const float *yq, const float *xr, const float *xq, int n);
  // The hand-over from the follower to the ridge, with both (demod.cpp): the carrier over the noise in 10 MHz as the
  // follower reads it, a ratio, lately; the ridge is in by it; and the follower's marks on their way to being as
  // late as the ridge and the clicks' repair make the stream
  std::atomic<float> _over{4};
  // the ridge looks; no signal at all; the ridge is in; and the follower rests meanwhile
  bool _armed = false, _none = false, _weak = false, _rest = false;
  std::deque<uint8_t> _late_marks;
  // With the follower or the ridge: a lock beside a signal that is good again (stuck_lock.h), and a front end without
  // them and the channel filter, for its plain discriminator
  std::unique_ptr<StuckLock> _stuck;
  std::unique_ptr<FrontEnd> _plain;
  std::vector<float> _plain_out;
  ChannelFilter *_chan = nullptr;  // the channel filter (channel_filter.h); null: none (DecoderOpts::channel_filter)
};

}  // namespace kp
