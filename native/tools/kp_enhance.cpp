// The repair of a recording (dvr/repair.h) on pictures without a video around them, for scripts/dvr-score.sh:
//   kp_enhance IN.nv12 NOTES OUT.nv12 WIDTH HEIGHT        IN has the notes' fields, one picture each
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <thread>

#include "lost_fields.h"
#include "repair.h"

using namespace kp;

int main(int argc, char **argv) {
  if (argc != 6 || std::atoi(argv[4]) != 720) return std::fprintf(stderr, "kp_enhance IN.nv12 NOTES OUT.nv12 720 HEIGHT\n"), 2;
  const int height = std::atoi(argv[5]);
  std::FILE *in = std::fopen(argv[1], "rb"), *out = std::fopen(argv[3], "wb");
  const int notes_fd = open(argv[2], O_RDONLY);
  if (!in || !out || notes_fd < 0) return std::perror("kp_enhance"), 1;
  const NotesReader notes(notes_fd);
  const std::vector<bool> lost = lost_fields(notes);
  const size_t fields = notes.fields(), size = static_cast<size_t>(720 * height * 3 / 2);
  constexpr size_t kPiece = 50, kReach = Repair::kReach;

  Repair repair(height / 2, static_cast<int>(std::max(1u, std::thread::hardware_concurrency() / 4)));
  std::vector<RepairField> hand;  // fields [at, at + hand.size())
  size_t at = 0;
  std::vector<uint8_t> picture(size);
  const std::atomic<bool> stop = false;
  bool ok = fields > 0;
  const auto t0 = std::chrono::steady_clock::now();
  for (size_t first = 0; ok && first < fields; first += kPiece) {
    const size_t count = std::min(kPiece, fields - first), from = first - std::min(first, kReach), to = std::min(fields, first + count + kReach);
    hand.erase(hand.begin(), hand.begin() + static_cast<long>(from - at)), at = from;
    std::vector<StoredField> n;
    const size_t have = at + hand.size();
    ok = notes.read(have, to - have, n);
    for (size_t i = 0; ok && i < n.size(); i++) {
      ok = std::fread(picture.data(), 1, size, in) == size;
      hand.push_back(field_of(picture.data(), height, std::move(n[i])));
      hand.back().lost = lost[have + i];
    }
    ok = ok && repair.run(hand, first - at, count, [&](size_t, const uint8_t *i420) {
      picture_of(i420, height, picture.data());
      ok = std::fwrite(picture.data(), 1, size, out) == size && ok;
    }, stop);
  }
  ok = std::fclose(out) == 0 && ok;
  const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
  std::fprintf(stderr, "%s: %zu fields in %.2f s\n", ok ? "done" : "FAILED: the pictures or the notes are not whole", fields, s);
  return ok ? 0 : 1;
}
