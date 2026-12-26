// kepyur radio: one RTL8812BU (wifi-sdr Receiver) + a DSP thread, for analog FPV video. Modes:
//   scan   - sweep the analog FPV bands, list humps that pass a sync check, into one list of pilots.
//   watch  - tune to one frequency and decode its video (frames to the FrameSink), whether or not a scan found
//            anything there
//   test   - stream at a given rate and only count banks (USB/controller soak, no DSP)
// The Receiver's sink only copies banks into a queue (wifi-sdr rule); everything else runs on the DSP thread and
// the threads after it. radio.cpp: the adapter, the queue, the DSP thread's loop, status. watch_analog.cpp: the watch
// pipeline and the scan step.
#pragma once
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <ostream>
#include <string>
#include <thread>
#include <vector>

#include "combine.h"
#include "blind_spot_repair.h"
#include "live_snr.h"
#include "analog_gain.h"
#include "picture_grade.h"
#include "stabilize.h"
#include "rules.h"
#include "spectrum.h"
#include "video.h"


namespace wsdr {
class Receiver;
}

namespace kp {

enum class Diversity { One, Combine, Best };

class Radio {
public:
  using Clock = std::chrono::steady_clock;
  // Frames: 720 x 484 / 576 with their standard.
  // raw: each frame as the decoder gave it, ahead of Stabilize: what a recording takes (its notes are of that picture)
  explicit Radio(FrameSink frames, FrameSink raw = {});
  ~Radio();
  Radio(const Radio &) = delete;
  Radio &operator=(const Radio &) = delete;

  // fd >= 0: the adapter behind this usbfs fd (Android); fd < 0: the first 8812BU on the bus (desktop).
  // Blocking (~5 s chip bring-up). Throws std::exception with a user-presentable message.
  void open(int fd);
  void close();
  bool is_open() const;
  bool superspeed() const;

  // Scan the analog bands, then watch (rules.h next_watch): the pilot at prefer_hz if listed (prefer_hz 0: what is
  // being watched), else the best seen in this scan, else prefer_hz anyway, else idle. The list keeps what earlier
  // scans found, except that pilot when a whole scan no longer sees it (rules.h drop_gone): then it is dropped and
  // not watched.
  void scan(double prefer_hz = 0);
  // The looping scan (the Android apps): pass after pass over the bands, nothing watched, each pass's spectrum into
  // the band picture (spectrum_json). A pass is the low band when low_band, else the common bands; only that band's
  // pilots are listed (rules.h drop_other_band), and after each pass those it did not see are dropped (drop_unseen).
  // Called for the other band while one runs: it starts there at once; for the same band: nothing changes. scan(),
  // watch() and stop_scan() end it.
  void survey(bool low_band);
  // Tune to hz and decode it. Needs no scan and nothing has to be there.
  void watch(double hz);
  void stream_test(int rate_sel, double seconds);
  void idle();
  // End a scan now: watch what it has found so far (as when it finishes), else idle. A looping scan: idle, the list
  // and the band picture kept. No-op outside a scan.
  void stop_scan();
  // The rate watch uses (the analog rate setting): 2 = 20 MS/s, the default; 1 = 40 MS/s, the chip tuned beside the
  // carrier (rules.h analog_centre; 20 all the same on USB 2); 3 = 10 MS/s, the chip's 10 MHz channel; kRateAuto =
  // Auto (rules.h AutoRate: 40, down while the link drops data). Takes effect on the next watch(). A change starts
  // Auto at 40 again.
  void set_watch_rate(int rate_sel);
  // Web multi-window: while on, every stream is 10 MS/s (rate_sel 3): open, idle, every watch whatever set_watch_rate
  // says, and the scan, which steps through narrow_scan_plan of the standard channels (of the
  // band scanned) instead of 40 MHz spans. From the next open, watch or scan pass; an idle stream retunes at once. Off (the
  // default): as before.
  void set_narrow(bool on);
  // Gain from the next tune on. >= kGainAuto (the default): one of three rungs, 30 dB for a weak signal, 15 or 0 for
  // one that would reach the receiver's ceiling (analog_gain.h AnalogGain, fpvDROID's; a scan and the stream test at
  // kGainScan); the chip's AGC steps upset the picture. 0 .. 49: fixed, dB. < 0: the chip's AGC (debug).
  static constexpr double kGainAuto = 999, kGainScan = 15;
  void set_gain(double db);
  // Low latency: the picture goes to the FrameSink in strips as it is decoded (Frame::y0, y1: 32 field lines at a
  // time, PictureOpts::strips), from the next field on.
  // For a sink that puts a strip on the screen at once: through a queue that shows every picture in turn it only costs.
  void set_strips(bool on) { _strips = on; }
  // Each field comes with what the decoder knows of its parts (Frame::notes), from the next field on.
  void set_notes(bool on) { _notes = on; }
  // Nobody sees the picture: the watch goes on, with its stream, but nothing is decoded. The status says that nothing is
  // locked. Off again: a new decoder, a picture within half a second.
  void set_rest(bool on) { _rest = on; }
  // Stabilize: a shaking picture (a camera fixed to a wing or a ground vehicle) steadied from the picture alone
  // (dsp/stabilize.h), from the next field on. It needs whole fields: no strips while it is on, so the latency's
  // `field` stage is a whole field's again, and `decode` grows by the stabilizer's time.
  void set_stabilize(bool on) { _stabilize = on; }
  // Weak signal boost. At 20 and 40 MS/s fpvDROID's three: the carrier followed ahead of the discriminator while
  // the channel filter is in (dsp/carrier_track.h), lines torn by interference held from the picture before
  // (dsp/torn_lines.h), and the noise filter (dsp/noise_filter.h); and under where the follower has a picture the
  // ridge demodulator's (dsp/ridge.h: without colour or fine detail, where there was snow; FrontEnd::hand_over). At
  // 10 MS/s the ridge in place of the discriminator while the signal is too weak for one, with the last two. The
  // decoder starts again when this changes.
  void set_ridge(bool on) { _ridge = on; }
  // The picture's brightness, contrast and saturation, -100 to 100 each (PictureOpts), from the next block on.
  void set_look(int brightness, int contrast, int saturation) {
    const auto held = [](int v) { return static_cast<int8_t>(v < -100 ? -100 : v > 100 ? 100 : v); };
    _brightness = held(brightness), _contrast = held(contrast), _saturation = held(saturation);
  }
  // Analog: the adapter's DC filter undone on the watched stream (Blind spot repair: blind_spot_repair.h), on by
  // default. Debug: off to see the picture without it. Takes effect with the next samples.
  void set_blind_spot_repair(bool on) { _repair.set_wanted(on); }
  // The picture grade's lines (picture_grade.h: poor under the first, ok again over the second), by the sync's
  // depth over its noise (DecoderStats::sync_snr).
  // Set on recordings by where the picture turns hard to fly on (docs/DEVELOPMENT.md, "Picture grade").
  // shortcut: first guess from recordings, confirm in the air
  static constexpr float kPoorSyncSnr = 7.f, kOkSyncSnr = 9.f;
  // What a watch does with the adapter's two antennas, from the next watch on (the scan listens on A).
  // One (the default): antenna A. Combine: both added in phase (dsp/combine.h), through fades one antenna does not
  // ride out, for more CPU. Best: one at a time, the cleaner one (dsp/combine.h), for about what one antenna costs; the status then says which is receiving ("ant_active": 0 = A, 1 = B).
  // An adapter with one path runs One and says so in the log.
  void set_diversity(Diversity d);
  // Debug: save the next `seconds` of watched IQ as PREFIX.cs16 + PREFIX.json (kp_replay reads
  // them). With two antennas B goes beside it as PREFIX-b.cs16 (kp_replay's --b).
  void record(double seconds, const std::string &prefix);

  // Status "latency", ms, the mean over the last second's frames: how old the picture is when it is handed to
  // the screen, as a sum of stages:
  //   usb_q    the bank that completed the field waiting for the DSP thread      (measured)
  //   demod    that bank through unpack, combine, its wait for the demod thread and demod (measured)
  //   decode_q its samples waiting for the decode thread                         (measured)
  //   decode   from there to the frame going to the FrameSink                    (measured)
  //   field    the picture's mean age when its field is complete: the field's last line is new, its first
  //            most of a field old (from the standard's line counts, not measured: NTSC 7.9, PAL 9.4); in strips
  //            (set_strips) half a strip: 1.0
  //   display  what the FrameSink's owner reports with note_display (the app: until the frame is posted to
  //            the screen's queue; with front-buffer drawing: until it is drawn in the buffer the display shows);
  //            0 if it does not
  //   screen   from there to the display lighting it, as note_screen has it (the app, front-buffer drawing: half
  //            a refresh, the mean wait for the scan to pass a line; a Quest layer: half a refresh and the
  //            compositor's take to lit, as measured on one headset; estimates); 0, and not in "latency", where it is not known (the phone
  //            compositor's queue)
  // Not in it: the camera and the transmitter, the adapter and USB before a bank arrives (a bank is 0.2 ms).
  void note_display(double ms) { _display_ms = static_cast<float>(ms); }
  void note_screen(double ms) { _screen_ms = static_cast<float>(ms); }
  // For the UI (polled). "watch" (while watching) is what the apps show; "video" and the rest the decoder's and the
  // pipeline's detail. watch.locked means a picture is coming: the decoder is locked and delivered frames in the last
  // second ("video".locked is the decoder's own flag).
  // ("passes": the looping scan's finished passes, while it runs and after its stop.)
  std::string status_json();
  // The band picture lo..hi: {"first_mhz":F,"bin_mhz":0.5,"at_mhz":F,"db":[F|null,...]}, dB over the floor (null: not
  // seen), at_mhz the hardware centre of the scan step being taken (0: not scanning).
  std::string spectrum_json(double lo_hz, double hi_hz);
  std::vector<Pilot> pilots();
  // The picture with this number (status "pilots", "pic"), kSnapWidth x kSnapHeight RGBA (dsp/snapshot.h); empty when
  // no listed pilot has it any more.
  std::vector<uint8_t> snapshot(uint64_t id);

private:
  enum class Mode { Idle, Scan, Watch, Test };
  struct Bank {
    std::vector<uint8_t> data;
    uint64_t seq;
    uint32_t gen;
    double fs, centre_hz, shift_hz;
    double gain_db;       // the gain the chip took it at (wifi-sdr's stamp, BankMeta::gain_db; < 0: not known)
    Clock::time_point t;  // when it arrived
  };
  struct ScanStep {
    double hz;  // what to tune to: the centre of a 40 MHz span (narrow: of the chip's 10 MHz channel)
    std::vector<double> carriers;  // narrow: the standard channels it covers (empty: a 40 MS/s step, or a filler)
  };

  // ---- shared (radio.cpp) ----
  void dsp_loop();
  void on_bank(const uint8_t *b, size_t n, uint64_t seq, uint32_t gen, double fs, double centre, double shift,
               double gain_db);
  void tune(double hz, int rate_sel);
  void handle_scan(Bank &b);
  void plan_pass();  // _plan: one pass's steps, from step 0
  // The step in hand is done capturing: start the retune to the one after it (a looping scan's last step: the next
  // pass's first). True when it was its pass's last.
  bool scan_next();
  // A step's sightings into the list; after a pass's last step (last), what next.
  void scan_found(std::vector<Pilot> found, bool last);
  void handle_test(Bank &b);
  // Debug recording, by the watch in hand: record_begin gives how many of this bank's ns samples to write to
  // _rec (and _rec_b), 0 when none; record_wrote closes the take when it is complete.
  size_t record_begin(const Bank &b, size_t ns, bool two);
  void record_wrote(size_t ns);
  void start_stream();
  bool reopen();  // DSP thread: a fresh bring-up of the adapter, same settings. False if it could not.
  // What the status's "watch" says of the watch in hand (under _m).
  struct WatchNow {
    bool locked;
    float fps;
    int bars;           // 0 while not locked
    double load;        // the busiest stage
    double latency_ms;  // 0: none yet
    bool poor;          // locked, and the picture grade says it is hard to fly on (the apps' edges)
  };
  uint64_t drops() const;  // every queue's, since open()

  FrameSink _frames, _raw;
  std::unique_ptr<wsdr::Receiver> _rx;
  int _fd = -1;                        // what open() was given, for reopen()
  std::mutex _rxm;                     // reopen() against close(): the receiver is not theirs at once
  std::atomic<uint64_t> _reopens{0};
  mutable std::mutex _m;  // mode, pilots, status fields below
  Mode _mode = Mode::Idle;
  uint64_t _mode_epoch = 0;  // bumped on every mode change; the DSP thread restarts its state
  double _watch_hz = 0, _req_hz = 0;
  double _req_centre = 0;  // tune(): the chip's centre where it was put beside the carrier (0: the nearest, as ever)
  int _req_rate = 1;
  double _resume_hz = 0;
  double _gain_db = kGainAuto;
  double _gain_now = -1, _gain_max = 0;  // status: the gain in use (-1: the chip's AGC); the receiver's range
  Diversity _div_req = Diversity::One;  // set_diversity
  int _paths = 1;                       // what the adapter has
  std::atomic<double> _beside{0};       // tune(): the carrier from the frequency the chip was asked for (Hz)
  std::atomic<int> _ants{1};            // antennas the watch listens to (DSP thread writes)
  std::atomic<int> _ant_active{-1};     // Best: the antenna receiving now (DSP thread writes); -1: not a Best watch
  FaultWindow _faults;            // stream restarts in this watch
  uint64_t _dropped_at_watch = 0; // every queue's drops when this watch began
  // recording (DSP thread writes; the request is under _m)
  double _rec_req_s = 0;
  std::string _rec_req_prefix;
  FILE *_rec = nullptr, *_rec_b = nullptr;  // _rec_b: antenna B, beside it as PREFIX-b.cs16
  std::string _rec_prefix;
  uint64_t _rec_left = 0, _rec_samples = 0;
  double _rec_fs = 0, _rec_centre = 0, _rec_shift = 0;
  std::vector<Pilot> _pilots;
  bool _loop = false;                     // survey(): a looping scan
  ScanBand _scan_band = ScanBand::Both;   // what its pass goes over (scan(): both)
  uint64_t _passes = 0;                   // the looping scan's finished passes
  double _at_hz = 0;                      // the hardware centre of the scan step being taken
  BandMap _band{5300e6, 6000e6, 0.5e6};   // every scan step's spectrum
  bool _superspeed = false, _open = false;
  std::string _chip;

  // bank queue
  std::mutex _qm;
  std::condition_variable _qcv;
  std::deque<Bank> _q;
  std::vector<std::vector<uint8_t>> _pool;
  size_t _qcap = 512;  // 100 ms at 40 MS/s
  std::atomic<uint64_t> _banks{0}, _dropped{0};
  std::atomic<uint64_t> _usb_gaps[3] = {};  // times the USB thread went 2-5, 5-8, over 8 ms without a bank

  std::thread _dsp;
  std::atomic<bool> _stop{false};
  std::atomic<bool> _strips{false};   // set_strips
  std::atomic<bool> _notes{false};    // set_notes
  std::atomic<bool> _rest{false};     // set_rest
  std::atomic<bool> _stabilize{false};  // set_stabilize
  std::atomic<bool> _ridge{false};      // set_ridge
  std::atomic<int8_t> _brightness{0}, _contrast{0}, _saturation{0};  // set_look
  PictureOpts picture_opts(bool boost) const;  // the switches as they are set now; boost: Weak signal boost
  std::atomic<bool> _narrow{false};     // set_narrow
  Stabilizer _steady;                 // decode thread
  bool _steady_on = false;            // ... its last field was steadied
  std::atomic<bool> _picture_poor{false};  // the watch's PictureGrade or TornGrade, as its decode thread last set it
  std::atomic<float> _display_ms{0};  // note_display
  std::atomic<float> _screen_ms{0};   // note_screen
  // Whether frames go to the sink: false while nothing is watched, so a frame still on its way through the
  // pipeline is not shown then.
  std::atomic<bool> _live{false};

  // DSP-thread state
  uint64_t _epoch_seen = ~0ull;
  uint32_t _gen_seen = ~0u;  // the stream the watch last had a bank of (~0: none, a reopen sets it so)
  AnalogGain _again;         // an analog watch's gain on Auto (tune() reads its pick too) ...
  LevelReading _level;       // ... the watched stream's size, as its banks give it
  double _again_hz = 0;      // the carrier those are of
  bool _again_held = false;  // held at the top rung: 40 MS/s with the carrier off the stream's centre
  BlindSpotRepair _repair;   // analog: the adapter's DC filter undone, ahead of the combiner (DSP thread)
  // scan
  std::vector<ScanStep> _plan;
  int _scan_rate = 1;  // the pass's rate_sel: 1, or 3 when narrow (plan_pass)
  size_t _step = 0;
  int _settle = 0;
  uint64_t _cap_last_seq = 0;
  uint64_t _watch_seq = 0;  // the last bank the watch in hand took
  double _cap_centre = 0;  // hardware centre of the capture
  int64_t _scan_t0_ms = 0;
  // test
  uint64_t _test_banks = 0, _test_gaps = 0, _test_last_seq = 0, _test_runs = 0;
  uint32_t _test_gen = 0;
  int64_t _test_t0_ms = 0, _test_end_ms = 0;
  double _test_fs = 0;
  std::string _test_result;
  // load
  double _busy_s = 0, _load = 0;
  // under _m: each thread's cpu time over the wall clock, beside its load (busy by the wall clock). Load well over
  // this: the thread waited for a core while it had work.
  double _cpu = 0;
  int64_t _load_t0_ms = 0;
  uint64_t _status_ticks = 0;

  // ---- analog (watch_analog.cpp) ----
  void reset_analog();           // DSP thread, on a mode change
  int begin_watch_analog();      // DSP thread: a new analog watch, before its tune; the rate to tune at
  void watch_analog(Bank &b);
  void tick_analog();            // DSP thread, once a second, under _m
  void log_status_analog();      // under _m
  void status_analog(std::ostream &o);  // under _m: "video" and the pipeline's numbers
  WatchNow now_analog();
  void decode_analog_loop();
  void on_frame(const Frame &f);
  bool watch_fault(double hz);
  void auto_step(double hz);     // DSP thread: Auto stepped down: log it and watch on at its rate
  void place_narrow(double hz);  // DSP thread: a 10 MS/s watch's chip moved where the video lies, at most twice
  void measure_snr(const Bank &b, bool half);  // DSP thread: from the bank as combined, in _half or in _iq
  void watch_gain_analog(const Bank &b);  // DSP thread: Auto gain, from the bank just unpacked
  void scan_analog(Bank &b);
  void scan_analog_done();
  void unpack(const Bank &b, std::vector<cf> &out, std::vector<cf> *out_b = nullptr);

  int _watch_rate = 2;
  AutoRate _auto;  // the rate Auto has come down to, until open() / a set_watch_rate() change
  // A 10 MS/s watch (place_narrow): the chip's centre a placement chose (Hz; 0: none yet, tune() places it by the
  // scan's hump or the carrier); whether the spectrum and the picture's levels have had their say in this watch.
  double _narrow_centre = 0;
  bool _placed_spectrum = false, _placed_lock = false;
  int64_t _place_t_ms = 0;
  float _ant_snr[2] = {};    // each antenna's carrier over noise as the combiner sees it, dB
  // Three threads for a watch, as fpvDROID has them (its analog_watch.h): the DSP thread makes one stream of the
  // antennas, the demod thread takes that through the front end (FrontEnd::demod), the decode thread makes the
  // pictures. One core does not do any two of them on every signal: MEASURED on a Quest 3S at 1.65 GHz, 40 MS/s, a
  // weak signal with Weak signal boost on, combining 310 ms a second of signal and demodulating 832.
  struct MBlock {
    std::shared_ptr<FrontEnd> fe;
    std::vector<cf> iq;            // a bank of the stream, the antennas combined
    // ... or (n > 0) its n samples in 16-bit floats, every I and then every Q (FrontEnd::demod_halves)
    std::vector<uint16_t> half;
    size_t n = 0;
    float usb_q_ms;                // its wait for the DSP thread
    Clock::time_point t_in;        // when the DSP thread took it
    double span = 0, lost = 0;     // s of the stream it holds, and how many are missing ahead of it
  };
  void demod_analog_loop();
  std::thread _demod;
  std::mutex _mqm;
  std::condition_variable _mqcv;
  std::deque<MBlock> _mq;
  std::vector<std::vector<cf>> _mpool;
  std::vector<std::vector<uint16_t>> _hpool;  // (MBlock::half's)
  // the bank in hand where it is combined in 16-bit floats (watch_analog): each antenna's I and Q as the ADC's
  // integers, and the stream
  std::vector<int16_t> _x16[4];
  std::vector<uint16_t> _half;
  std::atomic<uint64_t> _mdropped{0};  // demod queue drops
  double _mload = 0, _mcpu = 0;        // under _m
  struct DBlock {
    std::shared_ptr<FrontEnd> fe;
    std::vector<float> d;
    float usb_q_ms, demod_ms;      // its bank's wait for the DSP thread; from there to the end of its demod
    Clock::time_point t_done;      // when the demod thread queued it
    std::vector<uint8_t> noisy = {};  // the carrier follower's marks of d (FrontEnd::decode; empty: none)
    double span = 0, lost = 0;     // s of the stream it holds, and how many this queue let go of ahead of it
    Hole hole = {};                // FrontEnd::hole() as of d (MBlock::lost, where it comes out)
    unsigned cuts = 0;             // FrontEnd::cuts() as of d
    BlockReadings readings = {};   // FrontEnd::readings() as of d
  };
  // latency (see note_display): the block being decoded (decode thread), sums over this second's frames
  // (decode thread), the last second's means (under _m): usb_q, demod, decode_q, decode, field
  float _lat_blk[3] = {};
  Clock::time_point _lat_t;
  double _lat_sum[5] = {};
  int _lat_n = 0;
  float _lat[5] = {};
  std::thread _decoder;
  std::mutex _dqm;
  std::condition_variable _dqcv;
  std::deque<DBlock> _dq;
  std::vector<std::vector<float>> _dpool;
  std::atomic<uint64_t> _ddropped{0};  // decode queue drops
  double _dload = 0, _dcpu = 0;        // under _m
  // DSP-thread state
  std::shared_ptr<FrontEnd> _fe;
  LiveSnr _live_snr;   // of the watched carrier
  float _snr_db = -1;  // < 0: none yet (under _m)
  double _fe_fs = 0, _fe_shift = 0;
  bool _fe_ridge = false;               // ... and was made with the ridge demodulator
  std::vector<cf> _iq, _iq_b;           // the bank in hand; antenna B's (two antennas)
  std::unique_ptr<Combiner> _combiner;  // two antennas: built with the decoder
  // scan
  std::vector<std::complex<int16_t>> _cap;
  size_t _cap_need = 0;
  uint64_t _pilot_id = 0, _pic_id = 0;  // the last pilot's and picture's number
  std::vector<Hump> _humps;  // this step's candidates (from the first kPsdSpan of the capture)
  // video stats for status
  DecoderStats _vstats;
  std::weak_ptr<FrontEnd> _vstats_fe;  // the decoder _vstats are from (a 10 MS/s move builds a new one)
  uint64_t _frames_at_last = 0;
  int64_t _fps_t0_ms = 0;
  float _fps = 0;

};

int64_t now_ms();
// For the radio's own files:
constexpr double kFs = 40e6;
constexpr double kSettleS = 40 * 8192 / 40e6;  // after a retune: 40 banks at 40 MS/s, 10 at 10
double thread_cpu_s();  // cpu time this thread has had: against the wall clock it tells a slow path from not running
// Raise this thread's priority (the USB stream thread must never miss a chip deadline; the DSP thread must keep
// up). Best effort: logs what the OS allowed.
void boost_thread(const char *what, int nice = -10);

}  // namespace kp
