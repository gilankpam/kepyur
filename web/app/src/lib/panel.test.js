// ported from android/app/src/test/java/com/kepyur/app/PanelTest.kt, case for case
import { test, expect } from 'vitest';
import { isStale, rowKey } from './panel.js';
import { diversityFrom } from './prefs.js';

test('diversity_first_read', () => {
  expect(diversityFrom(null, null)).toBe('combine');
  expect(diversityFrom(null, true)).toBe('combine');
  expect(diversityFrom(null, false)).toBe('best');
  expect(diversityFrom('best', true)).toBe('best');
  expect(diversityFrom('combine', false)).toBe('combine');
  expect(diversityFrom('sideways', false)).toBe('combine'); // unknown: the default
});

const p = (age) => ({ mhz: 5695.0, name: 'R2', std: 'NTSC', bars: 3, ageS: age });

test('a_picture_is_old_after_15_s', () => {
  expect([3, 15, 16, 30].map((s) => isStale(p(s)))).toEqual([false, false, true, true]);
});

test('a_row_stays_as_the_measured_carrier_moves', () => { // the simulator's R4 on four passes: a new key is a new, empty picture
  expect(new Set([5769.15, 5769.16, 5769.14, 5769.13].map((mhz) => rowKey({ mhz }))).size).toBe(1);
  expect(rowKey({ mhz: 5769.15 })).not.toBe(rowKey({ mhz: 5773.2 })); // the closest two listed channels can be
});
