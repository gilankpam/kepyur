// See analog_decoder.h.
#include "analog_decoder.h"

#include <algorithm>
#include <atomic>
#include <cassert>
#include <cmath>
#include <deque>

#include "carrier_reading.h"
#include "clicks.h"
#include "log.h"
#include "seam.h"
#include "stuck_lock.h"

#define kp fpvdroid  // theirs. (Their headers find each other beside themselves, so not ours of the same names)
#include "fpvdroid/dsp/adapter_lines.h"
#include "fpvdroid/dsp/channel_filter.h"
#include "fpvdroid/dsp/log.h"
#include "fpvdroid/dsp/video.h"
#undef kp

namespace kp {
namespace {
namespace fd = fpvdroid;
constexpr int kHb = 23;  // the halfband's taps which is zero at its odd places but the middle's 0.5
struct HalfBand {
  float h[kHb];
  HalfBand() {
    for (int i = 0; i < kHb; i++) {
      const int k = i - kHb / 2;
      const double w = 0.5 - 0.5 * std::cos(2 * M_PI * (i + 0.5) / kHb);
      h[i] = k == 0 ? 0.5f : static_cast<float>(std::sin(M_PI * k / 2) / (M_PI * k) * w);
    }
  }
};
const HalfBand kHalfBand;
constexpr size_t kMark = fd::Demodulated::kMark;
static_assert(Clicks::kDelay % kMark == 0 && kDecoderFs == fd::kDecoderFs && kSamplesPerPixel == fd::kSamplesPerPixel);

fd::StreamCut cut_of(const Missing &m) {
  return {.lost = static_cast<uint64_t>(std::llround(std::max(0.0, m.seconds) * kDecoderFs)), .gap = m.gap};
}

fd::PictureOpts theirs(const PictureOpts &p, bool boost, bool auto_levels) {
  return {.comb = true, .smooth_lines = true, .strips = p.strips, .hold_torn = p.hold_torn, .auto_levels = auto_levels, .noise_filter = p.noise_filter,
          .follow_carrier = boost, .facts = p.notes, .brightness = p.brightness, .contrast = p.contrast, .saturation = p.saturation};
}

DecoderStats ours(const fd::DecoderStats &s) {
  DecoderStats o;
  o.acquiring = s.acquiring, o.sign = s.sign, o.tip = s.tip, o.blank = s.blank;
  o.lines = s.lines, o.lines_locked = s.lines_locked, o.fields = s.fields, o.frames = s.frames;
  o.acquisitions = s.acquisitions, o.losses = s.losses, o.rephases = s.rephases, o.level_jumps = s.level_jumps;
  o.fields_coasted = s.fields_coasted, o.starts_put_right = s.starts_put_right;
  o.line_us = s.line_us, o.lock_recent = s.lock_recent, o.colour = s.colour, o.burst_err = s.burst_err, o.std_name = s.std_name;
  o.holding = s.holding, o.holds = s.holds;
  o.sync_snr = s.sync_snr;
  o.filter_mhz = s.filter_mhz, o.filter_centre = s.filter_centre, o.filter_changes = s.filter_changes;
  o.rows_drawn = s.rows_drawn, o.rows_torn = s.rows_torn, o.rows_held = s.rows_held;
  return o;
}

// The counts since the decoder was made, which go on over a new front end: whoever takes the difference of two readings (the
// picture's grade: TornGrade) would take one that began at 0 again for a huge one.
constexpr uint64_t DecoderStats::*kCounts[] = {
    &DecoderStats::fields, &DecoderStats::frames, &DecoderStats::acquisitions, &DecoderStats::losses, &DecoderStats::rephases,
    &DecoderStats::level_jumps, &DecoderStats::fields_coasted, &DecoderStats::starts_put_right, &DecoderStats::holds,
    &DecoderStats::filter_changes, &DecoderStats::rows_drawn, &DecoderStats::rows_torn, &DecoderStats::rows_held};

// What fpvDROID's decoder logs goes where ours does.
void share_the_log() {
  static const bool once = [] {
    fd::set_log_sink([](fd::LogLevel l, const char *line) { logf(static_cast<LogLevel>(l), "%s", line); });
    return true;
  }();
  (void)once;
}

// 10 MS/s to 20: zeros between the samples, through the halfband at twice its taps, turned so that it lies
// round the middle of what the stream stands for.
struct BringUp {
  static constexpr int D = kHb / 2;
  Seam seam;
  std::vector<float> r = std::vector<float>(D), q = r, mr, mq;  // the input with what came before it; the samples between
  std::vector<cf> up;
  BringUp(double fs, double shift) : seam(fs, shift) {}
  // True: the cut moved through the signal, and what was made of the stream before is wrong.
  bool run(const cf *x, size_t n) {
    const bool tore = seam.look(x, n) && seam.tore();
    r.resize(D + n), q.resize(D + n), mr.resize(n), mq.resize(n), up.resize(2 * n);
    for (size_t i = 0; i < n; i++) r[D + i] = x[i].real(), q[D + i] = x[i].imag();
    const float *__restrict ur = r.data() + D, *__restrict uq = q.data() + D;
    float *__restrict ar = mr.data(), *__restrict aq = mq.data();
    float h[D / 2 + 1], g[D / 2 + 1];  // (its taps are the same from both ends, turned one way and the other)
    for (int t = 0; t <= D / 2; t++) {
      const double a = 2 * M_PI * seam.centre() / 20 * (D - 2 * t);
      h[t] = static_cast<float>(2 * kHalfBand.h[2 * t] * std::cos(a)), g[t] = static_cast<float>(2 * kHalfBand.h[2 * t] * std::sin(a));
    }
    for (size_t m = 0; m < n; m++) {
      float a = 0, b = 0;
      for (int t = 0; t <= D / 2; t++) {
        a += h[t] * (ur[m - t] + ur[m - (D - t)]) + g[t] * (uq[m - t] - uq[m - (D - t)]);
        b += h[t] * (uq[m - t] + uq[m - (D - t)]) - g[t] * (ur[m - t] - ur[m - (D - t)]);
      }
      ar[m] = a, aq[m] = b;
    }
    for (size_t m = 0; m < n; m++) up[2 * m] = cf(ar[m], aq[m]), up[2 * m + 1] = cf(ur[m - kHb / 4], uq[m - kHb / 4]);
    std::copy(r.end() - D, r.end(), r.begin()), std::copy(q.end() - D, q.end(), q.begin());
    return tore;
  }
};

struct Parts {
  Clicks clicks{kDecoderFs};
  StuckLock stuck{kDecoderFs};
  fd::FrontEnd plain;  // (only its demod() is used)
  fd::Demodulated out;
  Parts(double fs, double shift, fd::DecoderOpts o) : plain(fs, shift, {}, (o.channel_filter = false, o)) {}
};

struct Noting {
  static constexpr size_t kStep = BlockReadings::kStep;
  static_assert(kStep == kMark && CarrierReading::kTaps == fd::kFirTaps);
  // demod()'s side: the carrier over the noise from the powers of three steps (dsp/carrier_reading.h), late by the third
  CarrierReading reading{kDecoderFs};
  fd::Demodulated::Power last[2];
  std::deque<uint8_t> late_over;
  // decode()'s side: a field's worth of it and more, by sample, and where the clicks taken out begin; both by the module's
  // own count of samples (n: those it has)
  static constexpr size_t kMask = (size_t{1} << 19) - 1;
  std::vector<uint8_t> over = std::vector<uint8_t>(kMask + 1, RowNote::kUnknown);
  std::deque<uint64_t> clicks;
  uint64_t n = 0, before = 0;  // before: the samples of the front ends before this one
  std::vector<RowNote> rows;
  Look look;
  FieldNotes notes{};

  // Samples [from, to) of a block go to the module.
  void take(const BlockReadings &r, size_t from, size_t to) {
    for (size_t i = from; i < to;) {
      const size_t step = i / kStep, m = std::min(to, (step + 1) * kStep) - i;
      const uint64_t at = n + (i - from) - static_cast<uint64_t>(r.late);  // (under 0 at first: the ring's end)
      const uint8_t v = step < r.over.size() ? r.over[step] : RowNote::kUnknown;
      const size_t p = at & kMask, first = std::min(m, over.size() - p);  // (the rest: past the ring's end)
      std::fill_n(over.begin() + static_cast<long>(p), first, v), std::fill_n(over.begin(), m - first, v);
      i += m;
    }
    for (const uint32_t c : r.clicks)
      if (c >= from && c < to) clicks.push_back(n + (c - from));
    n += to - from;
    while (!clicks.empty() && clicks.front() + kMask < n) clicks.pop_front();
  }

  const FieldNotes *of(const fd::FieldFacts &f, const VideoStd &std, bool mends) {
    rows.assign(f.rows.size(), {});
    for (size_t k = 0; k < rows.size(); k++) row(f.rows[k], std, rows[k]);
    look = Look{f.look.gain, f.look.offset, f.look.colour};
    notes = {f.field, mends, (static_cast<double>(before) + f.start) / kDecoderFs, &look, rows.data(), static_cast<int>(rows.size())};
    return &notes;
  }

private:
  void row(const fd::RowFacts &f, const VideoStd &std, RowNote &r) const {
    r.flags = static_cast<uint8_t>((f.drawn ? RowNote::kDrawn : 0) | (f.locked ? RowNote::kLocked : 0) |
                                   (f.kept ? RowNote::kKept : 0) | (f.colour ? RowNote::kColour : 0));
    r.torn_run = f.torn_run, r.tip = f.tip, r.blank = f.blank, r.colour_noise = f.colour_noise;
    const double x0 = f.start + std.window.start_us * 1e-6 * kDecoderFs, w = 15 * kSamplesPerPixel;
    if (!f.drawn || x0 < 0 || x0 + static_cast<double>(kMask) < static_cast<double>(n)) return;
    const auto edge = [&](int c) { return static_cast<uint64_t>(x0 + c * w); };
    for (int c = 0; c < RowNote::kCells; c++) {
      uint8_t least = 255;
      static_assert(15 * kSamplesPerPixel < kStep);  // (three places in a cell of 22 samples: a value holds for 32)
      for (const double at : {0.0, 0.5, 1.0})
        if (const uint8_t v = over[std::min(static_cast<uint64_t>(x0 + (c + at) * w), n - 1) & kMask]; v != RowNote::kUnknown)
          least = std::min(least, v);
      r.over[c] = least == 255 ? RowNote::kUnknown : least;
    }
    const uint64_t from = edge(0), to = edge(RowNote::kCells);
    for (auto i = std::lower_bound(clicks.begin(), clicks.end(), from - BlockReadings::kClick); i != clicks.end() && *i < to; ++i)
      for (uint64_t s = std::max(*i, from), e = std::min(*i + BlockReadings::kClick, to); s < e; s++) {
        uint8_t &d = r.dots[std::min(static_cast<int>((static_cast<double>(s) - x0) / w), RowNote::kCells - 1)];
        if (d < 255) d++;
      }
  }
};

}  // namespace

struct AnalogDecoder::Impl {
  Impl(double fs, double shift, FrameSink sink, const Opts &o, const PictureOpts &p);
  void demod(fd::IqSamples x, Block &out, const Missing &ahead);
  void decode(Block &b, const Missing &ahead);
  DecoderStats stats() const;
  void read_carrier(Block &b, size_t late);
  std::shared_ptr<fd::FrontEnd> make();
  PictureOpts picture() const { return _picture.load(std::memory_order_relaxed); }

  const double _fs, _shift;  // _fs: as the module is given it
  const bool _boost, _auto_levels;
  const fd::DecoderOpts _opts;
  FrameSink _sink;
  std::atomic<PictureOpts> _picture;
  bool _halves = false;  // takes_halves()
  // demod()'s side
  std::unique_ptr<BringUp> _up;
  std::unique_ptr<Parts> _parts;  // with the boost
  std::shared_ptr<fd::FrontEnd> _fe;
  fd::Demodulated _made;
  std::deque<std::pair<size_t, fd::StreamCut>> _cuts;  // on their way out, from the start of the next output
  std::deque<uint8_t> _marks;                          // Demodulated::noisy, likewise
  // decode()'s side
  std::shared_ptr<fd::FrontEnd> _now;
  DecoderStats _before;  // kCounts of the front ends before
  fd::Demodulated _part;
  Noting _noting;
  Block _fed;  // feed()'s
  // from decode() to demod(), and from either to anyone
  std::atomic<float> _period{0};                  // the line, samples (0: no lock)
  std::atomic<bool> _young{true}, _stuck{false};  // no lock, or one of under 0.2 s; one beside the signal
  std::atomic<int> _restarts{0};
  std::atomic<fd::CarrierSpan::Span> _span{};
};

// (at 10 MS/s the clock's line is not where that says: the stream is brought up. The boost follows the carrier there too)
AnalogDecoder::Impl::Impl(double fs, double shift, FrameSink sink, const Opts &o, const PictureOpts &p)
    : _fs(std::max(fs, 20e6)), _shift(shift), _boost(o.boost), _auto_levels(o.auto_levels),
      _opts{.clock_hz = fs < 20e6 || o.centre_hz == 0 ? 0 : fd::AdapterLines::clock_from(o.centre_hz), 
            .chip_mhz = fs < 20e6 ? std::optional(static_cast<float>(-shift / 1e6)) : std::nullopt, .half_floats = o.half_floats},
      _sink(std::move(sink)), _picture(p) {
  assert(takes(fs));
  share_the_log();
  if (fs < 20e6) _up = std::make_unique<BringUp>(fs, shift);
  if (_boost) _parts = std::make_unique<Parts>(_fs, shift, _opts);
  _fe = _now = make();
  _halves = !_up && _fe->takes_halves();
}

std::shared_ptr<fd::FrontEnd> AnalogDecoder::Impl::make() {
  const auto sink = [this](const fd::Frame &f) {
    if (!_sink) return;
    Frame o{f.data, f.width, f.height, f.height == kPal.window.frame_lines() ? &kPal : &kNtsc, f.y0, f.y1};
    if (f.facts && f.finished()) o.notes = _noting.of(*f.facts, *o.std, _boost);
    _sink(o);
  };
  return std::make_shared<fd::FrontEnd>(_fs, _shift, sink, _opts, theirs(picture(), _boost, _auto_levels));
}

// Block::readings.over of the block just made, `late` samples back in the stream as the block then is.
void AnalogDecoder::Impl::read_carrier(Block &b, size_t late) {
  std::vector<uint8_t> &over = b.readings.over;
  over.clear();
  b.readings.late = Noting::kStep;
  if (!picture().notes) return _noting.late_over.clear();
  const size_t steps = (_made.d.size() + Noting::kStep - 1) / Noting::kStep;
  auto &last = _noting.last;
  if (_made.power.empty()) {
    over.assign(steps, RowNote::kGood), last[0] = last[1] = {};
  } else {
    float taps[fd::kFirTaps];
    fd::ChannelFilter::taps(_made.filter_mhz, kDecoderFs, taps);
    if (_up) {  // (a 10 MS/s stream has noise in 10 of the 20 MHz)
      const double mid = _up->seam.centre() - _shift / 1e6 - static_cast<double>(_made.filter_centre);
      _noting.reading.band(mid - 5, mid + 5);
    }
    _noting.reading.tune(taps);
    for (const auto &p : _made.power) {
      over.push_back(_noting.reading.of(p.in + last[0].in + last[1].in, p.off + last[0].off + last[1].off));
      last[1] = last[0], last[0] = p;
    }
  }
  if (late == 0) return;
  auto &q = _noting.late_over;
  q.resize(std::max(q.size(), late / Noting::kStep), RowNote::kUnknown);
  for (uint8_t &v : over) q.push_back(v), v = q.front(), q.pop_front();
}

void AnalogDecoder::Impl::demod(fd::IqSamples x, Block &out, const Missing &ahead) {
  bool anew = _stuck.exchange(false);
  if (_up) {
    anew |= _up->run(x.iq, x.n) && _young.load(std::memory_order_relaxed);
    x.iq = _up->up.data(), x.n = _up->up.size();
  }
  if (anew) _fe = make(), _restarts++;
  if (_parts && _parts->stuck.wanted()) {
    _parts->plain.demod(x, _parts->out);
    _parts->stuck.feed(_parts->out.d.data(), _parts->out.d.size());
  }
  _fe->set_picture(theirs(picture(), _boost, _auto_levels));
  std::swap(_made.d, out.d), std::swap(_made.noisy, out.noisy);  // (their storage)
  const fd::StreamCut missing = cut_of(ahead);
  _fe->demod(x, _made, missing);
  _span.store(_fe->span(), std::memory_order_relaxed);
  out.of = _fe, out.cut = {}, out.cut_at = 0;
  const size_t late = _boost ? static_cast<size_t>(Clicks::kDelay) : 0, made = _made.d.size();
  if (missing.lost || missing.gap) _cuts.emplace_back(late, missing);
  out.readings.clicks.clear();
  read_carrier(out, late);
  if (_boost) {
    _parts->clicks.run(_made.d.data(), made, _period.load(std::memory_order_relaxed), picture().notes ? &out.readings.clicks : nullptr);
    // the module's marks, as late
    auto &marks = _made.noisy;
    marks.resize((made + kMark - 1) / kMark, 0);
    _marks.resize(std::max(_marks.size(), late / kMark), 0);
    for (uint8_t &g : marks) {
      _marks.push_back(g);
      g = _marks.front(), _marks.pop_front();
    }
  }
  fd::StreamCut cut;
  for (; !_cuts.empty() && _cuts.front().first < made; _cuts.pop_front()) {
    out.cut_at = _cuts.front().first / kMark * kMark;
    cut.lose(_cuts.front().second, 0);
  }
  out.cut = {static_cast<double>(cut.lost) / kDecoderFs, cut.gap};
  for (auto &c : _cuts) c.first -= made;
  std::swap(_made.d, out.d), std::swap(_made.noisy, out.noisy);
}

void AnalogDecoder::Impl::decode(Block &b, const Missing &ahead) {
  if (b.of != _now) {
    _before = stats();
    _before.losses += !_before.acquiring;
    _now = std::static_pointer_cast<fd::FrontEnd>(b.of);
    _noting.before += _noting.n, _noting.n = 0, _noting.clicks.clear();
  }
  const size_t n = b.d.size();
  const auto put = [&](size_t from, size_t to, const fd::StreamCut &cut) {  // _part, which is [from, to) of b
    _part.cut = cut;
    // (as Decoder::lost has it: not while it acquires, nor over what tears the stream)
    if (cut.lost && !cut.torn() && !_now->stats().acquiring) _noting.n += cut.lost;
    _noting.take(b.readings, from, to);
    _now->decode(_part);
  };
  fd::StreamCut first = cut_of(ahead), second = cut_of(b.cut);
  if (b.cut_at == 0) first.lose(second, 0);
  if (b.cut_at == 0 || !(second.lost || second.gap)) {
    std::swap(_part.d, b.d), std::swap(_part.noisy, b.noisy);
    put(0, n, first);
    std::swap(_part.d, b.d), std::swap(_part.noisy, b.noisy);
  } else {
    const auto some = [&](size_t from, size_t to) {
      _part.d.assign(b.d.begin() + static_cast<long>(from), b.d.begin() + static_cast<long>(to));
      _part.noisy.clear();
      if (!b.noisy.empty()) _part.noisy.assign(b.noisy.begin() + static_cast<long>(from / kMark), b.noisy.end());
    };
    some(0, b.cut_at), put(0, b.cut_at, first);
    some(b.cut_at, n), put(b.cut_at, n, second);
  }
  const fd::DecoderStats s = _now->stats();
  const double lines = static_cast<double>(s.lines);
  _period.store(s.acquiring ? 0 : static_cast<float>(s.line_us * kDecoderFs / 1e6), std::memory_order_relaxed);
  _young.store(s.acquiring || lines * s.line_us < 0.2e6, std::memory_order_relaxed);
  if (!_boost) return;
  const bool wanting = !s.acquiring && s.lines >= 256 && s.lock_recent < 0.8f;
  if (_parts->stuck.stuck(wanting, static_cast<double>(n) / kDecoderFs)) {
    KP_LOGI("video: lost lock (the signal scores %.2f without the filter, which was at %+.2f MHz), a new decoder",
            _parts->stuck.score(), s.filter_centre);
    _stuck = true;
  }
}

DecoderStats AnalogDecoder::Impl::stats() const {
  DecoderStats s = ours(_now->stats());
  for (const auto c : kCounts) s.*c += _before.*c;
  return s;
}

AnalogDecoder::AnalogDecoder(double fs, double shift_hz, FrameSink sink, const Opts &o, const PictureOpts &p)
    : _i(std::make_unique<Impl>(fs, shift_hz, std::move(sink), o, p)) {}
AnalogDecoder::~AnalogDecoder() = default;

// (Our combiner takes the DC off each antenna, and what is left is taken off here once more, against fpvDROID's advice for
// its own (IqBlock::adapter_lines): on the weakest take of rec/, far-5770, 22 % of the lines were locked with that and 14 %
// without (14 starts, the difference 8.2 +- 2.4); on five other takes it was the same.)
void AnalogDecoder::demod(const cf *x, size_t n, Block &out, const Missing &ahead) { _i->demod({x, n}, out, ahead); }

void AnalogDecoder::demod_halves(const uint16_t *r, const uint16_t *q, size_t n, Block &out, const Missing &ahead) {
  fd::IqSamples in(nullptr, n);
  in.halves = {r, q}, in.half = true, in.adapter_lines = false;
  _i->demod(in, out, ahead);
}

bool AnalogDecoder::takes_halves() const { return _i->_halves; }

void AnalogDecoder::decode(Block &b, const Missing &ahead) { _i->decode(b, ahead); }

void AnalogDecoder::feed(const cf *x, size_t n) {
  _i->demod({x, n}, _i->_fed, {});
  _i->decode(_i->_fed, {});
}

void AnalogDecoder::set_picture(const PictureOpts &p) { _i->_picture.store(p, std::memory_order_relaxed); }

DecoderStats AnalogDecoder::stats() const { return _i->stats(); }

int AnalogDecoder::restarts() const { return _i->_restarts.load(std::memory_order_relaxed); }

std::optional<std::pair<double, double>> AnalogDecoder::span() const {
  const fd::CarrierSpan::Span s = _i->_span.load(std::memory_order_relaxed);
  if (!s.found()) return std::nullopt;
  return std::pair<double, double>(s.lo, s.hi);
}

}  // namespace kp
