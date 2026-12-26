import { test, expect } from 'vitest';
import { flushSync } from 'svelte';
import { createApp } from './app.svelte.js';
import { createRadio } from './radio.js';
import { makePrefs } from './prefs.js';
import { fakeWorker, fakeUsb } from './fakeworker.js';

// a command writes the app's log, which is state: an effect that asks for a picture must not depend on that
test('an_effect_asks_for_a_picture_once', () => {
  const worker = fakeWorker({ replies: { snapshot: 'AAAA' } });
  const store = { getItem: () => null, setItem() {}, removeItem() {} };
  const app = createApp({ radio: createRadio(worker), usb: fakeUsb(1), prefs: makePrefs(store), now: () => 0 });
  const stop = $effect.root(() => { $effect(() => { app.snapshot(5); }); });
  flushSync();
  expect(worker.sent).toEqual(['snapshot 5']);
  stop();
});
