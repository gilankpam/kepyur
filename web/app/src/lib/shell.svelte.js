// The page's windows (1 to MAX_WINDOWS, one adapter each, each its own worker + createApp): opened one at a time,
// every stream narrow (10 MS/s) with 2+ open, the Scan dialog's window and its fill, the last session.
import { createApp, ours } from './app.svelte.js';
import { AppState } from './signal.js';
import { pictureFrom } from './prefs.js';
import { MAX_WINDOWS, fillAssignments } from './windows.js';
import { LIVE_S } from './panel.js';

/** makeRadio: () => ({radio, terminate}), one per window */
export function createShell({ usb, prefs, makeRadio, now }) {
  const terminates = new Map(); // id -> its worker's terminate
  const savedHz = new Map(); // id -> watched hz at its last status: a change saves the session
  const identifyTimers = new Map();
  let nextId = 1;
  let lastPictures = prefs.pictures; // the last session's, until a window has opened
  let chain = Promise.resolve(); // addWindow: one open at a time (claims are tried in turn)
  let scanHz = null; // what the scanning window watched when Scan opened (it goes back to it): never handed out
  let filled = new Map(); // id -> hz this scan handed out, until that window's status shows it
  // shortcut: a window handed a channel this scan is not refilled if it goes idle again; release on idle if that matters

  const shell = $state({
    windows: [], // {id, app, identify, connect (not queued: the shell's own), opening}, grid order: window number = index + 1
    paired: 0,
    focusId: null, scanId: null,
    lastAdd: null, // the app of the add in flight, or of the last one that failed (its state and error say why); null once added
    get prefs() { return prefs; }, // not proxied: a getter
    get free() { return Math.max(0, shell.paired - shell.windows.length); },
    addWindow, closeWindow, openScan, closeScan, identify, start, setPref, setPicture,
  });

  const byId = (id) => shell.windows.find((w) => w.id === id);
  const opened = () => shell.windows.filter((w) => !w.opening); // an add in flight shows, but is no window yet
  const refresh = () => usb.getDevices().then((d) => void (shell.paired = d.filter(ours).length), () => {});
  usb.addEventListener('connect', refresh);
  usb.addEventListener('disconnect', refresh);
  refresh();

  usb.addEventListener('connect', (e) => {
    if (!ours(e.device)) return;
    // the first window's own USB 3 switch re-enumerates its adapter: no plug-in (one on a USB 2 port would loop for ever)
    const own = [AppState.OPENING, AppState.SWITCHING].includes(shell.lastAdd?.state);
    queue(() => reconnect(own));
  });

  // adds and reconnects one at a time (claims are tried in turn); a rejected one does not stop the next
  function queue(fn) {
    const p = chain.then(fn);
    chain = p.catch(() => {});
    return p;
  }

  /** The new window, or null (no free adapter, it failed, or MAX_WINDOWS open). picture: its picture's settings; without, the
   *  page's first window has the last session's first, one added later is plain. */
  function addWindow(fromClick, picture) {
    return queue(() => open(fromClick, picture));
  }

  // an adapter plugged in: each window without one in turn takes the first free one (two adapters look alike), back to
  // its own channel if it watched one; none free stops it. Failed windows wait for a click. No window yet: the first opens.
  async function reconnect(own) {
    if (!shell.windows.length) return own ? null : open(false);
    for (const w of [...shell.windows]) {
      if (!byId(w.id) || w.app.state !== AppState.NO_ADAPTER) continue; // closed meanwhile, or it has one
      if (!(await w.connect(false).catch(() => false))) break;
    }
    applyNarrow();
  }

  async function open(fromClick, picture = lastPictures[0]) {
    if (shell.windows.length >= MAX_WINDOWS) return null;
    const { radio, terminate } = makeRadio();
    const app = createApp({ radio, usb, prefs, picture, now });
    const id = nextId++;
    // the buttons' Connect / Retry wait their turn too (the shell's own calls are on the queue already: the plain ones);
    // dropped if the window was closed meanwhile
    const { connect, retry } = app;
    app.connect = (fromClick) => queue(() => byId(id) && connect(fromClick));
    app.retry = () => queue(() => byId(id) && retry());
    // this one opens at 10 MS/s with another open; the others switch once it has opened, so a failed add (none free,
    // the chooser closed) leaves them alone and a good one breaks their picture once, not for the whole open
    const others = opened().length;
    app.narrow = others + 1 >= 2;
    shell.lastAdd = app;
    radio.on('status', () => statusOf(id)); // after the app's own: its status is parsed by now
    terminates.set(id, terminate);
    // with another window open it shows while opening: at once with a paired adapter free, else once the chooser has
    // given one (a closed chooser shows nothing); the first one's progress is the page's card (App.svelte)
    const show = () => others && !byId(id) && shell.windows.push({ id, app, identify: false, connect, opening: true });
    app.onChosen = show;
    if (shell.free > 0) show();
    const ok = await connect(fromClick).catch(() => false);
    await refresh(); // the chooser may have paired one more
    if (!ok) {
      const i = shell.windows.findIndex((w) => w.id === id);
      if (i >= 0) shell.windows.splice(i, 1);
      terminate();
      terminates.delete(id);
      return null;
    }
    shell.lastAdd = null;
    lastPictures = [];
    if (byId(id)) byId(id).opening = false; // (the list's proxy: what the views see)
    else shell.windows.push({ id, app, identify: false, connect, opening: false });
    applyNarrow();
    saveSession();
    return byId(id);
  }

  async function closeWindow(id) {
    const i = shell.windows.findIndex((w) => w.id === id);
    if (i < 0 || shell.windows[i].opening) return; // an add in flight ends by itself (its window shows no Close)
    const [w] = shell.windows.splice(i, 1);
    if (shell.focusId === id) shell.focusId = null;
    if (shell.scanId === id) shell.scanId = null; // the dialog closes with it: no endSurvey
    savedHz.delete(id);
    applyNarrow();
    saveSession();
    await w.app.close();
    terminates.get(id)();
    terminates.delete(id);
  }

  /** 2+ windows open (an add in flight not counted, nor switched): every stream at 10 MS/s. One window's stuck or
   * failing command never holds up the others. */
  function applyNarrow() {
    const open = opened(), on = open.length >= 2;
    return Promise.allSettled(open.filter((w) => w.app.narrow !== on).map((w) => w.app.setNarrow(on)));
  }

  function openScan(id) {
    const w = byId(id);
    if (!w) return;
    if (shell.scanId != null && shell.scanId !== id) closeScan(null);
    shell.scanId = id;
    scanHz = w.app.watched?.hz ?? null;
    filled = new Map();
    w.app.survey(prefs.lowBand)?.catch(() => {});
  }

  /** pickHz: the channel picked in the dialog, or null (back to what it watched, else idle) */
  function closeScan(pickHz) {
    const w = byId(shell.scanId);
    shell.scanId = null;
    w?.app.endSurvey(pickHz);
  }

  function statusOf(id) {
    const w = byId(id);
    if (!w || w.opening) return; // still opening, or closed
    const hz = w.app.watched?.hz ?? null;
    if (hz !== savedHz.get(id)) {
      savedHz.set(id, hz);
      saveSession();
    }
    if (id !== shell.scanId) return;
    if (w.app.state !== AppState.RUNNING) return closeScan(null); // unplugged or failed mid-scan (the dialog also closes on a silent failure)
    // (the radio's list outlives a scan: only pilots heard lately)
    if (prefs.fillWindows) fill((w.app.status?.pilots ?? []).filter((p) => p.ageS <= LIVE_S));
  }

  // idle: running, nothing watched (or handed out), not scanning or testing
  function fill(pilots) {
    const others = shell.windows.filter((w) => w.id !== shell.scanId).map(({ id, app }) => {
      const hz = app.watched?.hz ?? filled.get(id) ?? null;
      return { id, hz, idle: hz == null && app.state === AppState.RUNNING && (app.status?.mode ?? 'idle') === 'idle' };
    });
    for (const a of fillAssignments(pilots, [{ id: shell.scanId, hz: scanHz, idle: false }, ...others])) {
      filled.set(a.id, a.hz);
      byId(a.id).app.pick({ hz: a.hz });
    }
  }

  function identify(id) {
    const w = byId(id);
    if (!w) return;
    w.identify = true;
    clearTimeout(identifyTimers.get(id));
    identifyTimers.set(id, setTimeout(() => (w.identify = false), 2000));
  }

  /** A setting of all windows: stored once, sent to each (one window's failure does not stop the rest). */
  function setPref(key, v) {
    prefs[key] = v;
    for (const w of shell.windows) w.app.setPref(key, v).catch(() => {});
  }

  /** A setting of one window's picture. */
  function setPicture(id, key, v) {
    byId(id)?.app.setPicture(key, v);
    saveSession();
  }

  /** 'one': one window, not tuned; 'last': the last session's windows (as many as are paired), each on its channel, with
   *  its picture. */
  async function start() {
    await refresh();
    const session = prefs.startWindows === 'last' ? prefs.session.slice(0, shell.paired) : [];
    if (!session.length) {
      if (shell.paired) await addWindow(false);
      return;
    }
    const pictures = lastPictures;
    for (const [i, hz] of session.entries()) {
      const w = await addWindow(false, pictures[i]).catch(() => null);
      if (w && hz > 0 && Number.isFinite(hz)) w.app.pick({ hz }); // stored entries are not checked
    }
  }

  function saveSession() {
    prefs.session = opened().map((w) => w.app.watched?.hz ?? null);
    prefs.pictures = opened().map((w) => pictureFrom(w.app.settings));
  }

  return shell;
}
