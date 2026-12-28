// HudDrag.kt: the HUD in the hand, in the sheet's units (hudlayout.js). A change goes in both.
import { SHEET_W, SHEET_H, pictureBox } from './hudlayout.js';

/** The side of the picture a point is toward: it stays `was` in the picture's middle and about the corners. */
export function sideAt(x, y, was, wide) {
  const p = pictureBox(wide);
  const u = (x - SHEET_W / 2) / ((p.r - p.l) / 2), v = (y - SHEET_H / 2) / ((p.b - p.t) / 2);
  if (Math.max(Math.abs(u), Math.abs(v)) < 0.35) return was;
  const beside = Math.abs(u) > Math.abs(v) * (was === 'left' || was === 'right' ? 0.87 : 1.15);
  return beside ? (u < 0 ? 'left' : 'right') : v < 0 ? 'top' : 'bottom';
}

/** A pointer on the HUD: it holds the HUD once it has moved. */
export class HudDrag {
  from = null; // held: the side it was taken from,
  to = null; //   and the one it would be dropped at
  #on = null; // the pointer came down on the HUD, which is there
  #x0 = 0;
  #y0 = 0;

  /** readout: where the HUD is; null: it is not shown. */
  down(x, y, readout, pos) {
    this.cancel();
    const b = readout;
    if (b && x > b.l - 8 && x < b.r + 8 && y > b.t - 8 && y < b.b + 8) { this.#on = pos; this.#x0 = x; this.#y0 = y; }
  }

  /** Whether the pointer holds it. */
  move(x, y, slop, wide) {
    if (this.#on == null) return false;
    if (this.from == null) {
      if (Math.hypot(x - this.#x0, y - this.#y0) <= slop) return false;
      this.from = this.#on;
    }
    this.to = sideAt(x, y, this.to ?? this.#on, wide);
    return true;
  }

  /** The side it is dropped at; null: it was not held. */
  up() {
    const to = this.to;
    this.cancel();
    return to;
  }

  cancel() { this.#on = null; this.from = null; this.to = null; }
}
