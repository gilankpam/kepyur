#include "spectrum.h"

#include <algorithm>
#include <cmath>

#include "analog_decoder.h"
#include "snapshot.h"

namespace kp {

// fpvDROID's (32c072e: carrier_span.cpp's); fft_inplace below stays kepyur's own
Fft::Fft(int n) : _n(n), _rev(n), _tw(std::max(1, n - 1)) {
  for (int i = 0, j = 0; i < n; i++) {
    _rev[i] = j;
    int bit = n >> 1;  // j: i with its bits the other way round, counted up from the top bit
    for (; j & bit; bit >>= 1) j ^= bit;
    j ^= bit;
  }
  // each from its own angle, in double: none carries the rounding of the one before
  for (int h = 1; h < n; h <<= 1)
    for (int k = 0; k < h; k++) {
      const double a = -M_PI * k / h;
      _tw[h - 1 + k] = cf(static_cast<float>(std::cos(a)), static_cast<float>(std::sin(a)));
    }
}

void Fft::butterflies(cf *x) const {
  // the first stage's twiddle is 1
  for (int i = 0; i + 1 < _n; i += 2) {
    const cf u = x[i], v = x[i + 1];
    x[i] = u + v;
    x[i + 1] = u - v;
  }
  for (int h = 2; h < _n; h <<= 1) {
    const cf *w = &_tw[h - 1];
    for (int i = 0; i < _n; i += 2 * h)
      for (int k = 0; k < h; k++) {
        const cf u = x[i + k], v = x[i + k + h] * w[k];
        x[i + k] = u + v;
        x[i + k + h] = u - v;
      }
  }
}

void Fft::run(cf *x) const {
  for (int i = 0; i < _n; i++)
    if (i < _rev[i]) std::swap(x[i], x[_rev[i]]);
  butterflies(x);
}

void Fft::run(const cf *in, const float *win, cf *out) const {
  for (int i = 0; i < _n; i++) out[_rev[i]] = in[i] * win[i];
  butterflies(out);
}

void Fft::run(const v4f *in, const float *win, v4f *out) const {
  const int n = _n;  // (its own: a store into out might change _n, for all the compiler knows)
  for (int i = 0; i < n; i++) out[_rev[i]] = in[i] * win[i];
  for (int i = 0; i + 3 < n; i += 4) {  // (the first two stages in one: they turn by nothing or by a quarter)
    const v4f a = out[i] + out[i + 1], b = out[i] - out[i + 1], c = out[i + 2] + out[i + 3], d = out[i + 2] - out[i + 3];
    const v4f e = __builtin_shufflevector(d, d, 1, 0, 3, 2) * v4f{1, -1, 1, -1};
    out[i] = a + c, out[i + 1] = b + e, out[i + 2] = a - c, out[i + 3] = b - e;
  }
  for (int h = 4; h < n; h <<= 1) {
    const cf *w = &_tw[h - 1];
    for (v4f *x = out; x < out + n; x += 2 * h)
      for (int k = 0; k < h; k++) {
        const v4f u = x[k], v = x[k + h], jv = __builtin_shufflevector(v, v, 1, 0, 3, 2) * v4f{-1, 1, -1, 1};
        const v4f t = v * w[k].real() + jv * w[k].imag();  // (v turned by w: jv is v a quarter on)
        x[k] = u + t, x[k + h] = u - t;
      }
  }
}


std::vector<float> hann(int n) {
  std::vector<float> w(n);
  for (int i = 0; i < n; i++) w[i] = static_cast<float>(0.5 - 0.5 * std::cos(2 * M_PI * i / n));
  return w;
}

void fft_inplace(cf *x, int n) {
  for (int i = 1, j = 0; i < n; i++) {
    int bit = n >> 1;
    for (; j & bit; bit >>= 1) j ^= bit;
    j ^= bit;
    if (i < j) std::swap(x[i], x[j]);
  }
  for (int len = 2; len <= n; len <<= 1) {
    const double a = -2 * M_PI / len;
    const cf wl(static_cast<float>(std::cos(a)), static_cast<float>(std::sin(a)));
    for (int i = 0; i < n; i += len) {
      cf w(1, 0);
      for (int k = 0; k < len / 2; k++) {
        const cf u = x[i + k], v = x[i + k + len / 2] * w;
        x[i + k] = u + v;
        x[i + k + len / 2] = u - v;
        w *= wl;
      }
    }
  }
}

Psd::Psd(int n) : _n(n), _win(n), _buf(n), _tmp(n), _acc(n, 0.0) {
  for (int i = 0; i < n; i++) _win[i] = static_cast<float>(0.5 - 0.5 * std::cos(2 * M_PI * i / n));
}

void Psd::reset() {
  std::fill(_acc.begin(), _acc.end(), 0.0);
  _fill = 0;
  _frames = 0;
}

void Psd::add(const cf *x, size_t count) {
  for (size_t i = 0; i < count; i++) {
    _buf[_fill++] = x[i];
    if (_fill < static_cast<size_t>(_n)) continue;
    for (int k = 0; k < _n; k++) _tmp[k] = _buf[k] * _win[k];
    fft_inplace(_tmp.data(), _n);
    for (int k = 0; k < _n; k++) _acc[k] += std::norm(_tmp[k]);
    _frames++;
    // 50 % overlap
    std::copy(_buf.begin() + _n / 2, _buf.end(), _buf.begin());
    _fill = _n / 2;
  }
}

std::vector<float> Psd::db() const {
  std::vector<float> out(_n);
  const double norm = _frames ? 1.0 / _frames : 1.0;
  for (int k = 0; k < _n; k++) {
    const int src = (k + _n / 2) % _n;  // fftshift
    out[k] = static_cast<float>(10 * std::log10(_acc[src] * norm + 1e-20));
  }
  return out;
}

float bw40_passband_db(double offset_hz) {
  // 0, 0.5, .. 20 MHz
  static constexpr float kDb[] = {0.f,   0.f,   0.f,   0.f,   0.f,   0.f,   0.f,   -0.1f, -0.1f, 0.1f,  0.2f,
                                  0.1f,  0.1f,  0.f,   -0.1f, -0.3f, -0.6f, -0.8f, -1.0f, -1.1f, -1.2f, -1.1f,
                                  -1.1f, -1.1f, -1.2f, -1.3f, -1.4f, -1.9f, -2.2f, -2.6f, -2.8f, -3.1f, -3.4f,
                                  -3.5f, -3.6f, -3.8f, -4.3f, -4.7f, -5.2f, -5.7f, -5.9f};
  constexpr int kLast = static_cast<int>(std::size(kDb)) - 1;
  const double x = std::fabs(offset_hz) / 0.5e6;
  const int i = static_cast<int>(x);
  if (i >= kLast) return kDb[kLast];
  const float f = static_cast<float>(x - i);
  return kDb[i] + (kDb[i + 1] - kDb[i]) * f;
}

// kepyur: was file-local
std::vector<float> smooth_db(const std::vector<float> &db, double bin_hz) {
  const int n = static_cast<int>(db.size());
  const int hw = std::max(2, static_cast<int>(0.3e6 / bin_hz));
  std::vector<float> sm(n), win;
  for (int i = 0; i < n; i++) {
    win.clear();
    for (int k = std::max(0, i - hw); k <= std::min(n - 1, i + hw); k++) win.push_back(db[k]);
    std::nth_element(win.begin(), win.begin() + win.size() / 2, win.end());
    sm[i] = win[win.size() / 2];
  }
  return sm;
}

float median_of(std::vector<float> v) {
  if (v.empty()) return 0;
  std::nth_element(v.begin(), v.begin() + v.size() / 2, v.end());
  return v[v.size() / 2];
}

std::vector<Hump> find_humps(const std::vector<float> &db, double fs, double edge_hz) {
  const int n = static_cast<int>(db.size());
  const double bin = fs / n;
  // median-smooth, then floor = lower quartile of the smoothed spectrum
  const std::vector<float> sm = smooth_db(db, bin);
  std::vector<float> sorted = sm;
  std::nth_element(sorted.begin(), sorted.begin() + n / 4, sorted.end());
  const float floor = sorted[n / 4];  // lower quartile: robust even when a wide signal fills much of the span
  const float thr = floor + 6.f;
  std::vector<Hump> out;
  int i = 0;
  while (i < n) {
    if (sm[i] <= thr) {
      i++;
      continue;
    }
    int j = i;
    while (j < n && sm[j] > thr) j++;
    const double f0 = (i - n / 2) * bin, f1 = (j - 1 - n / 2) * bin;
    const double width = f1 - f0 + bin;
    if (width >= 3.5e6 && width <= 24e6 && f0 > -edge_hz && f1 < edge_hz) {  // a VTX next to the phone: ~16 MHz
      double sw = 0, sf = 0;
      float pk = -1e9f;
      for (int k = i; k < j; k++) {
        const double p = std::pow(10.0, (sm[k] - floor) / 10.0);
        sw += p;
        sf += p * (k - n / 2) * bin;
        pk = std::max(pk, sm[k]);
      }
      out.push_back(Hump{sf / sw, width, pk, pk - floor});
    }
    i = j;
  }
  return out;
}

float carrier_snr(const std::vector<float> &db, double fs, double span_hz) {
  const int n = static_cast<int>(db.size());
  const double bin = fs / n;
  const std::vector<float> sm = smooth_db(db, bin);
  std::vector<float> in;
  float pk = -1e9f;
  for (int i = 0; i < n; i++) {
    if (std::fabs((i - n / 2) * bin) > span_hz) continue;
    in.push_back(sm[i]);
    pk = std::max(pk, sm[i]);
  }
  if (in.empty()) return 0;
  std::nth_element(in.begin(), in.begin() + in.size() / 10, in.end());
  return pk - in[in.size() / 10];
}

std::vector<float> passband_out(std::vector<float> db, double fs) {
  if (fs != 40e6) return db;
  const int n = static_cast<int>(db.size());
  const double bin = fs / n;
  for (int i = 0; i < n; i++) db[i] -= bw40_passband_db((i - n / 2) * bin);
  return db;
}

// TimedBins and BandMap below: fpvDROID's, upstream 6f9343c
namespace {
constexpr int64_t kAverageMs = 5000;  // a bin seen this recently is averaged with the new value
constexpr double kBridgeHz = 3e6;     // the widest gap get() fills in
constexpr size_t kAnchorBins = 4;     // overlap with fresh bins needed to carry their floor over (2 MHz)
constexpr float kAnchorDb = 3.f;      // ... and how far under this step's own quartile it has to be
}  // namespace

TimedBins::TimedBins(double lo_hz, double hi_hz, double bin_hz)
    : _lo(lo_hz), _bin(bin_hz), _t(static_cast<size_t>(std::max(1L, std::lround((hi_hz - lo_hz) / bin_hz) + 1)), 0) {}

void TimedBins::inside(double lo_hz, double hi_hz, int *first, int *last) const {
  *first = std::max(0, static_cast<int>(std::ceil((lo_hz - _lo) / _bin)));
  *last = std::min(size() - 1, static_cast<int>(std::floor((hi_hz - _lo) / _bin)));
}

void TimedBins::forget(double lo_hz, double hi_hz, int64_t older_than_ms) {
  const int j0 = std::max(0, static_cast<int>(std::floor((lo_hz - _lo) / _bin)));
  const int j1 = std::min(size() - 1, static_cast<int>(std::ceil((hi_hz - _lo) / _bin)));
  for (int j = j0; j <= j1; j++)
    if (_t[j] > 0 && _t[j] < older_than_ms) _t[j] = 0;
}

BandMap::BandMap(double lo_hz, double hi_hz, double bin_hz)
    : _bins(lo_hz, hi_hz, bin_hz), _db(static_cast<size_t>(_bins.size()), kNone) {}

void BandMap::add(const std::vector<float> &smoothed, double fs, double centre_hz, double use_hz, int64_t now_ms) {
  const int n = static_cast<int>(smoothed.size());
  if (n < 16 || fs <= 0) return;
  const double bin = fs / n;
  // Left in, the chip's passband would make an empty band's floor fall 3.5 dB from a step's centre to its edges: every
  // step would draw as a hump, and the DC points the next pass fills from its steps' edges, 15 MHz off their centres,
  // as dips of 2-2.5 dB every 15 MHz.
  const std::vector<float> sm = passband_out(smoothed, fs);
  // the floor: the lower quartile of the part that is used (the RX filter's roll-off beyond it would pull it down)
  std::vector<float> in;
  for (int i = 0; i < n; i++)
    if (std::fabs((i - n / 2) * bin) <= use_hz) in.push_back(sm[i]);
  if (in.size() < 8) return;
  std::nth_element(in.begin(), in.begin() + in.size() / 4, in.end());
  float floor = in[in.size() / 4];
  int j0, j1;
  _bins.inside(centre_hz - use_hz, centre_hz + use_hz, &j0, &j1);
  if (j1 < j0) return;
  const int64_t t = std::max<int64_t>(now_ms, 1);  // as TimedBins::write puts it
  const double grid = _bins.bin_hz();
  // each bin's level in this step's own terms: the mean of the input bins inside it (or the nearest, should none be)
  std::vector<float> level(static_cast<size_t>(j1 - j0 + 1), kNone);
  for (int j = j0; j <= j1; j++) {
    const double off = _bins.hz(j) - centre_hz;
    if (std::fabs(off) < kDcNotchHz) continue;
    int i0 = static_cast<int>(std::ceil((off - grid / 2) / bin)) + n / 2;
    int i1 = static_cast<int>(std::floor((off + grid / 2) / bin)) + n / 2;
    if (i1 < i0) i0 = i1 = static_cast<int>(std::lround(off / bin)) + n / 2;
    i0 = std::max(i0, 0);
    i1 = std::min(i1, n - 1);
    if (i1 < i0) continue;
    double s = 0;
    for (int i = i0; i <= i1; i++) s += sm[i];
    level[j - j0] = static_cast<float>(s / (i1 - i0 + 1));
  }
  // A signal wider than most of the span (DJI at 40 MHz, O4 at 60) leaves too little noise for the quartile, which
  // then sits on the signal and takes its middle out of the picture. Where this step overlaps bins that steps of
  // the last few seconds put in, those say where its floor is: the median of its level less theirs (the same
  // signal at another gain). Taken only when well under the quartile: a quartile of noise agrees with it to a dB
  // or so, and taking the lower of the two every time would walk the floor down, step after step.
  std::vector<float> d;
  for (int j = j0; j <= j1; j++)
    if (level[j - j0] != kNone && _bins.written(j) > 0 && t - _bins.written(j) < kAverageMs) d.push_back(level[j - j0] - _db[j]);
  if (d.size() >= kAnchorBins) {
    std::nth_element(d.begin(), d.begin() + d.size() / 2, d.end());
    if (d[d.size() / 2] < floor - kAnchorDb) floor = d[d.size() / 2];
  }
  for (int j = j0; j <= j1; j++) {
    if (level[j - j0] == kNone) continue;
    const float v = level[j - j0] - floor;
    _db[j] = _bins.written(j) > 0 && t - _bins.written(j) < kAverageMs ? 0.5f * (_db[j] + v) : v;
    _bins.write(j, t);
  }
}

std::vector<float> BandMap::get(double lo_hz, double hi_hz, double *first_hz) const {
  const int m = _bins.size();
  const int j0 = std::clamp(_bins.nearest(lo_hz), 0, m - 1);
  const int j1 = std::clamp(_bins.nearest(hi_hz), j0, m - 1);
  std::vector<float> out(static_cast<size_t>(j1 - j0 + 1));
  for (int j = j0; j <= j1; j++) out[j - j0] = _bins.written(j) > 0 ? _db[j] : kNone;
  const int maxgap = static_cast<int>(kBridgeHz / _bins.bin_hz());
  int last = -1;
  for (int k = 0; k < static_cast<int>(out.size()); k++) {
    if (out[k] == kNone) continue;
    if (last >= 0 && k - last > 1 && k - last - 1 <= maxgap)
      for (int q = last + 1; q < k; q++) out[q] = out[last] + (out[k] - out[last]) * (q - last) / (k - last);
    last = k;
  }
  if (first_hz) *first_hz = _bins.hz(j0);
  return out;
}

std::vector<Carrier> find_carriers(const std::vector<float> &db, double first_hz, double bin_hz) {
  constexpr float kOver = 6.f;           // dB over the floor, as find_humps
  constexpr double kMinWidth = 2e6;
  const int n = static_cast<int>(db.size());
  const int maxdip = std::max(1, static_cast<int>(2e6 / bin_hz));
  std::vector<Carrier> out;
  int i = 0;
  while (i < n) {
    if (db[i] <= kOver) {  // kNone too
      i++;
      continue;
    }
    int end = i + 1;  // one past the last bin over the threshold, dips of up to maxdip bins taken in
    for (int k = end; k < n && k - end < maxdip; k++)
      if (db[k] > kOver) end = k + 1;
    if ((end - i) * bin_hz >= kMinWidth) {
      double sw = 0, sk = 0;
      float pk = kOver;
      for (int k = i; k < end; k++) {
        if (db[k] <= kOver) continue;  // a dip does not pull the centre
        const double p = std::pow(10.0, db[k] / 10.0);
        sw += p;
        sk += p * k;
        pk = std::max(pk, db[k]);
      }
      out.push_back(Carrier{(first_hz + sk / sw * bin_hz) / 1e6, (end - i) * bin_hz / 1e6, pk});
    }
    i = end;
  }
  return out;
}

// s of IQ enough to tell video by: 60 ms of acquisition and ~300 lines
constexpr double kJudgeS = 0.09;

VideoCheck check_video(const cf *x, size_t n, double fs, double offset_hz) {
  VideoCheck r;
  AnalogDecoder fe(fs, offset_hz, [&](const Frame &f) {
    if (f.finished()) r.picture = shrink_rgba(f.data, f.width, f.height, kSnapWidth, kSnapHeight);
  }, {});
  const auto judge = [&] {
    const DecoderStats s = fe.stats();
    const bool video = s.acquisitions > 0 && s.lines > 200 && s.lock_recent > 0.6f;
    if (r.video && !video) return;
    r.video = video;
    r.std_name = s.std_name;
    r.lock = s.lock_recent;
    r.dev_mhz = 3.5f * (s.blank - s.tip);
  };
  // judged at kJudgeS and at the end: what comes after is there for the picture, and does not lose a channel
  const size_t first = std::min(n, static_cast<size_t>(kJudgeS * fs));
  fe.feed(x, first);
  judge();
  fe.feed(x + first, n - first);
  judge();
  if (!r.video) r.picture.clear();
  return r;
}

const std::vector<FpvChannel> &fpv_channels() {
  static const std::vector<FpvChannel> ch = {
      {"A1", 5865}, {"A2", 5845}, {"A3", 5825}, {"A4", 5805}, {"A5", 5785}, {"A6", 5765}, {"A7", 5745}, {"A8", 5725},
      {"B1", 5733}, {"B2", 5752}, {"B3", 5771}, {"B4", 5790}, {"B5", 5809}, {"B6", 5828}, {"B7", 5847}, {"B8", 5866},
      {"E1", 5705}, {"E2", 5685}, {"E3", 5665}, {"E4", 5645}, {"E5", 5885}, {"E6", 5905}, {"E7", 5925}, {"E8", 5945},
      {"F1", 5740}, {"F2", 5760}, {"F3", 5780}, {"F4", 5800}, {"F5", 5820}, {"F6", 5840}, {"F7", 5860}, {"F8", 5880},
      {"R1", 5658}, {"R2", 5695}, {"R3", 5732}, {"R4", 5769}, {"R5", 5806}, {"R6", 5843}, {"R7", 5880}, {"R8", 5917},
      {"L1", 5362}, {"L2", 5399}, {"L3", 5436}, {"L4", 5473}, {"L5", 5510}, {"L6", 5547}, {"L7", 5584}, {"L8", 5621},
  };
  return ch;
}

const FpvChannel *nearest_channel(double mhz, double max_off_mhz) {
  const FpvChannel *best = nullptr;
  double bd = max_off_mhz;
  // Raceband first on ties: it is by far the most common
  static const char order[] = {'R', 'F', 'A', 'B', 'E', 'L'};
  for (char band : order)
    for (const auto &c : fpv_channels()) {
      if (c.name[0] != band) continue;
      const double d = std::fabs(c.mhz - mhz);
      if (d < bd - 0.01) {
        bd = d;
        best = &c;
      }
    }
  return best;
}

}  // namespace kp
