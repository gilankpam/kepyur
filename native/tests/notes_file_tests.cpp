// kp_notes_file_tests: a recording's notes on disk (dvr/notes_file.h). ctest: notes_file.CASE.
#include <algorithm>
#include <cmath>
#include <vector>

#include "cases.h"
#include "decoder_tests.h"
#include "notes_file.h"
#include "temp_file.h"

namespace {

constexpr int kRows = 288;

// Field k, each value another.
StoredField field(int k) {
  Noise r{static_cast<uint64_t>(1000 + k)};
  const auto any = [&](double most) { return std::floor(r.uniform() * (most + 1)); };
  StoredField f;
  f.pts = 90000 + static_cast<uint64_t>(k) * 1800, f.parity = k & 1, f.mends = k % 3 == 0, f.at_s = k * 0.02 + 1e-7;
  f.look = {1 + 0.01f * static_cast<float>(k), -0.3f, 0.5f};
  f.rows.resize(kRows);
  for (RowNote &n : f.rows) {
    n.flags = static_cast<uint8_t>(any(15)), n.torn_run = static_cast<uint8_t>(any(12));
    for (uint8_t &v : n.over) v = static_cast<uint8_t>(any(61));
    for (uint8_t &v : n.dots) v = static_cast<uint8_t>(any(255));
    n.tip = static_cast<float>(any(8000) / 1000 - 6), n.blank = static_cast<float>(any(8000) / 1000 - 4), n.colour_noise = static_cast<float>(any(1000) / 1000);
  }
  return f;
}
bool add(NotesWriter &w, const StoredField &f) {
  return w.add({f.parity, f.mends, f.at_s, &f.look, f.rows.data(), static_cast<int>(f.rows.size())}, f.pts);
}
// What is read back: as it went in, but the readings to 2 dB, the levels to 1/256 MHz and the colour's noise to 1 %.
bool near(uint8_t got, uint8_t was) {
  if (was == RowNote::kUnknown || was == RowNote::kGood || got == RowNote::kUnknown || got == RowNote::kGood) return got == was;
  return std::abs(got - was) <= 1;
}
bool same(const StoredField &a, const StoredField &b) {
  if (a.pts != b.pts || a.parity != b.parity || a.mends != b.mends || a.at_s != b.at_s || a.look.gain != b.look.gain ||
      a.look.offset != b.look.offset || a.look.colour != b.look.colour || a.rows.size() != b.rows.size()) return false;
  return std::equal(a.rows.begin(), a.rows.end(), b.rows.begin(), [](const RowNote &x, const RowNote &y) {
    return x.flags == y.flags && x.torn_run == y.torn_run && std::ranges::equal(x.over, y.over, near) && std::ranges::equal(x.dots, y.dots) &&
           std::fabs(x.tip - y.tip) <= 1.f / 512 && std::fabs(x.blank - y.blank) <= 1.f / 512 && std::fabs(x.colour_noise - y.colour_noise) <= 0.01f * y.colour_noise;
  });
}
Bytes written(int n) {
  TempFile f;
  NotesWriter w(f.fd);
  for (int k = 0; k < n; k++) CHECK(add(w, field(k)));
  CHECK(w.flush() && w.bytes() == f.size());
  return f.read(0, f.size());
}
bool reads(const NotesReader &r, size_t first, size_t count) {
  std::vector<StoredField> got;
  if (!r.read(first, count, got) || got.size() != count) return false;
  for (size_t i = 0; i < count; i++) if (!same(got[i], field(static_cast<int>(first + i)))) return false;
  return true;
}

void what_goes_in_comes_out() {
  TempFile f;
  f.put(written(120));
  const NotesReader r(f.fd);
  CHECK(r.fields() == 120 && reads(r, 0, 120));
  CHECK(r.pts(0) == field(0).pts && r.pts(75) == field(50).pts && r.pts(119) == field(100).pts);
}
// A weak signal's notes, whose readings are never still, are no big part of a recording: 5 Mbit/s is 37 MB a minute.
void a_weak_one_is_small() {
  TempFile f;
  NotesWriter w(f.fd);
  Noise r{5};
  const auto normal = [&] { return (r.uniform() + r.uniform() + r.uniform() + r.uniform() - 2) * 1.7; };  // (sd 1)
  for (int k = 0; k < 100; k++) {
    StoredField s = field(k);
    for (RowNote &n : s.rows) {
      n.flags = 3, n.torn_run = 0;
      for (int c = 0; c < RowNote::kCells; c++) n.over[c] = static_cast<uint8_t>(std::clamp(17 + 1.5 * normal(), 1., 60.)), n.dots[c] = r.uniform() < 0.02 ? 6 : 0;
      n.tip = static_cast<float>(-2 + 0.01 * normal()), n.blank = static_cast<float>(0.02 * normal()), n.colour_noise = static_cast<float>(0.1 + 0.001 * normal());
    }
    CHECK(add(w, s));
  }
  const double mb_a_minute = static_cast<double>(w.bytes()) / 1e6 / 2 * 60;
  const bool ok = mb_a_minute < 15;
  CHECK(ok);
  if (shown(ok)) std::fprintf(stderr, "  %.1f MB a minute\n", mb_a_minute);
}
void from_the_middle() {
  TempFile f;
  f.put(written(120));
  const NotesReader r(f.fd);
  CHECK(reads(r, 70, 10) && reads(r, 45, 60) && reads(r, 119, 1));
  std::vector<StoredField> got;
  CHECK(!r.read(115, 6, got) && !r.read(120, 1, got));
}
void cut_anywhere() {
  const Bytes all = written(120);
  size_t ends[4] = {0, 0, 0, all.size()};
  for (int k = 1; k < 3; k++) {  // where chunk k ends: as long as a file of so many fields
    ends[k] = written(50 * k).size();
  }
  Noise r{77};
  for (int i = 0; i < 200; i++) {
    const size_t cut = i < 3 ? ends[i + 1] - 1 : i < 6 ? ends[i - 2] : static_cast<size_t>(r.uniform() * static_cast<double>(all.size() + 1));
    const size_t whole = cut >= ends[3] ? 120 : cut >= ends[2] ? 100 : cut >= ends[1] ? 50 : 0;
    TempFile f;
    f.put(Bytes(all.begin(), all.begin() + static_cast<long>(cut)));
    const NotesReader n(f.fd);
    CHECK(n.fields() == whole);
    if (whole && i % 10 < 3) CHECK(reads(n, whole - 50 + (whole == 120 ? 30 : 0), whole == 120 ? 20 : 50));
  }
}
void a_flipped_bit_is_not_believed() {
  Bytes all = written(120);
  all[(written(50).size() + written(100).size()) / 2] ^= 4;
  TempFile f;
  f.put(all);
  const NotesReader r(f.fd);
  std::vector<StoredField> got;
  CHECK(r.fields() == 120 && reads(r, 0, 50) && !r.read(60, 1, got) && reads(r, 100, 20));
}
void another_version_is_refused() {
  Bytes all = written(60);
  all[4]++;
  TempFile f, none;
  f.put(all);
  CHECK(NotesReader(f.fd).fields() == 0 && NotesReader(none.fd).fields() == 0);
}
void other_rows_are_refused() {
  TempFile f;
  NotesWriter w(f.fd);
  StoredField a = field(0), b = field(1);
  b.rows.resize(242);
  CHECK(add(w, a) && !add(w, b) && add(w, field(1)));
}

constexpr TestCase kCases[] = {
    KP_CASE(what_goes_in_comes_out), KP_CASE(a_weak_one_is_small), KP_CASE(from_the_middle), KP_CASE(cut_anywhere),
    KP_CASE(a_flipped_bit_is_not_believed), KP_CASE(another_version_is_refused), KP_CASE(other_rows_are_refused),
};
}  // namespace

int main(int argc, char **argv) {
  run_cases(kCases, argc, argv);
  std::printf("%d checks, %d failed\n", g_checks, g_failed);
  return g_failed ? 1 : 0;
}
