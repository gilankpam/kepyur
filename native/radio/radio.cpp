// The adapter, the bank queue, the DSP thread's loop, the scan's steps, recording, status.
#include "radio.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <ctime>
#include <iomanip>
#include <sstream>
#include <stdexcept>

#include "log.h"
#include "receiver.h"
#include "stream88xx.h"
#include "stream_cu.h"

#include <sys/resource.h>
#include <unistd.h>

namespace kp {

int64_t now_ms() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

double thread_cpu_s() {
  timespec ts{};
  clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts);
  return ts.tv_sec + ts.tv_nsec * 1e-9;
}

void boost_thread(const char *what, int nice) {
  const int tid = static_cast<int>(gettid());
  const int rc = setpriority(PRIO_PROCESS, tid, nice);
  KP_LOGI("radio: %s thread %d nice %d: %s", what, tid, nice, rc == 0 ? "ok" : "refused");
}

namespace {
// The USB stream thread goes above the others: the chip gives up on a bank the host has not taken once the
// posted transfers are used up, while every queue after it holds far longer. On a busy Quest the threads here
// waited a fifth of their time for a core, and at equal priority the stream restarted 3-4 times a minute.
constexpr int kUsbNice = -19;

std::string jstr(const std::string &s) {
  std::string o = "\"";
  for (char c : s) {
    if (c == '"' || c == '\\') o += '\\';
    if (static_cast<unsigned char>(c) < 0x20) continue;
    o += c;
  }
  return o + "\"";
}
}  // namespace

Radio::Radio(FrameSink frames, FrameSink raw) : _frames(std::move(frames)), _raw(std::move(raw)) {
}

Radio::~Radio() { close(); }

#ifdef __EMSCRIPTEN__
// WebUSB reads kept in flight (16 KiB each). wifi-sdr's 512 is 8 MiB, and Linux allows 16 MiB of them in all
// (usbfs_memory_mb): two adapters fill it. At 10 MS/s 192 (3 MiB, ~60 ms) lets four fit; wifi-sdr measured 256
// and 512 drop-free there, 64 0.4 % (receiver.cpp stream_cfg). Other rates keep its default (0).
static int web_depth(int rate_sel) { return rate_sel == 3 ? 192 : 0; }
#endif

bool Radio::is_open() const {
  std::lock_guard<std::mutex> l(_m);
  return _open;
}

bool Radio::superspeed() const {
  std::lock_guard<std::mutex> l(_m);
  return _superspeed;
}

void Radio::open(int fd) {
  close();
  auto log = std::make_shared<Logger>();
  auto rx = std::make_unique<wsdr::Receiver>(log);
  wsdr::RxSettings s;
  s.freq = 5769e6;
  s.rate_sel = _narrow ? 3 : 1;  // 40 MS/s (narrow: 10)
  s.wide = true;
  s.agc = true;  // (the first tune sets the gain its mode wants)
#ifndef __EMSCRIPTEN__  // (WebUSB reads are queued from JavaScript; not tried there)
  // 31 ms of queued USB reads at 40 MS/s: on a loaded Quest 3S the stream thread is away > 8 ms a few times a
  // minute and the default 256 (10 ms) then missed the chip's deadline (2026-11-24)
  s.depth = 768;
#else
  s.depth = web_depth(s.rate_sel);
#endif
  KP_LOGI("radio: opening adapter (%s)", fd >= 0 ? "Android fd" : "bus scan");
  rx->open(wsdr::kPid8812bu, s, -1, {}, fd);
  const auto caps = rx->caps();
  KP_LOGI("radio: %s, USB %s, fastest continuous rate %.1f MS/s", caps.chip.c_str(), caps.superspeed ? "3" : "2",
          wsdr::Receiver::rate_of(caps.min_rate_sel) / 1e6);
  if (!caps.superspeed) {
    // 40 MS/s does not stream on USB 2; open at a rate it can, so the stream still comes up for diagnostics
    s.rate_sel = caps.min_rate_sel;
    rx->set(s);
  }
  {
    std::lock_guard<std::mutex> l(_m);
    _superspeed = caps.superspeed;
    _gain_max = caps.gain_max;
    _gain_now = -1;
    _paths = caps.paths;
    _chip = caps.chip;
    _open = true;
    _mode = Mode::Idle;
    _mode_epoch++;
    _req_hz = s.freq;
    _req_rate = s.rate_sel;
    _auto.reset();
    _faults.clear();
    _dropped_at_watch = 0;
  }
  _fd = fd;
  _reopens = 0;
  _banks = 0;
  _dropped = 0;
  _ddropped = 0;
  _mdropped = 0;
  for (auto &g : _usb_gaps) g = 0;
  _stop = false;
  _rx = std::move(rx);
  _dsp = std::thread([this] { dsp_loop(); });
  _demod = std::thread([this] { demod_analog_loop(); });
  _decoder = std::thread([this] { decode_analog_loop(); });
  start_stream();
}

void Radio::start_stream() {
  _rx->start([this](const uint8_t *b, size_t n, const wsdr::BankMeta &m) {
    // Banks wifi-sdr dropped just before this one (the host collected them too late: BankMeta::gap), and stale ones
    // (BankMeta::stale: partly an older bank and the chip's own words). A watch leaves them out: its decoder is told
    // how much is missing, by the banks' numbers (watch_analog). Elsewhere they go on as zeros, so the stream keeps its
    // time: a scan's capture starts over at a gap left out (scan_analog), and might never end on a slow link.
    static const std::vector<uint8_t> zeros(wsdr::Stream8822b::kBankSamples * 8);
    static constexpr uint32_t kMostFilled = 250;
    if (m.gap || m.stale) {
      bool watch;
      {
        std::lock_guard<std::mutex> l(_m);
        watch = _mode == Mode::Watch;
      }
      if (watch && m.stale) return;
      if (!watch && m.gap <= kMostFilled)
        for (uint32_t g = m.gap; g && n <= zeros.size(); g--)
          on_bank(zeros.data(), n, m.seq - g, m.gen, m.fs, m.centre_hz, m.shift_hz + _beside, -1);
    }
    // (the shift: the watched carrier from the chip's centre, which tune() may have put beside it. A bank still of
    // the tuning before fails the watches' check of centre + shift as it did, unless both asked the chip for the same
    // frequency, and then it is tuned as the new ones are.)
    on_bank(m.stale && n <= zeros.size() ? zeros.data() : b, n, m.seq, m.gen, m.fs, m.centre_hz, m.shift_hz + _beside,
            m.stale ? -1 : m.gain_db);
  });
}

// On some USB 3 hosts (a Quest 3S; wifi-sdr FINDINGS, the C2H wedge) the chip's send path jams and no stream
// restart gets a packet out of it again: only a fresh bring-up does (about 1.6 s on the Quest). The receiver does
// this itself except with a granted fd (Android), which only its owner can open again.
bool Radio::reopen() {
  std::lock_guard<std::mutex> l(_rxm);
  if (_stop) return false;
  const auto t0 = now_ms();
  try {
    _rx->open(wsdr::kPid8812bu, _rx->settings(), -1, {}, _fd);
    start_stream();
  } catch (const std::exception &e) {
    KP_LOGE("radio: reopen failed: %s", e.what());
    return false;
  }
  _reopens++;
  KP_LOGI("radio: adapter reopened in %lld ms", (long long)(now_ms() - t0));
  return true;
}

void Radio::close() {
  _stop = true;
  _qcv.notify_all();
  if (_rx) {
    std::lock_guard<std::mutex> l(_rxm);
    _rx->stop();
  }
  if (_dsp.joinable()) _dsp.join();
  _mqcv.notify_all();
  if (_demod.joinable()) _demod.join();
  _dqcv.notify_all();
  if (_decoder.joinable()) _decoder.join();
  {
    std::scoped_lock l(_mqm, _dqm);
    _mq.clear();
    _dq.clear();
  }
  _fe.reset();
  for (FILE **f : {&_rec, &_rec_b})
    if (*f) std::fclose(*f), *f = nullptr;
  if (_rx) {
    _rx->close();
    _rx.reset();
    KP_LOGI("radio: closed");
  }
  std::lock_guard<std::mutex> l(_m);
  _open = false;
  _mode = Mode::Idle;
  std::lock_guard<std::mutex> q(_qm);
  _q.clear();
}

// Receiver stream thread: copy only.
void Radio::on_bank(const uint8_t *b, size_t n, uint64_t seq, uint32_t gen, double fs, double centre, double shift,
                    double gain_db) {
  thread_local bool boosted = false;
  if (!boosted) {
    boosted = true;
    boost_thread("usb stream", kUsbNice);
  }
  // how long this thread went without a bank (they come every 0.2 ms): the chip's deadline is missed when it is
  // away for longer than the posted transfers last. Counted from 2, 5 and 8 ms; a restart's own gap is not.
  thread_local Clock::time_point last;
  thread_local uint32_t last_gen = ~0u;
  const auto t_now = Clock::now();
  if (gen == last_gen) {
    const double ms = std::chrono::duration<double, std::milli>(t_now - last).count();
    if (ms >= 2) _usb_gaps[ms >= 8 ? 2 : ms >= 5 ? 1 : 0]++;
  }
  last = t_now, last_gen = gen;
  std::vector<uint8_t> v;
  {
    std::lock_guard<std::mutex> l(_qm);
    if (!_pool.empty()) {
      v = std::move(_pool.back());
      _pool.pop_back();
    }
  }
  v.assign(b, b + n);
  {
    std::lock_guard<std::mutex> l(_qm);
    if (_q.size() >= _qcap) {
      _pool.push_back(std::move(_q.front().data));
      _q.pop_front();
      _dropped++;
    }
    _q.push_back(Bank{std::move(v), seq, gen, fs, centre, shift, gain_db, t_now});
  }
  _banks++;
  _qcv.notify_one();
}

void Radio::tune(double hz, int rate_sel) {
  wsdr::RxSettings s = _rx->settings();
  s.freq = hz;
  s.rate_sel = rate_sel;
  s.wide = true;
#ifdef __EMSCRIPTEN__
  s.depth = web_depth(rate_sel);
#endif
  {
    std::lock_guard<std::mutex> l(_m);
    // A watch: the chip's centre is the rule's (analog_centre: beside the carrier at 40 MS/s), asked for as
    // the frequency itself, and how far the carrier lies from it goes onto every bank's shift (start_stream). Only
    // where the chip has a 40 MHz channel at that centre (5090 to 6155 MHz: wifi-sdr Receiver::channel_for).
    _req_centre = 0;
    if (_mode == Mode::Watch && rate_sel == 3) {
      // 10 MS/s: the chip's 10 MHz channel on the 5 MHz grid where it best holds the video (rules.h narrow_centre):
      // a later placement's (place_narrow), else by the hump the scan saw of it, else the carrier's nearest.
      _auto.tuned(now_ms());
      double c = _narrow_centre;
      if (c == 0) {
        const Pilot *p = nullptr;
        for (const Pilot &q : _pilots)
          if (std::fabs(q.hz - hz) <= 4e6 && (!p || std::fabs(q.hz - hz) < std::fabs(p->hz - hz))) p = &q;
        const double w = p ? p->width_hz : 0, lo = (p ? p->hz : hz) - w / 2, hi = (p ? p->hz : hz) + w / 2;
        c = narrow_centre(lo, hi);
        KP_LOGI("radio: 10 MS/s: the chip at %.0f MHz for %.1f..%.1f MHz (%s)", c / 1e6, lo / 1e6, hi / 1e6,
                p && w > 0 ? "scan" : "carrier");
      }
      s.freq = _req_centre = c;
    } else if (_mode == Mode::Watch) {
      _auto.tuned(now_ms());  // (a stream's start drops a few banks)
      const double c = analog_centre(hz, wsdr::Receiver::rate_of(rate_sel));
      if (c != analog_centre(hz, 20e6) && c >= 5090e6 && c <= 6155e6) {
        s.freq = _req_centre = c;
        KP_LOGI("radio: the chip's centre %.0f MHz, the carrier %+.1f MHz beside it", c / 1e6, (hz - c) / 1e6);
      }
    }
    _beside = hz - s.freq;
    // Auto: a watch's pick; a scan, a sweep and the stream test at what the chip idles at
    s.agc = _gain_db < 0;
    if (!s.agc) s.gain_db = _gain_db < kGainAuto ? _gain_db : _mode == Mode::Watch ? _again.db() : kGainScan;
    _gain_now = s.agc ? -1 : s.gain_db;
  }
  _rx->set(s);
  std::lock_guard<std::mutex> l(_m);
  _req_hz = hz;
  _req_rate = rate_sel;
}

void Radio::scan(double prefer_hz) {
  std::lock_guard<std::mutex> l(_m);
  if (prefer_hz > 0) _resume_hz = prefer_hz;
  else if (_mode == Mode::Watch) _resume_hz = _watch_hz;
  else _resume_hz = 0;
  _loop = false, _passes = 0;
  _scan_band = ScanBand::Both;
  _mode = Mode::Scan;
  _mode_epoch++;
}

void Radio::survey(bool low_band) {
  std::lock_guard<std::mutex> l(_m);
  const ScanBand band = low_band ? ScanBand::Low : ScanBand::Main;
  const bool same = band == _scan_band;
  _scan_band = band;
  drop_other_band(_pilots, band);
  _band.forget(5300e6, 6000e6, now_ms() - 60000);  // (as fpvDROID's sweep start; the toggle too, for a stale L picture)
  if (_mode == Mode::Scan && _loop && same) return;
  _loop = true, _passes = 0;
  _mode = Mode::Scan;
  _mode_epoch++;
}

void Radio::watch(double hz) {
  std::lock_guard<std::mutex> l(_m);
  _loop = false, _passes = 0;
  _watch_hz = hz;
  _mode = Mode::Watch;
  _mode_epoch++;
}

void Radio::stream_test(int rate_sel, double seconds) {
  std::lock_guard<std::mutex> l(_m);
  _mode = Mode::Test;
  _mode_epoch++;
  _req_rate = rate_sel;
  _test_end_ms = static_cast<int64_t>(seconds * 1000);
}

void Radio::idle() {
  std::lock_guard<std::mutex> l(_m);
  _mode = Mode::Idle;
  _mode_epoch++;
}

void Radio::set_narrow(bool on) {
  std::lock_guard<std::mutex> l(_m);
  const bool was = _narrow.exchange(on);
  // the DSP loop's fresh Idle retunes the stream to 10 MS/s; a fresh Watch starts again at the rate narrow says (a
  // channel picked just before, whose status the app has not seen yet, would else stay at the old rate)
  if ((on && _mode == Mode::Idle) || (on != was && _mode == Mode::Watch)) _mode_epoch++;
}

void Radio::stop_scan() {
  std::lock_guard<std::mutex> l(_m);
  if (_mode != Mode::Scan) return;
  const double hz = _loop ? 0 : next_watch(_pilots, _resume_hz, _scan_t0_ms);
  KP_LOGI("scan: stopped at step %zu of %zu, %zu pilot(s) listed", _step, _plan.size(), _pilots.size());
  _loop = false;
  if (hz > 0) {
    _watch_hz = hz;
    _mode = Mode::Watch;
  } else {
    _mode = Mode::Idle;
  }
  _mode_epoch++;  // (so a step still in flight leaves the result alone)
}

void Radio::set_watch_rate(int rate_sel) {
  if (rate_sel != kRateAuto && (rate_sel < 1 || rate_sel > 3)) rate_sel = 2;
  std::lock_guard<std::mutex> l(_m);
  if (rate_sel != _watch_rate) _auto.reset();
  _watch_rate = rate_sel;
}

void Radio::set_gain(double db) {
  std::lock_guard<std::mutex> l(_m);
  _gain_db = db;
}

void Radio::set_diversity(Diversity d) {
  std::lock_guard<std::mutex> l(_m);
  _div_req = d;
}

void Radio::record(double seconds, const std::string &prefix) {
  std::lock_guard<std::mutex> l(_m);
  _rec_req_s = seconds;
  _rec_req_prefix = prefix;
}

std::vector<uint8_t> Radio::snapshot(uint64_t id) {
  std::shared_ptr<const std::vector<uint8_t>> pic;
  {
    std::lock_guard<std::mutex> l(_m);
    for (const Pilot &p : _pilots)
      if (p.pic_id == id) pic = p.pic;
  }
  return pic ? *pic : std::vector<uint8_t>();
}

std::vector<Pilot> Radio::pilots() {
  std::lock_guard<std::mutex> l(_m);
  return _pilots;
}

uint64_t Radio::drops() const {
  uint64_t n = _dropped + _mdropped + _ddropped;
  return n;
}

void Radio::dsp_loop() {
  boost_thread("dsp");
  Bank b;
  _load_t0_ms = now_ms();
  double cpu_t0 = thread_cpu_s();
  uint64_t faults = 0, fault_banks = ~0ull, reopen_banks = ~0ull;
  int reopens_in_a_row = 0;
  // every stream fault's reason, as it happens (after a run of failed restarts only the last one is left).
  // True when this fault is a restart that failed: no bank since the fault before.
  const auto note_faults = [&](const wsdr::RxStatus &rs) {
    if (rs.restarts == faults) return false;
    const bool failed = _banks == fault_banks;
    faults = rs.restarts;
    fault_banks = _banks;
    KP_LOGW("radio: stream fault %llu: %s", (unsigned long long)faults, rs.last_fault.c_str());
    return failed;
  };
  while (!_stop) {
    bool idle;
    {
      std::unique_lock<std::mutex> l(_qm);
      _qcv.wait_for(l, std::chrono::milliseconds(200), [&] { return !_q.empty() || _stop; });
      idle = _q.empty();
      if (!idle) {
        b = std::move(_q.front());
        _q.pop_front();
      }
    }
    if (idle) {
      if (_stop) break;
      const wsdr::RxStatus rs = _rx->status();
      const bool failed = note_faults(rs);
#ifdef __EMSCRIPTEN__  // a reopen is not tried over WebUSB: as before, only a receiver that gave up ends the loop
      if (rs.running) continue;
      (void)failed, (void)reopen_banks, (void)reopens_in_a_row;
      KP_LOGE("radio: receiver stopped: %s", rs.error.c_str());
      break;
#else
      if (!failed && rs.running) continue;
      // a restart got nothing, or the receiver gave up: the jam above (or the adapter is gone, and reopen fails).
      // A Quest 3S has spells where every reopened stream jams again for minutes: stopping there left a dead
      // receiver until a replug, so it goes on for as long as the adapter opens, slower after three with no bank.
      reopens_in_a_row = _banks == reopen_banks ? reopens_in_a_row + 1 : 1;
      KP_LOGW("radio: stream jammed (%s): reopening the adapter", rs.last_fault.c_str());
      bool step = false;  // Auto: jams count too (a lower rate might cure them)
      double watch_hz;
      {
        std::lock_guard<std::mutex> l(_m);
        step = _mode == Mode::Watch && _watch_rate == kRateAuto && !_narrow && _auto.jam(now_ms());
        watch_hz = _watch_hz;
      }
      if (reopens_in_a_row > 3) {
        std::unique_lock<std::mutex> l(_qm);
        _qcv.wait_for(l, std::chrono::seconds(std::min(reopens_in_a_row - 3, 5)), [&] { return _stop.load(); });
        if (_stop) break;
      }
      if (!reopen()) {
        KP_LOGE("radio: receiver stopped: %s", rs.last_fault.c_str());
        break;
      }
      faults = 0, fault_banks = ~0ull, reopen_banks = _banks;
      _gen_seen = ~0u;  // the watch takes the new stream as a restart
      if (step) auto_step(watch_hz);
      continue;
#endif
    }
    const auto t0 = Clock::now();
    Mode mode;
    uint64_t epoch;
    {
      std::lock_guard<std::mutex> l(_m);
      mode = _mode;
      epoch = _mode_epoch;
    }
    const bool fresh = epoch != _epoch_seen;
    _epoch_seen = epoch;
    if (fresh) {
      // a mode change: set the radio up for it (a new watch builds a new decoder)
      reset_analog();
      _live = false;
      _ants = 1;
      _ant_active = -1;
      _gen_seen = ~0u;
      if (mode == Mode::Watch) {
        double hz;
        {
          std::lock_guard<std::mutex> l(_m);
          hz = _watch_hz;
          _faults.clear();
          _dropped_at_watch = drops();
        }
        const int rate = begin_watch_analog();
        KP_LOGI("radio: watch %.3f MHz at %.0f MS/s", hz / 1e6, wsdr::Receiver::rate_of(rate) / 1e6);
        tune(hz, rate);
        _live = true;
      } else if (mode == Mode::Scan) {
        plan_pass();
        _settle = -1;
        _scan_t0_ms = now_ms();
        KP_LOGI("radio: scan, %zu steps", _plan.size());
        tune(_plan[0].hz, _scan_rate);
      } else if (mode == Mode::Test) {
        int rate;
        {
          std::lock_guard<std::mutex> l(_m);
          rate = _req_rate;
          _test_result.clear();
        }
        _test_banks = _test_gaps = 0;
        _test_last_seq = 0;
        _test_t0_ms = 0;
        _test_fs = wsdr::Receiver::rate_of(rate);
        KP_LOGI("radio: stream test at %.1f MS/s", _test_fs / 1e6);
        tune(5769e6, rate);
      } else if (mode == Mode::Idle && _narrow) {  // (never on Android: idle stays at the rate it was left at)
        double hz;
        int rate;
        {
          std::lock_guard<std::mutex> l(_m);
          hz = _req_hz, rate = _req_rate;
        }
        if (rate != 3) tune(hz, 3);
      }
    }
    switch (mode) {
    case Mode::Watch: watch_analog(b); break;
    case Mode::Scan: handle_scan(b); break;
    case Mode::Test: handle_test(b); break;
    case Mode::Idle: break;
    }
    {
      std::lock_guard<std::mutex> l(_qm);
      if (_pool.size() < _qcap) _pool.push_back(std::move(b.data));
    }
    _busy_s += std::chrono::duration<double>(Clock::now() - t0).count();
    const int64_t t = now_ms();
    if (t - _load_t0_ms >= 1000) {
      const wsdr::RxStatus rs = _rx->status();
      note_faults(rs);
      bool step = false;  // Auto: the share of banks dropped, the link's and the app's
      double watch_hz;
      {
        std::lock_guard<std::mutex> l(_m);
        step = _mode == Mode::Watch && _watch_rate == kRateAuto && !_narrow &&
               _auto.counts(t, _banks, _dropped + _mdropped + _ddropped + rs.drops + rs.stale);
        watch_hz = _watch_hz;
      }
      if (step) auto_step(watch_hz);
      const double dt = (t - _load_t0_ms) / 1000.0, cpu = thread_cpu_s();
      std::lock_guard<std::mutex> l(_m);
      _load = _busy_s / dt;
      _cpu = (cpu - cpu_t0) / dt;
      cpu_t0 = cpu;
      _busy_s = 0;
      _load_t0_ms = t;
      tick_analog();
      if (++_status_ticks % 5 == 0 && _mode == Mode::Watch) log_status_analog();
    }
  }
}

void Radio::handle_scan(Bank &b) {
  if (_step >= _plan.size()) return;
  scan_analog(b);
}

void Radio::plan_pass() {
  std::vector<ScanStep> plan;
  std::lock_guard<std::mutex> l(_m);  // (status_json and stop_scan read _plan and _step)
  _scan_rate = _narrow ? 3 : 1;
  if (_narrow) {
    for (const auto &[lo, hi] : {std::pair{5645.0, 5945.0}, {5300.0, 5640.0}}) {
      if (_scan_band == (lo < 5645 ? ScanBand::Main : ScanBand::Low)) continue;
      std::vector<double> cs;
      for (const FpvChannel &ch : fpv_channels())
        if (ch.mhz >= lo && ch.mhz <= hi) cs.push_back(ch.mhz * 1e6);
      for (const NarrowStep &n : narrow_scan_plan(cs)) plan.push_back({n.centre_hz, n.carriers_hz});
    }
  } else {
    for (double hz : scan_centres(_scan_band)) plan.push_back({hz, {}});
  }
  _plan.swap(plan);
  _step = 0;
}

bool Radio::scan_next() {
  _step++;
  const bool last = _step == _plan.size();
  if (last) {
    bool loop;
    {
      std::lock_guard<std::mutex> l(_m);
      loop = _loop;
    }
    if (loop) plan_pass();  // the next pass at once
  }
  // start the next retune now; the chip settles while this step is analysed
  if (_step < _plan.size()) {
    tune(_plan[_step].hz, _scan_rate);
    _settle = -1;
  }
  return last;
}

void Radio::scan_found(std::vector<Pilot> found, bool last) {
  std::lock_guard<std::mutex> l(_m);
  drop_other_band(found, _scan_band);  // (also of a step taken before the band was switched)
  merge_pilots(_pilots, found);
  if (!last || _mode_epoch != _epoch_seen) return;  // (a mode asked for meanwhile stands)
  if (_loop) {  // (scan_next has started the next pass: _loop changes only with a new mode)
    drop_unseen(_pilots, _scan_t0_ms);
    _passes++;
    _scan_t0_ms = now_ms();
    KP_LOGI("scan: pass %llu done, %zu pilot(s) listed", (unsigned long long)_passes, _pilots.size());
    return;
  }
  // the channel watched before the scan, not seen in it: off the air, not listed or resumed (a Stop keeps it)
  if (drop_gone(_pilots, _resume_hz, _scan_t0_ms)) {
    KP_LOGI("scan: %.0f MHz not seen again, dropped", _resume_hz / 1e6);
    _resume_hz = 0;
  }
  const double hz = next_watch(_pilots, _resume_hz, _scan_t0_ms);
  KP_LOGI("scan: done, %zu pilot(s) listed%s", _pilots.size(), hz > 0 ? ", watching" : "");
  if (hz > 0) {
    _watch_hz = hz;
    _mode = Mode::Watch;
  } else {
    _mode = Mode::Idle;
  }
  _mode_epoch++;
}

size_t Radio::record_begin(const Bank &b, size_t ns, bool two) {
  // A format change can retune the sample rate. Each recording has one rate.
  if (_rec && b.fs != _rec_fs) {
    _rec_left = 0;
    record_wrote(0);
  }
  if (!_rec) {
    double secs;
    std::string prefix;
    {
      std::lock_guard<std::mutex> l(_m);
      secs = _rec_req_s;
      prefix = _rec_req_prefix;
      _rec_req_s = 0;
    }
    if (secs <= 0) return 0;
    _rec = std::fopen((prefix + ".cs16").c_str(), "wb");
    if (!_rec) {
      KP_LOGE("record: cannot open %s.cs16", prefix.c_str());
      return 0;
    }
    std::setvbuf(_rec, nullptr, _IOFBF, 1 << 20);
    if (two && !(_rec_b = std::fopen((prefix + "-b.cs16").c_str(), "wb"))) {
      KP_LOGE("record: cannot open %s-b.cs16", prefix.c_str());
      std::fclose(_rec);
      _rec = nullptr;
      return 0;
    }
    if (_rec_b) std::setvbuf(_rec_b, nullptr, _IOFBF, 1 << 20);
    _rec_prefix = prefix;
    _rec_left = static_cast<uint64_t>(secs * b.fs);
    _rec_samples = 0;
    _rec_fs = b.fs;
    _rec_centre = b.centre_hz;
    _rec_shift = b.shift_hz;
    KP_LOGI("record: %.1f s at %.0f MS/s -> %s.cs16", secs, b.fs / 1e6, prefix.c_str());
  }
  return std::min<uint64_t>(ns, _rec_left);
}

void Radio::record_wrote(size_t ns) {
  _rec_left -= ns;
  _rec_samples += ns;
  if (_rec_left > 0) return;
  std::fclose(_rec);
  _rec = nullptr;
  const int ants = _rec_b ? 2 : 1;
  if (_rec_b) std::fclose(_rec_b), _rec_b = nullptr;
  if (FILE *j = std::fopen((_rec_prefix + ".json").c_str(), "w")) {
    std::fprintf(j, "{\"format\":\"cs16\",\"sample_rate\":%.0f,\"centre_hz\":%.0f,\"shift_hz\":%.0f,\"samples\":%llu,"
                 "\"antennas\":%d,\"source\":\"kepyur watch\"}\n", _rec_fs, _rec_centre, _rec_shift,
                 (unsigned long long)_rec_samples, ants);
    std::fclose(j);
  }
  KP_LOGI("record: done, %llu samples -> %s.cs16", (unsigned long long)_rec_samples, _rec_prefix.c_str());
}

void Radio::handle_test(Bank &b) {
  if (std::fabs(b.fs - _test_fs) > 1) return;
  const int64_t t = now_ms();
  if (_test_t0_ms == 0) {
    _test_t0_ms = t;
    _test_last_seq = b.seq;
    _test_gen = b.gen;
    _test_runs = 1;
    KP_LOGI("test: first bank at %.1f MS/s (gen %u)", b.fs / 1e6, b.gen);
  } else if (b.gen != _test_gen) {
    _test_gen = b.gen;  // a stream restart (seq starts over): counted as a run, not as a gap
    _test_runs++;
    KP_LOGW("test: stream restarted (gen %u): %s", b.gen, _rx->status().last_fault.c_str());
  } else if (b.seq != _test_last_seq + 1) {
    _test_gaps++;
  }
  _test_last_seq = b.seq;
  _test_banks++;
  const double el = (t - _test_t0_ms) / 1000.0;
  const double expect = el * b.fs / wsdr::Stream8822b::kBankSamples;
  std::ostringstream o;
  o << "{\"rate_msps\":" << b.fs / 1e6 << ",\"seconds\":" << el << ",\"banks\":" << _test_banks
    << ",\"expected\":" << static_cast<uint64_t>(expect) << ",\"seq_gaps\":" << _test_gaps
    << ",\"stream_runs\":" << _test_runs
    << ",\"restarts\":" << _rx->status().restarts << ",\"queue_dropped\":" << _dropped.load()
    << ",\"done\":" << (el * 1000 >= _test_end_ms ? "true" : "false") << "}";
  std::lock_guard<std::mutex> l(_m);
  _test_result = o.str();
  if (el * 1000 >= _test_end_ms) {
    KP_LOGI("test: result %s", _test_result.c_str());
    _mode = Mode::Idle;
    _mode_epoch++;
  }
}

std::string Radio::status_json() {
  std::ostringstream o;
  wsdr::RxStatus rs;
  if (_rx) rs = _rx->status();
  const int64_t t = now_ms();
  std::lock_guard<std::mutex> l(_m);
  static const char *modes[] = {"idle", "scan", "watch", "test"};
  const char *usb = _faults.unstable(t) ? "unstable" : "ok";
  o << "{\"open\":" << (_open ? "true" : "false") << ",\"usb3\":" << (_superspeed ? "true" : "false")
    << ",\"chip\":" << jstr(_chip) << ",\"rx_state\":" << jstr(wsdr::rx_state_name(rs.state))
    << ",\"rx_error\":" << jstr(rs.error) << ",\"last_fault\":" << jstr(rs.last_fault)
    << ",\"mode\":\"" << modes[static_cast<int>(_mode)] << "\",\"freq_hz\":" << _req_hz
    << ",\"watch_hz\":" << _watch_hz << ",\"fs\":" << rs.fs
    << ",\"banks\":" << _banks.load() << ",\"dropped\":" << _dropped.load()
    << ",\"decode_dropped\":" << _mdropped + _ddropped << ",\"restarts\":" << rs.restarts
    << ",\"reopens\":" << _reopens.load() << ",\"usb_unstable\":" << (_faults.unstable(t) ? "true" : "false")
    << ",\"dsp_load\":" << std::max(_load, _mload) << ",\"antennas\":" << _ants.load() << ",\"gain_db\":" << _gain_now
    << ",\"gain_auto\":" << (_gain_db >= kGainAuto ? "true" : "false")
    << ",\"watch_msps\":" << (_mode == Mode::Watch ? wsdr::Receiver::rate_of(_req_rate) / 1e6 : 0)
    << ",\"rate_auto\":" << (_watch_rate == kRateAuto ? "true" : "false");
  if (const int act = _ant_active; _mode == Mode::Watch && act >= 0) o << ",\"ant_active\":" << act;
  if (_mode == Mode::Scan) o << ",\"scan_step\":" << _step << ",\"scan_steps\":" << _plan.size();
  if (_loop || _passes) o << ",\"passes\":" << _passes;
  if (_mode == Mode::Watch) {
    const WatchNow w = now_analog();
    const auto *ch = nearest_channel(_watch_hz / 1e6);
    o << ",\"watch\":{\"mhz\":" << _watch_hz / 1e6
      << ",\"name\":" << jstr(ch ? ch->name : "") << ",\"locked\":" << (w.locked ? "true" : "false")
      << ",\"fps\":" << w.fps << ",\"bars\":" << w.bars << ",\"antennas\":" << _ants.load()
      << ",\"latency_ms\":" << w.latency_ms << ",\"load\":" << w.load
      << ",\"dropped\":" << drops() - _dropped_at_watch << ",\"usb\":\"" << usb << "\""
      << ",\"picture\":\"" << (w.poor ? "poor" : "ok") << "\"}";
  }
  status_analog(o);  // "video" and what the pipeline measures, of the watch last in hand
  o << ",\"test\":" << (_test_result.empty() ? "null" : _test_result);
  o << ",\"pilots\":[";
  for (size_t i = 0; i < _pilots.size(); i++) {
    const auto &p = _pilots[i];
    o << (i ? "," : "") << "{\"mhz\":" << p.hz / 1e6
      << ",\"name\":" << jstr(p.name) << ",\"std\":" << jstr(p.std_name) << ",\"bars\":" << p.bars();
    o << ",\"snr\":" << p.snr_db << ",\"id\":" << p.id << ",\"pic\":" << p.pic_id;
    o << ",\"age_s\":" << (t - p.seen_ms) / 1000 << "}";
  }
  o << "]}";
  return o.str();
}

std::string Radio::spectrum_json(double lo_hz, double hi_hz) {
  double first = 0, at;
  std::vector<float> db;
  {
    std::lock_guard<std::mutex> l(_m);
    db = _band.get(lo_hz, hi_hz, &first);
    at = _mode == Mode::Scan ? _at_hz : 0;
  }
  std::ostringstream o;
  o << std::fixed << std::setprecision(1) << "{\"first_mhz\":" << first / 1e6 << ",\"bin_mhz\":" << _band.bin_hz() / 1e6
    << ",\"at_mhz\":" << at / 1e6 << ",\"db\":[";
  for (size_t i = 0; i < db.size(); i++) {
    o << (i ? "," : "");
    if (db[i] == BandMap::kNone) o << "null";
    else o << db[i];
  }
  o << "]}";
  return o.str();
}

}  // namespace kp
