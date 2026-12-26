// kepyur: what the decoder knows of each part of a field (PictureOpts::notes), for a recording that is repaired after
// the flight (native/dvr): where the picture is good, where it is noise, and what was already mended in it.
#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

namespace kp {

struct Look;

struct RowNote {
  static constexpr int kCells = 48;  // across the row, 15 pixels each
  enum : uint8_t {
    kDrawn = 1,
    kLocked = 2,  // its hsync was found
    kKept = 4,    // left as it was a frame before (Hold torn lines)
    kColour = 8,
  };
  static constexpr uint8_t kUnknown = 0, kGood = 61;
  uint8_t flags = 0;
  uint8_t torn_run = 0;       // its longest run of noisy blocks of 4.2 us (torn_lines.h)
  uint8_t over[kCells] = {};  // carrier over the noise in 10 MHz, dB + 11, 1 to 60; kUnknown; kGood: too little noise to
                              // have the channel filter in
  uint8_t dots[kCells] = {};  // samples of clicks mended (clicks.h; FieldNotes::mends: are they looked for)
  float tip = 0, blank = 0;   // the sync's levels, MHz
  float colour_noise = 0;     // BurstLock::noise
};

struct FieldNotes {
  int parity;       // 0 or 1: which of the two fields
  bool mends;
  double at_s;      // when it began, by the decoder's own count of samples: from 0 again with each decoder
  const Look *look; // the sliders it was drawn with
  const RowNote *rows;
  int count;
};

// What demod() found in a block besides its output, for decode() to put into the notes (FrontEnd::readings, read).
struct BlockReadings {
  static constexpr size_t kStep = 32;
  std::vector<uint8_t> over;    // of each kStep samples, as RowNote::over; empty: not known
  std::vector<uint32_t> clicks; // where in the block each mended click begins ...
  static constexpr int kClick = 6;  // ... and how many samples it has
  int late = 0;  // samples: what `over` says is of the output so much before
};

}  // namespace kp
