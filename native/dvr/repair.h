// A recording's fields made better after the flight, each from itself and the three either side of it: what one lost to
// noise, another has. By the decoder's notes (dsp/field_notes.h) it knows where which is good.
//
//   noise    of each spot: what the notes' reading means for the picture (measured, repair.cpp), and more where a field
//            is rougher than the same spot of its neighbours: the notes have no reading while the signal was good
//            enough for the decoder to have its channel filter out, and a short dip shows in the picture alone
//   guide    the field shrunk four times across and twice down, noisy pixels counting for less
//   motion   to the field before and the one after, at a grid of points 16 pixels apart: once by the guides, then once
//            more by guides that were cleaned with the first answer; further ones by going on from field to field
//   blend    each 8 pixels of a row against the same place of its neighbours: weighed by their noise and by how badly
//            they fit, so that what moved, came or went is left to the field itself
//   rows     a third of a row brighter or darker than its surroundings in the cleaned guide is put right
//
// What stands still on the screen is not moved with the picture: NTSC's half lines at the top and bottom, and the black
// margins a camera has at the sides (as wide as the picture shows them). Where the signal was good hardly anything changes.
//
// What it cannot do: a fade that is over all of the seven fields alike stays, and so does detail that Weak signal boost
// smoothed away in all of them. A field drawn some lines off its place stays there. No files, no hardware.
#pragma once
#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <span>
#include <vector>

#include "notes_file.h"

namespace kp {

struct RepairField {
  std::vector<uint8_t> i420;  // the field alone: 720 x rows, the colours half of that both ways
  StoredField notes;
  bool lost = false;  // static and nothing else: given out as it came, and not looked at by others (lost_fields.h)
};

// A recorded picture (720 wide) to its field: every other line of it, the even ones for the upper field (notes.parity 1). The
// lines between are made up of those (or, in recordings from before 2026-12-28, are the same ones again).
RepairField field_of(const uint8_t *nv12, int height, StoredField notes);

// Fields, one after the other, to pictures: the lines between made up as the decoder makes them (fpvDROID's Smooth lines).
class Pictures {
public:
  Pictures();
  ~Pictures();
  void picture_of(const uint8_t *i420, int height, int parity, uint8_t *nv12);

private:
  struct Work;
  std::unique_ptr<Work> _w;
};

class Repair {
public:
  static constexpr int kVersion = 3;  // raised with every change that makes another picture: pieces of two do not match
  static constexpr int kLeastRows = 160;  // of a field: with less there is no room for the motion's patches
  static constexpr int kReach = 9;    // a repaired field depends on so many either side

  Repair(int rows, int threads);
  ~Repair();
  // Fields [first, first + count) of `in`, in order. The kReach either side of them have to be in it, as far as the
  // recording has them. What it worked out for a field is kept for the next call, by the field's time. false: stopped.
  bool run(std::span<const RepairField> in, size_t first, size_t count,
           const std::function<void(size_t, const uint8_t *i420)> &out, const std::atomic<bool> &stop);

  // Tests: what the last run() found the field at `pts` to have moved by, from the field before it: pixels of the picture
  // to the right, rows of the field down; at a place of the field.
  struct Shift {
    float x, y;
  };
  Shift motion(uint64_t pts, int x, int row) const;

private:
  struct Work;
  struct Plan;
  void each(size_t from, size_t to, const std::function<void(size_t)> &job, const std::atomic<bool> &stop) const;

  const int _rows, _threads;
  std::map<uint64_t, std::unique_ptr<Work>> _work;  // by the field's time
};

}  // namespace kp
