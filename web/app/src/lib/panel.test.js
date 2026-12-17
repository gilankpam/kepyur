// ported from android/app/src/test/java/com/kepyur/app/PanelTest.kt, case for case
import { test, expect } from 'vitest';
import { rowState, panelRows, countText } from './panel.js';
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

const w = (mhz) =>
  ({ mhz, name: 'R4', locked: true, fps: 60, bars: 3, antennas: 1, latencyMs: 20, dropped: 0, usb: 'ok' });

test('panel_rows_watched_not_listed', () => {
  const rows = panelRows([], w(5769.0));
  expect(rows.length).toBe(1);
  expect(rows[0]).toEqual({ mhz: 5769.0, name: 'R4', std: '', bars: 3, ageS: 0 });
});

test('panel_rows_watched_listed_no_duplicate', () => {
  const ps = [p(3), { mhz: 5769.0, name: 'R4', std: 'PAL', bars: 2, ageS: 1 }];
  expect(panelRows(ps, w(5770.0))).toBe(ps);
});

test('panel_rows_nothing', () => {
  expect(panelRows([], null)).toEqual([]);
  expect(panelRows([p(3)], null)).toEqual([p(3)]);
});

test('count_text', () => {
  expect(countText('scan', 3)).toBe('3 found so far');
  expect(countText('watch', 5)).toBe('5 found');
  expect(countText('idle', 0)).toBe('0 found');
});
