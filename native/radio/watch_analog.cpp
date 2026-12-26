// The analog half of the radio: its watch (the antennas combined on the DSP thread; demod and the video decoder
// each on a thread of its own)
// and its scan step (a spectrum of 40 MHz, a sync check on every hump; narrow: of 10 MHz, on its channels with one).
#include <algorithm>
#include <cmath>
#include <cstring>
#include <tuple>

#include "dc_restore.h"
#include "half.h"
#include "log.h"
#include "radio.h"
#include "receiver.h"
#include "stream_cu.h"

namespace kp {

namespace {
constexpr double kEdge = 16.5e6;     // usable +- span at 40 MS/s (BW40 DFIR is flat to ~17 MHz)
constexpr double kEdge10 = 4.4e6;    // ... at 10 MS/s (the chip's 10 MHz channel: rules.h narrow_centre)
constexpr double kNearCarrier = 3e6;  // a narrow step: a hump this close to a standard channel makes it a candidate
// s of IQ per scan step with a candidate: the check's 90 ms (check_video) and on to a whole picture in colour, which at
// 10 MS/s comes later (the band's cut moved, seam.h, and the signal acquired again). Measured on recordings of a few
// cameras: a whole picture after 77-100 ms, one in full colour after 94-120 ms, at 10 MS/s up to 178. So there is room
// for the picture but none for its colour: from a camera that locks slower it can be grey or tinted.
constexpr double capture_s(double fs) { return fs < 20e6 ? 0.18 : 0.12; }
constexpr double kPsdSpan = 0.012;   // s of it for the spectrum

#if defined(__aarch64__)
// fpvDROID's (its native/radio/bank_paths.h, e1a1f16): n of a bank's words (a multiple of 8) as both antennas' samples,
// the ADC's integers: A's I and Q into x[0] and x[1], B's into x[2] and x[3]. Eight words at a time: taken apart into
// their four 16-bit parts, an antenna's 12 bits of I or of Q lie in one of those or across two, and go to the top of
// an integer, then down with the sign.
void unpack_both(const uint8_t *p, size_t n, int16_t *const x[4]) {
  for (size_t i = 0; i < n; i += 8) {
    const uint16x8x4_t w = vld4q_u16(reinterpret_cast<const uint16_t *>(p + 8 * i));
    const auto put = [i](int16_t *to, uint16x8_t top) {
      vst1q_s16(to + i, vshrq_n_s16(vreinterpretq_s16_u16(top), 4));
    };
    put(x[0], vshlq_n_u16(w.val[0], 4));                             // [11:0]
    put(x[1], vsliq_n_u16(vshrq_n_u16(w.val[0], 8), w.val[1], 8));   // [23:12]
    put(x[2], vsliq_n_u16(vshrq_n_u16(w.val[1], 4), w.val[2], 12));  // [35:24]
    put(x[3], w.val[2]);                                             // [47:36]
  }
}
#endif
}  // namespace

void Radio::reset_analog() {
  _fe.reset();
  _combiner.reset();
}

// Watch at 20 MS/s: half the samples of 40, and a bank has 390 us to be shipped in instead of 185, which no host
// has missed (at 40 a phone drawing by GPU was late 50 times a minute, 2026-12-03). 40 MS/s is a setting
// (set_watch_rate), or Auto's start (rules.h AutoRate), and not on USB 2: there the chip is tuned beside the carrier
// (rules.h analog_centre), its DC out of the picture. Both on a 40 MHz channel: at 20 MHz width the OFDM
// CCA/AGC froze the LA in 120-sample runs (wifi-sdr RxSettings::wide). At 20 MS/s wifi-sdr gives the stream the
// chip's 20 MHz receive filter, but only at a fixed gain (Auto is one: analog_gain.h AnalogGain); with the chip's own
// gain control (set_gain < 0) it has the 40 MHz one, and what lies 10 to 20 MHz from the centre folds into the
// stream (found by fpvDROID, 2026-12-08: 2 dB on a weak signal; wifi-sdr #39). Until 2026-12-09 every 20 MS/s
// watch had the 40 MHz filter, whatever these comments said.
int Radio::begin_watch_analog() {
  _live_snr.restart();
  std::lock_guard<std::mutex> l(_m);
  // Another carrier than the last one watched: the top rung again, nothing known of its level. The same one: the
  // rung it had; the reading starts over with the new stream.
  if (std::fabs(_watch_hz - _again_hz) > 1e6) _again = AnalogGain(), _again_hz = _watch_hz, _again_held = false;
  _again.forget();
  _level.restart();
  for (auto &v : _lat) v = 0;
  _snr_db = -1;
  _vstats = {}, _fps = 0;  // the last channel's lock until the new decoder's first second: not this one's
  _picture_poor = false;
  _narrow_centre = 0, _placed_spectrum = _placed_lock = false;
  if (_narrow) return 3;
  const int rate = _watch_rate == kRateAuto ? _auto.rate_sel() : _watch_rate;
  return !_superspeed && rate == 1 ? 2 : rate;
}

// out_b: path B beside it (the 8812BU's word carries both antennas: wifi-sdr stream_cu.h).
// The fields are wsdr::la_i / la_q / path_b_i / path_b_q's (12 bits each, from bit 0, 12, 24 and 36 of the
// little-endian word), cut from its 32-bit halves, each antenna in a loop of its own: those the NDK's Clang
// vectorises (2.5 x faster than through the 64-bit word; the same numbers).
void Radio::unpack(const Bank &b, std::vector<cf> &out, std::vector<cf> *out_b) {
  const size_t ns = b.data.size() / 8;
  const uint8_t *p = b.data.data();
  const auto s12 = [](uint32_t x, int lsb) { return static_cast<float>(static_cast<int32_t>(x << (20 - lsb)) >> 20); };
  out.resize(ns);
  float *a = reinterpret_cast<float *>(out.data());  // re, im, re, im ...
  for (size_t i = 0; i < ns; i++) {
    uint32_t lo;
    __builtin_memcpy(&lo, p + 8 * i, 4);
    a[2 * i] = s12(lo, 0);
    a[2 * i + 1] = s12(lo, 12);
  }
  if (!out_b) return;
  out_b->resize(ns);
  float *bb = reinterpret_cast<float *>(out_b->data());
  for (size_t i = 0; i < ns; i++) {
    uint32_t lo, hi;
    __builtin_memcpy(&lo, p + 8 * i, 4);
    __builtin_memcpy(&hi, p + 8 * i + 4, 4);
    const uint32_t x = lo >> 24 | hi << 8;  // bits 24 .. 55
    bb[2 * i] = s12(x, 0);
    bb[2 * i + 1] = s12(x, 12);
  }
}

// A stream restart during a watch. In Auto, three of them within 5 s (rules.h AutoRate) step the watch down a rate
// for the rest of the session; true when it did (the bank in hand is from the old stream). A link that cannot carry
// 40 MS/s restarts every 0.2-0.3 s (Chrome's WebUSB: ~14k transfers/s against the 24.4k needed); a healthy one runs
// minutes without one. A fixed rate stays where it was put.
bool Radio::watch_fault(double hz) {
  {
    const int64_t t = now_ms();
    std::lock_guard<std::mutex> l(_m);
    _faults.add(t);
    if (_watch_rate != kRateAuto || _narrow || !_auto.restart(t)) return false;
  }
  auto_step(hz);
  return true;
}

void Radio::auto_step(double hz) {
  int rate;
  std::string why;
  {
    std::lock_guard<std::mutex> l(_m);
    rate = _auto.rate_sel();
    why = _auto.why();
    _faults.clear();
  }
  KP_LOGW("radio: Auto: %s: %.0f MS/s from now on", why.c_str(), wsdr::Receiver::rate_of(rate) / 1e6);
  _fe.reset();
  _gen_seen = ~0u;
  tune(hz, !_superspeed && rate == 1 ? 2 : rate);
}

// Auto gain (analog_gain.h AnalogGain, fpvDROID's GainControl::watch as kepyur has it): the watched stream's size,
// both antennas when both are in use (they share the gain; the stronger decides), from the banks the chip took at
// the pick alone (its stamp: a bank taken while a change was under way is not read). At 40 MS/s with the carrier
// 4.5 MHz or more off the stream's centre the pick is held at the top rung, where the limiter's harm to the colour is
// small. A change goes to the receiver as the gain alone, which the stream applies while it runs.
void Radio::watch_gain_analog(const Bank &b) {
  {
    std::lock_guard<std::mutex> l(_m);
    if (_gain_db < kGainAuto || _gain_max <= 0) return;  // by hand, the chip's own, or no gain range (the simulator)
  }
  const int64_t t = now_ms();
  const bool held = b.fs >= 40e6 && std::fabs(b.shift_hz) >= 4.5e6;
  bool changed = false;
  float size = 0;
  if (held != _again_held) _again_held = held, _again.forget(), _level.restart();
  if (held) {
    changed = _again.to_top();
  } else if (b.gain_db >= 0 && std::fabs(b.gain_db - _again.db()) < 1) {  // (the stamp is on 0.95 dB steps)
    LevelReading::Looked la, lb;
    LevelReading::look(_iq.data(), _iq.size(), la);
    if (_combiner) LevelReading::look(_iq_b.data(), _iq_b.size(), lb);
    _level.add(la, _combiner ? &lb : nullptr, t);
    // the glance: a collapse of the stream answered without waiting for the reading to end
    if (const std::optional<float> g = _level.glance(t); g && _again.glanced(*g, t)) {
      changed = true, size = *g;
    } else if (const std::optional<LevelReading::Reading> r = _level.reading(t)) {
      changed = _again.read(r->size, r->len, t), size = r->size;
    }
  }
  if (!changed) return;
  _again.forget();
  _level.restart();
  wsdr::RxSettings s = _rx->settings();
  const double was = s.gain_db;
  s.gain_db = _again.db();
  _rx->set(s);
  KP_LOGI("radio: gain %.0f -> %.0f dB: %s (size %.0f counts rms)", was, s.gain_db,
          held ? "held at the top at 40 MS/s off centre" : s.gain_db > was ? "the stream is weak" : "at the ceiling",
          size);
  std::lock_guard<std::mutex> l(_m);
  _gain_now = s.gain_db;
}

void Radio::measure_snr(const Bank &b, bool half) {
  const size_t n = b.data.size() / 8;
  std::optional<float> snr;
#if defined(__aarch64__)
  if (half) {
    const uint16_t *r = _half.data(), *q = r + n;
    snr = _live_snr.block(n, b.fs, now_ms(), [r, q](size_t i) { return cf(half::to32(r[i]), half::to32(q[i])); });
  }
#endif
  if (!half) snr = _live_snr.block(n, b.fs, now_ms(), [&](size_t i) { return _iq[i]; });
  if (!snr) return;
  std::lock_guard<std::mutex> l(_m);
  _snr_db = *snr;
}

// (Weak signal boost: with it, Hold torn lines and the noise filter)
PictureOpts Radio::picture_opts(bool boost) const {
  return {.strips = _strips.load() && !_stabilize.load(), .hold_torn = boost, .noise_filter = boost, .notes = _notes.load(),
          .brightness = _brightness.load(), .contrast = _contrast.load(), .saturation = _saturation.load()};
}

void Radio::watch_analog(Bank &b) {
  const auto t_in = Clock::now();
  double req, req_centre;
  int req_rate;
  {
    std::lock_guard<std::mutex> l(_m);
    req = _req_hz;
    req_centre = _req_centre;
    req_rate = _req_rate;
  }
  // ignore banks from before the retune (or the rate change of a fallback; or the same carrier with the chip not
  // yet beside it)
  if (std::fabs(b.centre_hz + b.shift_hz - req) > 1e3 || b.fs != wsdr::Receiver::rate_of(req_rate)) return;
  if (req_centre > 0 && b.centre_hz != req_centre) return;
  if (_rest) {
    reset_analog();
    _gen_seen = b.gen, _watch_seq = b.seq;  // (what goes by meanwhile is not missing)
    std::lock_guard<std::mutex> l(_m);
    _vstats = {}, _fps = 0;  // (each time: the last decoder says how it is until its last block)
    return;
  }
  const bool ridge = _ridge.load();
  if (!_fe || b.fs != _fe_fs || b.shift_hz != _fe_shift || ridge != _fe_ridge) {
    DecoderOpts opts;
    // Weak signal boost: at 20 and 40 MS/s the carrier followed (dsp/carrier_track.h: the colour stays), and the
    // ridge under where that has a picture (FrontEnd::hand_over); at 10 the ridge alone, which holds more of a
    // picture there (the follower's filters are made for a 20 MS/s stream's signal)
    opts.ridge = ridge;
    opts.follow_carrier = ridge && b.fs >= 20e6;
    opts.clicks = ridge;
    _fe = std::make_shared<FrontEnd>(b.fs, b.shift_hz, [this](const Frame &f) { on_frame(f); }, opts,
                                     picture_opts(ridge));
    _fe_fs = b.fs;
    _fe_shift = b.shift_hz;
    _fe_ridge = ridge;
    _repair.new_stream();
    bool two, asked, best;
    {
      std::lock_guard<std::mutex> l(_m);
      asked = _div_req != Diversity::One;
      two = asked && _paths >= 2;
      best = two && _div_req == Diversity::Best;
    }
    if (asked && !two) KP_LOGW("radio: one antenna (the adapter has one path)");
    _combiner = two ? std::make_unique<Combiner>(Combiner::skew_for(b.fs), best, b.fs, b.shift_hz) : nullptr;
    _ants = two ? 2 : 1;
    _ant_active = best ? 0 : -1;
    if (two) KP_LOGI("radio: two antennas, %s", best ? "the cleaner one at a time" : "combined");
  } else if (b.gen != _gen_seen) {
    // same settings: keep the decoder; it re-phases onto the restarted stream within a few lines
    std::string why;
    if (_rx) why = _rx->status().last_fault;
    KP_LOGW("radio: stream restarted (gen %u, %s), decoder keeps going", b.gen, why.c_str());
    if (watch_fault(req)) return;
  }
  // Banks missing ahead of this one, in one run of the stream: numbers stepped over (the receiver's gaps, stale banks
  // left out, this thread's queue)
  const double span = b.data.size() / 8 / b.fs;
  const double lost = b.gen == _gen_seen && b.seq > _watch_seq ? static_cast<double>(b.seq - _watch_seq - 1) * span : 0;
  _watch_seq = b.seq;
  _gen_seen = b.gen;
  const size_t rec_ns = record_begin(b, b.data.size() / 8, _combiner != nullptr);
  // From the bank's words to the demod thread in 16-bit floats (fpvDROID's: half the bytes, eight samples to a
  // register), where nothing else wants the samples as 32-bit ones: the antennas combined at 40 MS/s with the chip
  // tuned so far beside the carrier that the blind spot repair is off and the gain's pick held (watch_gain_analog),
  // no recording.
  bool half = false;
#if defined(__aarch64__)
  half = _combiner && _fe->takes_halves() && b.fs >= 40e6 && std::fabs(b.shift_hz) >= DcRestore::kNearHz && !rec_ns &&
         _combiner->halves(b.data.size() / 8);
  static_assert(DcRestore::kNearHz >= 4.5e6);  // (held from there: watch_gain_analog)
  if (half) {
    const size_t ns = b.data.size() / 8;
    for (auto &v : _x16) v.resize(ns);
    int16_t *const x[4] = {_x16[0].data(), _x16[1].data(), _x16[2].data(), _x16[3].data()};
    unpack_both(b.data.data(), ns, x);
    _half.resize(2 * ns + 16);  // (and room for a register's read past the end)
    _combiner->process(x, ns, _half.data(), _half.data() + ns);
  }
#endif
  if (!half) unpack(b, _iq, _combiner ? &_iq_b : nullptr);
  watch_gain_analog(b);
  // Debug recording: the watched IQ as int16 (LA value << 4, as wsdr_probe writes .cs16), whole banks, each
  // antenna as it came (B not delayed: kp_replay --b lines it up itself).
  if (const size_t ns = rec_ns) {
    std::vector<int16_t> buf(2 * ns);
    const auto write = [&](const std::vector<cf> &iq, FILE *f) {
      for (size_t i = 0; i < ns; i++) {
        buf[2 * i] = static_cast<int16_t>(static_cast<int>(iq[i].real()) * 16);
        buf[2 * i + 1] = static_cast<int16_t>(static_cast<int>(iq[i].imag()) * 16);
      }
      std::fwrite(buf.data(), 4, ns, f);
    };
    write(_iq, _rec);
    if (_rec_b) write(_iq_b, _rec_b);
    record_wrote(ns);
  }
  {
    double gain;
    {
      std::lock_guard<std::mutex> l(_m);
      gain = _gain_now;
    }
    // the gain this bank was taken at where the chip's stamp says another (a change in flight; within 1 dB it is the
    // one asked, on the chip's 0.95 dB steps: fpvDROID's StampedGain)
    if (b.gain_db >= 0 && std::fabs(b.gain_db - gain) >= 1) gain = std::round(b.gain_db);
    _repair.bank({b.fs, b.shift_hz, gain}, now_ms(), _iq, _combiner ? &_iq_b : nullptr);
  }
  if (_combiner && !half) {
    _combiner->process(_iq.data(), _iq_b.data(), _iq.size());
    if (_ant_active >= 0) _ant_active = _combiner->selected();
  }
  measure_snr(b, half);
  {
    std::lock_guard<std::mutex> l(_mqm);
    if (_mq.size() >= 128) {  // ~26 ms behind: drop the oldest (the decoder is told)
      MBlock gone = drop_oldest(_mq);
      if (gone.n) _hpool.push_back(std::move(gone.half));
      else _mpool.push_back(std::move(gone.iq));
      _mdropped++;
    }
    const float waited = std::chrono::duration<float, std::milli>(t_in - b.t).count();
    if (half) {
      _mq.push_back(MBlock{_fe, {}, std::move(_half), b.data.size() / 8, waited, t_in, span, lost});
      _half.clear();  // (moved from) ... and an earlier bank's room for the next
      if (!_hpool.empty()) _half = std::move(_hpool.back()), _hpool.pop_back();
    } else {
      _mq.push_back(MBlock{_fe, std::move(_iq), {}, 0, waited, t_in, span, lost});
      _iq.clear();
      if (!_mpool.empty()) _iq = std::move(_mpool.back()), _mpool.pop_back();
    }
  }
  _mqcv.notify_one();
  place_narrow(req);
}

void Radio::demod_analog_loop() {
  boost_thread("demod");
  double busy = 0, cpu_t0 = thread_cpu_s();
  int64_t t0 = now_ms();
  while (!_stop) {
    MBlock blk;
    {
      std::unique_lock<std::mutex> l(_mqm);
      _mqcv.wait_for(l, std::chrono::milliseconds(200), [&] { return !_mq.empty() || _stop; });
      if (_mq.empty()) continue;
      blk = std::move(_mq.front());
      _mq.pop_front();
    }
    const auto ta = Clock::now();
    std::vector<float> d;
    std::vector<uint8_t> noisy;  // the carrier follower's marks of d (FrontEnd::demod; empty: none)
    {
      std::lock_guard<std::mutex> l(_dqm);
      if (!_dpool.empty()) {
        d = std::move(_dpool.back());
        _dpool.pop_back();
      }
    }
    if (blk.lost > 0) blk.fe->missing(blk.lost);
    if (blk.n) blk.fe->demod_halves(blk.half.data(), blk.half.data() + blk.n, blk.n, d, &noisy);
    else blk.fe->demod(blk.iq.data(), blk.iq.size(), d, &noisy);
    {
      std::lock_guard<std::mutex> l(_mqm);
      if (blk.n && _hpool.size() < 256) _hpool.push_back(std::move(blk.half));
      else if (!blk.n && _mpool.size() < 256) _mpool.push_back(std::move(blk.iq));
    }
    const auto t_done = Clock::now();
    {
      std::lock_guard<std::mutex> l(_dqm);
      if (_dq.size() >= 128) {  // ~26 ms behind: drop the oldest (the decoder is told)
        _dq.front().lost += _dq.front().hole.seconds;  // (goes with it)
        _dpool.push_back(drop_oldest(_dq).d);
        _ddropped++;
      }
      const unsigned cuts = blk.fe->cuts();
      const Hole hole = blk.fe->hole();
      BlockReadings readings = blk.fe->readings();
      _dq.push_back(DBlock{std::move(blk.fe), std::move(d), blk.usb_q_ms,
                           std::chrono::duration<float, std::milli>(t_done - blk.t_in).count(), t_done,
                           std::move(noisy), blk.span, 0, hole, cuts, std::move(readings)});
    }
    _dqcv.notify_one();
    busy += std::chrono::duration<double>(t_done - ta).count();
    if (const int64_t t = now_ms(); t - t0 >= 1000) {
      const double cpu = thread_cpu_s();
      std::lock_guard<std::mutex> l(_m);
      _mload = busy / ((t - t0) / 1000.0);
      _mcpu = (cpu - cpu_t0) / ((t - t0) / 1000.0);
      cpu_t0 = cpu;
      busy = 0;
      t0 = t;
    }
  }
}

// A 10 MS/s watch: the chip's 10 MHz channel (flat to +-4.4 MHz, on the 5 MHz grid) placed again where the video
// lies, once by the stream's own spectrum (the first placement had only the scan's hump, or only the carrier), then
// once by the decoder's levels after a solid lock (rules.h level_swing, levels_trusted). Each moves the chip only where another grid point holds the span better; the carrier watched stays the
// same, and the decoder is built again for the new shift: one glitch.
void Radio::place_narrow(double hz) {
  const int64_t t = now_ms();
  if (_fe_fs != 10e6 || t - _place_t_ms < 1000) return;
  _place_t_ms = t;
  double lo = 0, hi = 0, centre;
  const char *why = nullptr;
  {
    std::lock_guard<std::mutex> l(_m);
    centre = _req_centre;
    if (!_placed_spectrum) {
      if (const CarrierSpan::Span sp = _fe->span(); sp.found()) {
        _placed_spectrum = true;
        std::tie(lo, hi) = seen_span(hz + sp.lo * 1e6, hz + sp.hi * 1e6, centre, hz);
        why = "the spectrum";
      }
    }
    if (!why && !_placed_lock) {
      const DecoderStats &st = _vstats;
      // (only the current decoder's: the one before a move still publishes while its last blocks drain)
      if (_vstats_fe.lock() == _fe && levels_trusted(st.acquiring, st.lock_recent, st.sync_snr)) {
        _placed_lock = true;
        const auto [a, b] = level_swing(st.tip, st.blank, st.sign, std::strcmp(st.std_name, "PAL") == 0);
        lo = hz + a * 1e6, hi = hz + b * 1e6, why = "the picture's levels";
      }
    }
  }
  if (!why) return;
  const double c = narrow_centre(lo, hi);
  if (c == centre) {
    KP_LOGI("radio: 10 MS/s: the chip stays at %.0f MHz for %.1f..%.1f MHz (%s)", c / 1e6, lo / 1e6, hi / 1e6, why);
    return;
  }
  KP_LOGI("radio: 10 MS/s: the chip to %.0f MHz for %.1f..%.1f MHz (%s)", c / 1e6, lo / 1e6, hi / 1e6, why);
  {
    std::lock_guard<std::mutex> l(_m);
    _narrow_centre = c;
  }
  _fe.reset();
  _gen_seen = ~0u;
  tune(hz, 3);
}

void Radio::decode_analog_loop() {
  boost_thread("decode");
  std::shared_ptr<FrontEnd> cur;
  double busy = 0, cpu_t0 = thread_cpu_s();
  int64_t t0 = now_ms(), graded_ms = 0;
  PictureGrade grade(kPoorSyncSnr, kOkSyncSnr);
  TornGrade torn;
  while (!_stop) {
    DBlock blk;
    {
      std::unique_lock<std::mutex> l(_dqm);
      _dqcv.wait_for(l, std::chrono::milliseconds(200), [&] { return !_dq.empty() || _stop; });
      if (_dq.empty()) continue;
      blk = std::move(_dq.front());
      _dq.pop_front();
    }
    const auto ta = Clock::now();
    if (blk.fe != cur) {
      cur = blk.fe;
      _frames_at_last = 0;
      _fps_t0_ms = now_ms();
      for (auto &s : _lat_sum) s = 0;
      _lat_n = 0;
      grade.reset(), torn.reset(), _picture_poor = false;
      _steady_on = false;  // another stream: the stabilizer starts over
    }
    _lat_blk[0] = blk.usb_q_ms, _lat_blk[1] = blk.demod_ms;
    _lat_blk[2] = std::chrono::duration<float, std::milli>(ta - blk.t_done).count();
    _lat_t = ta;
    cur->set_picture(picture_opts(_ridge.load()));
    if (blk.lost > 0) cur->lost(blk.lost);
    cur->cut_at(blk.cuts);
    cur->read(blk.readings);
    cur->decode(blk.d, 0, blk.noisy.empty() ? nullptr : blk.noisy.data(), blk.hole);
    busy += std::chrono::duration<double>(Clock::now() - ta).count();
    if (const int64_t now = now_ms(); now - graded_ms >= 100) {  // 10 times a second
      graded_ms = now;
      const DecoderStats s = cur->stats();
      if (s.sync_snr > 0) grade.add(s.sync_snr, 1, now);  // (0: not known)
      torn.add(s.rows_torn, s.rows_drawn, s.acquisitions, now);
      _picture_poor = grade.poor() || torn.poor();
    }
    {
      std::lock_guard<std::mutex> l(_dqm);
      if (_dpool.size() < 256) _dpool.push_back(std::move(blk.d));
    }
    const int64_t t = now_ms();
    if (t - _fps_t0_ms >= 1000) {
      const auto s = cur->stats();
      std::lock_guard<std::mutex> l(_m);
      _vstats = s;
      _vstats_fe = cur;
      for (int i = 0; i < 5; i++) _lat[i] = _lat_n ? static_cast<float>(_lat_sum[i] / _lat_n) : 0, _lat_sum[i] = 0;
      _lat_n = 0;
      _fps = static_cast<float>((s.frames - _frames_at_last) * 1000.0 / (t - _fps_t0_ms));
      _frames_at_last = s.frames;
      _fps_t0_ms = t;
    }
    if (t - t0 >= 1000) {
      const double cpu = thread_cpu_s();
      std::lock_guard<std::mutex> l(_m);
      _dload = busy / ((t - t0) / 1000.0);
      _dcpu = (cpu - cpu_t0) / ((t - t0) / 1000.0);
      cpu_t0 = cpu;
      busy = 0;
      t0 = t;
    }
  }
}

// Decode thread, from inside decode(): a frame is complete. The block in hand carried the end of its field.
void Radio::on_frame(const Frame &f) {
  if (_raw && _live) _raw(f);
  // Stabilize: a whole field goes on steadied (strips are off with it, but one on its way may still come: as it is).
  // Ahead of the latency's reading, so its time is in `decode`.
  const uint8_t *steadied = nullptr;
  if (_stabilize && f.y0 == 0 && f.finished()) {
    if (!_steady_on) _steady.reset();
    steadied = _steady.step(f.data, f.width, f.height, _picture_poor, static_cast<float>((f.std->field_lines + 0.5) * f.std->T_us * 1e-6));
  }
  _steady_on = steadied != nullptr;
  for (int i = 0; i < 3; i++) _lat_sum[i] += _lat_blk[i];
  _lat_sum[3] += std::chrono::duration<double, std::milli>(Clock::now() - _lat_t).count();
  // the field went out when the next one's vertical sync began: its lines are from (lines a field - its first line) down
  // to (lines a field - its first line - its lines) line periods old then. A strip went out at its last line: its
  // (y1 - y0) / 2 field lines are from none to that many line periods old
  const bool strip = f.y1 - f.y0 < f.height;
  _lat_sum[4] += (strip ? (f.y1 - f.y0) / 4.0 : f.std->field_lines + 0.5 - f.std->window.first_line - f.std->window.lines / 2.0) * f.std->T_us / 1e3;
  _lat_n++;
  if (!_live) return;
  if (!steadied) return _frames(f);
  Frame g = f;
  g.data = steadied;
  _frames(g);
}

void Radio::scan_analog(Bank &b) {
  const double req = _plan[_step].hz, fs = b.fs, edge = fs >= kFs ? kEdge : kEdge10;
  if (std::fabs(b.centre_hz + b.shift_hz - req) > 1e3 || fs != wsdr::Receiver::rate_of(_scan_rate)) return;
  if (_settle < 0) {
    _settle = static_cast<int>(std::lround(kSettleS * fs / (b.data.size() / 8)));
    _cap.clear();
    _cap_need = static_cast<size_t>(kPsdSpan * fs);  // first just enough for the spectrum
    _humps.clear();
    std::lock_guard<std::mutex> l(_m);
    _at_hz = b.centre_hz;
  }
  if (_settle > 0) {
    _settle--;
    _cap_last_seq = b.seq;
    return;
  }
  if (!_cap.empty() && b.seq != _cap_last_seq + 1) _cap.clear();  // a gap: start the capture over
  _cap_last_seq = b.seq;
  _cap_centre = b.centre_hz;
  const size_t ns = b.data.size() / 8;
  const uint8_t *p = b.data.data();
  for (size_t i = 0; i < ns && _cap.size() < _cap_need; i++) {
    uint64_t w;
    std::memcpy(&w, p + 8 * i, 8);
    _cap.emplace_back(static_cast<int16_t>(wsdr::la_i(w)), static_cast<int16_t>(wsdr::la_q(w)));
  }
  if (_cap.size() < _cap_need) return;
  if (_cap_need < static_cast<size_t>(capture_s(fs) * fs)) {
    // spectrum first: a step with no candidate is done now; otherwise keep capturing for the sync check
    std::vector<cf> x(_cap.size());
    for (size_t i = 0; i < _cap.size(); i++) x[i] = cf(_cap[i].real(), _cap[i].imag());
    Psd psd(1024);
    psd.add(x.data(), x.size());
    const auto db = psd.db();
    const auto smoothed = smooth_db(db, fs / db.size());
    {
      std::lock_guard<std::mutex> l(_m);
      _band.add(smoothed, fs, _cap_centre, edge, now_ms());
    }
    _humps = find_humps(db, fs, edge);
    if (fs < kFs) {
      // narrow: each hump to the step's channel nearest it (R4 and B3, 2 MHz apart, share a step), checked at the
      // channel itself (offset_hz)
      std::vector<Hump> cand;
      for (const Hump &h : _humps) {
        const double at = _cap_centre + h.offset_hz;
        double best = 0;
        for (const double c : _plan[_step].carriers)
          if (std::fabs(at - c) <= kNearCarrier && (best == 0 || std::fabs(at - c) < std::fabs(at - best))) best = c;
        const double off = best - _cap_centre;
        if (best > 0 && std::none_of(cand.begin(), cand.end(), [&](const Hump &k) { return k.offset_hz == off; }))
          cand.push_back({off, h.width_hz, h.peak_db, h.snr_db});
      }
      _humps.swap(cand);
    }
    if (!_humps.empty()) {
      _cap_need = static_cast<size_t>(capture_s(fs) * fs);
      return;
    }
  }
  scan_analog_done();
}

void Radio::scan_analog_done() {
  const double centre = _cap_centre;  // the samples are centred on the hardware centre, not the request
  const double fs = wsdr::Receiver::rate_of(_scan_rate);  // (before scan_next: a new pass may change it)
  const bool last = scan_next();
  std::vector<cf> x(_humps.empty() ? 0 : _cap.size());
  for (size_t i = 0; i < x.size(); i++) x[i] = cf(_cap[i].real(), _cap[i].imag());
  std::vector<Pilot> found;
  for (const auto &h : _humps) {
    auto vc = check_video(x.data(), x.size(), fs, h.offset_hz);
    const double mhz = (centre + h.offset_hz) / 1e6;
    KP_LOGI("scan: %.1f MHz hump %+.2f MHz (%.1f MHz wide, %.1f dB) -> %s %s lock %.2f", centre / 1e6,
            h.offset_hz / 1e6, h.width_hz / 1e6, h.snr_db, vc.video ? "VIDEO" : "no video", vc.std_name, vc.lock);
    if (!vc.video) continue;
    Pilot pl;
    pl.id = ++_pilot_id;
    pl.hz = mhz * 1e6;
    const auto *ch = nearest_channel(mhz);
    pl.name = ch ? ch->name : "";
    pl.std_name = vc.std_name;
    pl.snr_db = h.snr_db;
    pl.width_hz = h.width_hz;
    pl.seen_ms = now_ms();
    if (!vc.picture.empty()) {
      pl.pic_id = ++_pic_id;
      pl.pic = std::make_shared<const std::vector<uint8_t>>(std::move(vc.picture));
    }
    found.push_back(pl);
  }
  _cap.clear();
  scan_found(found, last);
}

void Radio::tick_analog() {
  for (int a = 0; a < 2; a++) _ant_snr[a] = _combiner ? _combiner->snr_db(a) : 0;
}

void Radio::log_status_analog() {
  KP_LOGI("status: watch %.1f MHz, antennas %d (a %.0f b %.0f dB), cpu dsp %.0f%% demod %.0f%% decode %.0f%%, dropped usb "
          "%llu demod %llu decode %llu, restarts %llu, dropped banks %llu, "
          "reopens %llu, gain retries %u, %s %s%s lock %.2f fps %.0f, acq %llu lost %llu rephase %llu, holds %llu, fields "
          "coasted %llu, sync snr %.0f, rows torn %llu of %llu, filter %.0f MHz at %+.2f (levels %.0f spectrum %.0f, %llu changes), cpu time: dsp %.0f%% "
          "demod %.0f%% decode %.0f%%, usb gaps 2/5/8 ms: %llu/%llu/%llu, latency usb queue %.1f demod %.1f decode queue %.1f "
          "decode %.1f field %.1f display %.1f screen %.1f = %.1f ms", _watch_hz / 1e6, _ants.load(), _ant_snr[0],
          _ant_snr[1], _load * 100, _mload * 100, _dload * 100,
          (unsigned long long)_dropped.load(), (unsigned long long)_mdropped.load(),
          (unsigned long long)_ddropped.load(),
          (unsigned long long)(_rx ? _rx->status().restarts : 0), (unsigned long long)(_rx ? _rx->status().drops : 0),
          (unsigned long long)_reopens.load(), _rx ? _rx->status().gain_retries : 0u, _vstats.std_name, _vstats.colour ? "colour" : "grey", _vstats.holding ? " held" : _vstats.ridge ? " ridge" : "", _vstats.lock_recent, _fps,
          (unsigned long long)_vstats.acquisitions, (unsigned long long)_vstats.losses,
          (unsigned long long)_vstats.rephases, (unsigned long long)_vstats.holds,
          (unsigned long long)_vstats.fields_coasted, _vstats.sync_snr,
          (unsigned long long)_vstats.rows_torn, (unsigned long long)_vstats.rows_drawn, _vstats.filter_mhz,
          _vstats.filter_centre, _vstats.filter_levels, _vstats.filter_spectrum,
          (unsigned long long)_vstats.filter_changes, _cpu * 100, _mcpu * 100, _dcpu * 100,
          (unsigned long long)_usb_gaps[0].load(), (unsigned long long)_usb_gaps[1].load(),
          (unsigned long long)_usb_gaps[2].load(), _lat[0], _lat[1], _lat[2], _lat[3], _lat[4],
          _display_ms.load(), _screen_ms.load(), now_analog().latency_ms);
}

// A picture is coming: most lines find their hsync, or the signal is weak and the decoder holds its grid by the
// fold of the lines (holding; lock_recent is then the few lines that still find theirs).
static bool locked(const DecoderStats &s) { return !s.acquiring && (s.lock_recent > 0.5f || s.holding); }

Radio::WatchNow Radio::now_analog() {
  WatchNow w;
  w.locked = locked(_vstats);
  w.fps = _fps;
  w.bars = w.locked ? snr_bars(_snr_db) : 0;
  w.load = std::max({_load, _mload, _dload});
  w.latency_ms = _lat[4] > 0 ? _lat[0] + _lat[1] + _lat[2] + _lat[3] + _lat[4] + _display_ms + _screen_ms : 0;
  w.poor = w.locked && _picture_poor;
  return w;
}

void Radio::status_analog(std::ostream &o) {
  const bool watching = _mode == Mode::Watch;
  o << ",\"demod_load\":" << _mload << ",\"decode_load\":" << _dload;
  if (watching && _ants == 2) o << ",\"ant_snr_db\":[" << _ant_snr[0] << "," << _ant_snr[1] << "]";
  if (watching && _snr_db >= 0) o << ",\"snr_db\":" << _snr_db;
  if (watching && _lat[4] > 0) {
    o << ",\"latency\":{\"usb_q\":" << _lat[0] << ",\"demod\":" << _lat[1] << ",\"decode_q\":" << _lat[2]
      << ",\"decode\":" << _lat[3] << ",\"field\":" << _lat[4] << ",\"display\":" << _display_ms.load();
    if (_screen_ms > 0) o << ",\"screen\":" << _screen_ms.load();
    o << ",\"total\":" << now_analog().latency_ms << "}";
  }
  o << ",\"video\":{\"locked\":" << (locked(_vstats) ? "true" : "false")
    << ",\"holding\":" << (_vstats.holding ? "true" : "false") << ",\"filter_mhz\":" << _vstats.filter_mhz
    << ",\"lock\":" << _vstats.lock_recent << ",\"std\":\"" << _vstats.std_name << "\",\"fps\":" << _fps
    << ",\"acquisitions\":" << _vstats.acquisitions << ",\"losses\":" << _vstats.losses
    << ",\"rephases\":" << _vstats.rephases << ",\"colour\":" << (_vstats.colour ? "true" : "false") << "}";
}

}  // namespace kp
