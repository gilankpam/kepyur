#include "rules.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace kp {

int Pilot::bars() const { return snr_bars(snr_db); }

void merge_pilots(std::vector<Pilot> &list, const std::vector<Pilot> &found) {
  for (const auto &f : found) {
    auto it = std::find_if(list.begin(), list.end(), [&](const Pilot &p) { return std::fabs(p.hz - f.hz) < 4e6; });
    if (it == list.end()) {
      list.push_back(f);
      continue;
    }
    const uint64_t id = it->id;
    const auto [pic_id, pic] = f.pic ? std::pair{f.pic_id, f.pic} : std::pair{it->pic_id, it->pic};
    if (f.snr_db < it->snr_db - 3) it->seen_ms = f.seen_ms;
    else *it = f;
    it->id = id, it->pic_id = pic_id, it->pic = pic;
  }
  std::stable_sort(list.begin(), list.end(), [](const Pilot &a, const Pilot &b) {
    if (a.bars() != b.bars()) return a.bars() > b.bars();
    return a.snr_db > b.snr_db;
  });
}

double next_watch(const std::vector<Pilot> &list, double resume_hz, int64_t scan_t0_ms) {
  if (resume_hz > 0)
    for (const auto &p : list)
      if (std::fabs(p.hz - resume_hz) < 4e6) return p.hz;
  for (const auto &p : list)
    if (p.seen_ms >= scan_t0_ms) return p.hz;
  return resume_hz > 0 ? resume_hz : 0;
}

bool drop_gone(std::vector<Pilot> &list, double resume_hz, int64_t scan_t0_ms) {
  if (resume_hz <= 0) return false;
  const auto same = [&](const Pilot &p) { return std::fabs(p.hz - resume_hz) < 4e6; };
  if (std::any_of(list.begin(), list.end(), [&](const Pilot &p) { return same(p) && p.seen_ms >= scan_t0_ms; }))
    return false;
  list.erase(std::remove_if(list.begin(), list.end(), same), list.end());
  return true;
}

// analog scan: a hump up to ~13 MHz wide is fully inside some step's span
constexpr double kScanStep = 20e6;

std::vector<double> scan_centres(ScanBand band) {
  std::vector<double> c;
  if (band != ScanBand::Low)
    for (double hz = 5652e6; hz <= 5940e6; hz += kScanStep) c.push_back(hz);
  if (band != ScanBand::Main)
    for (double hz = 5370e6; hz <= 5630e6; hz += kScanStep) c.push_back(hz);
  return c;
}

void drop_other_band(std::vector<Pilot> &list, ScanBand band) {
  if (band == ScanBand::Both) return;
  std::erase_if(list, [&](const Pilot &p) { return (p.hz < 5635e6) != (band == ScanBand::Low); });
}

std::vector<NarrowStep> narrow_scan_plan(const std::vector<double> &carriers_hz) {
  std::vector<double> cs = carriers_hz;
  std::sort(cs.begin(), cs.end());
  std::vector<NarrowStep> plan;
  double last = -1e18;
  for (double c : cs) {
    if (c - last < 1e3) continue;
    last = c;
    const double centre = narrow_centre(c, c);
    if (!plan.empty() && plan.back().centre_hz == centre) {
      plan.back().carriers_hz.push_back(c);
      continue;
    }
    if (!plan.empty())
      for (double f = plan.back().centre_hz + 10e6; centre - f > 1e3; f += 10e6) plan.push_back({f, {}});
    plan.push_back({centre, {c}});
  }
  return plan;
}

void drop_unseen(std::vector<Pilot> &list, int64_t pass_t0_ms) {
  list.erase(std::remove_if(list.begin(), list.end(), [&](const Pilot &p) { return p.seen_ms < pass_t0_ms; }),
             list.end());
}

double analog_centre(double hz, double fs) {
  const double c0 = std::round(hz / 5e6) * 5e6;
  if (fs < 40e6) return c0;
  double best = c0, err = 1e18;
  for (int k = -3; k <= 3; k++) {
    const double c = c0 + k * 5e6, e = std::fabs(std::fabs(hz - c) - kBeside40);
    if (e < err) err = e, best = c;
  }
  return best;
}

void FaultWindow::add(int64_t now_ms) {
  t_.push_back(now_ms);
  while (t_.size() > 3) t_.pop_front();
}

bool FaultWindow::unstable(int64_t now_ms) const {
  return t_.size() >= 3 && now_ms - t_.front() <= 5000;
}

void AutoRate::reset() {
  rate_ = kTop;
  quiet_until_ = 0;
  counts_.clear();
  restarts_.clear();
  jams_.clear();
  why_.clear();
}

void AutoRate::tuned(int64_t now_ms) {
  quiet_until_ = now_ms + kQuietMs;
  counts_.clear();
}

bool AutoRate::step(int64_t now_ms, std::string why) {
  if (rate_ >= kBottom) return false;
  rate_++;
  why_ = std::move(why);
  counts_.clear();
  restarts_.clear();
  jams_.clear();
  quiet_until_ = now_ms + kQuietMs;
  return true;
}

bool AutoRate::counts(int64_t now_ms, uint64_t banks, uint64_t dropped) {
  if (now_ms < quiet_until_) return false;
  // (counts that went back: the adapter was opened again, its own counts start from 0)
  if (!counts_.empty() && (banks < counts_.back().banks || dropped < counts_.back().dropped)) counts_.clear();
  counts_.push_back({now_ms, banks, dropped});
  // A sliding window: against the newest count at least kWindowMs old; older ones are no longer needed.
  while (counts_.size() > 2 && now_ms - counts_[1].t >= kWindowMs) counts_.pop_front();
  const Count &o = counts_.front();
  if (now_ms - o.t < kWindowMs || banks <= o.banks) return false;
  const double share = double(dropped - o.dropped) / double(banks - o.banks);
  if (share <= kDropShare) return false;
  char why[64];
  std::snprintf(why, sizeof why, "%.1f %% of banks dropped in %.0f s", share * 100, (now_ms - o.t) / 1e3);
  return step(now_ms, why);
}

bool AutoRate::restart(int64_t now_ms) {
  if (now_ms < quiet_until_) return false;
  restarts_.add(now_ms);
  return restarts_.unstable(now_ms) && step(now_ms, "3 restarts in 5 s");
}

bool AutoRate::jam(int64_t now_ms) {
  jams_.push_back(now_ms);
  while (now_ms - jams_.front() > kJamWindowMs) jams_.pop_front();
  return jams_.size() >= 2 && step(now_ms, "2 jams in 30 s");
}

double narrow_centre(double lo_hz, double hi_hz) {
  constexpr double kGrid = 5e6, kFlat = 4.4e6;
  const double mid = (lo_hz + hi_hz) / 2;
  double best = 0, best_out = 0;
  for (double c = std::round(lo_hz / kGrid) * kGrid - kGrid; c <= std::round(hi_hz / kGrid) * kGrid + kGrid; c += kGrid) {
    const double out = std::max(0.0, c - kFlat - lo_hz) + std::max(0.0, hi_hz - c - kFlat);
    // 1 kHz: equal spans out, apart from rounding.
    if (best == 0 || out < best_out - 1e3 || (out < best_out + 1e3 && std::fabs(c - mid) < std::fabs(best - mid)))
      best = c, best_out = out;
  }
  return best;
}

std::pair<double, double> seen_span(double lo_hz, double hi_hz, double chip_hz, double carrier_hz) {
  constexpr double kSeen = 4e6, kNear = 0.5e6;
  lo_hz = std::min(lo_hz, carrier_hz), hi_hz = std::max(hi_hz, carrier_hz);
  const bool low = lo_hz <= chip_hz - kSeen + kNear, high = hi_hz >= chip_hz + kSeen - kNear;
  if (low && !high) lo_hz = std::min(lo_hz, hi_hz - kTypicalSwing);
  if (high && !low) hi_hz = std::max(hi_hz, lo_hz + kTypicalSwing);
  return {lo_hz, hi_hz};
}

std::pair<double, double> level_swing(double tip, double blank, double sign, bool pal) {
  const double k = pal ? 10.0 / 3 : 3.5, a = sign * tip, b = sign * (tip + k * (blank - tip));
  return {std::min({a, b, 0.0}), std::max({a, b, 0.0})};
}

bool levels_trusted(bool acquiring, float lock_recent, float sync_snr) {
  return !acquiring && lock_recent > 0.9f && sync_snr >= 9;
}

int snr_bars(float snr_db) { return snr_db >= 35 ? 4 : snr_db >= 25 ? 3 : snr_db >= 15 ? 2 : 1; }

}  // namespace kp
