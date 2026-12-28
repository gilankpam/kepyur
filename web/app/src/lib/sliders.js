// PictureSliders.kt: the rules of the sliders over the picture, in the sheet's units (hudlayout.js). A change goes in both.
export const SLIDER_L = 500, SLIDER_R = 940, SLIDER_H = 48; // a row's ends and height
export const SLIDER_STEP = 1.1; // units along the line for 1 of the value

/** A slider's value: in steps of 5, and it catches at 0. */
export const lookAt = (v) => (Math.abs(v) < 4 ? 0 : Math.round(Math.min(Math.max(v, -100), 100) / 5) * 5);

/** A pointer on slider i at x0, whose value was `from`: it counts from where it began to move, so a click alone, or one
 *  that rolls a little, changes nothing. */
export class SliderDrag {
  #from;
  #x0;
  #start = null; // null: not moved yet

  constructor(i, from, x0) { this.i = i; this.#from = from; this.#x0 = x0; }

  at(x, slop) {
    if (this.#start == null) {
      if (Math.abs(x - this.#x0) <= slop) return this.#from;
      this.#start = x;
    }
    return lookAt(this.#from + (x - this.#start) / SLIDER_STEP);
  }
}

/** The middle of a row, the ratio's after the look's three: clear of the HUD and of the pill opposite it. */
export const phoneRowY = (pos, i) => (pos === 'top' ? 482 : pos === 'bottom' ? 435 : 536) + 54 * i;

/** Where the rows go together: their left and top, and how much smaller they are. The page's own: a window is often too
 *  narrow for them and a HUD at a side (readout; null: not shown), so they make room for it. */
export function rowsAt(pos, fit, readout) {
  const lo = (readout && pos === 'left' ? readout.r : fit.visible.l) + 9;
  const hi = (readout && pos === 'right' ? readout.l : fit.visible.r) - 9;
  const w = SLIDER_R - SLIDER_L;
  const scale = Math.min(1, (hi - lo) / w);
  return { l: Math.max(lo, Math.min(SLIDER_L, hi - w * scale)), t: phoneRowY(pos, 0) - SLIDER_H / 2, scale };
}
