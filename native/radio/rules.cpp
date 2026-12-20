#include "rules.h"

#include <algorithm>
#include <cmath>

namespace kp {

int Pilot::bars() const { return snr_bars(snr_db); }

void merge_pilots(std::vector<Pilot> &list, const std::vector<Pilot> &found) {
  for (const auto &f : found) {
    auto it = std::find_if(list.begin(), list.end(), [&](const Pilot &p) { return std::fabs(p.hz - f.hz) < 4e6; });
    if (it == list.end()) list.push_back(f);
    else if (f.snr_db < it->snr_db - 3) it->seen_ms = f.seen_ms;
    else *it = f;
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

uint32_t gap_fill(bool watch, double bank_s) {
  return watch ? static_cast<uint32_t>(kGapFillS / bank_s) : 250;
}

void FaultWindow::add(int64_t now_ms) {
  t_.push_back(now_ms);
  while (t_.size() > 3) t_.pop_front();
}

bool FaultWindow::unstable(int64_t now_ms) const {
  return t_.size() >= 3 && now_ms - t_.front() <= 5000;
}

int snr_bars(float snr_db) { return snr_db >= 35 ? 4 : snr_db >= 25 ? 3 : snr_db >= 15 ? 2 : 1; }

}  // namespace kp
