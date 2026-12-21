// The window rules: rate, grid and focus layouts, which pilot an idle window takes, who else watches a channel
import { test, expect } from 'vitest';
import { effectiveRate, rateControl, gridLayout, fillAssignments, watchersOf, scanHeader } from './windows.js';

test('rate_is_10_with_two_or_more', () => {
  expect(effectiveRate('40', 1)).toBe('40');
  expect(effectiveRate('auto', 2)).toBe('10');
  expect(effectiveRate('20', 4)).toBe('10');
});

test('rate_control_state', () => {
  expect(rateControl('40', 1)).toEqual({ disabled: false, value: '40', note: null });
  expect(rateControl('auto', 2)).toEqual({ disabled: true, value: '10', note: '10 MS/s while 2 or more windows are open' });
  expect(rateControl('20', 4)).toEqual({ disabled: true, value: '10', note: '10 MS/s while 2 or more windows are open' });
});

test('grid_two_side_by_side', () => {
  const g = gridLayout(2, 0, null);
  expect(g.cells).toEqual([{ col: '1', row: '1' }, { col: '2', row: '1' }]);
  expect(g.slot).toBe(false);
});

test('grid_three_with_free_slot', () => {
  const g = gridLayout(3, 1, null);
  expect(g.cells[2]).toEqual({ col: '1', row: '2' });
  expect(g.slot).toBe(true);
});

test('grid_three_without_free', () => {
  const g = gridLayout(3, 0, null);
  expect(g.cells[2]).toEqual({ col: '1 / 3', row: '2' });
  expect(g.slot).toBe(false);
});

test('grid_one_and_four', () => {
  expect(gridLayout(1, 3, null).cells).toEqual([{ col: '1', row: '1' }]);
  expect(gridLayout(4, 0, null).cells[3]).toEqual({ col: '2', row: '2' });
});

test('grid_focus_second_of_four', () => {
  const g = gridLayout(4, 0, 1);
  expect(g.cols).toBe('minmax(0, 3fr) minmax(0, 1fr)');
  expect(g.cells[1]).toEqual({ col: '1', row: '1 / 4' });
  expect(g.cells.map((c) => c.col)).toEqual(['2', '1', '2', '2']);
  expect(g.cells.map((c) => c.row)).toEqual(['1', '1 / 4', '2', '3']);
  expect(g.slot).toBe(false);
});

const pilots = [{ mhz: 5769, bars: 5 }, { mhz: 5658, bars: 4 }, { mhz: 5800, bars: 3 }];

test('fill_gives_strongest_unwatched_to_idle_in_order', () => {
  const w = [{ id: 1, idle: false, hz: 5769e6 }, { id: 2, idle: true, hz: null }, { id: 3, idle: true, hz: null }];
  expect(fillAssignments(pilots, w)).toEqual([{ id: 2, hz: 5658e6 }, { id: 3, hz: 5800e6 }]);
});

test('fill_skips_pilots_within_4_mhz_of_each_other', () => {
  const w = [{ id: 1, idle: true, hz: null }, { id: 2, idle: true, hz: null }];
  expect(fillAssignments([{ mhz: 5800, bars: 5 }, { mhz: 5803, bars: 4 }, { mhz: 5840, bars: 2 }], w)).toEqual([{ id: 1, hz: 5800e6 }, { id: 2, hz: 5840e6 }]);
});

test('fill_never_touches_a_watching_window', () => {
  expect(fillAssignments(pilots, [{ id: 1, idle: false, hz: 5700e6 }])).toEqual([]);
});

test('fill_with_too_few_pilots_leaves_the_rest_idle', () => {
  const w = [{ id: 1, idle: true, hz: null }, { id: 2, idle: true, hz: null }];
  expect(fillAssignments([{ mhz: 5800, bars: 5 }], w)).toEqual([{ id: 1, hz: 5800e6 }]);
});

test('watchers_excludes_self', () => {
  const w = [{ n: 1, hz: 5800e6 }, { n: 2, hz: 5800.5e6 }, { n: 3, hz: 5840e6 }, { n: 4, hz: null }];
  expect(watchersOf(5800e6, w, 1)).toEqual([2]);
  expect(watchersOf(5800e6, w, null)).toEqual([1, 2]);
});

test('on_air_count_and_filled_text', () => {
  const pilots = [{ mhz: 5658 }, { mhz: 5800 }];
  const windows = [{ n: 1, hz: null }, { n: 2, hz: 5658e6 }, { n: 3, hz: 5800e6 }];
  expect(scanHeader(pilots, windows)).toEqual({ onAir: 2, filled: '2 of 3 windows filled' });
  expect(scanHeader([], [{ n: 1, hz: null }, { n: 2, hz: null }])).toEqual({ onAir: 0, filled: '0 of 2 windows filled' });
});
