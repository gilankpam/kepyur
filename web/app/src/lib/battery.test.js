import { test, expect } from 'vitest';
import { batteryShown, watchBattery } from './battery.js';

test('a_charged_one_on_its_charger_is_not_shown', () => {
  expect(batteryShown({ level: 0.87, charging: true })).toBe(87);
  expect(batteryShown({ level: 1, charging: false })).toBe(100);
  expect(batteryShown({ level: 1, charging: true })).toBeNull(); // also what a PC without one says
});

const tick = () => new Promise((r) => setTimeout(r, 0));

test('it_is_followed_until_stopped', async () => {
  const b = Object.assign(new EventTarget(), { level: 0.5, charging: false });
  const got = [];
  const stop = watchBattery((v) => got.push(v), { getBattery: async () => b });
  await tick();
  b.level = 0.49; b.dispatchEvent(new Event('levelchange'));
  b.charging = true; b.dispatchEvent(new Event('chargingchange'));
  stop();
  b.level = 0.48; b.dispatchEvent(new Event('levelchange'));
  expect(got).toEqual([50, 49, 49]);
});

test('a_browser_that_does_not_tell_shows_none', async () => {
  const got = [];
  watchBattery((v) => got.push(v), {})();
  watchBattery((v) => got.push(v), { getBattery: () => Promise.reject(new Error('NotAllowedError')) });
  await tick();
  expect(got).toEqual([]);
});

test('stopped_before_the_browser_answered_it_says_nothing', async () => {
  const got = [];
  watchBattery((v) => got.push(v), { getBattery: async () => Object.assign(new EventTarget(), { level: 0.5, charging: false }) })();
  await tick();
  expect(got).toEqual([]);
});
