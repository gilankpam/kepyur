// kepyur: fpvDROID's (its native/dsp/colour_cells.h, ac388bc), taken as it is but for how noisy a cell is taken to be
// (kOwnNoise, kPaler), and for the noise measured in the picture (look).
// fpvDROID decoder: a noisy signal's colour, in cells of the picture (with the comb filter: LineSeparator::draw
// has it done to each row BurstLock::calm says is noisy).
//
// Coloured snow is as fine as the colour filter lets it be, a megahertz and more across, and another on every line
// and in every field. The picture's colours change slowly along a row, from row to row and from field to field. So
// the colour is taken in cells of 8 pixels, the mean over 24 pixels about each cell's start, and each cell
// is followed by a Kalman filter, down the field and from the last field to this one: what the row above and the last
// field have there, each for as much as it is still worth, and the row's own for as much as its noise leaves of it.
// The colour is drawn as a straight line from each cell to the next, paler where even all of that together is unsure.
//  - Detail finer than a cell is put back on top as far as the pixels under it are spread wider than noise spreads
//    them.
//  - The picture moves, and its light changes. Where a row's colour over a few cells is off what the last field had
//    there by more than their noise, the last field counts for less.
// MEASURED on ten clips of a scene behind recorded weak links, on top of the reference (colour_reference.h): the
// colour's error against the scene 11.1 to 9.4 and 12.1 to 10.7 levels. A coloured box moving 9 and 14 pixels a field
// leaves none of its colour behind after four fields with noise a fifth of that, and 6 and 2 % with noise nearly as
// large.
#pragma once
#include <algorithm>
#include <cstdint>
#include <vector>

#include "lanes.h"

namespace kp {

template <typename N> class ColourCells {
  using T = typename N::T;

public:
  // width: the picture's pixels. Everything is forgotten.
  void set_width(int width);
  // kepyur: how noisy the colour is from place to place, by the picture itself. The burst does not tell: a signal that
  // comes by two ways falls out with itself at some brightnesses and not at others, and its colour was coloured snow there
  // while the burst, on blanking, was clean (up to 0.4 of black to white on a flight that read 0.16 over the burst). And
  // what is read over the bursts takes half a field to follow a dip that lasts some tens of lines.
  // The colour band of a row, on the reference, and of the lines it is combed with above and below it. Those two have the
  // subcarrier the same way round against each other: a colour is the same in both and so is the brightness's fine detail,
  // and what they differ by is noise. (Or an edge: so it is no more than this row is off the mean of the two.)
  // goes_on: the row above in the field was drawn last; else what is known of the noise is forgotten.
  // True: some of the row is noisy, and smooth() is to have it, which goes by this from there on.
  struct Band {
    const T *u, *v;  // as smooth() has them
  };
  bool look(Band above, Band row, Band below, float scale, bool goes_on);
  bool look_at_none(bool goes_on);  // ... a row without both of them: as noisy as the row above was
  // Row k of a field, in its turn: its colour u, v, in place, an entry for every second pixel from the picture's first
  // on. There are to be kWindow / 2 of the line's before that one, and kWindow after the last. scale: from the row's
  // units to U and V's, black to white; noise: the colour path's noise, a pixel (the row's units, mean square). field:
  // which one it is, counted from 1, the ones that did not come here too (a clean signal's: what a row had before those
  // is as old as it is). runs_on: the row above in the field came here last; else this one starts over.
  void smooth(T *u, T *v, float scale, float noise, uint64_t field, int64_t k, bool runs_on);

private:
  static constexpr int kCell = 4, kWindow = 12;  // (entries: 8 pixels, and 24)
  static constexpr int kRows = 300;
  // The noise in a cell's mean, U and V together: so much of the cell's spread (less its detail), and of the noise in
  // the row. MEASURED behind the comb on a flat colour through three amounts of noise: 0.06, 0.10 and 0.16 of the row's;
  // taken for 0.11, 0.12 and 0.15.
  // kepyur: three times fpvDROID's 0.16 and 0.035, and kPaler three times its 0.01, which leaves the colours as strong. With
  // theirs a fair NTSC signal had streaks of colour in its flat parts: up to two thirds more colour noise than kepyur had
  // before the cells (edge-gone, edge-snowy, spot-5765), now no more for how strong the colours are. MEASURED on recordings
  // with noise added, against the same without: 9 to 12 % nearer at 6 dB in PAL and on still NTSC scenes, about the same on
  // moving NTSC ones. A change of the light takes a little longer: 0.89 of the way in the second field, for 0.91.
  static constexpr float kOwnNoise = 0.48f, kUsualNoise = 0.105f;
  // How far colours go from one row to the next, and from one field to the next (U and V, black to white, squared), and
  // how far from grey they are to begin with (kAnyColour). MEASURED, as all of these here, on two weak links with the
  // scene known: with kRowWalk ten times that, or kFieldWalk twice, the colours' error is 3 to 4 % larger.
  static constexpr float kRowWalk = 1e-4f, kFieldWalk = 5e-3f, kAnyColour = 0.04f;
  // Fields after which what a row had is forgotten: colours have gone as far then as they are from grey to begin with
  static constexpr uint64_t kStale = static_cast<uint64_t>(kAnyColour / kFieldWalk + 0.5f);
  // The row above and the last field are not two witnesses (the row above has the last field in it): together this much
  // less sure than two would be. (As two, 19 and 34 % of the pictures had patches of a wrong hue, for 0 and 11 %.)
  static constexpr float kNotTwo = 1.5f;
  // As unsure as this: half as strong. (All of it as strong, the colours have 0.86 of their strength, for 0.79, and
  // 12 % more of the noise.)
  static constexpr float kPaler = 0.03f;
  // Fine detail is what a cell's spread has over the noise's own, and less of it the noisier the row (4 % less noise so
  // where the signal is weakest).
  static constexpr float kDetailLess = 100;
  // The last field's colour is another: by what the row is off it over kChangedCells cells, more than kChanged times
  // the noise's. Then it is that much less sure (kDoubt times): a change of the light 8 dB over the noise is 0.86 of
  // the way there in the first field, for 0.68.
  static constexpr float kChanged = 16, kDoubt = 2;
  static constexpr int kChangedCells = 5;

  // What is known of a row's cells: the colour (U and V), and how unsure it is (mean square, U and V together).
  struct Row {
    float *u, *v, *p;
  };
  Row row(size_t k) { return {&_rows[3 * k * _m], &_rows[(3 * k + 1) * _m], &_rows[(3 * k + 2) * _m]}; }
  // What the picture itself shows counts as noise for what it is over this (U and V, black to white, squared). A row whose
  // bursts are clean is smoothed once a cell of it is over by as much again: from 0.14 of black to white on, not 0.1. Its
  // other cells then count from 0.1 on.
  // Under that is what grass and leaves leave of themselves: MEASURED at 20 and 40 MS/s, PAL and NTSC, 99 of 100 rows of
  // the clean takes are at most 0.03 to 0.1, noisy ones 0.15 and over. Against the mean of a still camera's pictures
  // (rec/pal-10, pal-40, ab-still) the colour is off by the least with this one of 0.1, 0.13, 0.16 and 0.2 (rows smoothed
  // from 0.14, 0.18, 0.23 and 0.28 on), and by more the larger it is. rec/pal-10 is over it with no noise added: 9.6
  // levels off without look(), 7.3 with it, at 0.94 of the strength.
  static constexpr float kPictureNoise = 0.1f * 0.1f;
  static constexpr float kPlaceRows = 0.25f;  // how fast that follows a row
  static constexpr float kMostPlace = 1;      // ... and no more than this: a number, whatever the row is

  // For n sums of kCell entries, N::kN at a time: each(c, from), the sums from c on, which are of the N::kN * kCell
  // entries from `from` on. (The last ones end where the row's entries do.)
  template <typename F> KP_LANE_FN static void by_fours(int n, F each) {
    for (int g = 0; g < n; g += N::kN) {
      const int c = std::min(g, n - N::kN);
      each(c, c * kCell - kWindow / 2);
    }
  }
  void measure(const T *u, const T *v, float scale, float noise);
  void compare(const Row &last, bool known, float walk);

  int _cells = 0;      // a row's cells: one at every kCell-th entry, and one past the last
  size_t _m = 0;       // ... to a multiple of four
  std::vector<float> _rows;    // each row as it was drawn last, and the row drawn last of all (kRows)
  std::vector<uint64_t> _at;   // in which field that was (0: never)
  // the row in hand, by cells: its mean, the noise in that, how much of its spread is detail; what it is drawn as
  std::vector<float> _mu, _mv, _noise, _detail, _du, _dv;
  std::vector<float> _place, _excess;  // the noise by the picture (look), and what of it is over kPictureNoise
  bool _place_known = false, _noisy = false;  // (_noisy: what look() said)
  std::vector<float> _doubt;  // ... how much less sure the last field's is, for being off this row's (compare)
  std::vector<float> _sum;    // (scratch)
  std::vector<T> _entries;    // (scratch: sums of kCell entries)
};

}  // namespace kp
