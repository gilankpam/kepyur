// The keyboard in place of Android's touch: F full screen, S stats (the hovered or only window), Esc closes the top dialog
import { test, expect } from 'vitest';
import { keyAction } from './keys.js';

const k = (key, mods = {}) => ({ key, ctrlKey: false, metaKey: false, altKey: false, ...mods });

test('f_is_fullscreen_any_case', () => {
  expect(keyAction(k('f'), { dialogOpen: false, running: false })).toBe('fullscreen');
  expect(keyAction(k('F'), { dialogOpen: false, running: true })).toBe('fullscreen');
});

test('c_does_nothing_now', () => {
  expect(keyAction(k('c'), { dialogOpen: false, running: true })).toBeNull(); // the channel panel is gone
});

test('s_is_stats_only_running_without_a_dialog', () => {
  expect(keyAction(k('s'), { dialogOpen: false, running: true })).toBe('stats');
  expect(keyAction(k('s'), { dialogOpen: true, running: true })).toBeNull();
  expect(keyAction(k('s'), { dialogOpen: false, running: false })).toBeNull();
});

test('escape_closes', () => {
  expect(keyAction(k('Escape'), { dialogOpen: true, running: true })).toBe('close');
});

test('modifiers_pass_through', () => {
  for (const m of ['ctrlKey', 'metaKey', 'altKey']) expect(keyAction(k('f', { [m]: true }), { dialogOpen: false, running: true })).toBeNull();
});

test('keys_in_a_dialog_do_nothing_but_escape', () => {
  expect(keyAction(k('f'), { dialogOpen: true, running: true })).toBeNull();
  expect(keyAction(k('c'), { dialogOpen: true, running: true })).toBeNull();
});

test('h_is_the_hud_only_running_without_a_dialog', () => {
  expect(keyAction(k('h'), { dialogOpen: false, running: true })).toBe('hud');
  expect(keyAction(k('H'), { dialogOpen: false, running: true })).toBe('hud');
  expect(keyAction(k('h'), { dialogOpen: true, running: true })).toBeNull();
  expect(keyAction(k('h'), { dialogOpen: false, running: false })).toBeNull();
});
