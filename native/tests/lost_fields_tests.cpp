// Which fields are static alone (dvr/lost_fields.h), on what the decoder notes of signals made here.
#include <atomic>
#include <cstdio>

#include "cases.h"
#include "lost_fields.h"
#include "noted_signals.h"

namespace {

void check(bool ok, const char *what, const char *mode, double value) {
  g_checks++, g_failed += !ok;
  if (shown(ok)) std::printf("%s %s, %s: %.2f\n", ok ? "  ok  " : "FAILED", mode, what, value);
}

// Through a file, as the enhancer has them.
std::vector<bool> lost(const Seen &s) {
  std::FILE *f = std::tmpfile();
  NotesWriter w(fileno(f));
  const Look look;
  for (size_t i = 0; i < s.at.size(); i++) {
    const FieldNotes n{s.parity[i], s.mends, s.at[i], &look, s.notes[i].data(), static_cast<int>(s.notes[i].size())};
    CHECK(w.add(n, static_cast<uint64_t>(s.at[i] * 90000)));
  }
  CHECK(w.flush());
  const std::vector<bool> l = lost_fields(NotesReader(fileno(f)));
  CHECK(l.size() == s.at.size());
  const std::atomic<bool> stop = true;
  CHECK(lost_fields(NotesReader(fileno(f)), 0, SIZE_MAX, &stop).empty());
  std::vector<bool> parts;  // asked for in pieces: the same
  for (size_t at = 0; at < l.size(); at += 37)
    for (const bool x : lost_fields(NotesReader(fileno(f)), at, 37)) parts.push_back(x);
  CHECK(parts == l);
  std::fclose(f);
  return l;
}
// % of the fields from..to s
double share(const Seen &s, const std::vector<bool> &l, double from, double to) {
  int n = 0, all = 0;
  for (size_t i = 0; i < l.size(); i++)
    if (s.at[i] >= from && s.at[i] < to) all++, n += l[i];
  return all ? 100. * n / all : -1;
}

void a_flight(const Mode &m) {
  constexpr double kNone = -60;
  const auto db = [](double t) { return t < 1 ? 20. : t < 2.4 ? kNone : t < 2.7 ? 14. : t < 4 ? kNone : t < 4.8 ? 20. : t < 5.1 ? kNone : t < 5.6 ? 20. : 6.; };
  const Seen s = watch(on_air(bars(7.2), m.fs, db), m, opts(m), picture(m, true));
  const std::vector<bool> l = lost(s);
  check(share(s, l, 0, 0.98) == 0, "a good picture", m.name, share(s, l, 0, 0.98));
  const bool found = m.fs == 20e6;  // (one antenna at the other rates: it is not, see lost_fields.cpp)
  if (found) check(share(s, l, 1.2, 2.2) == 100, "noise alone is lost", m.name, share(s, l, 1.2, 2.2));
  check(share(s, l, 2.45, 2.65) == 0, "a glimpse is kept", m.name, share(s, l, 2.45, 2.65));
  if (found) check(share(s, l, 2.9, 3.8) == 100, "noise after it is lost", m.name, share(s, l, 2.9, 3.8));
  check(share(s, l, 4.1, 5.6) == 0, "a short dropout is repaired", m.name, share(s, l, 4.1, 5.6));
  check(share(s, l, 5.6, 7.2) == 0, "a weak picture is not lost", m.name, share(s, l, 5.6, 7.2));
}
void at_10() { a_flight(kModes[0]); }
void at_10_boost() { a_flight(kModes[1]); }
void at_20() { a_flight(kModes[2]); }
void at_20_boost() { a_flight(kModes[3]); }
void at_40() { a_flight(kModes[4]); }
void at_40_boost() { a_flight(kModes[5]); }

void nothing_good_at_all() {
  Seen s;
  for (int i = 0; i < 120; i++) {
    std::vector<RowNote> rows(242);
    for (RowNote &r : rows) r.flags = RowNote::kDrawn, r.torn_run = 15, std::fill_n(r.over, RowNote::kCells, uint8_t{2});
    s.notes.push_back(rows), s.parity.push_back(i & 1), s.at.push_back(i / 59.94);
  }
  check(share(s, lost(s), 0, 9) == 100, "static from end to end", "made", share(s, lost(s), 0, 9));
}
void no_reading_is_no_loss() {  // Weak signal boost off and the filter out, or a rate without a reading
  Seen s;
  for (int i = 0; i < 120; i++) {
    std::vector<RowNote> rows(242);
    for (RowNote &r : rows) r.flags = RowNote::kDrawn | RowNote::kLocked;
    s.notes.push_back(rows), s.parity.push_back(i & 1), s.at.push_back(i / 59.94);
  }
  check(share(s, lost(s), 0, 9) == 0, "nothing known", "made", share(s, lost(s), 0, 9));
}

}  // namespace

int main(int argc, char **argv) {
  static constexpr TestCase kCases[] = {KP_CASE(at_10), KP_CASE(at_10_boost), KP_CASE(at_20), KP_CASE(at_20_boost), KP_CASE(at_40), KP_CASE(at_40_boost),
                                        KP_CASE(nothing_good_at_all), KP_CASE(no_reading_is_no_loss)};
  run_cases(kCases, argc, argv);
  std::printf("%d checks, %d failed\n", g_checks, g_failed);
  return g_failed != 0;
}
