// The radio client (createRadio) and the app's connect flow (createApp), against fakeworker.js.
import { test, expect, vi, afterEach } from 'vitest';
import { createRadio } from './radio.js';
import { createApp } from './app.svelte.js';
import { fakeWorker, fakeUsb } from './fakeworker.js';
import { makePrefs } from './prefs.js';
import { AppState } from './signal.js';

afterEach(() => vi.useRealTimers());

const memory = () => { const m = new Map(); return { getItem: (k) => m.get(k) ?? null, setItem: (k, v) => m.set(k, String(v)), removeItem: (k) => m.delete(k) }; };

function setup({ replies = {}, silent = [], devices = 1, timeoutMs = 15000, storage = memory() } = {}) {
  const worker = fakeWorker({ replies, silent });
  const radio = createRadio(worker, { timeoutMs });
  const usb = fakeUsb(devices);
  const prefs = makePrefs(storage);
  const app = createApp({ radio, usb, prefs, now: () => 0 });
  return { worker, radio, usb, prefs, app };
}

test('same_op_replies_in_order', async () => {
  const worker = fakeWorker({ replies: { watch: [{ ok: true, text: 'a' }, { ok: true, text: 'b' }] } });
  const radio = createRadio(worker);
  const [x, y] = await Promise.all([radio.cmd('watch 1'), radio.cmd('watch 2')]);
  expect([x.text, y.text]).toEqual(['a', 'b']);
});

test('cmd_times_out', async () => {
  vi.useFakeTimers();
  const radio = createRadio(fakeWorker({ silent: ['open'] }), { timeoutMs: 15000 });
  const p = radio.cmd('open');
  const caught = p.catch((e) => e.message);
  await vi.advanceTimersByTimeAsync(15000);
  expect(await caught).toBe('timeout: open');
});

test('a_late_reply_is_not_the_next_ones', async () => { // the bridge answers every command, in order, however late
  vi.useFakeTimers();
  const worker = fakeWorker({ silent: ['snapshot'] });
  const radio = createRadio(worker, { timeoutMs: 15000 });
  const first = radio.cmd('snapshot 1').catch((e) => e.message);
  await vi.advanceTimersByTimeAsync(15000);
  expect(await first).toBe('timeout: snapshot');
  const second = radio.cmd('snapshot 2');
  for (const text of ['one', 'two']) worker.onmessage({ data: { t: 'ev', json: { ev: 'reply', cmd: 'snapshot', ok: true, text } } });
  expect((await second).text).toBe('two');
});

test('connect_happy_path', async () => {
  let stateAtOpen = null;
  const s = setup({ replies: { open: () => { stateAtOpen = s.app.state; return { ok: true, text: 'USB 3' }; } } });
  await s.app.connect(false);
  expect(stateAtOpen).toBe(AppState.OPENING);
  expect(s.app.state).toBe(AppState.RUNNING);
  expect(s.worker.sent).toContain('diversity 1');
  expect(s.worker.sent.some((c) => c.startsWith('comb'))).toBe(false); // the comb filter is always on
  expect(s.worker.sent).toContain('stabilize 0');
  expect(s.worker.sent).toContain('ridge 0');
  expect(s.worker.sent).toContain('watchrate 2'); // Settings' Analog rate: 20 MS/s unless chosen otherwise
  expect(s.app.channels.length).toBeGreaterThan(0);
});

test('connect_usb2', async () => {
  const s = setup({ replies: { open: 'USB 2' } });
  await s.app.connect(false);
  expect(s.app.state).toBe(AppState.USB2);
  expect(s.worker.sent).toContain('close');
});

test('connect_open_access_error', async () => {
  const s = setup({ replies: { open: { ok: false, text: 'LIBUSB_ERROR_ACCESS' } } });
  await s.app.connect(false);
  expect(s.app.state).toBe(AppState.ERROR);
  expect(s.app.errorBody).toMatch(/other programs or tabs/);
  expect(s.app.driverHint).toBe(true);
});

test('open_timeout_lands_on_error', async () => {
  vi.useFakeTimers();
  const s = setup({ silent: ['open'] });
  const done = s.app.connect(false);
  await vi.advanceTimersByTimeAsync(15000);
  await done;
  expect(s.app.state).toBe(AppState.ERROR);
  expect(s.app.errorDetail).toMatch(/timeout: open/);
});

test('no_paired_adapter_without_a_click_waits', async () => {
  const s = setup({ devices: 0 });
  await s.app.connect(false);
  expect(s.app.state).toBe(AppState.NO_ADAPTER);
  expect(s.worker.sent).not.toContain('open');
});

test('usb3_switch_then_open', async () => {
  const s = setup({ replies: { usb3: 'requested' } });
  const done = s.app.connect(false);
  await vi.waitFor(() => expect(s.app.state).toBe(AppState.SWITCHING));
  s.usb.replug(); // the adapter comes back as SuperSpeed
  await done;
  expect(s.app.state).toBe(AppState.RUNNING);
});

test('a_new_watch_is_remembered', async () => {
  const s = setup();
  await s.app.connect(false);
  s.worker.emit({ ev: 'status', st: { mode: 'watch', watch: { mhz: 5658, name: 'R1', locked: true }, pilots: [] } });
  expect(s.prefs.last).toEqual({ hz: 5658e6 });
  expect(s.app.watched).toEqual({ hz: 5658e6 });
});

test('setting_change_rewatches', async () => {
  const s = setup();
  await s.app.connect(false);
  s.worker.emit({ ev: 'status', st: { mode: 'watch', watch: { mhz: 5695, name: 'R2', locked: true }, pilots: [] } });
  s.worker.sent.length = 0;
  await s.app.setPref('diversity', 'best');
  expect(s.worker.sent).toEqual(['diversity 2', 'watch 5695000000']);
  expect(s.prefs.diversity).toBe('best');
});

test('stabilize_changes_without_a_new_watch', async () => {
  const s = setup();
  await s.app.connect(false);
  s.worker.emit({ ev: 'status', st: { mode: 'watch', watch: { mhz: 5695, name: 'R2', locked: true }, pilots: [] } });
  s.worker.sent.length = 0;
  await s.app.setPref('stabilize', true);
  expect(s.worker.sent).toEqual(['stabilize 1']); // from the next field: the decoder is not rebuilt
  expect([s.prefs.stabilize, s.app.settings.stabilize]).toEqual([true, true]);
});

test('weak_signal_boost_changes_without_a_new_watch', async () => {
  const s = setup();
  await s.app.connect(false);
  s.worker.emit({ ev: 'status', st: { mode: 'watch', watch: { mhz: 5695, name: 'R2', locked: true }, pilots: [] } });
  s.worker.sent.length = 0;
  await s.app.setPref('ridge', true);
  expect(s.worker.sent).toEqual(['ridge 1']); // the radio starts its decoder again itself
  expect([s.prefs.ridge, s.app.settings.ridge]).toEqual([true, true]);
  await s.app.connect(false);
  expect(s.worker.sent).toContain('ridge 1'); // a reconnect sends the stored choice
});

// ---- the picture's look (the sliders) ----

test('the_look_is_sent_at_connect', async () => {
  const s = setup();
  s.app.setPicture('brightness', 10); s.app.setPicture('contrast', -5);
  await vi.waitFor(() => expect(s.worker.sent.at(-1)).toBe('look 10 -5 0'));
  s.worker.sent.length = 0;
  await s.app.connect(false);
  expect(s.worker.sent).toContain('look 10 -5 0');
});

test('the_look_changes_without_a_new_watch', async () => {
  const s = setup();
  await s.app.connect(false);
  s.worker.emit({ ev: 'status', st: { mode: 'watch', watch: { mhz: 5695, name: 'R2', locked: true }, pilots: [] } });
  s.worker.sent.length = 0;
  await s.app.setPicture('contrast', 20);
  expect(s.worker.sent).toEqual(['look 0 20 0']);
});

test('a_fast_slider_sends_the_last_value_and_no_queue', async () => {
  const silent = [];
  const s = setup({ silent });
  await s.app.connect(false);
  s.worker.sent.length = 0;
  silent.push('look');
  for (const v of [5, 10, 15, 20]) s.app.setPicture('brightness', v);
  expect(s.worker.sent).toEqual(['look 5 0 0']);
  s.worker.emit({ ev: 'reply', cmd: 'look', ok: true, text: '5 0 0' });
  await vi.waitFor(() => expect(s.worker.sent).toEqual(['look 5 0 0', 'look 20 0 0']));
  s.worker.emit({ ev: 'reply', cmd: 'look', ok: true, text: '20 0 0' });
  await new Promise((r) => setTimeout(r, 5));
  expect(s.worker.sent.length).toBe(2);
});

test('a_look_never_answered_does_not_stop_the_next', async () => {
  vi.useFakeTimers();
  const silent = [];
  const s = setup({ silent });
  await s.app.connect(false);
  s.worker.sent.length = 0;
  silent.push('look');
  const first = s.app.setPicture('brightness', 5);
  await vi.advanceTimersByTimeAsync(15000);
  await first; // not rejected
  s.app.setPicture('brightness', 10);
  expect(s.worker.sent).toEqual(['look 5 0 0', 'look 10 0 0']);
});

test('ratio_and_hud_send_nothing', async () => {
  const s = setup();
  await s.app.connect(false);
  s.worker.sent.length = 0;
  await s.app.setPicture('wide', true);
  await s.app.setPref('readoutPos', 'top');
  expect(s.worker.sent).toEqual([]);
  expect([s.app.settings.wide, s.app.settings.readoutPos]).toEqual([true, 'top']);
});

test('blocked_storage_keeps_the_choice_for_the_session', async () => {
  const boom = () => { throw new Error('SecurityError'); };
  const s = setup({ storage: { getItem: boom, setItem: boom, removeItem: boom } });
  await s.app.connect(false);
  s.worker.sent.length = 0;
  await s.app.setPicture('brightness', 40);
  await s.app.setPref('readoutPos', 'right');
  expect([s.app.settings.brightness, s.app.settings.readoutPos]).toEqual([40, 'right']);
  expect(s.worker.sent).toEqual(['look 40 0 0']);
});

// ---- unplug (the radio's rx_state 'lost': the shell reconnects) ----
const watchStatus = { mode: 'watch', watch_hz: 5658e6, watch: { mhz: 5658, name: 'R1', locked: true, fps: 59.9 }, ant_snr_db: [24, 18], pilots: [] };

async function flying() {
  const s = setup();
  await s.app.connect(false);
  s.worker.emit({ ev: 'status', st: watchStatus });
  expect(s.app.flying).toBe(true);
  return s;
}

test('unplug_while_flying_keeps_video', async () => {
  const s = await flying();
  s.worker.emit({ ev: 'status', st: { ...watchStatus, rx_state: 'lost' } });
  expect(s.worker.sent).toContain('close');
  expect(s.app.state).toBe(AppState.NO_ADAPTER);
  expect(s.app.sheet).toBe('none');
  expect(s.app.video.pill.title).toBe('Adapter unplugged');
  // the radio's own status (closed now) does not replace the last one: it is replayed
  s.worker.emit({ ev: 'status', st: { mode: 'idle', open: false, pilots: [] } });
  expect(s.app.video.pill.title).toBe('Adapter unplugged');
  expect(s.app.video.antennas.map((a) => a.text)).toEqual(['lost', 'lost']);
});

test('unplug_not_flying_shows_the_card', async () => {
  const s = setup();
  await s.app.connect(false);
  s.worker.emit({ ev: 'status', st: { mode: 'idle', pilots: [] } });
  s.worker.emit({ ev: 'status', st: { mode: 'idle', pilots: [], rx_state: 'lost' } });
  expect(s.app.state).toBe(AppState.NO_ADAPTER);
  expect(s.app.sheet).toBe('card');
});

// ---- the final review's fixes ----
test('worker_error_is_fatal', async () => {
  const worker = fakeWorker();
  const radio = createRadio(worker);
  let fatal = null;
  radio.on('fatal', (m) => (fatal = m));
  worker.onerror({ message: 'import failed' });
  expect(fatal).toMatch(/import failed/);
});

test('status_silence_stops_the_view', async () => {
  vi.useFakeTimers();
  let t = 0;
  const worker = fakeWorker();
  const radio = createRadio(worker);
  const app = createApp({ radio, usb: fakeUsb(1), prefs: makePrefs(memory()), now: () => t });
  await app.connect(false);
  worker.emit({ ev: 'status', st: watchStatus });
  t = 1000; await vi.advanceTimersByTimeAsync(1000);
  expect(app.state).toBe(AppState.RUNNING); // 1 s: still fine
  t = 3000; await vi.advanceTimersByTimeAsync(2000);
  expect(app.state).toBe(AppState.ERROR);
  expect(app.errorTitle).toBe('The receiver stopped');
});

test('fake_worker_answers_new_commands', async () => {
  const w = fakeWorker();
  const radio = createRadio(w);
  expect(await radio.cmd('narrow 1')).toMatchObject({ ok: true, text: 'on' });
  expect(JSON.parse((await radio.cmd('spectrum 5630000000 5955000000')).text).bin_mhz).toBe(0.5);
  w.postMessage({ t: 'only', index: 1 });
  expect(w.only).toEqual([1]);
});

// ---- one window of several (multi): the claim loop, narrow, the looping scan ----
// a window with another of this page's open (the shell sets narrow then)
const setupMulti = (o) => { const s = setup(o); s.app.narrow = true; return s; };
const busy = { ok: false, text: 'claim failed (adapter busy?)' };

test('multi_connect_skips_a_busy_adapter', async () => {
  const s = setupMulti({ devices: 2, replies: { open: [busy, 'USB 3'] } });
  expect(await s.app.connect(false)).toBe(true);
  expect(s.worker.only).toEqual([0, 1]);
  expect(s.app.state).toBe(AppState.RUNNING);
});

// Windows: Chrome refuses a descriptor read on an adapter another window claimed, so libusb skips it and usb3 / open
// find nothing; that one is busy too, not a failed start
const hidden = { ok: false, text: 'adapter not found' };

test('multi_connect_skips_an_adapter_windows_hides', async () => {
  const s = setupMulti({ devices: 2, replies: { usb3: ['NotFound', 'not_needed'], open: [hidden, 'USB 3'] } });
  expect(await s.app.connect(false)).toBe(true);
  expect(s.worker.only).toEqual([0, 1]);
  expect(s.app.state).toBe(AppState.RUNNING);
});

test('multi_one_adapter_windows_hides_opens_the_chooser', async () => {
  const s = setupMulti({ devices: 1, replies: { usb3: 'NotFound', open: hidden } });
  let asked = 0;
  s.usb.requestDevice = async () => { asked++; throw Object.assign(new Error('none'), { name: 'NotFoundError' }); };
  expect(await s.app.connect(true)).toBe(false);
  expect(asked).toBe(1);
  expect(s.app.state).toBe(AppState.NO_ADAPTER);
  expect(s.app.errorDetail).toBe('No free adapter');
});

// the only window: an adapter another tab or program holds is the access error, not a quiet "No free adapter"
test('lone_window_busy_is_the_access_error', async () => {
  const s = setup({ replies: { open: busy } });
  expect(await s.app.connect(false)).toBe(false);
  expect(s.app.state).toBe(AppState.ERROR);
  expect(s.app.errorBody).toMatch(/other programs or tabs/);
});

test('multi_connect_all_busy_is_no_free_adapter', async () => {
  const s = setupMulti({ devices: 2, replies: { open: busy } });
  expect(await s.app.connect(false)).toBe(false);
  expect(s.app.state).toBe(AppState.NO_ADAPTER);
  expect(s.app.errorDetail).toBe('No free adapter');
});

test('multi_all_busy_chooser_closed_is_no_free_adapter', async () => {
  const s = setupMulti({ devices: 1, replies: { open: busy } });
  s.usb.requestDevice = async () => { throw Object.assign(new Error('none'), { name: 'NotFoundError' }); };
  expect(await s.app.connect(true)).toBe(false);
  expect(s.app.errorDetail).toBe('No free adapter');
});

test('multi_usb3_not_back_is_an_error', async () => {
  vi.useFakeTimers();
  const s = setupMulti({ replies: { usb3: 'requested' } });
  const done = s.app.connect(false);
  await vi.advanceTimersByTimeAsync(8000);
  expect(await done).toBe(false);
  expect(s.app.state).toBe(AppState.ERROR);
  expect(s.app.errorBody).toBe('The adapter did not come back after switching to USB 3. Unplug it and plug it in again.');
});

test('multi_usb3_switch_starts_over', async () => {
  const s = setupMulti({ devices: 2, replies: { usb3: ['requested', 'not_needed'], open: [busy, 'USB 3'] } });
  const done = s.app.connect(false);
  await vi.waitFor(() => expect(s.app.state).toBe(AppState.SWITCHING));
  s.usb.replug();
  expect(await done).toBe(true);
  expect(s.worker.only).toEqual([0, 0, 1]); // re-enumerated: the list order may differ, so from the first again
});

test('multi_ignores_usb_disconnect', async () => {
  const s = setupMulti({ devices: 2 });
  await s.app.connect(false);
  s.usb.unplug(1);
  expect(s.app.state).toBe(AppState.RUNNING);
});

test('multi_fresh_connect_does_not_tune', async () => {
  const s = setupMulti();
  s.prefs.remember({ hz: 5658e6 }); // another window's channel
  await s.app.connect(false);
  expect(s.worker.sent.some((c) => c.startsWith('watch '))).toBe(false);
});

test('multi_reconnect_mid_flight_rewatches_its_own_channel', async () => {
  const s = setupMulti();
  await s.app.connect(false);
  s.worker.emit({ ev: 'status', st: watchStatus });
  s.prefs.remember({ hz: 5769e6 }); // another window watched since
  s.worker.emit({ ev: 'status', st: { ...watchStatus, rx_state: 'lost' } });
  expect(s.app.state).toBe(AppState.NO_ADAPTER);
  s.worker.sent.length = 0;
  await s.app.connect(false);
  expect(s.worker.sent).toContain('watch 5658000000');
});

// a watch: the radio restarts it at the new rate itself (Radio::set_narrow), so a pick whose status has not come yet
// follows too
test('set_narrow_on_a_watch_sends_only_narrow', async () => {
  const s = setup();
  await s.app.connect(false);
  s.worker.emit({ ev: 'status', st: { mode: 'watch', watch: { mhz: 5769, name: 'R4', locked: true }, pilots: [] } });
  s.worker.sent.length = 0;
  await s.app.setNarrow(true);
  expect(s.app.narrow).toBe(true);
  expect(s.worker.sent).toEqual(['narrow 1']);
  expect(s.prefs.analogRate).toBe(makePrefs(memory()).analogRate); // the stored rate is never changed by narrow
});

// the radio opens at the rate narrow says: a window added as the second streams at 10 MS/s from its open
test('connect_sends_narrow_before_open', async () => {
  const s = setupMulti();
  s.app.narrow = true;
  await s.app.connect(false);
  const at = (c) => s.worker.sent.findIndex((x) => x.startsWith(c));
  expect(at('narrow 1')).toBeGreaterThanOrEqual(0);
  expect(at('narrow 1')).toBeLessThan(at('usb3'));
  expect(at('narrow 1')).toBeLessThan(at('open'));
  expect(s.worker.sent.filter((c) => c.startsWith('narrow'))).toEqual(['narrow 1']);
});

// an idle window: the radio retunes its idle stream itself on narrow (Radio::set_narrow); no idle or watch from here,
// which could undo a pick whose status has not come yet
test('set_narrow_on_an_idle_window_sends_only_narrow', async () => {
  const s = setupMulti();
  await s.app.connect(false);
  s.worker.emit({ ev: 'status', st: { mode: 'idle', pilots: [] } });
  s.worker.sent.length = 0;
  await s.app.setNarrow(true);
  expect(s.worker.sent).toEqual(['narrow 1']);
});

test('survey_then_close_resumes', async () => {
  const s = setup();
  await s.app.connect(false);
  s.worker.emit({ ev: 'status', st: watchStatus });
  s.app.survey(false);
  expect(s.worker.sent.at(-1)).toBe('survey 0');
  s.app.endSurvey(null);
  expect(s.worker.sent.at(-1)).toBe('watch 5658000000');

  const idle = setup();
  await idle.app.connect(false);
  idle.app.survey(true);
  expect(idle.worker.sent.at(-1)).toBe('survey 1');
  idle.app.endSurvey(null);
  expect(idle.worker.sent.at(-1)).toBe('stop');
  idle.app.endSurvey(5769e6);
  expect(idle.worker.sent.at(-1)).toBe('watch 5769000000');
});

test('survey_again_keeps_the_channel_to_go_back_to', async () => {
  const s = setup();
  await s.app.connect(false);
  s.worker.emit({ ev: 'status', st: watchStatus });
  s.app.survey(false);
  s.worker.emit({ ev: 'status', st: { ...watchStatus, mode: 'scan', watch: undefined, watch_hz: 0 } }); // nothing watched while it scans
  s.app.survey(true); // the Low band toggle, or Scan after Stop
  s.app.endSurvey(null);
  expect(s.worker.sent.at(-1)).toBe('watch 5658000000');
});

test('sliders_and_the_band_picture_do_not_fill_the_log', async () => {
  const radio = createRadio(fakeWorker({ replies: { look: ['0 0 0', { ok: false, text: 'bad arguments' }] } }));
  const log = [];
  radio.on('log', (t) => log.push(t));
  for (const c of ['look 0 0 0', 'spectrum 1 2', 'ridge 1', 'look x']) await radio.cmd(c);
  expect(log).toEqual(['> ridge 1', '< ridge: ridge', '< look: bad arguments']);
});

test('snapshot_is_the_pictures_bytes_or_null', async () => {
  const whole = 'BwcH'.repeat((240 * 180 * 4) / 3); // every byte 7
  const s = setup({ replies: { snapshot: [whole, { ok: false, text: 'gone' }, 'AAAA'] } });
  await s.app.connect(false);
  const got = await s.app.snapshot(5);
  expect(s.worker.sent.at(-1)).toBe('snapshot 5');
  expect([got.length, got[0], got.at(-1)]).toEqual([240 * 180 * 4, 7, 7]);
  expect(await s.app.snapshot(5)).toBe(null); // its channel was dropped meanwhile
  expect(await s.app.snapshot(5)).toBe(null); // not a whole picture
});

test('a_long_reply_is_cut_in_the_log', async () => { // a picture is 230 KB of text
  const radio = createRadio(fakeWorker({ replies: { snapshot: 'A'.repeat(5000), open: 'USB 3' } }));
  const log = [];
  radio.on('log', (t) => log.push(t));
  expect((await radio.cmd('snapshot 1')).text.length).toBe(5000);
  await radio.cmd('open');
  expect(log.every((t) => t.length < 250)).toBe(true);
  expect(log.at(-1)).toBe('< open: USB 3');
});

test('spectrum_and_close', async () => {
  const s = setup();
  await s.app.connect(false);
  expect((await s.app.spectrum(5630e6, 5955e6)).binMhz).toBe(0.5);
  expect(s.worker.sent.at(-1)).toBe('spectrum 5630000000 5955000000');
  await s.app.close();
  expect(s.worker.sent.at(-1)).toBe('close');
  expect(s.app.state).toBe(AppState.NO_ADAPTER);
});

test('multi_all_busy_chooser_adds_one', async () => {
  const s = setupMulti({ replies: { open: [busy, busy, 'USB 3'] } });
  const t4u = (await s.usb.getDevices())[0];
  let list = [t4u];
  s.usb.getDevices = async () => list;
  s.usb.requestDevice = async () => (list = [t4u, { ...t4u }])[1]; // the user pairs a second adapter
  expect(await s.app.connect(true)).toBe(true);
  expect(s.worker.only).toEqual([0, 0, 1]); // paired one more: the list's order may differ, so from the first again
});

// the claim loop outlasts the click's activation: the chooser then refuses, as if closed
test('multi_all_busy_chooser_refused_is_no_free_adapter', async () => {
  const s = setupMulti({ replies: { open: busy } });
  s.usb.requestDevice = async () => { throw Object.assign(new Error('needs a user gesture'), { name: 'SecurityError' }); };
  expect(await s.app.connect(true)).toBe(false);
  expect(s.app.state).toBe(AppState.NO_ADAPTER);
  expect(s.app.errorDetail).toBe('No free adapter');
});

// a closed window, or an add that failed, keeps no watchdog running (each holds its app alive)
test('the_watchdog_runs_only_while_a_window_is_open', async () => {
  vi.useFakeTimers();
  const failed = setupMulti({ replies: { open: busy } });
  expect(await failed.app.connect(false)).toBe(false);
  expect(vi.getTimerCount()).toBe(0);
  const s = setupMulti();
  expect(await s.app.connect(false)).toBe(true);
  expect(vi.getTimerCount()).toBe(1);
  await s.app.close();
  expect(vi.getTimerCount()).toBe(0);
});

test('multi_usb2_adapter_does_not_block_the_next', async () => {
  const s = setupMulti({ devices: 2, replies: { open: ['USB 2', 'USB 3'] } });
  expect(await s.app.connect(false)).toBe(true);
  expect(s.worker.only).toEqual([0, 1]);
  expect(s.worker.sent.filter((c) => c === 'open' || c === 'close')).toEqual(['open', 'close', 'open']);
});

test('multi_usb2_and_busy_says_usb2', async () => {
  for (const open of [['USB 2', busy], [busy, 'USB 2']]) {
    const s = setupMulti({ devices: 2, replies: { open } });
    let asked = 0;
    s.usb.requestDevice = async () => { asked++; };
    expect(await s.app.connect(true)).toBe(false);
    expect(s.app.state).toBe(AppState.USB2);
    expect(asked).toBe(0);
  }
});

// every 8812BU starts at USB 2 after a plug: the one stuck there is switched once, so the good one gets its switch too
test('multi_each_adapter_gets_its_own_usb3_switch', async () => {
  const s = setupMulti({ devices: 2, replies: { usb3: 'requested', open: ['USB 2', 'USB 3'] } });
  let list = await s.usb.getDevices();
  s.usb.getDevices = async () => list;
  const done = s.app.connect(false);
  for (const i of [0, 1]) {
    await vi.waitFor(() => { expect(s.app.state).toBe(AppState.SWITCHING); expect(s.worker.sent.filter((c) => c === 'usb3').length).toBe(i + 1); });
    list = list.map((d, j) => (j === i ? { ...d } : d)); // back as a new device
    s.usb.replug();
  }
  expect(await done).toBe(true);
  expect(s.worker.sent.filter((c) => c === 'usb3').length).toBe(2);
  expect(s.worker.only.at(-1)).toBe(1);
});

// at USB 2 an open takes longer than the command timeout, and the radio is stuck until it ends: such an adapter is
// passed over unopened (its one switch tried first)
test('multi_an_adapter_at_usb2_is_never_opened', async () => {
  for (const versions of [[2, 3], [3, 2], [2, 2]]) {
    const s = setupMulti({ devices: 2, replies: { usb3: 'already_tried' } });
    (await s.usb.getDevices()).forEach((d, i) => (d.usbVersionMajor = versions[i]));
    let opened = [];
    s.worker.onCmd = (c) => c === 'open' && opened.push(s.worker.only.at(-1));
    const good = versions.indexOf(3);
    expect(await s.app.connect(false)).toBe(good >= 0);
    expect(opened).toEqual(good >= 0 ? [good] : []);
    expect(s.app.state).toBe(good >= 0 ? AppState.RUNNING : AppState.USB2);
  }
});

// an adapter starts at USB 2, and the system's own Wi-Fi driver on it keeps the switch out (#54): the driver, not the port
test('usb2_with_the_systems_driver_on_it_asks_for_the_driver', async () => {
  for (const usb3 of ['NotFound', 'failed: adapter not found', 'failed: open: LIBUSB_ERROR_ACCESS', 'failed: claim: LIBUSB_ERROR_BUSY'])
    for (const make of [setup, setupMulti]) {
      const s = make({ replies: { usb3 } });
      (await s.usb.getDevices())[0].usbVersionMajor = 2;
      expect(await s.app.connect(true)).toBe(false);
      expect(s.app.state).toBe(AppState.ERROR);
      expect(s.app.driverHint).toBe(true);
      expect(s.app.errorDetail).toBe(usb3);
      expect(s.worker.sent).not.toContain('open');
    }
  // the switch had the adapter: the port, the cable or the chip
  for (const usb3 of ['already_tried', 'unsupported', 'failed: read 0x000000c4 failed: LIBUSB_ERROR_IO']) {
    const s = setup({ replies: { usb3 } });
    (await s.usb.getDevices())[0].usbVersionMajor = 2;
    await s.app.connect(true);
    expect(s.app.state).toBe(AppState.USB2);
  }
});

test('one_without_the_driver_does_not_block_the_next', async () => {
  const s = setupMulti({ devices: 2, replies: { usb3: ['NotFound', 'not_needed'] } });
  (await s.usb.getDevices())[0].usbVersionMajor = 2;
  expect(await s.app.connect(false)).toBe(true);
  expect(s.worker.only).toEqual([0, 1]);
});

// the same at USB 3 (it stays there until it loses power): on Windows libusb does not list it
test('usb3_with_the_systems_driver_on_it_asks_for_the_driver', async () => {
  const s = setup({ replies: { usb3: 'NotFound', open: hidden } });
  await s.app.connect(false);
  expect(s.app.state).toBe(AppState.ERROR);
  expect(s.app.driverHint).toBe(true);
});

test('multi_no_driver_and_busy_asks_for_the_driver', async () => {
  for (const usb3 of [['NotFound', 'not_needed'], ['not_needed', 'NotFound']]) {
    const s = setupMulti({ devices: 2, replies: { usb3, open: busy } });
    (await s.usb.getDevices())[usb3.indexOf('NotFound')].usbVersionMajor = 2;
    let asked = 0;
    s.usb.requestDevice = async () => { asked++; };
    expect(await s.app.connect(true)).toBe(false);
    expect(s.app.driverHint).toBe(true);
    expect(asked).toBe(0);
  }
});

test('unplugged_while_the_receiver_loads_is_not_the_driver', async () => {
  const s = setup();
  const lists = [await s.usb.getDevices(), []];
  s.usb.getDevices = async () => lists.shift() ?? [];
  await s.app.connect(false);
  expect(s.app.state).toBe(AppState.ERROR);
  expect(s.app.errorBody).toMatch(/^Unplug the adapter/);
  expect(s.app.driverHint).toBe(false);
});
