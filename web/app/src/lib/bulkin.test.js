// SPDX-License-Identifier: GPL-2.0-only
// wifi-sdr's web/site/wsdr_bulkin.js, the stream's bulk-IN reader, against a fake adapter
import { test } from 'vitest';
import assert from 'node:assert/strict';
import { ADAPTERS, wsdrBulkIn } from '../../../../third_party/wifi-sdr/web/site/wsdr_bulkin.js';

const BYTES = 64, RING = 256, DEPTH = 128;
const CTL = 0, DONE = 64, LEN = DONE + RING * 4, STATUS = LEN + RING * 4, BUF = STATUS + RING * 4;
const tick = (ms = 0) => new Promise((r) => setTimeout(r, ms));

// aborts: releaseInterface ends the pending reads (the WebUSB spec); limit: reads the browser has memory for
function setup({ aborts = true, limit = Infinity } = {}) {
  const heap = new SharedArrayBuffer(BUF + RING * BYTES);
  const M = { HEAP32: new Int32Array(heap), HEAPU8: new Uint8Array(heap) };
  const dev = {
    vendorId: ADAPTERS[0][0], productId: ADAPTERS[0][1], opened: true, queue: [], releases: 0,
    transferIn() {
      return new Promise((ok, no) => {
        if (this.queue.length >= limit) return setTimeout(() => no(new Error('no memory')), 5);
        this.queue.push({ ok, no });
      });
    },
    async releaseInterface() {
      this.releases++;
      if (aborts) for (const t of this.queue.splice(0)) t.no(new Error('aborted'));
    },
    async claimInterface() {},
    async clearHalt() {},
  };
  Object.defineProperty(globalThis, 'navigator', { configurable: true, value: { usb: { getDevices: async () => [dev] } } });
  const logs = [];
  const reader = wsdrBulkIn(() => M, (l) => logs.push(l));
  let head = 0;
  const packet = (n) => ({ status: 'ok', data: new DataView(new Uint32Array([n]).buffer) });
  return {
    dev, logs, packet,
    inflight: () => M.HEAP32[CTL / 4 + 2],
    async start() {
      head = 0;
      M.HEAP32.fill(0, 0, BUF / 4);
      reader.wsdrBulkStart(CTL, DONE, LEN, STATUS, BUF, RING, DEPTH, BYTES);
      while (!Atomics.load(M.HEAP32, CTL / 4 + 1)) await tick();
    },
    async stop() {
      reader.wsdrBulkStop(CTL);
      while (!Atomics.load(M.HEAP32, CTL / 4)) await tick(1);
    },
    // the stream's side: what has landed, in slot order ('error': a slot with status 1)
    read(max = Infinity) {
      const got = [];
      for (; got.length < max; head++) {
        const k = head % RING;
        if (!Atomics.load(M.HEAP32, DONE / 4 + k)) break;
        got.push(M.HEAP32[STATUS / 4 + k] ? 'error' : new DataView(heap).getUint32(BUF + k * BYTES, true));
        Atomics.store(M.HEAP32, DONE / 4 + k, 0);
        Atomics.notify(M.HEAP32, DONE / 4 + k);
      }
      return got;
    },
  };
}
const range = (a, b) => Array.from({ length: b - a }, (_, i) => a + i);

test('reads that settle out of order land in the order they were posted', async () => {
  const s = setup();
  await s.start();
  const got = [];
  for (let n = 0; n < 1000; n += 10) {
    const batch = s.dev.queue.splice(0, 10).map((t, i) => [t, n + i]);
    [batch[3], batch[7]] = [batch[7], batch[3]];
    for (const [t, v] of batch) { t.ok(s.packet(v)); await null; await null; }
    await tick();
    got.push(...s.read());
  }
  assert.deepEqual(got, range(0, 1000));
  assert.equal(s.dev.queue.length, DEPTH);
});

test('reads the browser does not abort take the next run\'s first packets', async () => {
  const s = setup({ aborts: false });
  await s.start();
  await s.stop();
  assert.equal(s.dev.queue.length, DEPTH);
  s.dev.queue.shift().ok(s.packet(9999)); // between two runs: nobody's
  await tick();
  await s.start();
  assert.equal(s.dev.queue.length, DEPTH);
  for (const n of range(0, 300)) { s.dev.queue.shift().ok(s.packet(n)); if (n % 50 === 49) await tick(); if (n === 149) assert.deepEqual(s.read(), range(0, 150)); }
  await tick();
  assert.deepEqual(s.read(), range(150, 300));
  const { releases } = s.dev;
  const t0 = performance.now();
  await s.stop();
  assert.equal(s.dev.releases, releases); // known not to help here: no wait for it
  assert.ok(performance.now() - t0 < 200);
});

test('reads the browser aborts are gone, and the next run posts its own', async () => {
  const s = setup();
  await s.start();
  await s.stop();
  assert.equal(s.dev.releases, 1);
  assert.equal(s.dev.queue.length, 0);
  await s.start();
  assert.equal(s.dev.queue.length, DEPTH);
  s.dev.queue.shift().ok(s.packet(5));
  await tick();
  assert.deepEqual(s.read(), [5]);
});

test('a carried read that fails is posted again; the run\'s own failure ends it', async () => {
  const s = setup({ aborts: false });
  await s.start();
  await s.stop();
  await s.start();
  s.dev.queue.shift().no(new Error('late abort'));
  s.dev.queue.shift().ok(s.packet(1));
  await tick();
  assert.deepEqual(s.read(), [1]);
  assert.equal(s.dev.queue.length, DEPTH);
  for (const t of s.dev.queue.splice(0)) t.no(new Error('unplugged'));
  await tick(5);
  for (const t of s.dev.queue.splice(0)) t.no(new Error('unplugged'));
  await tick(5);
  assert.deepEqual(s.read(), ['error']);
});

test('a first read of a replaced adapter object that fails later costs the new run nothing', async () => {
  const s = setup({ aborts: false });
  await s.start();
  const old = s.dev;
  old.opened = false; // replugged: the browser hands out a new device object
  const dev = { ...old, opened: true, queue: [], releases: 0 };
  Object.defineProperty(globalThis, 'navigator', { configurable: true, value: { usb: { getDevices: async () => [dev] } } });
  await s.start();
  assert.equal(dev.queue.length, DEPTH);
  old.queue.shift().no(new Error('device gone'));
  await tick(5);
  for (const n of range(0, DEPTH)) dev.queue.shift().ok(s.packet(n));
  await tick(5);
  assert.deepEqual(s.read(), range(0, DEPTH));
  assert.equal(s.inflight(), DEPTH);
  assert.equal(dev.queue.length, DEPTH);
});

test('a first batch that runs out of memory keeps what it got', async () => {
  const s = setup({ limit: 100 });
  await s.start();
  await tick(30);
  assert.equal(s.inflight(), 100);
  for (const n of range(0, 500)) { s.dev.queue.shift().ok(s.packet(n)); if (n % 20 === 19) { await tick(); assert.deepEqual(s.read(), range(n - 19, n + 1)); } }
  assert.equal(s.dev.queue.length, 100);
});

test('a stream that stops reading holds the reads back', async () => {
  const s = setup();
  await s.start();
  let n = 0;
  while (s.dev.queue.length) { s.dev.queue.shift().ok(s.packet(n++)); await tick(); }
  assert.equal(n, RING);
  assert.deepEqual(s.read(10), range(0, 10));
  await tick(10);
  assert.equal(s.dev.queue.length, 10);
  for (; n < RING + 10; n++) s.dev.queue.shift().ok(s.packet(n));
  await tick(10);
  assert.deepEqual(s.read(), range(10, RING + 10));
});

test('a stall ends the run with an error', async () => {
  const s = setup();
  await s.start();
  s.dev.queue.shift().ok({ status: 'stall' });
  await tick();
  assert.deepEqual(s.read(), ['error']);
});
