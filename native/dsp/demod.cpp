// kepyur front end, demod()'s half: IQ at the stream's rate in, discriminator output (MHz) out. See video.h.
// Block-wise and branch-free so the compiler vectorises it (the spike's per-sample loop used a whole
// phone core at 40 MS/s). Per chunk of <= kTab samples: DC removal (block mean, smoothed), mix by a
// precomputed rotation table, halfband /2 over a work array with 22 samples of history (or, at 10 MS/s, x2 before
// all of it), the channel filter while
// the sync is noisy (channel_filter.h, fpvDROID's), discriminator.
#include <algorithm>
#include <cmath>
#include <cstring>

#include "carrier_track.h"
#include "carrier_reading.h"
#include "channel_filter.h"
#include "clicks.h"
#include "discriminator.h"
#include "half_demod.h"
#include "log.h"
#include "torn_lines.h"
#include "ridge.h"
#include "seam.h"
#include "stuck_lock.h"
#include "vec.h"
#include "video.h"

namespace kp {

void FrontEnd::set_shift(double s) {
  _shift = s;
  tune(_shift + (_chan ? _chan->centre() : 0.f) * 1e6);
}

// The mixer brings hz to 0.
void FrontEnd::tune(double hz) {
  _tr.resize(kTab);
  _ti.resize(kTab);
  for (int i = 0; i < kTab; i++) {
    const double a = -2 * M_PI * hz / _fs_mix * i;
    _tr[i] = static_cast<float>(std::cos(a));
    _ti[i] = static_cast<float>(std::sin(a));
  }
  const double a = -2 * M_PI * hz / _fs_mix * kTab;
  _stepN = cf(static_cast<float>(std::cos(a)), static_cast<float>(std::sin(a)));
  _rot = cf(1, 0);
#if defined(__aarch64__)
  if (_half_demod) _half_demod->tune(hz, _fs_mix);
#endif
}

// x2: zeros between the samples, through the halfband (twice its taps). Its odd places are zero but the centre, so each
// input sample gives one output that is itself (kHb / 4 + 0.5 samples back) and one between, from the even places,
// which are the same from both ends: six products for each, over I and Q as straight arrays so they vectorise.
// With the band cut elsewhere than at +-5 MHz (seam.h) the halfband lies round the middle of what the stream stands for:
// its taps turn, one way ahead of its centre and the other way behind it.
void FrontEnd::bring_up(const cf *x, size_t n) {
  constexpr int D = kHb / 2;
  _uxr.resize(D + n), _uxi.resize(D + n), _umr.resize(n), _umi.resize(n);
  for (size_t i = 0; i < n; i++) _uxr[D + i] = x[i].real(), _uxi[D + i] = x[i].imag();
  const float *__restrict ur = _uxr.data() + D, *__restrict ui = _uxi.data() + D;
  float *__restrict mr = _umr.data(), *__restrict mi = _umi.data();
  if (_seam->look(x, n)) {
    KP_LOGI("video: 10 MS/s: the band runs %+.1f..%+.1f MHz%s", _seam->centre() - 5, _seam->centre() + 5,
            _seam->tore() ? ", and the signal is acquired by that" : "");
    if (_seam->tore()) _cuts++;
  }
  float h[D / 2 + 1], g[D / 2 + 1];
  for (int t = 0; t <= D / 2; t++) {
    const double a = 2 * M_PI * _seam->centre() * 1e6 / _fs_mix * (D - 2 * t);
    h[t] = static_cast<float>(2 * _h[2 * t] * std::cos(a)), g[t] = static_cast<float>(2 * _h[2 * t] * std::sin(a));
  }
  for (size_t m = 0; m < n; m++) {
    float ar = 0, ai = 0;
    for (int t = 0; t <= D / 2; t++) {
      ar += h[t] * (ur[m - t] + ur[m - (D - t)]) + g[t] * (ui[m - t] - ui[m - (D - t)]);
      ai += h[t] * (ui[m - t] + ui[m - (D - t)]) - g[t] * (ur[m - t] - ur[m - (D - t)]);
    }
    mr[m] = ar, mi[m] = ai;
  }
  _up.resize(2 * n);
  for (size_t m = 0; m < n; m++) {
    _up[2 * m] = cf(mr[m], mi[m]);
    _up[2 * m + 1] = cf(ur[m - kHb / 4], ui[m - kHb / 4]);
  }
  std::copy(_uxr.end() - D, _uxr.end(), _uxr.begin()), _uxr.resize(D);
  std::copy(_uxi.end() - D, _uxi.end(), _uxi.begin()), _uxi.resize(D);
}

// (The channel filter and the follower are late too, by some 30 samples: that falls into the line the hole cuts.)
void FrontEnd::missing(double seconds) {
  static_assert(Ridge::kDelay % TornLines::kMark == 0 && Clicks::kDelay % TornLines::kMark == 0);  // (decode()'s marks)
  _holes.push_back({static_cast<size_t>((_ridge ? Ridge::kDelay : 0) + (_clicks ? Clicks::kDelay : 0)), seconds});
}

// The notes' reading of a chunk behind and before the channel filter (carrier_reading.h).
void FrontEnd::read_carrier(const float *yr, const float *yq, const float *xr, const float *xq, int n) {
  if (_chan->in_use().width > 0) _reading->read(yr, yq, xr, xq, n, _chan->taps(), _readings.over);
  else _reading->good(n, _readings.over);
}

void FrontEnd::demod(const cf *xs, size_t n, std::vector<float> &out, std::vector<uint8_t> *noisy) {
  demod_any(xs, nullptr, nullptr, n, out, noisy);
}

void FrontEnd::demod_halves(const uint16_t *r, const uint16_t *q, size_t n, std::vector<float> &out,
                            std::vector<uint8_t> *noisy) {
  demod_any(nullptr, r, q, n, out, noisy);
}

// xs, or the same stream in 16-bit floats (hr, hq: with _half_demod only)
void FrontEnd::demod_any(const cf *xs, const uint16_t *hr, const uint16_t *hq, size_t n, std::vector<float> &out,
                         std::vector<uint8_t> *noisy) {
  (void)hr, (void)hq;  // (arm64's alone)
  out.clear();
  if (_stuck && _stuck->wanted()) {  // (a poor lock: what the stream shows past the filter and the follower)
    _plain->demod_any(xs, hr, hq, n, _plain_out, nullptr);
    _stuck->feed(_plain_out.data(), _plain_out.size());
  }
  if (noisy) noisy->clear();
  if (_interpolate) {
    bring_up(xs, n);
    xs = _up.data();
    n = _up.size();
  }
  // the channel filter as decode() last wanted it: its middle goes to 0 (the mixer), and comes back onto the
  // discriminator's output below
  if (_chan && _chan->retune()) tune(_shift + _chan->centre() * 1e6);
  const float centre = _chan ? _chan->centre() : 0.f;
  _readings.over.clear(), _readings.clicks.clear();
  const bool notes = _picture.load(std::memory_order_relaxed).notes;
  const bool reads = notes && _chan;
  if (reads) {
    if (!_reading) _reading = std::make_unique<CarrierReading>(_fs_out);
    _reading->begin();
    if (_seam) {
      const double mid = _seam->centre() - _shift / 1e6 - centre;
      _reading->band(mid - 5, mid + 5);
    }
  }
  // shortcut: the follower is not told of samples lost on the way (CarrierTrack::lost, fpvDROID's StreamCut), so the
  // first lines after a dropped block have the carrier followed a little off; tell it when drops are seen to matter
  if (_track) {  // (followed while the channel filter is in and the decoder has a line grid: fpvDROID's rule)
    _follow = _chan->in_use().width > 0 && !_rest ? _period.load(std::memory_order_relaxed) : 0;
    if (_follow <= 0) _track->stop();
  }
  const float k = static_cast<float>(_fs_out / (2 * M_PI) / 1e6);  // rad/sample -> MHz
  constexpr int H = kHb - 1;
  // The channel filter wants room for its history in front of each chunk it is given: the halfband's own in front of
  // the mixed samples (not used at 20 MS/s), or as much in front of the decimated ones.
  constexpr int P = ChannelFilter::kHistory;
  static_assert(P == H);
  const bool look = _ridge && _chan->in_use().width > 0;  // the ridge searches: the channel filter is in
  // DC: block mean, smoothed across blocks (the adapter's DC line)
  // (four sums side by side: one alone waits for its own last add, 1.5 cycles a sample)
  const auto mean = [](const cf *x, int m) {
    const float *xf = reinterpret_cast<const float *>(x);  // re, im, re, im ...
    f4 s0{}, s1{}, s2{}, s3{};
    int i4 = 0;
    for (; i4 + 8 <= m; i4 += 8) {
      s0 += load4(xf + 2 * i4), s1 += load4(xf + 2 * i4 + 4);
      s2 += load4(xf + 2 * i4 + 8), s3 += load4(xf + 2 * i4 + 12);
    }
    const f4 s = (s0 + s1) + (s2 + s3);
    float sr = s[0] + s[2], si = s[1] + s[3];
    for (int i = i4; i < m; i++) {
      sr += x[i].real();
      si += x[i].imag();
    }
    return cf(sr / m, si / m);
  };
  // the marks of the ny outputs from o0 on, by the one in the middle of each kMark (the carrier followed)
  const auto mark = [&](size_t o0, int ny) {
    constexpr size_t kMark = TornLines::kMark;
    if (!noisy) return;
    noisy->resize((o0 + ny + kMark - 1) / kMark, 0);
    for (size_t g = o0 / kMark; _follow > 0 && g * kMark + kMark / 2 < o0 + ny; g++)
      if (const size_t i = g * kMark + kMark / 2; i >= o0) (*noisy)[g] = _track->noisy()[i - o0];
  };
  // The ridge makes the stream Ridge::kDelay later than the follower's marks were made for, and the clicks' repair
  // Clicks::kDelay: so are they, and where the ridge's output goes out there are none (it is not the stream they tell of).
  // shortcut: by whole marks and for the whole call, so up to 31 samples a call out; by the sample if Hold torn lines
  // is seen to hold the wrong rows at a hand-over
  const auto late_marks = [&] {
    if ((!_ridge && !_clicks) || !_track || !noisy) return;
    const size_t then = _clicks ? Clicks::kDelay / TornLines::kMark : 0;  // (after the ridge)
    _late_marks.resize(std::max(_late_marks.size(), then + (_ridge ? Ridge::kDelay / TornLines::kMark : 0)), 0);
    for (uint8_t &g : *noisy) {
      _late_marks.push_back(g);
      if (_ridge && _ridge->in()) _late_marks[then] = 0;
      g = _late_marks.front();
      _late_marks.pop_front();
    }
  };
  const auto finish = [&] {
    _hole = {};
    for (; !_holes.empty() && _holes.front().at < out.size(); _holes.pop_front())
      _hole = {_holes.front().at, _hole.seconds + _holes.front().seconds};
    for (Hole &h : _holes) h.at -= out.size();
    if (_clicks) _clicks->run(out.data(), out.size(), _period.load(std::memory_order_relaxed), notes ? &_readings.clicks : nullptr);
    late_marks();
    if (reads) {  // (as late as the stream, as the marks are)
      _readings.late = CarrierReading::kLate - (_track ? CarrierTrack::kDelay : 0);
      _late_over.resize(std::max(_late_over.size(), static_cast<size_t>((_ridge ? Ridge::kDelay : 0) + (_clicks ? Clicks::kDelay : 0)) / BlockReadings::kStep), RowNote::kUnknown);
      for (uint8_t &v : _readings.over) _late_over.push_back(v), v = _late_over.front(), _late_over.pop_front();
    } else {
      _late_over.clear();
    }
  };
#if defined(__aarch64__)
  if (_half_demod) {  // 40 MS/s in 16-bit floats (half_demod.h): the same steps, and the same _dc, _rot and _phase
    while (n > 0) {
      const int m = static_cast<int>(std::min<size_t>(n, kTab));
      const HalfSamples hs = {hr, hq};
      _dc += ((hr ? HalfDemod::mean(hs, m) : mean(xs, m)) - _dc) * 0.3f;
      const cf rot = _rot;
      _rot = m < kTab ? rot * cf(_tr[m], _ti[m]) : rot * _stepN;
      _rot /= std::abs(_rot);
      const size_t o0 = out.size();
      out.resize(o0 + static_cast<size_t>(m / 2 + 1));
      const int ny = hr ? _half_demod->run(hs, m, _phase, _dc, rot, _tr.data(), _ti.data(), k, centre, _follow,
                                           out.data() + o0, look)
                        : _half_demod->run(FloatSamples{xs}, m, _phase, _dc, rot, _tr.data(), _ti.data(), k, centre,
                                           _follow, out.data() + o0, look);
      out.resize(o0 + static_cast<size_t>(ny));
      if (_track && ny > 0) mark(o0, ny);
      if (reads && ny > 0) {
        const HalfDemod::Wide w = _half_demod->wide(ny);
        read_carrier(w.yr, w.yq, w.xr, w.xq, ny);
      }
      if (_ridge && ny > 0) hand_over(_half_demod->late_r(), _half_demod->late_q(), out.data() + o0, ny, centre, look);
      if (hr) hr += m, hq += m;
      else xs += m;
      n -= m;
    }
    finish();
    return;
  }
#endif
  while (n > 0) {
    const int m = static_cast<int>(std::min<size_t>(n, kTab));
    _dc += (mean(xs, m) - _dc) * 0.3f;
    const float dr = _dc.real(), di = _dc.imag();
    const float pr = _rot.real(), pi = _rot.imag();
    float *wr = _wr.data() + H, *wi = _wi.data() + H;
    const float *tr = _tr.data(), *ti = _ti.data();
    for (int i = 0; i < m; i++) {
      const float xr = xs[i].real() - dr, xi = xs[i].imag() - di;
      const float cr = pr * tr[i] - pi * ti[i], ci = pr * ti[i] + pi * tr[i];  // rot * step^i
      wr[i] = xr * cr - xi * ci;
      wi[i] = xr * ci + xi * cr;
    }
    _rot *= _stepN;
    if (m < kTab) {  // a short chunk: the next one starts at step^m, not step^kTab
      _rot = cf(pr, pi) * cf(tr[m], ti[m]);
    }
    _rot /= std::abs(_rot);
    // halfband /2 (or pass through), then the discriminator
    const size_t o0 = out.size();
    const float *yr = wr, *yi = wi;  // what the discriminator reads: the mixed samples, or every other one filtered
    float *fr = _wr.data(), *fq = _wi.data();  // ... with the channel filter's room in front
    int ny = m;
    if (_decimate) {
      const float *r = _wr.data(), *q = _wi.data();
      const int j0 = _phase;
      ny = m - 1 - j0 >= 0 ? (m - 1 - j0) / 2 + 1 : 0;  // windows that end inside this chunk
      fr = _yr.data(), fq = _yi.data();
      // Output j's window starts at j0 + 2 j. The filter is zero at its odd places but the centre (0.5) and the
      // same from both ends: even and odd places as straight arrays, six products over the even for each output, four
      // outputs at a time (vec.h; past ny the last group works on what the arrays held, and is not used).
      if (ny > 0) {
        float *er = _er.data(), *ei = _ei.data(), *cr = _cr.data(), *ci = _ci.data();
        for (int e = 0; e < ny + kHb / 2; e++) {  // (the odd places: the centres from kHb / 4 on, one past the windows at the end)
          er[e] = r[j0 + 2 * e];
          cr[e] = r[j0 + 2 * e + 1];
          ei[e] = q[j0 + 2 * e];
          ci[e] = q[j0 + 2 * e + 1];
        }
        for (int j = 0; j < ny; j += 4) {
          f4 a = 0.5f * load4(cr + j + kHb / 4), b = 0.5f * load4(ci + j + kHb / 4);
          for (int t = 0; t < kHb / 4 + 1; t++) {
            a += _h[2 * t] * (load4(er + j + t) + load4(er + j + kHb / 2 - t));
            b += _h[2 * t] * (load4(ei + j + t) + load4(ei + j + kHb / 2 - t));
          }
          store4(fr + P + j, a);
          store4(fq + P + j, b);
        }
      }
      yr = fr + P, yi = fq + P;
      _phase = j0 + 2 * ny - m;  // where the next window starts, relative to the next chunk
      std::memmove(_wr.data(), _wr.data() + m, H * sizeof(float));
      std::memmove(_wi.data(), _wi.data() + m, H * sizeof(float));
    }
    // ... or with the channel filter what that makes of them
    if (_chan && ny > 0) {
      _chan->look(fr + P, fq + P, ny);  // (now and then, the spectrum: where the carrier goes)
      const ChannelFilter::Stream f = _chan->run(fr, fq, ny);
      yr = f.r;
      yi = f.q;
      if (reads) read_carrier(yr, yi, fr + P / 2, fq + P / 2, ny);
    }
    out.resize(o0 + ny);
    float *d = out.data() + o0;
    bool followed = false;  // d has the output already
    if (_track && ny > 0) {
      const float *r = _past_r.take(yr, ny), *q = _past_q.take(yi, ny);
      // (the carrier followed: from here to the output. The filter is half its length late.)
      if ((followed = _follow > 0)) _track->demod(r, q, fr + P / 2, fq + P / 2, ny, _follow, _chan->taps(), centre, d);
      else if (look) _track->measure(r, q, fr + P / 2, fq + P / 2, ny, _chan->taps());  // (for the hand-over)
      mark(o0, ny);
      // (not followed, the stream is only as late as if it were; and so the ridge reads it)
      yr = r - CarrierTrack::kDelay, yi = q - CarrierTrack::kDelay;
      if (!followed) _prev = cf(yr[-1], yi[-1]);
    }
    if (followed) {
      if (_ridge) hand_over(yr, yi, d, ny, centre, look);
    } else if (ny > 0) {
      discriminate(yr, yi, ny, _prev.real(), _prev.imag(), k, d);
      _prev = cf(yr[ny - 1], yi[ny - 1]);
      if (centre != 0)
        for (int j = 0; j < ny; j++) d[j] += centre;
      if (_ridge && _track) hand_over(yr, yi, d, ny, centre, look);
      else if (_ridge) _ridge->run(yr, yi, d, ny, centre, look);
    }
    xs += m;
    n -= m;
  }
  finish();
}

// With the follower and the ridge both: n samples of the stream as the follower was given it and as late as its
// output (r, q), and that output (d), through the ridge, which is in by the follower's reading of the carrier over
// the noise in 10 MHz (CarrierStrength: as a ratio, a strong moment counting as no more than kCap, over kLately).
// The follower's picture is the better one while it has one: colour, and sharp. MEASURED on rec/gone-for-good-20
// (a signal that fades to nothing; the change from frame to frame, of 255, the follower's picture and the ridge's):
// at a reading of 2 to 4 dB 22 and 19, 0 to 2 dB 28 and 18, -2 to 0 38 and 21, -4 to -2 70 and 34, -6 to -4 106
// and 45, -8 to -6 118 and 57; with no signal at all the reading is -10 to -11 and the ridge draws black and white
// streaks where the discriminator has snow, which is what says "no signal".
void FrontEnd::hand_over(const float *r, const float *q, float *d, int n, float centre, bool look) {
  constexpr float kCap = 4, kLately = 0.02f;
  constexpr float kIn = 0.71f, kOut = 1.0f;      // the ridge is in under -1.5 dB, out again over 0
  constexpr float kNone = 0.14f, kSome = 0.17f;  // ... and not under -8.5 dB: nothing there
  // It looks from 0 dB on, and on to 1.5: its searches cost as much as the follower, which a signal that stays a
  // little over the hand-over should not pay for. (In cold it has a picture within a few lines.)
  constexpr float kArm = kOut, kDisarm = 1.41f;
  float over = kCap;
  if (look) {
    over = _over.load(std::memory_order_relaxed);
    const float now = std::min(std::pow(10.f, _track->db() / 10), kCap);
    over += std::min(1.f, static_cast<float>(n / (kLately * _fs_out))) * (now - over);
  }
  _over.store(over, std::memory_order_relaxed);
  _none = over < (_none ? kSome : kNone);
  _armed = look && !_none && over < (_armed ? kDisarm : kArm);
  _weak = _armed && over < (_weak ? kOut : kIn);
  _rest = _weak && over < kIn;  // (the follower is not run for nothing: only measured, and followed again before it is wanted)
  _ridge->told(_weak);
  _ridge->run(r, q, d, n, centre, _armed);
}

}  // namespace kp
