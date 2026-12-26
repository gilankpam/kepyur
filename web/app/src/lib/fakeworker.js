// A stand-in for public/worker.js and navigator.usb: the tests script it, and ?fake replays a scan and a watch so
// the UI can be looked at without an adapter.
const CHANNELS = JSON.stringify(
  Object.entries({ A: [5865, 5845, 5825, 5805, 5785, 5765, 5745, 5725], B: [5733, 5752, 5771, 5790, 5809, 5828, 5847, 5866],
    E: [5705, 5685, 5665, 5645, 5885, 5905, 5925, 5945], F: [5740, 5760, 5780, 5800, 5820, 5840, 5860, 5880],
    R: [5658, 5695, 5732, 5769, 5806, 5843, 5880, 5917], L: [5362, 5399, 5436, 5473, 5510, 5547, 5584, 5621] })
    .flatMap(([b, fs]) => fs.map((mhz, i) => ({ name: `${b}${i + 1}`, mhz }))));

/** replies: op -> text | {ok, text} | (line) => {ok, text} | an array of those, used in turn. silent: ops never answered. */
export function fakeWorker({ replies = {}, silent = [] } = {}) {
  const defaults = { usb3: 'not_needed', open: 'USB 3', channels: CHANNELS,
    narrow: (l) => (l.endsWith('1') ? 'on' : 'off'), survey: 'surveying',
    spectrum: '{"first_mhz":5630.0,"bin_mhz":0.5,"at_mhz":0.0,"db":[]}' };
  const used = {};
  const w = {
    sent: [],
    only: [],
    onmessage: null,
    emit(ev) {
      w.onmessage?.({ data: { t: 'ev', json: ev } });
    },
    postMessage(m) {
      if (m.t === 'only') w.only.push(m.index);
      if (m.t !== 'cmd') return;
      w.sent.push(m.text);
      const op = m.text.split(' ')[0];
      w.onCmd?.(m.text);
      if (silent.includes(op)) return;
      let r = replies[op] ?? defaults[op] ?? op;
      if (Array.isArray(r)) r = r[Math.min((used[op] = (used[op] ?? -1) + 1), r.length - 1)];
      if (typeof r === 'function') r = r(m.text);
      if (typeof r === 'string') r = { ok: true, text: r };
      queueMicrotask(() => w.emit({ ev: 'reply', cmd: op, ...r }));
    },
  };
  queueMicrotask(() => w.onmessage?.({ data: { t: 'ready' } }));
  return w;
}

const T4U = { vendorId: 0x2357, productId: 0x0115 };

/** navigator.usb with `n` paired adapters; replug() / unplug(i) (the i-th) fire its events. */
export function fakeUsb(n = 1) {
  const listeners = { connect: [], disconnect: [] };
  let devices = Array.from({ length: n }, () => ({ ...T4U }));
  return {
    async getDevices() { return devices; },
    async requestDevice() { if (!devices.length) throw Object.assign(new Error('none'), { name: 'NotFoundError' }); return devices[0]; },
    addEventListener(t, fn) { listeners[t].push(fn); },
    removeEventListener(t, fn) { listeners[t] = listeners[t].filter((f) => f !== fn); },
    replug(listed = true) {
      devices = listed ? [{ ...T4U }] : [];
      listeners.connect.forEach((f) => f({ device: { ...T4U } }));
    },
    unplug(i = 0) {
      const d = devices[i] ?? { ...T4U };
      devices = devices.filter((x) => x !== d);
      listeners.disconnect.forEach((f) => f({ device: d }));
    },
  };
}

/** ?fake=N: N adapters and a worker per window; each claims a free one (as the real ones do) and replays the scenario;
 *  the third of four loses its signal. */
export function fakeSite(n) {
  const usb = fakeUsb(n);
  let claimed = 0;
  const workers = []; // the console: workers[i].terminate() stops one (the watchdog's error), emit() fakes a status
  function makeWorker() {
    let mine = false;
    const w = fakeWorker({ replies: {
      open: () => {
        if (!mine && claimed >= n) return { ok: false, text: 'claim failed (adapter busy?)' };
        if (!mine) claimed++;
        mine = true;
        return 'USB 3';
      },
      close: () => {
        if (mine) claimed--;
        mine = false;
        return 'closed';
      },
      spectrum: (line) => w.spectrum(line),
      snapshot: (line) => fakePicture(Number(line.split(' ')[1])),
    } });
    const i = workers.push(w);
    fakeScenario(w, { lose: n === 4 && i === 3 });
    return w;
  }
  return { usb, makeWorker, workers };
}

/** A sky and a ground, a tint and a slope of their own for each channel (ID's last digit): base64 RGBA. */
function fakePicture(id) {
  const ch = id % 10, slope = ((ch * 7) % 5 - 2) / 12;
  let s = '';
  for (let y = 0; y < 180; y++) for (let x = 0; x < 240; x++) {
    const sky = y < 85 + (x - 120) * slope + 4 * Math.sin(x / 19 + id);
    const c = sky ? [110 + 20 * ch, 160, 200] : [80, 95 - 10 * ch, 60];
    s += String.fromCharCode(...c.map((v) => Math.min(255, v + ((x * 31 + y * 17) % 13))), 255);
  }
  return btoa(s);
}

/** ?fake: a scan finds F4 and R1 (the Low band's L3 alone), then a locked watch on R1 with two antennas (the Scan dialog's survey loops instead);
 *  lose: the picture goes 6 s into a watch and stays gone. */
export function fakeScenario(w, { lose = false } = {}) {
  let mode = 'idle', step = 0, watch = null, t0 = 0, looping = false, low = false;
  const pilots = [];
  let shots = 0;
  const found = (p) => {
    const i = pilots.findIndex((x) => x.mhz === p.mhz);
    p.pic = ++shots * 10 + (p.mhz % 10 ? 1 : 2);
    p.seen = Date.now();
    if (i < 0) pilots.push(p); else pilots[i] = p;
  };
  w.onCmd = (line) => {
    const [op, a] = line.split(' ');
    if (op === 'scan' || op === 'survey') { mode = 'scan'; step = 0; looping = op === 'survey'; }
    if (op === 'survey' && low !== (a === '1')) { low = !low; pilots.length = 0; }
    if (op === 'stop' && mode === 'scan') mode = !looping && watch ? 'watch' : 'idle';
    if (op === 'watch') { mode = 'watch'; watch = { mhz: Number(a) / 1e6 }; t0 = Date.now(); looping = false; }
    if (op === 'idle') mode = 'idle';
  };
  const timer = setInterval(() => {
    if (mode === 'scan') {
      step++;
      if (low) step === 9 && found({ mhz: 5436, name: 'L3', std: 'PAL', bars: 3 });
      else if (step === 8) found({ mhz: 5800, name: 'F4', std: 'PAL', bars: 4 });
      else if (step === 20) found({ mhz: 5658, name: 'R1', std: 'NTSC', bars: 3 });
      if (step >= 28 && looping) step = 0;
      else if (step >= 28) { mode = 'watch'; watch = { mhz: 5658 }; t0 = Date.now(); }
    }
    const t = Date.now() - t0;
    const locked = mode === 'watch' && t > 1200 && !(lose && t > 6000);
    const name = watch ? (pilots.find((p) => Math.abs(p.mhz - watch.mhz) < 4)?.name ?? '') : '';
    const jitter = Math.sin(Date.now() / 900) * 3;
    w.emit({ ev: 'status', st: {
      mode, freq_hz: 5658e6, scan_step: step, scan_steps: 28, open: true, usb3: true, chip: '8812BU',
      watch_hz: watch ? watch.mhz * 1e6 : 0,
      watch: mode === 'watch' ? { mhz: watch.mhz, name, locked, fps: locked ? 59.94 : 0, bars: 4, antennas: 2,
        latency_ms: 38 + jitter, dropped: 0, usb: 'ok' } : undefined,
      ant_snr_db: mode === 'watch' ? [27 + jitter, 19 - jitter] : [], pilots: pilots.map((p) => ({ ...p, id: p.pic % 10, mhz: p.mhz + (p.pic % 100 - 50) / 50, age_s: Math.floor((Date.now() - p.seen) / 1000) })), dsp_load: 0.42, dropped: 0, decode_dropped: 0, gain_db: 30,
      latency: { usb_q: 1.2, demod: 6.1, decode_q: 0.4, decode: 9.8, field: 7.9, display: 4.1 },
    } });
  }, 250);
  // the band picture: a floor with humps at 5436, 5658 and 5800 MHz; the sweep runs the band up with the scan's step
  w.spectrum = (line) => {
    const [lo, hi] = line.split(' ').slice(1).map((v) => Number(v) / 1e6);
    const hump = (f, c, h) => h * Math.exp(-(((f - c) / 5) ** 2));
    const db = [];
    for (let f = lo; f <= hi; f += 0.5) db.push(+(5 + 1.6 * Math.sin(f * 0.37) + 1.1 * Math.sin(f * 0.83 + 1) + 0.5 * Math.sin(f * 1.9) + hump(f, 5436, 30) + hump(f, 5658, 34) + hump(f, 5800, 26)).toFixed(1));
    const at = mode === 'scan' ? (low ? 5340 + (300 * step) / 28 : 5640 + (315 * step) / 28) : 0;
    return JSON.stringify({ first_mhz: lo, bin_mhz: 0.5, at_mhz: at, db });
  };
  w.terminate = () => clearInterval(timer);
}
