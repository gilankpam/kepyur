// ported from android/app/src/test/java/com/kepyur/app/PanelTest.kt, case for case
import { test, expect } from 'vitest';
import { rowState } from './panel.js';
import { diversityFrom } from './prefs.js';
import { Tone } from './tone.js';

test('diversity_first_read', () => {
  expect(diversityFrom(null, null)).toBe('combine');
  expect(diversityFrom(null, true)).toBe('combine');
  expect(diversityFrom(null, false)).toBe('best');
  expect(diversityFrom('best', true)).toBe('best');
  expect(diversityFrom('combine', false)).toBe('combine');
  expect(diversityFrom('sideways', false)).toBe('combine'); // unknown: the default
});

const p = (age) => ({ mhz: 5695.0, name: 'R2', std: 'NTSC', bars: 3, ageS: age });

test('row_state_watching_live_stale', () => {
  expect(rowState(p(3), false)).toEqual(['Live', Tone.MUTED]);
  expect(rowState(p(15), false)).toEqual(['Live', Tone.MUTED]);
  expect(rowState(p(30), false)).toEqual(['seen 30s ago', Tone.CAUTION]);
  expect(rowState(p(30), true)).toEqual(['Watching', Tone.ACCENT]);
});
