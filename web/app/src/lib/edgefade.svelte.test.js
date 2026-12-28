// EdgeFade.kt's rules: how the glow comes, is held and goes (the light itself is CSS)
import { test, expect, vi, beforeEach, afterEach } from 'vitest';
import { createFade } from './edgefade.svelte.js';
import { Tone } from './tone.js';

beforeEach(() => vi.useFakeTimers());
afterEach(() => vi.useRealTimers());

test('a_warning_is_held_2_s_then_fades', () => {
  const f = createFade();
  f.show(Tone.CRITICAL, true);
  expect([f.tone, f.on, f.ms]).toEqual([Tone.CRITICAL, true, 150]);
  f.show(Tone.NONE, false);
  vi.advanceTimersByTime(1999);
  expect([f.tone, f.on]).toEqual([Tone.CRITICAL, true]);
  f.show(Tone.NONE, false); // a status every 250 ms: the hold is not begun again
  vi.advanceTimersByTime(1);
  expect([f.tone, f.on, f.ms]).toEqual([Tone.CRITICAL, false, 600]);
  vi.advanceTimersByTime(600);
  expect(f.tone).toBe(Tone.NONE); // nothing left to animate
});

test('it_pulses_until_it_has_faded', () => {
  const f = createFade();
  f.show(Tone.CAUTION, true); f.show(Tone.NONE, false);
  vi.advanceTimersByTime(1999);
  expect(f.pulse).toBe(true);
});

test('picture_back_is_not_held', () => {
  const f = createFade();
  f.show(Tone.ACCENT, false); f.show(Tone.NONE, false);
  expect([f.on, f.pulse]).toEqual([false, false]);
});

test('a_new_warning_ends_the_hold', () => {
  const f = createFade();
  f.show(Tone.CRITICAL, true); f.show(Tone.NONE, false);
  vi.advanceTimersByTime(1000);
  f.show(Tone.CAUTION, true);
  vi.advanceTimersByTime(5000);
  expect([f.tone, f.on]).toEqual([Tone.CAUTION, true]);
});

test('a_warning_while_it_fades_stays', () => {
  const f = createFade();
  f.show(Tone.CRITICAL, true); f.show(Tone.NONE, false);
  vi.advanceTimersByTime(2300);
  f.show(Tone.CRITICAL, true);
  vi.advanceTimersByTime(5000);
  expect([f.tone, f.on]).toEqual([Tone.CRITICAL, true]);
});

test('stopped_nothing_is_left_waiting', () => {
  const f = createFade();
  f.show(Tone.CRITICAL, true); f.show(Tone.NONE, false); f.stop();
  expect(vi.getTimerCount()).toBe(0);
});
