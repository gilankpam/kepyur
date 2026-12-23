// SPDX-License-Identifier: GPL-2.0-only
// The JavaScript half of the web build's bulk-IN reader (src/bulkin_js.h has the contract): pass the two functions
// this returns to the module's factory (createWsdr({ ...wsdrBulkIn(() => mod, log), ... })). They run on the
// module's main thread, which never blocks. From kepyur's web/app/public/worker.js (gilankpam/kepyur, GPL-2.0);
// here a slot is reused only after the stream released it (back-pressure, as the native reader's
// resubmit-on-release), so a stream that pauses is never overwritten.
//
// Reads are handed on in the order they were posted, and those a browser cannot abort go on into the next run (both
// for Chrome on Windows, which completes reads out of order and leaves some posted after releaseInterface).
//
// One adapter per page: the reader reads from the one opened adapter (WebUSB gives it no way to tell which libusb
// handle the stream belongs to; the 8812BU's serial is the same on every unit).

// The adapters the reader looks for among the opened WebUSB devices (vendor, product).
export const ADAPTERS = [[0x0bda, 0xb812], [0x0bda, 0xc812], [0x0bda, 0xa81a], [0x2357, 0x0115], [0x2357, 0x012d],
  [0x2357, 0x0138], [0x0411, 0x03d0]];
// As the native reader's kMinDepth: a run whose first reads hit the browser's (the kernel's usbfs) memory limit keeps
// what it posted, if that is this many or more.
const MIN_DEPTH = 64;

export function wsdrBulkIn(getModule, log = () => {}) {
  // gen: the current run (a start or a stop begins a new one); run: what the current run does with a read (null: none
  // runs); reads: every read posted and not handed on yet, oldest first; keeps: this browser leaves a stopped run's
  // reads posted (wsdrBulkStop)
  const bulk = { gen: 0, run: null, reads: [], dev: null, keeps: false };
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  // The opened adapter. libusb's WebUSB backend opens each device for a moment while it enumerates: wait a little
  // for exactly one to be open. The last one found is kept while it stays open (no getDevices on every start).
  const openedAdapter = async () => {
    if (bulk.dev?.opened) return bulk.dev;
    for (let i = 0; ; i++) {
      const open = (await navigator.usb.getDevices()).filter((d) => d.opened && ADAPTERS.some(([v, p]) => d.vendorId === v && d.productId === p));
      if (open.length === 1) return (bulk.dev = open[0]);
      if (i >= 25) {
        log(open.length ? `bulk-IN: ${open.length} adapters open; the reader takes one adapter per page`
          : 'bulk-IN: no adapter open over WebUSB');
        return null;
      }
      await sleep(20);
    }
  };

  // Reads complete on the endpoint in the order they were posted, but their promises need not settle in it: Chrome on
  // Windows settled about 1 in 500 before an older one (Chrome 159, 8812BU, 20 MS/s). So what has completed is handed
  // on from the head of the queue only: to the run in hand, or to nobody between two runs.
  let handing = false;
  const hand = async () => {
    if (handing) return;
    handing = true;
    try {
      while (bulk.reads.length && bulk.reads[0].done) {
        const { run } = bulk;
        if (run && !(await run.room())) continue; // (that run ended while it waited)
        const r = bulk.reads.shift();
        if (run) run.take(r);
      }
    } finally {
      handing = false;
    }
  };
  const pending = () => bulk.reads.filter((r) => !r.done).length;
  const post = (dev, bytes, first) => {
    const r = { dev, first, done: false, res: null, err: null };
    bulk.reads.push(r);
    dev.transferIn(4, bytes).then((res) => {
      r.res = res;
      r.done = true;
      hand();
    }, (e) => {
      r.err = e;
      r.done = true;
      if (r.first && bulk.run?.refused(r)) return;
      hand();
    });
  };

  function wsdrBulkStart(ctl, done, len, status, buf, ring, depth, slotBytes) {
    const gen = ++bulk.gen;
    bulk.run = null;
    const M = getModule();
    const flag = (k) => (done >> 2) + k;
    const put = (k, bytes, st) => {
      const H32 = M.HEAP32;
      if (bytes) M.HEAPU8.set(bytes, buf + k * slotBytes);
      H32[(len >> 2) + k] = bytes ? bytes.length : 0;
      H32[(status >> 2) + k] = st;
      Atomics.store(H32, flag(k), 1);
      Atomics.notify(H32, flag(k));
    };
    // ctl[2]: the reads this run keeps in flight; ctl[1] = 1 once its first batch is posted (start() waits on it)
    const posted = (n) => {
      Atomics.store(M.HEAP32, (ctl >> 2) + 2, n);
      Atomics.store(M.HEAP32, (ctl >> 2) + 1, 1);
      Atomics.notify(M.HEAP32, (ctl >> 2) + 1);
    };
    (async () => {
      const dev = await openedAdapter();
      if (gen !== bulk.gen) return;
      if (!dev) {
        posted(0);
        return put(0, null, 1);
      }
      // The reads a stopped run left posted take this run's first packets: they are this run's now. (Not another
      // adapter's.) One that fails says nothing about this run: it is posted again.
      bulk.reads = bulk.reads.filter((r) => r.dev === dev);
      for (const r of bulk.reads) {
        r.first = false;
        r.carried = true;
      }
      // The n-th read handed on fills slot n % ring (landed). One pump posts the reads; before each it waits until the
      // slot the read will land in is free, so every read lands in a slot the stream released.
      let landed = 0, want = depth, pumping = false, stopped = false, capped = false, initial = true;
      const t0 = performance.now();
      const mine = () => gen === bulk.gen && !stopped;
      const fail = (why) => {
        log(`bulk-IN: ${why}`);
        stopped = true;
        put(landed % ring, null, 1);
      };
      const free = async (k) => { // release() notifies; false: the run ended
        while (Atomics.load(M.HEAP32, flag(k)) !== 0) {
          const w = Atomics.waitAsync(M.HEAP32, flag(k), 1, 200);
          if (w.async) await w.value;
          if (!mine()) return false;
        }
        return true;
      };
      const pump = async () => {
        if (pumping) return;
        pumping = true;
        try {
          while (mine() && bulk.reads.length < want) {
            const k = (landed + bulk.reads.length) % ring;
            if (Atomics.load(M.HEAP32, flag(k)) !== 0) {
              if (!(await free(k))) return;
              continue; // (reads were handed on meanwhile)
            }
            post(dev, slotBytes, initial);
          }
        } finally {
          pumping = false;
        }
      };
      bulk.run = {
        room: async () => stopped || free(landed % ring),
        take(r) {
          if (stopped) return;
          if (r.err || r.res.status !== 'ok' || !r.res.data) {
            if (r.carried) return void pump();
            if (r.err) return fail(String(r.err));
            if (r.res.status === 'stall') dev.clearHalt('in', 4).catch(() => {});
            return fail(`transfer ${r.res.status}`);
          }
          const d = r.res.data;
          put(landed++ % ring, new Uint8Array(d.buffer, d.byteOffset, d.byteLength), 0);
          pump();
        },
        // the run's first batch ran out of memory: keep the ring at what was posted (native: NO_MEM)
        // (not one of this run's: a first read of another adapter object, left out above, can fail after this start)
        refused(r) {
          const i = bulk.reads.indexOf(r);
          if (stopped || i < 0 || bulk.reads.length <= MIN_DEPTH) return false;
          bulk.reads.splice(i, 1);
          want = bulk.reads.length;
          const ms = (performance.now() - t0).toFixed(1);
          if (!capped) setTimeout(() => gen === bulk.gen && log(`bulk-IN: ${r.err} ${ms} ms after the post; running with ${want} reads in flight`), 500);
          capped = true;
          Atomics.store(M.HEAP32, (ctl >> 2) + 2, want);
          return true;
        },
      };
      pump(); // (the first batch posts before this returns: every slot is free)
      initial = false;
      posted(bulk.reads.length); // (a read refused for memory is refused ~20 ms later: ctl[2] follows, and the log says)
    })();
  }

  function wsdrBulkStop(ctl) {
    const gen = ++bulk.gen;
    bulk.run = null; // what completes from here on is dropped: none of it is written to the heap
    const M = getModule();
    (async () => {
      const dev = await openedAdapter();
      // WebUSB cannot cancel a transfer: releasing the interface aborts every pending one. Where it does not (Chrome
      // on Windows), the reads stay posted and the next run goes on with them; later stops then do not wait for it.
      // A newer run (a start after this stop gave up waiting) ends it: its reads are not this stop's to abort.
      for (let round = 0; round < 2 && dev && !bulk.keeps && pending() > 0 && gen === bulk.gen; round++) {
        try {
          await dev.releaseInterface(0);
          await dev.claimInterface(0);
        } catch (e) {
          log(`bulk-IN abort: ${e}`);
        }
        const t0 = performance.now();
        while (pending() > 0 && performance.now() - t0 < 400) await sleep(1);
      }
      if (pending() > 0 && !bulk.keeps && gen === bulk.gen) {
        bulk.keeps = true;
        log(`bulk-IN abort: ${pending()} reads still pending; the next run goes on with them`);
      }
      // acknowledged in any case: the C++ side keeps this stop's block until then (bulkin_js.h), and frees it after
      Atomics.store(M.HEAP32, ctl >> 2, 1);
      Atomics.notify(M.HEAP32, ctl >> 2);
    })();
  }

  return { wsdrBulkStart, wsdrBulkStop };
}
