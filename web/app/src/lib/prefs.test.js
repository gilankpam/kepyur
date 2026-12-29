// Prefs.kt's keys and defaults over localStorage (kepyur.<key>), plus what a browser's storage can throw at it
import { test, expect } from 'vitest';
import { makePrefs, analogRateFrom, rateSel, analogRateLabel } from './prefs.js';

function memory(init = {}) {
  const m = new Map(Object.entries(init));
  return { getItem: (k) => (m.has(k) ? m.get(k) : null), setItem: (k, v) => m.set(k, String(v)), removeItem: (k) => m.delete(k), m };
}

test('defaults', () => {
  const p = makePrefs(memory());
  expect([p.diversity, p.readout, p.readoutPos, p.last, p.recent]).toEqual(['combine', true, 'left', null, []]);
});

test('round_trip', () => {
  const s = memory();
  const p = makePrefs(s);
  p.diversity = 'best'; p.readout = false; p.readoutPos = 'bottom';
  expect([p.stabilize, p.ridge]).toEqual([false, false]);
  p.stabilize = p.ridge = true;
  p.remember({ hz: 5658e6 });
  p.remember({ hz: 5695e6 });
  const q = makePrefs(s);
  expect([q.diversity, q.readout, q.readoutPos]).toEqual(['best', false, 'bottom']);
  expect([q.stabilize, q.ridge]).toEqual([true, true]);
  expect(q.last).toEqual({ hz: 5695e6 });
  expect(q.recent).toEqual([{ hz: 5695e6 }, { hz: 5658e6 }]);
});

// an older version kept the last channel's video system too ("last_kind", 1 = the other system): its frequency is kept
test('last_from_an_older_version', () => {
  const p = makePrefs(memory({ 'kepyur.last_hz': '5658000000', 'kepyur.last_kind': '1', 'kepyur.recent': '"5658000000:1,5695000000:0"' }));
  expect(p.last).toEqual({ hz: 5658e6 });
  expect(p.recent).toEqual([{ hz: 5658e6 }, { hz: 5695e6 }]);
});

test('prefs_survive_throwing_storage', () => {
  const boom = () => { throw new Error('SecurityError'); };
  const p = makePrefs({ getItem: boom, setItem: boom, removeItem: boom });
  expect([p.stabilize, p.diversity, p.readout, p.readoutPos, p.last, p.recent]).toEqual([false, 'combine', true, 'left', null, []]);
  expect(() => { p.stabilize = true; p.remember({ hz: 5658e6 }); }).not.toThrow();
  expect(makePrefs(null).readout).toBe(true); // no storage at all
});

test('prefs_garbage_falls_back', () => {
  const p = makePrefs(memory({
    'kepyur.readout_pos': '"sideways"', 'kepyur.diversity': '"x"', 'kepyur.recent': '{not json',
    'kepyur.stabilize': '"yes"', 'kepyur.last_hz': '"abc"', 'kepyur.last_kind': '0',
  }));
  expect(p.readoutPos).toBe('left');
  expect(p.diversity).toBe('combine');
  expect(p.recent).toEqual([]);
  expect(p.stabilize).toBe(false);
  expect(p.last).toBeNull();
});

test('old_lastMhz_migrates_once', () => {
  const s = memory({ 'kepyur.lastMhz': '5800' });
  const p = makePrefs(s);
  expect(p.last).toEqual({ hz: 5800e6 });
  expect(s.m.has('kepyur.lastMhz')).toBe(false);
  // a later write wins over nothing left to migrate
  p.remember({ hz: 5658e6 });
  expect(makePrefs(s).last).toEqual({ hz: 5658e6 });
});

test('blocked_storage_property_is_no_storage', async () => {
  const { browserStorage } = await import('./prefs.js');
  // Chrome with site data blocked: reading localStorage itself throws
  const g = { get localStorage() { throw new DOMException('denied', 'SecurityError'); } };
  expect(browserStorage(g)).toBeNull();
  expect(makePrefs(browserStorage(g)).readout).toBe(true);
  const ls = { getItem: () => null };
  expect(browserStorage({ localStorage: ls })).toBe(ls);
});

// Analog rate: what was stored wins; before it was ever stored, the old "Analog at 40 MS/s" on means Auto, off 20
test('analog_rate_from_old_switch', () => {
  expect(analogRateFrom(null, null)).toBe('20');
  expect(analogRateFrom(null, false)).toBe('20');
  expect(analogRateFrom(null, true)).toBe('auto');
  expect(analogRateFrom('10', true)).toBe('10');
  expect(analogRateFrom('bogus', null)).toBe('20');
});

test('rate_sel_of_each_choice', () => {
  expect(['10', '20', '40', 'auto'].map(rateSel)).toEqual([3, 2, 1, -1]);
});

test('auto_shows_the_rate_in_use', () => {
  expect(analogRateLabel('auto', 20)).toBe('Auto (20 MS/s)');
  expect(analogRateLabel('auto', 0)).toBe('');
  expect(analogRateLabel('40', 40)).toBe('');
});

test('analog_rate_migrates_rate40', () => {
  expect(makePrefs(memory()).analogRate).toBe('20');
  const s = memory({ 'kepyur.rate40': 'true' });
  const p = makePrefs(s);
  expect(p.analogRate).toBe('auto');
  p.analogRate = '10';
  expect(makePrefs(s).analogRate).toBe('10');
});

test('new_prefs_defaults', () => {
  const s = memory();
  const p = makePrefs(s);
  expect([p.layout, p.startWindows, p.fillWindows, p.lowBand, p.session]).toEqual(['grid', 'one', true, false, []]);
  p.layout = 'focus'; p.startWindows = 'last'; p.fillWindows = false; p.lowBand = true; p.session = [5800e6, null];
  const q = makePrefs(s);
  expect([q.layout, q.startWindows, q.fillWindows, q.lowBand, q.session]).toEqual(['focus', 'last', false, true, [5800e6, null]]);
});

test('session_rejects_bad_values', () => {
  expect(makePrefs(memory({ 'kepyur.session': '"x"' })).session).toEqual([]);
  expect(makePrefs(memory({ 'kepyur.session': '[1,2,3,4,5]' })).session).toEqual([1, 2, 3, 4]);
  expect(makePrefs(memory({ 'kepyur.layout': '"x"', 'kepyur.start_windows': '3' })).layout).toBe('grid');
});

test('pictures_one_for_each_window', () => {
  const s = memory();
  const p = makePrefs(s), plain = { brightness: 0, contrast: 0, saturation: 0, wide: false };
  expect(p.pictures).toEqual([]);
  p.pictures = [plain, { brightness: 35, contrast: -20, saturation: 100, wide: true }];
  expect(makePrefs(s).pictures).toEqual([plain, { brightness: 35, contrast: -20, saturation: 100, wide: true }]);
});

test('a_bad_picture_is_held', () => {
  const at = (v) => makePrefs(memory({ 'kepyur.pictures': v })).pictures;
  expect(['["abc"]', '[{"brightness":"abc"}]', '[{"brightness":500}]', '[{"brightness":-500}]', '[{"brightness":12.6}]', '[null]'].map((v) => at(v)[0].brightness)).toEqual([0, 0, 100, -100, 13, 0]);
  expect(at('[{"wide":"yes"}]')[0].wide).toBe(false);
  expect(at('{"brightness":3}')).toEqual([]); expect(at('oops')).toEqual([]);
  expect(at('[1,2,3,4,5]').length).toBe(4);
});
