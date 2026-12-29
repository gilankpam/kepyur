// The shell (createShell): the window list over a fakeWorker per window and fakeUsb(n).
import { test, expect, vi } from 'vitest';
import { createShell } from './shell.svelte.js';
import { createRadio } from './radio.js';
import { fakeWorker, fakeUsb } from './fakeworker.js';
import { makePrefs } from './prefs.js';
import { AppState } from './signal.js';

const memory = () => { const m = new Map(); return { getItem: (k) => m.get(k) ?? null, setItem: (k, v) => m.set(k, String(v)), removeItem: (k) => m.delete(k) }; };
const stored = (o) => { const m = memory(); for (const [k, v] of Object.entries(o)) m.setItem(`kepyur.${k}`, JSON.stringify(v)); return m; };
const busy = { ok: false, text: 'claim failed (adapter busy?)' };

// replies[i], silent[i]: the i-th worker's; order: every worker's commands as "i cmd"
function setup({ devices = 2, replies = [], silent = [], throwAt = -1, storage = memory() } = {}) {
  const usb = fakeUsb(devices);
  const prefs = makePrefs(storage);
  const workers = [], terminated = [], order = [];
  const shell = createShell({ usb, prefs, now: () => 0, makeRadio: () => {
    const i = workers.length;
    if (i === throwAt) { workers.push(null); throw new Error('no worker'); }
    const worker = fakeWorker({ replies: replies[i] ?? {}, silent: silent[i] ?? [] });
    worker.onCmd = (line) => order.push(`${i} ${line}`);
    workers.push(worker);
    return { radio: createRadio(worker), terminate: () => terminated.push(i) };
  } });
  return { usb, prefs, shell, workers, terminated, order };
}

const watching = (mhz) => ({ ev: 'status', st: { mode: 'watch', watch_hz: mhz * 1e6, watch: { mhz, name: '', locked: true }, pilots: [] } });
const scanning = (pilots, extra = {}) => ({ ev: 'status', st: { mode: 'scan', pilots, ...extra } });
const R4 = { mhz: 5769, name: 'R4', bars: 4 }, R1 = { mhz: 5658, name: 'R1', bars: 3 }, F4 = { mhz: 5800, name: 'F4', bars: 2 };
const watches = (w) => w.sent.filter((c) => c.startsWith('watch '));

test('two_windows_go_narrow', async () => {
  const s = setup();
  await s.shell.addWindow(false);
  await s.shell.addWindow(false);
  expect(s.shell.windows.length).toBe(2);
  expect(s.workers[0].sent).toContain('narrow 1');
  expect(s.workers[1].sent).toContain('narrow 1');
  expect(s.shell.windows.map((w) => w.app.narrow)).toEqual([true, true]);
  expect([s.shell.paired, s.shell.free]).toEqual([2, 0]);
});

// the first window goes to 10 MS/s once the second has opened, not while it opens: its picture breaks once
test('the_others_go_narrow_once_a_new_window_opens', async () => {
  const s = setup();
  await s.shell.addWindow(false);
  await s.shell.addWindow(false);
  expect(s.order.indexOf('1 open')).toBeGreaterThan(-1);
  expect(s.order.indexOf('0 narrow 1')).toBeGreaterThan(s.order.indexOf('1 open'));
  expect(s.order).toContain('1 narrow 1'); // the new one opened at 10 MS/s itself
});

// an add shows its window at once, opening: not counted for the rate, not saved, no Close
test('a_new_window_shows_while_it_opens', async () => {
  const s = setup({ silent: [[], ['open']] });
  const one = await s.shell.addWindow(false);
  s.workers[0].emit(watching(5769));
  const adding = s.shell.addWindow(false);
  await vi.waitFor(() => expect(s.order).toContain('1 open'));
  expect(s.shell.windows.map((w) => w.opening)).toEqual([false, true]);
  expect(s.workers[0].sent).not.toContain('narrow 1');
  expect(s.prefs.session).toEqual([5769e6]);
  await s.shell.closeWindow(s.shell.windows[1].id); // ignored while opening
  expect(s.shell.windows.length).toBe(2);
  s.workers[1].emit({ ev: 'reply', cmd: 'open', ok: true, text: 'USB 3' });
  const two = await adding;
  expect(two.opening).toBe(false);
  expect(s.shell.windows.map((w) => w.id)).toEqual([one.id, two.id]);
  await vi.waitFor(() => expect(s.workers[0].sent).toContain('narrow 1'));
});

// a failed add takes its opening window away and never touches the others' rate
test('a_failed_add_leaves_the_others_alone', async () => {
  const s = setup({ replies: [{}, { open: busy }] });
  await s.shell.addWindow(false);
  s.workers[0].sent.length = 0;
  expect(await s.shell.addWindow(false)).toBe(null);
  expect(s.shell.windows.length).toBe(1);
  expect(s.workers[0].sent).toEqual([]);
});

// Retry waits for an add in flight: the claims are tried one at a time
test('retry_waits_for_an_add', async () => {
  const s = setup({ devices: 2, silent: [[], ['open']] });
  const one = await s.shell.addWindow(false);
  const adding = s.shell.addWindow(false);
  await vi.waitFor(() => expect(s.order).toContain('1 open'));
  s.workers[0].sent.length = 0;
  const retried = one.app.retry();
  await new Promise((r) => setTimeout(r, 50)); // (unqueued, it reaches open well within this)
  expect(s.workers[0].sent).toEqual([]); // still queued behind the add
  s.workers[1].emit({ ev: 'reply', cmd: 'open', ok: true, text: 'USB 3' });
  await adding;
  await retried;
  expect(s.workers[0].sent).toContain('open');
});

test('windows_open_one_at_a_time', async () => {
  const s = setup();
  const a = s.shell.addWindow(false), b = s.shell.addWindow(false);
  await Promise.all([a, b]);
  const firstOfSecond = s.order.findIndex((l) => l.startsWith('1 '));
  expect(firstOfSecond).toBeGreaterThan(s.order.indexOf('0 open'));
  expect(firstOfSecond).toBeGreaterThan(s.order.indexOf('0 channels')); // the first window was fully open
});

test('a_failed_add_does_not_break_the_chain', async () => {
  const s = setup({ devices: 3, throwAt: 1 });
  const [a, b, c] = await Promise.allSettled([s.shell.addWindow(false), s.shell.addWindow(false), s.shell.addWindow(false)]);
  expect(a.value).not.toBe(null);
  expect(b.status).toBe('rejected'); // the worker could not be made
  expect(c.value).not.toBe(null);
  expect(s.shell.windows.length).toBe(2);
});

test('a_stuck_window_does_not_hold_up_adding', async () => {
  const stuck = [];
  const s = setup({ devices: 3, silent: [stuck] });
  await s.shell.addWindow(false);
  stuck.push('narrow'); // window 1 opened, then never answers narrow again
  await s.shell.addWindow(false);
  expect(await s.shell.addWindow(false)).not.toBe(null);
  expect(s.shell.windows.length).toBe(3);
});

test('back_to_one_window_restores_rate', async () => {
  const s = setup();
  const one = await s.shell.addWindow(false);
  const two = await s.shell.addWindow(false);
  s.workers[0].emit(watching(5769));
  s.workers[0].sent.length = 0;
  await s.shell.closeWindow(two.id);
  await vi.waitFor(() => expect(s.workers[0].sent).toEqual(['narrow 0'])); // the radio restarts the watch itself
  expect(s.shell.windows.map((w) => w.id)).toEqual([one.id]);
  expect(s.terminated).toEqual([1]);
  expect(s.workers[1].sent.at(-1)).toBe('close');
  expect(s.prefs.session).toEqual([5769e6]);
});

// none free: the new window shows once the chooser gives an adapter, not while it is open
test('add_with_none_free_shows_after_the_chooser', async () => {
  const s = setup({ devices: 1, replies: [{}, { open: [busy, busy, 'USB 3'] }] });
  await s.shell.addWindow(false);
  const t4u = (await s.usb.getDevices())[0];
  let list = [t4u], during = null;
  s.usb.getDevices = async () => list;
  s.usb.requestDevice = async () => { during = s.shell.windows.length; return (list = [t4u, { ...t4u }])[1]; };
  const adding = s.shell.addWindow(true);
  await vi.waitFor(() => expect(during).toBe(1)); // the chooser open: no window yet
  await vi.waitFor(() => expect(s.shell.windows.length).toBe(2));
  const two = await adding;
  expect(two.opening).toBe(false);
});

test('add_with_none_free_leaves_nothing', async () => {
  const s = setup({ devices: 1, replies: [{}, { open: busy }] });
  await s.shell.addWindow(false);
  let during = null;
  s.usb.requestDevice = async () => { during = s.shell.windows.length; throw Object.assign(new Error('none'), { name: 'NotFoundError' }); };
  expect(await s.shell.addWindow(true)).toBe(null);
  expect(during).toBe(1); // nothing showed while the chooser was open
  expect(s.shell.windows.length).toBe(1);
  expect(s.terminated).toEqual([1]);
  expect(s.shell.lastAdd.errorDetail).toBe('No free adapter'); // the page says why
  expect(s.shell.windows[0].app.narrow).toBe(false); // still one window: full rate
});

async function three() {
  const s = setup({ devices: 3 });
  for (let i = 0; i < 3; i++) await s.shell.addWindow(false);
  s.workers[0].emit(watching(5769));
  return s;
}

test('fill_gives_idle_windows_channels', async () => {
  const s = await three();
  const [w1] = s.shell.windows;
  s.shell.openScan(w1.id);
  expect(s.workers[0].sent.at(-1)).toBe('survey 0');
  s.workers[0].emit(scanning([R4, R1, F4]));
  expect(watches(s.workers[1])).toEqual(['watch 5658000000']);
  expect(watches(s.workers[2])).toEqual(['watch 5800000000']);
  s.workers[0].emit(scanning([R4, R1, F4])); // handed out already: not again
  expect(watches(s.workers[1]).length + watches(s.workers[2]).length).toBe(2);
  s.shell.closeScan(null);
  expect(s.shell.scanId).toBe(null);
  expect(s.workers[0].sent.at(-1)).toBe('watch 5769000000'); // back to its channel
});

test('fill_off_assigns_nothing', async () => {
  const s = await three();
  s.prefs.fillWindows = false;
  s.shell.openScan(s.shell.windows[0].id);
  s.workers[0].emit(scanning([R4, R1, F4]));
  expect(watches(s.workers[1])).toEqual([]);
  expect(watches(s.workers[2])).toEqual([]);
});

test('close_scanning_window_ends_scan', async () => {
  const s = await three();
  const w2 = s.shell.windows[1];
  s.shell.openScan(w2.id);
  expect(s.shell.scanId).toBe(w2.id);
  await s.shell.closeWindow(w2.id);
  expect(s.shell.scanId).toBe(null);
  expect(s.workers[1].sent.at(-1)).toBe('close'); // no endSurvey
  s.workers[1].emit(scanning([R1, F4]));
  expect(watches(s.workers[2])).toEqual([]);
});

test('unplug_while_scanning_closes_scan', async () => {
  const s = setup();
  await s.shell.addWindow(false);
  await s.shell.addWindow(false);
  s.shell.openScan(s.shell.windows[0].id);
  s.workers[0].emit(scanning([], { rx_state: 'lost' }));
  expect(s.shell.scanId).toBe(null);
  expect(s.shell.windows[0].app.state).toBe(AppState.NO_ADAPTER);
  expect(s.shell.windows[1].app.state).toBe(AppState.RUNNING);
  expect(s.shell.windows.length).toBe(2); // the window stays, showing the unplug
});

test('last_session_with_fewer_adapters', async () => {
  const s = setup({ devices: 2 });
  s.prefs.session = [5658e6, null, 5769e6];
  s.prefs.startWindows = 'last';
  await s.shell.start();
  expect(s.shell.windows.length).toBe(2);
  expect(s.workers[0].sent).toContain('watch 5658000000');
  expect(watches(s.workers[1])).toEqual([]);
});

test('start_one_does_not_tune', async () => {
  const s = setup({ devices: 2 });
  s.prefs.remember({ hz: 5769e6 });
  await s.shell.start();
  expect(s.shell.windows.length).toBe(1);
  expect(watches(s.workers[0])).toEqual([]);
});

test('identify_lasts_two_seconds', async () => {
  vi.useFakeTimers();
  try {
    const s = setup({ devices: 1 });
    const w = await s.shell.addWindow(false);
    s.shell.identify(w.id);
    expect(s.shell.windows[0].identify).toBe(true);
    vi.advanceTimersByTime(2000);
    expect(s.shell.windows[0].identify).toBe(false);
  } finally {
    vi.useRealTimers();
  }
});

// ---- replug: an unplugged window takes the first free adapter (two adapters look alike) ----
async function lostTwo(s, which) {
  await s.shell.addWindow(false);
  await s.shell.addWindow(false);
  const mhz = [5658, 5769];
  mhz.forEach((m, i) => s.workers[i].emit(watching(m)));
  for (const i of which) s.workers[i].emit({ ev: 'status', st: { ...watching(mhz[i]).st, rx_state: 'lost' } });
  for (const i of which) expect(s.shell.windows[i].app.unplugged).toBe(true);
  s.order.length = 0;
}

test('replug_reconnects_the_unplugged_window', async () => {
  const s = setup();
  await lostTwo(s, [1]);
  s.workers[1].emit(watching(5880)); // while unplugged the last picture's figures stay: its own channel below
  s.usb.unplug(1);
  s.usb.replug();
  await vi.waitFor(() => expect(s.shell.windows[1].app.state).toBe(AppState.RUNNING));
  const two = s.order.filter((l) => l.startsWith('1 ')).map((l) => l.slice(2));
  expect(two).toContain('open');
  expect(two.at(-1)).toBe('watch 5769000000');
  expect(s.order.filter((l) => l.startsWith('0 '))).toEqual([]); // window 1 untouched
});

test('replug_with_two_unplugged_takes_them_in_order', async () => {
  const s = setup();
  await lostTwo(s, [0, 1]);
  s.usb.replug();
  await vi.waitFor(() => expect(s.shell.windows.map((w) => w.app.state)).toEqual([AppState.RUNNING, AppState.RUNNING]));
  const firstOfTwo = s.order.findIndex((l) => l.startsWith('1 '));
  expect(firstOfTwo).toBeGreaterThan(s.order.indexOf('0 channels')); // one at a time, window order
});

test('replug_stops_when_no_adapter_is_free', async () => {
  const s = setup({ replies: [{ open: ['USB 3', busy] }] });
  await lostTwo(s, [0, 1]);
  s.usb.replug();
  await vi.waitFor(() => expect(s.order).toContain('0 open'));
  await s.shell.addWindow(false); // queued behind the reconnects: they are done
  expect(s.shell.windows[0].app.state).toBe(AppState.NO_ADAPTER);
  expect(s.order.filter((l) => l.startsWith('1 '))).toEqual([]); // not tried once none was free
});

test('replug_leaves_idle_and_failed_windows', async () => {
  const s = setup();
  await s.shell.addWindow(false);
  await s.shell.addWindow(false);
  s.workers[1].emit({ ev: 'status', st: { mode: 'idle', rx_state: 'error', rx_error: 'x', pilots: [] } });
  expect(s.shell.windows[1].app.state).toBe(AppState.ERROR);
  s.order.length = 0;
  s.usb.replug();
  await s.shell.addWindow(false);
  expect(s.order.filter((l) => /^[01] /.test(l))).toEqual([]);
});

test('replug_does_not_race_an_add', async () => {
  const s = setup({ devices: 3 });
  await lostTwo(s, [1]);
  s.usb.replug();
  await s.shell.addWindow(false);
  expect(s.order.findIndex((l) => l.startsWith('2 '))).toBeGreaterThan(s.order.indexOf('1 channels'));
});

test('replug_reconnects_an_idle_window', async () => {
  const s = setup({ devices: 1 });
  await s.shell.addWindow(false);
  s.workers[0].emit({ ev: 'status', st: { mode: 'idle', pilots: [], rx_state: 'lost' } });
  expect(s.shell.windows[0].app.state).toBe(AppState.NO_ADAPTER);
  s.usb.replug();
  await vi.waitFor(() => expect(s.shell.windows[0].app.state).toBe(AppState.RUNNING));
  expect(watches(s.workers[0])).toEqual([]); // idle again, not tuned
});

test('plugging_in_after_the_page_opened_starts_a_window', async () => {
  const s = setup({ devices: 0 });
  await s.shell.start();
  expect(s.shell.windows.length).toBe(0);
  s.usb.replug();
  await vi.waitFor(() => expect(s.shell.windows[0]?.app.state).toBe(AppState.RUNNING));
});

// the USB 3 switch re-enumerates the adapter: that connect event is not a plug-in, or a USB 2 port would loop for ever
test('its_own_usb3_switch_does_not_open_again', async () => {
  const s = setup({ devices: 1, replies: Array(3).fill({ usb3: 'requested', open: 'USB 2' }) });
  const adding = s.shell.addWindow(false);
  await vi.waitFor(() => expect(s.shell.lastAdd?.state).toBe(AppState.SWITCHING));
  s.usb.replug();
  expect(await adding).toBe(null);
  expect(s.shell.lastAdd.state).toBe(AppState.USB2);
  await new Promise((r) => setTimeout(r, 50));
  expect(s.workers.length).toBe(1);
  s.usb.replug(); // the user moved it to another port
  await vi.waitFor(() => expect(s.workers.length).toBe(2));
});

// the radio's list outlives a scan: a pilot not heard lately is not handed out
test('fill_skips_a_pilot_not_heard_lately', async () => {
  const s = await three();
  s.shell.openScan(s.shell.windows[0].id);
  s.workers[0].emit(scanning([{ ...R1, age_s: 600 }, { ...F4, age_s: 2 }]));
  expect(watches(s.workers[1])).toEqual(['watch 5800000000']);
  expect(watches(s.workers[2])).toEqual([]);
});

// its radio may still be answering close (window 2's here never does): the queued Retry must not open it again
test('a_closed_window_drops_its_queued_retry', async () => {
  const s = setup({ devices: 3, silent: [[], ['close'], ['open']] });
  await s.shell.addWindow(false);
  const two = await s.shell.addWindow(false);
  const adding = s.shell.addWindow(false);
  await vi.waitFor(() => expect(s.order).toContain('2 open'));
  const retried = two.app.retry(), connected = two.app.connect(true);
  s.shell.closeWindow(two.id);
  s.workers[1].sent.length = 0;
  s.workers[2].emit({ ev: 'reply', cmd: 'open', ok: true, text: 'USB 3' });
  await adding;
  await Promise.all([retried, connected]);
  expect(s.workers[1].sent).toEqual([]);
});

test('a_setting_goes_to_every_window', async () => {
  const s = setup();
  await s.shell.addWindow(false);
  await s.shell.addWindow(false);
  for (const w of s.workers) w.sent.length = 0;
  s.shell.setPref('ridge', true);
  await vi.waitFor(() => expect(s.workers.map((w) => w.sent)).toEqual([['ridge 1'], ['ridge 1']]));
  expect(s.prefs.ridge).toBe(true);
});

test('with_storage_blocked_a_window_added_later_has_the_choices_too', async () => {
  const boom = () => { throw new Error('SecurityError'); };
  for (const storage of [{ getItem: boom, setItem: boom, removeItem: boom }, null]) {
    const s = setup({ storage });
    await s.shell.addWindow(false);
    s.shell.setPref('readoutPos', 'right'); s.shell.setPref('readout', false);
    await s.shell.addWindow(false);
    const { readoutPos, readout } = s.shell.windows[1].app.settings;
    expect([readoutPos, readout]).toEqual(['right', false]);
    expect(s.prefs.readout).toBe(false); // what Settings shows
  }
});

// ---- the picture's settings: each window has its own

const ZERO = { brightness: 0, contrast: 0, saturation: 0, wide: false };
const picture = (w) => { const { brightness, contrast, saturation, wide } = w.app.settings; return { brightness, contrast, saturation, wide }; };
const looks = (w) => w.sent.filter((c) => c.startsWith('look '));

test('a_picture_setting_changes_its_own_window_only', async () => {
  const s = setup();
  const a = await s.shell.addWindow(false), b = await s.shell.addWindow(false);
  const before = looks(s.workers[0]).length;
  s.shell.setPicture(b.id, 'brightness', 40); s.shell.setPicture(b.id, 'wide', true);
  await vi.waitFor(() => expect(looks(s.workers[1]).at(-1)).toBe('look 40 0 0'));
  expect(picture(a)).toEqual(ZERO); expect(looks(s.workers[0]).length).toBe(before);
  expect(s.prefs.pictures).toEqual([ZERO, { ...ZERO, brightness: 40, wide: true }]);
});

test('an_added_window_starts_with_the_plain_picture', async () => {
  const t = setup({ storage: stored({ pictures: [{ ...ZERO, contrast: 20 }, { ...ZERO, contrast: 50 }] }) }); // the second window of the last session: not for one added by hand
  await t.shell.start();
  expect(picture(t.shell.windows[0]).contrast).toBe(20);
  expect(looks(t.workers[0])).toEqual(['look 0 20 0']);
  expect(picture(await t.shell.addWindow(false))).toEqual(ZERO);
  expect(looks(t.workers[1])).toEqual(['look 0 0 0']);
});

test('the_last_sessions_windows_get_their_pictures_back', async () => {
  const t = setup({ storage: stored({ start_windows: 'last', session: [5658e6, 5800e6], pictures: [{ ...ZERO, contrast: 20 }, { ...ZERO, wide: true }] }) });
  await t.shell.start();
  expect(t.shell.windows.map(picture)).toEqual([{ ...ZERO, contrast: 20 }, { ...ZERO, wide: true }]);
});

test('the_first_try_failed_the_next_has_the_picture', async () => {
  const t = setup({ replies: [{ open: busy }], devices: 1, storage: stored({ pictures: [{ ...ZERO, contrast: 20 }] }) });
  expect(await t.shell.addWindow(false)).toBeNull();
  expect(picture(await t.shell.addWindow(true)).contrast).toBe(20);
});

test('a_closed_windows_picture_goes_with_it', async () => {
  const s = setup();
  const a = await s.shell.addWindow(false), b = await s.shell.addWindow(false);
  s.shell.setPicture(a.id, 'brightness', 10); s.shell.setPicture(b.id, 'brightness', 40);
  await s.shell.closeWindow(a.id);
  expect(s.prefs.pictures).toEqual([{ ...ZERO, brightness: 40 }]);
});

test('an_unplugged_window_keeps_its_picture', async () => {
  const s = setup({ devices: 1 });
  const a = await s.shell.addWindow(false);
  s.shell.setPicture(a.id, 'saturation', -30);
  await a.app.retry();
  expect(looks(s.workers[0]).at(-1)).toBe('look 0 0 -30');
});
