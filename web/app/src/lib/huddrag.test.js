// ported from android/app/src/test/java/com/kepyur/app/HudDragTest.kt; which finger counts is the browser's pointer capture here
import { test, expect } from 'vitest';
import { HudDrag, sideAt } from './huddrag.js';

const box = { l: 292, t: 420, r: 425, b: 660 };
function held() {
  const d = new HudDrag();
  d.down(350, 500, box, 'left');
  expect(d.move(1100, 540, 8, false)).toBe(true);
  return d;
}

test('a_drag_changes_the_side', () => {
  const d = held();
  expect([d.from, d.to]).toEqual(['left', 'right']); expect(d.up()).toBe('right');
  expect([d.from, d.to]).toEqual([null, null]);
});
test('a_tap_is_not_a_drag', () => {
  const d = new HudDrag();
  d.down(350, 500, box, 'left');
  expect(d.move(354, 503, 8, false)).toBe(false); expect(d.up()).toBeNull();
});
test('a_drag_back_near_the_start_is_still_one', () => {
  const d = held();
  expect(d.move(351, 500, 8, false)).toBe(true); expect(d.up()).toBe('left');
});
test('beside_the_hud_is_not_on_it', () => {
  const d = new HudDrag();
  d.down(600, 500, box, 'left');
  expect(d.move(1100, 540, 8, false)).toBe(false); expect(d.up()).toBeNull();
});
test('a_hidden_hud_is_not_grabbed', () => {
  const d = new HudDrag();
  d.down(350, 500, null, 'left');
  expect(d.move(1100, 540, 8, false)).toBe(false);
});
test('cancelled_it_is_dropped_nowhere', () => {
  const d = held();
  d.cancel();
  expect(d.from).toBeNull(); expect(d.up()).toBeNull(); expect(d.move(720, 340, 8, false)).toBe(false);
});
test('after_a_cancel_the_next_press_works', () => {
  const d = held();
  d.cancel();
  d.down(350, 500, box, 'left');
  expect(d.move(720, 340, 8, false)).toBe(true); expect([d.from, d.to]).toEqual(['left', 'top']);
});
test('sides', () => {
  expect(sideAt(720, 350, 'left', false)).toBe('top'); expect(sideAt(720, 730, 'left', false)).toBe('bottom');
  expect(sideAt(300, 540, 'top', false)).toBe('left'); expect(sideAt(1100, 540, 'top', true)).toBe('right');
  for (const p of ['left', 'right', 'top', 'bottom']) expect(sideAt(730, 545, p, false)).toBe(p);
});
