// ported from android/app/src/test/java/com/kepyur/app/PictureSlidersTest.kt (what is touched: the page's own elements)
import { test, expect } from 'vitest';
import { SLIDER_L, SLIDER_R, SLIDER_H, SliderDrag, lookAt, phoneRowY, rowsAt } from './sliders.js';
import { hudLayout, phoneFit } from './hudlayout.js';

test('values_step_and_catch_at_zero', () => {
  expect([0, 3.9, 4, 7, -5, 140, -140].map(lookAt)).toEqual([0, 0, 5, 5, -5, 100, -100]);
  for (let v = -100; v <= 100; v += 5) expect(lookAt(v)).toBe(v); // a touch alone changes nothing
});
test('a_finger_that_only_rolls_changes_nothing', () => {
  const d = new SliderDrag(0, 10, 700);
  for (const x of [703, 695, 707]) expect(d.at(x, 8)).toBe(10);
});
test('a_drag_counts_from_where_it_began_to_move', () => {
  const d = new SliderDrag(0, 10, 700);
  expect([709, 720, 709, 500].map((x) => d.at(x, 8))).toEqual([10, 20, 10, -100]);
});

function clearRows(sizes) {
  for (const [w, h] of sizes) for (const pos of ['left', 'right', 'top', 'bottom']) for (const wide of [false, true]) {
    const f = phoneFit(w, h, wide), l = hudLayout(pos, 2, wide, f), at = `${w} x ${h} ${pos} ${wide}`;
    const at0 = rowsAt(pos, f, l.readout), k = at0.scale;
    for (let i = 0; i <= 3; i++) {
      const row = { l: at0.l, t: at0.t + 54 * i * k, r: at0.l + (SLIDER_R - SLIDER_L) * k, b: at0.t + (54 * i + SLIDER_H) * k };
      expect(row.l >= f.visible.l && row.r <= f.visible.r, at).toBe(true);
      expect(row.t >= f.visible.t && row.b <= f.visible.b, at).toBe(true);
      expect(row.l < l.readout.r && l.readout.l < row.r && row.t < l.readout.b && l.readout.t < row.b, at).toBe(false);
      expect(row.t < l.pillTop + l.pillH && l.pillTop < row.b, at).toBe(false);
    }
  }
}
test('rows_are_clear_of_the_hud_and_the_pill', () => clearRows([[880, 400], [800, 360]]));
test('sliders_are_clear_of_the_hud_and_the_pill_in_a_laptops_windows', () =>
  clearRows([[1920, 1080], [1280, 800], [960, 1080], [640, 800], [960, 540], [640, 400]]));

test('on_a_phone_the_rows_are_where_the_phone_has_them', () => {
  for (const [w, h] of [[880, 400], [800, 360]]) for (const pos of ['left', 'right', 'top', 'bottom']) {
    const f = phoneFit(w, h, false);
    expect(rowsAt(pos, f, hudLayout(pos, 2, false, f).readout)).toEqual({ l: SLIDER_L, t: phoneRowY(pos, 0) - SLIDER_H / 2, scale: 1 });
  }
});
test('rows_with_no_hud_stay_in_the_middle', () => expect(rowsAt('left', phoneFit(640, 800, false), null).l).toBe(SLIDER_L));
test('rows_stay_readable', () => { // the narrowest: a 4:3 window or a taller one, the HUD at a side
  const f = phoneFit(640, 800, false);
  expect(rowsAt('left', f, hudLayout('left', 2, false, f).readout).scale).toBeGreaterThan(0.8);
});
