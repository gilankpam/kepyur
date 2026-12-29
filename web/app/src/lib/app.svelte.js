// The app's state and actions: MainActivity.kt's connect / render / pick / scan / settings, mapped to WebUSB.
import { untrack } from 'svelte';
import { parseStatus } from './status.js';
import { parseChannels } from './channels.js';
import { SignalTracker, AppState, Sheet, sheetFor } from './signal.js';
import { DIV_BEST, DIV_COMBINE } from './kinds.js';
import { cutLog, reportText } from './report.js';
import { LOOK, pictureFrom, rateSel } from './prefs.js';
import { parseSpectrum } from './spectrum.js';
import { SNAP_W, SNAP_H } from './panel.js';

// T4U v3, T3U, T3U Plus; BUFFALO WI-U3-866DHP; Realtek's own 8812BU id (public/pin.js has a copy: the worker counts the same ones)
export const ADAPTERS = [0x0115, 0x012d, 0x0138].map((productId) => ({ vendorId: 0x2357, productId }))
  .concat({ vendorId: 0x0411, productId: 0x03d0 }, { vendorId: 0x0bda, productId: 0xb812 });
export const ours = (d) => ADAPTERS.some((a) => a.vendorId === d.vendorId && a.productId === d.productId);
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
// another window holds this adapter: Linux fails the claim; on Windows Chrome refuses even a descriptor read while
// another context has it claimed, so libusb's WebUSB backend skips it and the open reports "adapter not found"
const BUSY = /claim|busy|adapter not found/i;
// the USB 3 switch could not get at the adapter: the system's own Wi-Fi driver has it (Windows: libusb does not even list it)
const NO_ACCESS = /^(notfound|failed: (adapter not found|open:|claim:))/i;
const LOG_LINES = 2000; // 10 minutes of a watch is ~150 lines; Report a problem cuts by time and size (report.js)

// One window (the shell's): it claims the first free paired adapter; an unplug shows as the radio's rx_state 'lost'
// (the shell reconnects); a fresh connect never tunes by itself.
/** picture: what its picture's settings start at (none: plain); the rest of the settings are all windows' (prefs) */
export function createApp({ radio, usb, prefs, picture = null, now = () => performance.now() }) {
  const tracker = new SignalTracker();
  const log = []; // the last LOG_LINES lines, always (Copy details, Report a problem, ?debug)
  const logT = []; // Date.now() of each line in log
  let switching = false; // the USB 3 switch: the adapter disconnects on purpose
  let lastWatchKey = '';
  let watchingHz = 0;
  let testPlan = [], testRunning = false, testResults = [];
  let connectGen = 0; // each connect's number: an unplug or a newer connect supersedes the one in flight
  let lastStatusAt = 0; // the radio's status comes every 250 ms; silence means the receiver stopped
  let lastRunning = null; // the last status while running: replayed while unplugged mid-flight (the radio is closed)
  let resumeHz = 0; // watched when the looping scan opened: back to it when it closes without a pick
  let surveying = false; // a Scan dialog is open: surveying again (Low band, Scan after Stop) keeps resumeHz

  const app = $state({
    state: AppState.NO_ADAPTER,
    errorTitle: '', errorBody: '', errorDetail: '', driverHint: false,
    status: null, // parsed (status.js), the last one
    raw: null, // the last status as the radio sent it (?debug)
    video: null, // SignalTracker's VideoState
    sheet: Sheet.STATUS_CARD,
    flying: false,
    watched: null, // {hz} watched now, from the last status
    channels: [],
    testLine: null, statsOn: false, logTick: 0,
    narrow: false, // every stream at 10 MS/s (2+ windows); the stored rate stays as it is
    settings: { stabilize: prefs.stabilize, ridge: prefs.ridge, analogRate: prefs.analogRate, diversity: prefs.diversity, readout: prefs.readout, readoutPos: prefs.readoutPos,
      ...pictureFrom(picture) },
    recent: prefs.recent, last: prefs.last,
    painted: null, // {n, ms}: frames the worker drew in the last second, and their mean age when drawn (?debug)
    // the video's canvas, handed to the worker once: frames are drawn there, never copied to the page
    attachCanvas: (c) => { const off = c.transferControlToOffscreen(); radio.post({ t: 'canvas', canvas: off }, [off]); },

    connect, retry, pick, command: (t) => cmd(t), stopScan, setPref, setPicture, startUsbTest, details, report, logLines: () => log,
    setNarrow, survey, endSurvey, spectrum, snapshot, close,
    get unplugged() { return app.flying && app.state === AppState.NO_ADAPTER; },
  });

  function addLog(line) {
    log.push(`${new Date().toLocaleTimeString()} ${line}`);
    logT.push(Date.now());
    if (log.length > LOG_LINES) { log.shift(); logT.shift(); }
    app.logTick++;
  }
  radio.on('log', addLog);
  radio.on('fatal', (msg) => fail('The receiver could not start', 'This browser could not run the receiver. Use a current Chrome or Edge.', msg));
  radio.on('status', (e) => (lastStatusAt = now()));
  radio.on('status', (e) => render({ ...e.st, sent: e.sent, skipped: e.skipped })); // + the bridge's frame counts (?debug)
  radio.on('painted', (m) => (app.painted = m));

  const cmd = (text) => radio.cmd(text);

  function setState(s) {
    app.state = s;
    if (s === AppState.RUNNING && !watchdog) watchdog = setInterval(checkStatus, 500); // (a failed add never runs one)
    app.sheet = sheetFor(s, app.status?.mode ?? 'idle', app.flying);
  }

  function fail(title, body, detail, driverHint = false) {
    addLog(`error: ${title}: ${detail}`);
    Object.assign(app, { errorTitle: title, errorBody: body, errorDetail: detail, driverHint });
    setState(AppState.ERROR);
  }

  async function paired() {
    return (await usb.getDevices()).filter(ours);
  }

  function waitForAdapter(ms) {
    return new Promise((resolve) => {
      const t = setTimeout(() => done(false), ms);
      const on = (e) => ours(e.device) && done(true);
      function done(v) {
        clearTimeout(t);
        usb.removeEventListener('connect', on);
        resolve(v);
      }
      usb.addEventListener('connect', on);
    });
  }

  // A frozen picture that still looks healthy is the worst failure: no status for 1.5 s while running stops the view.
  let watchdog = 0; // from the first RUNNING until close()
  function checkStatus() {
    if (app.state === AppState.RUNNING && now() - lastStatusAt > 1500)
      fail('The receiver stopped', 'The receiver in this page stopped responding. Try again, or reload the page.',
        `no status for ${((now() - lastStatusAt) / 1000).toFixed(1)} s`);
  }

  /** true when RUNNING */
  async function connect(fromClick) {
    await tryConnect(fromClick);
    return app.state === AppState.RUNNING;
  }

  async function tryConnect(fromClick) {
    if ([AppState.OPENING, AppState.RUNNING, AppState.SWITCHING].includes(app.state)) return;
    const gen = ++connectGen;
    const stale = () => gen !== connectGen; // unplugged, or another connect took over: stop quietly
    try {
      if (!(await paired()).length) {
        if (stale()) return;
        if (!fromClick) return setState(AppState.NO_ADAPTER);
        try {
          await usb.requestDevice({ filters: ADAPTERS });
          app.onChosen?.(); // the shell shows the window now (none was free before the chooser)
        } catch (e) {
          if (e.name === 'NotFoundError') return setState(AppState.NO_ADAPTER); // the chooser was closed
          throw e;
        }
      }
      if (stale()) return;
      setState(AppState.OPENING);
      await radio.ready();
      if (stale()) return;
      await cmd(`narrow ${app.narrow ? 1 : 0}`); // before open: the radio opens (and idles) at 10 MS/s when narrow
      if (stale()) return;
      // two adapters look alike (same serial, no bus/port), so each paired one in turn, shown alone to libusb;
      // one another window holds fails its claim
      let list = await paired(), n = list.length, switches = 0, asked = false, op = { ok: false, text: 'adapter not found' }; // unplugged mid-start: none to try
      let locked = ''; // why the USB 3 switch could not get at an adapter still at USB 2 (NO_ACCESS)
      const switched = new Set(), usb2 = new Set(); // of list: back from a USB 3 switch (one each); at USB 2
      for (let i = 0; i < n; i++) {
        if (usb2.has(list[i])) continue;
        radio.post({ t: 'only', index: i });
        let why = ''; // the switch's answer, when it was not switched
        if (switches < n && !switched.has(list[i])) { // at most n per connect: one on a USB 2 port comes back at USB 2 each time
          switching = true;
          const sw = await cmd('usb3');
          if (stale()) return (switching = false);
          if (/^requested/i.test(sw.text)) {
            switches++;
            setState(AppState.SWITCHING);
            const back = await waitForAdapter(8000);
            if (stale()) return (switching = false);
            const after = await paired();
            if (!back || !after.length) {
              switching = false;
              return fail('The adapter did not come back', 'The adapter did not come back after switching to USB 3. Unplug it and plug it in again.', 'not back 8 s after the USB 3 switch');
            }
            after.filter((d) => !list.includes(d)).forEach((d) => switched.add(d)); // it comes back as a new device
            list = after;
            await sleep(300);
            if (stale()) return (switching = false);
            setState(AppState.OPENING);
            switching = false;
            i = -1; // re-enumerated: the list's order may have changed, so from the first again (busy ones fail fast)
            continue;
          }
          switching = false;
          why = sw.text;
        }
        if (list[i]?.usbVersionMajor < 3) { // still at USB 2: no video, and its open outlasts the command timeout
          if (NO_ACCESS.test(why)) { // not the port's fault
            locked = why;
            continue;
          }
          usb2.add(list[i]);
          op = { ok: false, text: 'USB 2' };
          continue;
        }
        op = await cmd('open');
        if (stale()) return;
        if (op.ok && op.text === 'USB 2') { // no video from this one: the next may be on a USB 3 port
          await cmd('close');
          if (stale()) return;
          usb2.add(list[i]);
          op = { ok: false, text: 'USB 2' };
          continue;
        }
        if (op.ok || !BUSY.test(op.text)) break;
        if (i === n - 1 && fromClick && !asked && !usb2.size && !locked) { // every one busy: the chooser, for an adapter not yet paired
          asked = true;
          try {
            await usb.requestDevice({ filters: ADAPTERS });
            app.onChosen?.();
            i = -1; // paired one more: the list's order may have changed, so from the first again (as after a switch)
          } catch (e) {
            // NotFoundError: the chooser was closed; SecurityError: the claims outlasted the click's activation
            if (e.name !== 'NotFoundError' && e.name !== 'SecurityError') throw e;
          }
          if (stale()) return;
          list = await paired();
          n = list.length;
        }
      }
      const noAccess = (text) => fail('Could not open the adapter', 'Close other programs or tabs using it. On Windows or Linux, set up the driver first.', text, true);
      if (!op.ok && locked) return noAccess(locked);
      if (!op.ok && usb2.size) return setState(AppState.USB2);
      if (app.narrow && !op.ok && BUSY.test(op.text)) { // a lone window gets the access error below, as before multi-window
        addLog('no free adapter');
        setState(AppState.NO_ADAPTER);
        app.errorDetail = 'No free adapter';
        return;
      }
      if (!op.ok) {
        const access = n && /access|claim|busy|not found|LIBUSB_ERROR|permission|denied/i.test(op.text); // n 0: unplugged, not the driver
        return access
          ? noAccess(op.text)
          : fail('The radio did not start', 'Unplug the adapter, plug it back in and try again.', op.text);
      }
      await cmd(`diversity ${prefs.diversity === 'best' ? DIV_BEST : DIV_COMBINE}`);
      await cmd(`stabilize ${prefs.stabilize ? 1 : 0}`);
      await cmd(`ridge ${prefs.ridge ? 1 : 0}`);
      await sendLook();
      await cmd(`watchrate ${rateSel(prefs.analogRate)}`);
      if (stale()) return;
      const ch = await cmd('channels');
      if (stale()) return;
      app.channels = parseChannels(ch.text);
      lastStatusAt = now();
      setState(AppState.RUNNING);
      // a replug mid-flight: back to this window's own channel (prefs are shared), not the start panel
      if (app.flying && watchingHz) pick({ hz: watchingHz });
    } catch (e) {
      switching = false;
      if (stale()) return;
      fail('Could not connect', 'Unplug the adapter, plug it back in and try again.', e?.message ?? String(e));
    }
  }

  // the card's Try again: the radio closed, then a fresh connect (a click, so the chooser may open)
  function retry() {
    radio.cmd('close').catch(() => {});
    app.state = AppState.NO_ADAPTER;
    return connect(true);
  }

  // the adapter went away: the radio closed; mid-flight the video view stays (last frame, red edges, the pill)
  function unplugged() {
    if (switching || ![AppState.RUNNING, AppState.OPENING, AppState.USB2].includes(app.state)) return;
    addLog(`adapter unplugged${app.flying ? ' while watching' : ''}`);
    connectGen++; // a connect still in flight stops where it is
    cmd('close').catch(() => {});
    setState(AppState.NO_ADAPTER);
    if (app.flying && lastRunning) render(lastRunning);
  }

  function render(st) {
    app.raw = st;
    if (app.unplugged) st = lastRunning; // the video view keeps the last picture's figures, marked lost
    else if (app.state !== AppState.RUNNING) return;
    else lastRunning = st;
    if (st.rx_state === 'lost' && !app.unplugged) return unplugged();
    const rs = parseStatus(st);
    app.status = rs;
    const m = rs.mode;
    const t = st.test;
    app.testLine = m === 'test'
      ? (t ? `${(t.rate_msps ?? 0).toFixed(0)} MS/s  ${(t.seconds ?? 0).toFixed(0)} s  banks ${t.banks} / ${t.expected}  gaps ${t.seq_gaps}  restarts ${t.restarts}  dropped ${t.queue_dropped}` : 'Starting…')
      : testRunning ? 'Starting…' : null;
    const watching = m === 'watch' && rs.watch ? { hz: st.watch_hz || rs.watch.mhz * 1e6 } : null;
    if (watching) watchingHz = watching.hz;
    app.watched = watching;
    // a changed channel (scan end, Stop, a pick) is a new tune; a scan's (or Stop's) pick is remembered like the user's own
    const key = watching ? `${watching.hz}` : '';
    if (key !== lastWatchKey && watching) { tracker.tuned(now()); remember(watching); }
    lastWatchKey = key;
    app.video = tracker.update(rs, now(), app.unplugged);
    const sheet = testRunning ? Sheet.NONE : sheetFor(app.state, m, app.flying);
    app.sheet = sheet;
    if (m === 'watch') app.flying = true;
    else if (sheet === Sheet.PANEL) app.flying = false;
    if (testRunning && m === 'idle' && t?.done) { testResults.push(JSON.stringify(t)); nextTest(); }
    if (st.rx_state === 'error' && !app.unplugged) fail('The adapter stopped', 'Unplug the adapter, plug it back in and try again.', st.rx_error || 'rx error');
  }

  function remember(t) {
    prefs.remember(t);
    app.recent = prefs.recent;
    app.last = prefs.last;
  }

  function watch(hz) {
    endTest();
    tracker.tuned(now());
    return cmd(`watch ${Math.round(hz)}`);
  }

  // a row, Last used, the tune grid: the user's own choice
  function pick(t) {
    if (app.state !== AppState.RUNNING) return;
    watch(t.hz);
    watchingHz = t.hz;
    remember(t);
  }

  function stopScan() {
    if (app.state === AppState.RUNNING) cmd('stop');
  }

  // One look at a time: a slider moves faster than a busy radio answers, and only where it is now matters.
  let looking = null, lookChanged = false;
  function sendLook() {
    lookChanged = true;
    return (looking ??= (async () => {
      while (lookChanged) {
        lookChanged = false;
        await cmd(`look ${LOOK.map((k) => app.settings[k]).join(' ')}`).catch(() => {});
      }
      looking = null;
    })());
  }

  /** This window's own: the shell stores it. */
  async function setPicture(key, v) {
    app.settings[key] = v;
    if (LOOK.includes(key)) await sendLook();
  }

  async function setPref(key, v) {
    prefs[key] = v;
    app.settings[key] = v; // (not read back: blocked storage would undo it)
    if (key === 'stabilize' || key === 'ridge') return void (await cmd(`${key} ${v ? 1 : 0}`));  // the radio takes it up in a running watch
    if (key === 'diversity') await cmd(`diversity ${v === 'best' ? DIV_BEST : DIV_COMBINE}`);
    else if (key === 'analogRate') await cmd(`watchrate ${rateSel(prefs.analogRate)}`);
    else return;
    // the decoder is rebuilt by a new watch (only a watch in the last status)
    if (app.status?.watch && app.state === AppState.RUNNING) await watch(watchingHz);
  }

  // 2+ windows: every stream at 10 MS/s; the radio restarts an idle stream or a watch at the new rate itself (Radio::set_narrow)
  async function setNarrow(on) {
    app.narrow = on;
    if (app.status?.watch) tracker.tuned(now()); // the restart reads as tuning, not lost
    await cmd(`narrow ${on ? 1 : 0}`);
  }

  // the Scan dialog: the scan loops as the band picture until closed
  function survey(lowBand) {
    if (app.state !== AppState.RUNNING) return;
    endTest();
    if (!surveying) resumeHz = app.watched?.hz ?? 0;
    surveying = true;
    return cmd(`survey ${lowBand ? 1 : 0}`);
  }

  // closed on a pick, else back to what was watched, else idle (a looping scan's stop; its list kept)
  function endSurvey(pickHz) {
    surveying = false;
    if (app.state !== AppState.RUNNING) return;
    if (pickHz) pick({ hz: pickHz });
    else if (resumeHz > 0) watch(resumeHz);
    else cmd('stop');
  }

  async function spectrum(loHz, hiHz) {
    const r = await cmd(`spectrum ${Math.round(loHz)} ${Math.round(hiHz)}`).catch(() => null); // polled: a timeout is a missed frame
    return r?.ok ? parseSpectrum(r.text) : null;
  }

  /** The scan's picture with this number (a pilot's pic), SNAP_W x SNAP_H RGBA; null: gone, or no answer. */
  async function snapshot(id) {
    const r = await untrack(() => cmd(`snapshot ${id}`)).catch(() => null); // (asked from an effect: the log it writes is state)
    if (!r?.ok) return null;
    const px = Uint8ClampedArray.from(atob(r.text), (c) => c.charCodeAt(0));
    return px.length === SNAP_W * SNAP_H * 4 ? px : null;
  }

  // the window closed: the radio too (a stuck one cannot hold the close up past its timeout)
  async function close() {
    connectGen++; // a connect still in flight stops where it is
    clearInterval(watchdog);
    watchdog = 0;
    await cmd('close').catch(() => {});
    setState(AppState.NO_ADAPTER);
  }

  // a USB test cut short (a scan or watch): not rerun, the start panel back
  function endTest() {
    if (!testRunning) return;
    addLog('usbtest: interrupted');
    testRunning = false;
    testPlan = [];
  }

  function startUsbTest() {
    if (app.state !== AppState.RUNNING || testRunning) return;
    testPlan = [[1, 60], [2, 60]]; // 40 MS/s for 60 s, then 20 MS/s for 60 s
    testResults = [];
    nextTest();
  }

  function nextTest() {
    const t = testPlan.shift();
    if (!t) {
      testRunning = false;
      addLog(`usbtest: all done: ${testResults.join(' | ')}`);
      if (watchingHz) pick({ hz: watchingHz }); // back to this window's own channel (prefs.last is any window's), else idle
      return;
    }
    testRunning = true;
    addLog(`usbtest: rate_sel ${t[0]} for ${t[1]} s`);
    cmd(`test ${t[0]} ${t[1]}`);
  }

  /** "Copy details": the error, then Report a problem's text. */
  function details() {
    return [app.errorTitle, app.errorDetail, '', report()].join('\n');
  }

  /** Report a problem: a header (build, browser, OS, adapter) and the recent log, as one code block. */
  function report() {
    const nav = globalThis.navigator;
    const header = [`Kepyur ${typeof __BUILD__ === 'string' ? __BUILD__ : 'dev'}`, nav?.userAgent?.match(/(Edg|Chrome)\/[\d.]+/)?.[0],
      nav?.userAgentData?.platform ?? nav?.platform, app.status && `${app.status.chip || 'Adapter'} · USB ${app.status.usb3 ? 3 : 2}`]
      .filter(Boolean).join(' · ');
    return reportText(header, cutLog(log, logT));
  }

  return app;
}
