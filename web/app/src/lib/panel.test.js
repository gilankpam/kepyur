// ported from android/app/src/test/java/com/kepyur/app/PanelTest.kt, case for case
import { test, expect } from 'vitest';
import { isStale } from './panel.js';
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
