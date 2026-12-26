// The radio's rules, kept apart from the hardware so they can be tested: how a scan's sightings merge into the
// list of pilots and what is watched next, when stream restarts count as an unstable USB link, signal bars from
// the SNR. (An analog watch's gain: analog_gain.h.)
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace kp {

// A video signal a scan found.
struct Pilot {
  uint64_t id = 0;       // its own number for as long as it is listed: hz moves from pass to pass (2.5 MHz in pal-40)
  double hz = 0;         // carrier, as measured
  std::string name;      // nearest standard channel ("R4"), "" if none
  std::string std_name;  // NTSC / PAL
  float snr_db = 0;      // the hump over the noise floor
  double width_hz = 0;   // the hump's width: where the video's energy lies (a 10 MS/s watch places the chip by it)
  int64_t seen_ms = 0;   // steady-clock ms of the last scan that saw it
  uint64_t pic_id = 0;   // its last picture's number, a new one for each (0: none yet) ...
  std::shared_ptr<const std::vector<uint8_t>> pic;  // ... and the picture (dsp/snapshot.h)
  int bars() const;      // 1..4
};

// Merge sightings into `list`. The same pilot (within 4 MHz) is replaced by the newer sighting unless that has over
// 3 dB less SNR, then only seen_ms is updated; its picture is the newest one either way, its id the first one. Sorted best first: most bars, then SNR.
void merge_pilots(std::vector<Pilot> &list, const std::vector<Pilot> &found);

// What to watch after a scan that began at scan_t0_ms; 0 = go idle. In order: the listed pilot within 4 MHz of
// resume_hz (what was watched before the scan, or asked for); the best pilot seen in this scan; resume_hz itself if
// > 0 (nothing there now, but it was asked for or being watched).
double next_watch(const std::vector<Pilot> &list, double resume_hz, int64_t scan_t0_ms);

// After a whole scan: the channel watched before it (resume_hz) is off the air when nothing within 4 MHz was seen
// since scan_t0_ms. Then its row is dropped from `list` and true says not to resume it (next_watch with resume_hz 0:
// the best of this scan, else idle).
bool drop_gone(std::vector<Pilot> &list, double resume_hz, int64_t scan_t0_ms);

// What a pass goes over: the common bands (A, B, E, F, R: 5645..5945 MHz), the low band (L: 5362..5621), or both.
enum class ScanBand { Main, Low, Both };
// The centres of one pass, in scan order, Hz, 40 MS/s and 20 MHz apart: main 5652..5932 MHz, low 5370..5630, both the
// main ones first.
std::vector<double> scan_centres(ScanBand band);
// A band's outer steps hear past its end: what they find of the other band (the border 5635 MHz) is dropped from `list`.
void drop_other_band(std::vector<Pilot> &list, ScanBand band);

// One step of the 10 MS/s scan (Radio::set_narrow): the chip's centre and the carriers it covers (none: a filler).
struct NarrowStep {
  double centre_hz;
  std::vector<double> carriers_hz;
};
// The 10 MS/s scan's steps for these carriers: one per narrow_centre(c, c), carriers sharing a centre sharing a step,
// ascending, with fillers every 10 MHz where two steps are further apart (so the band picture has no gap BandMap cannot
// bridge). Order does not matter; carriers within 1 kHz count once.
// shortcut: only VTXs within 2.5 MHz of a standard channel are found at 10 MS/s; upgrade if off-grid VTXs matter
std::vector<NarrowStep> narrow_scan_plan(const std::vector<double> &carriers_hz);

// After a whole pass: the pilots it did not see (seen_ms before pass_t0_ms) are dropped from `list`.
void drop_unseen(std::vector<Pilot> &list, int64_t pass_t0_ms);

// The chip's centre for an analog watch of a carrier at hz, streaming at fs (fpvDROID's off-centre tuning,
// Radio::offset_centre). The chip tunes on a 5 MHz grid and takes out what lies at its centre (its DC: dc_restore.h),
// which is in the video's swing with the centre nearest the carrier. At 40 MS/s: the centre whose distance from the
// carrier is nearest kBeside40, either side (4.5 to 7.5 MHz then), which keeps the swing of any transmitter clear of
// the DC and inside the stream's flat band. At 20 MS/s: the nearest one. The stream ends 10 MHz from its centre and no
// place beside it serves every transmitter: one that clears a sync 1.2 MHz deep has the DC on the tip of one 2 MHz
// deep (recorded: channel_filter.cpp tip_reach).
inline constexpr double kBeside40 = 6e6;
double analog_centre(double hz, double fs);

// A full queue of blocks on their way to the decoder (Radio::MBlock, DBlock) lets go of its oldest, which is returned:
// the one behind it says how much is missing ahead of it, unless it is for another decoder (fe).
template <typename Block> Block drop_oldest(std::deque<Block> &q) {
  Block gone = std::move(q.front());
  q.pop_front();
  if (!q.empty() && q.front().fe == gone.fe) q.front().lost += gone.span + gone.lost;
  return gone;
}

// Stream restarts during a watch: unstable at 3 or more within the last 5 s.
class FaultWindow {
 public:
  void add(int64_t now_ms);
  bool unstable(int64_t now_ms) const;
  void clear() { t_.clear(); }

 private:
  std::deque<int64_t> t_;
};

// The analog rate setting's Auto, as a watch rate (Radio::set_watch_rate, the watchrate command). 1 / 2 / 3 are fixed
// 40 / 20 / 10 MS/s.
inline constexpr int kRateAuto = -1;

// Auto (docs/superpowers/specs/2026-12-21-analog-rate-design.md): the watch starts at 40 MS/s and steps down one level
// (40 -> 20 -> 10) when the link cannot carry it, to lower the USB load; it never steps back up until reset() (the
// adapter opened again, or the setting changed). A step when, within kWindowMs, the stream restarted 3 times
// (FaultWindow's rule) or over kDropShare of the banks were dropped (the radio's and the decoder's queues and the
// banks wifi-sdr dropped or handed on stale: the picture breaks the same way and a lower rate cures both); or when the
// adapter jammed twice within kJamWindowMs (an internal reopen: no banks come, so neither rule sees it). Drops and
// restarts are not counted for kQuietMs after a tune or a step (a stream's start drops a few); jams always are.
// The thresholds are a first guess, to be tuned on the phone and the Quest.
class AutoRate {
 public:
  static constexpr int kTop = 1, kBottom = 3;
  static constexpr int64_t kQuietMs = 3000, kWindowMs = 5000, kJamWindowMs = 30000;
  static constexpr double kDropShare = 0.01;

  int rate_sel() const { return rate_; }
  void reset();
  void tuned(int64_t now_ms);
  // Cumulative counts, about once a second. True: stepped down.
  bool counts(int64_t now_ms, uint64_t banks, uint64_t dropped);
  bool restart(int64_t now_ms);
  bool jam(int64_t now_ms);
  // The last step's reason, for the log.
  std::string why() const { return why_; }

 private:
  struct Count {
    int64_t t;
    uint64_t banks, dropped;
  };
  bool step(int64_t now_ms, std::string why);
  int rate_ = kTop;
  int64_t quiet_until_ = 0;
  std::deque<Count> counts_;
  FaultWindow restarts_;
  std::deque<int64_t> jams_;
  std::string why_;
};

// The chip's centre for a 10 MS/s watch: its 10 MHz channel is flat to +-4.4 MHz and tunes only on the 5 MHz grid.
// The grid point whose flat part leaves least of [lo_hz, hi_hz] (where the video's energy lies, absolute Hz) outside,
// ties to the one nearest the span's middle. lo == hi (only the carrier known): the nearest grid point. A span wider
// than 8.8 MHz: the grid point nearest its middle.
double narrow_centre(double lo_hz, double hi_hz);

// A 10 MS/s watch's spectrum (CarrierSpan) shows only +-4 MHz of the chip's centre (0.4 fs). A span that reaches within
// 0.5 MHz of one of those edges and not the other runs on past it: taken as kTypicalSwing long from its other end
// (spot-5765's swing 7.8 MHz, ab-still's 4.3), so narrow_centre can move the chip that way. The watched carrier is in
// the swing, so the span always holds it: energy at the edge far from it (a strong video folded in from past the
// channel, 17-20 dB down) does not run the chip off. Absolute Hz.
inline constexpr double kTypicalSwing = 7e6;
std::pair<double, double> seen_span(double lo_hz, double hi_hz, double chip_hz, double carrier_hz);

// The video's swing from the decoder's levels (DecoderStats tip, blank, sign: the right way up, as sync_levels.h keeps
// them), MHz from the carrier: the sync tip to white, 3.5 sync depths NTSC (10/3 PAL), the raw frequency being sign x
// level. Upside down the tip is the high end. The carrier (0) is always in it, as in seen_span.
std::pair<double, double> level_swing(double tip, double blank, double sign, bool pal);

// Levels a placement may go by: locked, and the sync as clean as an ok picture (Radio::kOkSyncSnr). A weak signal's
// levels shrink together and would read the swing narrow.
bool levels_trusted(bool acquiring, float lock_recent, float sync_snr);

// 1..4 bars from the SNR: 15 dB -> 2, 25 -> 3, 35 -> 4.
int snr_bars(float snr_db);

}  // namespace kp
