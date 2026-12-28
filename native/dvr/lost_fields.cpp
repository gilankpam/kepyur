// Which fields of a recording are static and nothing else. See lost_fields.h.
#include "lost_fields.h"

#include <algorithm>

#include "mp4.h"

namespace kp {

namespace {

// Where only noise is, the carrier's reading (RowNote::over, as the file has it) is 2.4 to 3.8 on average over a field:
// measured on two takes whose signal goes away (20 and 40 MS/s) and on four faded into noise (10, 20, 40 MS/s), two antennas,
// Weak signal boost on and off. From 4 to 4.6 on the repair gets a faint picture out of what looks like static, so the line is
// no higher: static that is not found becomes a softer grey, no harm, and that happens with one antenna at 40 MS/s (4.6, made
// up) and often at 10 (the reading is missing or too high where the channel takes the noise beside the signal that it goes by).
// And few of its rows are taken for having a sync (2026-12-28, 13 takes faded into noise): 2.7 % at most where a signal went
// away by itself, up to 3.7 on most of the made ones, now and then more, which is then not found. The one faint picture seen
// under that reading (rec/far-5765, with the boost) has 6 to 9 %.
constexpr double kNoise = 4, kSyncs = 0.045;
constexpr int kAround = 2;           // looked at over so many fields either side, no further away than kNear: single ones waver
constexpr uint64_t kNear = 9000;     // 0.1 s
constexpr uint64_t kLeast = 45000;   // half a second: less is a dropout, which the repair fills
// Fields read either side of the ones asked for: kLeast of them and kAround more, however close they are (at least 10 ms, see
// FieldClock). A run of noise that goes on beyond is long enough by what is seen of it.
constexpr size_t kBeside = 2 * NotesWriter::kChunk;
static_assert((kBeside - kAround) * kClock / 100 > kLeast);

struct Sum {
  uint64_t pts;
  double over = 0, known = 0, syncs = 0, rows = 0;
};
Sum sum_of(const StoredField &f) {
  Sum s{f.pts};
  for (const RowNote &r : f.rows) {
    s.rows++, s.syncs += (r.flags & RowNote::kLocked) != 0;
    for (const uint8_t o : r.over)
      if (o != RowNote::kUnknown) s.over += o, s.known++;
  }
  return s;
}

}  // namespace

std::vector<bool> lost_fields(const NotesReader &notes, size_t first, size_t count, const std::atomic<bool> *stop) {
  first = std::min(first, notes.fields()), count = std::min(count, notes.fields() - first);
  // (by whole chunks: a damaged one is unknown as a whole)
  const size_t from = (first - std::min(first, kBeside)) / NotesWriter::kChunk * NotesWriter::kChunk;
  const size_t to = first + count + std::min(kBeside, notes.fields() - first - count);
  std::vector<Sum> all;
  std::vector<StoredField> some;
  for (size_t at = from; at < to; at += NotesWriter::kChunk) {
    if (stop && *stop) return {};
    const size_t n = std::min(NotesWriter::kChunk, notes.fields() - at);
    if (notes.read(at, n, some))
      for (const StoredField &f : some) all.push_back(sum_of(f));
    else all.resize(at - from + n, Sum{0});
  }
  const size_t n = all.size();
  std::vector<bool> noise(n), lost(n);
  for (size_t i = 0; i < n; i++) {
    double over = 0, known = 0, syncs = 0, rows = 0;
    for (size_t k = i - std::min<size_t>(i, kAround); k < std::min(n, i + kAround + 1); k++)
      if (std::max(all[k].pts, all[i].pts) - std::min(all[k].pts, all[i].pts) < kNear) over += all[k].over, known += all[k].known, syncs += all[k].syncs, rows += all[k].rows;
    // (most of it has to be known)
    noise[i] = known > rows * RowNote::kCells / 2 && over <= kNoise * known && syncs <= kSyncs * rows;
  }
  for (size_t i = 0; i < n;) {
    size_t end = i + 1;
    while (noise[i] && end < n && noise[end]) end++;
    // from the last field that shows something to the next one: where the decoder drew nothing there was no more to see
    const uint64_t since = all[i ? i - 1 : 0].pts, until = all[std::min(end, n - 1)].pts;
    if (noise[i] && until - since >= kLeast) std::fill(lost.begin() + static_cast<long>(i), lost.begin() + static_cast<long>(end), true);
    i = end;
  }
  const auto asked = lost.begin() + static_cast<long>(first - from);
  return {asked, asked + static_cast<long>(count)};
}

}  // namespace kp
