// public/pin.js: the worker's {t:'only'} pin, the one adapter libusb is shown
import { test, expect } from 'vitest';
import { OURS, pinOf, shown } from '../../public/pin.js';
import { ADAPTERS } from './app.svelte.js';

const T4U = { vendorId: 0x2357, productId: 0x0115 }, MOUSE = { vendorId: 0x046d, productId: 0xc077 };
const RTL_8812CU = { vendorId: 0x0bda, productId: 0xc812 }; // wsdr_bulkin's list has it, the page's does not

test('the_worker_counts_the_pages_adapters', () => {
  expect(OURS.map(([vendorId, productId]) => ({ vendorId, productId }))).toEqual(ADAPTERS);
});

test('the_index_counts_only_the_pages_adapters', () => {
  const a = { ...T4U }, b = { ...T4U };
  expect(pinOf([MOUSE, a, RTL_8812CU, b], 1)).toBe(b);
  expect(pinOf([a], 1)).toBeUndefined(); // gone since: nothing shown
  expect(shown([a], pinOf([a], 1))).toEqual([]);
});

test('null_shows_all', () => {
  const all = [{ ...T4U }, { ...T4U }];
  expect(pinOf(all, null)).toBeNull();
  expect(shown(all, null)).toBe(all);
});

test('the_pinned_adapter_survives_another_being_unplugged', () => {
  const a = { ...T4U }, b = { ...T4U };
  const pin = pinOf([a, b], 1);
  expect(shown([a, b], pin)).toEqual([b]);
  expect(shown([b], pin)).toEqual([b]); // window 1's adapter unplugged: index 1 no longer exists, b is still b
});

test('a_re_enumerated_adapter_is_not_the_pinned_one', () => {
  const a = { ...T4U }, b = { ...T4U };
  const pin = pinOf([a, b], 0);
  expect(shown([{ ...T4U }, b], pin)).toEqual([]); // a replugged (a new object): not taken for a, nor b instead
});
