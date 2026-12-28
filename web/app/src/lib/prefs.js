// Prefs.kt over the browser's storage: kepyur.<key> = JSON. Best effort: a private window or blocked storage
// throws, and anything unreadable is the default.
import { pushRecent, encodeRecent, decodeRecent } from './channels.js';

/** Diversity as stored (anything unknown: combine); antennas2 is v0.0.1's Android switch (on = combine, off = best). */
export const diversityFrom = (stored, antennas2) => (stored === 'best' || (stored == null && antennas2 === false) ? 'best' : 'combine');

/** The analog rate as stored ('10' | '20' | '40' | 'auto'; anything unknown: 20), or before it was ever stored what
 *  the "Analog at 40 MS/s" switch (rate40) meant: on = Auto (40, down by itself when the link cannot keep up), off = 20. */
export const analogRateFrom = (stored, rate40) =>
  ['10', '20', '40', 'auto'].includes(stored) ? stored : stored == null && rate40 === true ? 'auto' : '20';

/** The radio's watch rate (the watchrate command) for an analog rate: rate_sel 3 / 2 / 1, Auto -1. */
export const rateSel = (rate) => ({ 10: 3, 40: 1, auto: -1 })[rate] ?? 2;

/** Under the setting in Auto: the rate it is at now ('' when not Auto or not watching). */
export const analogRateLabel = (rate, inUseMsps) => (rate === 'auto' && inUseMsps > 0 ? `Auto (${Math.round(inUseMsps)} MS/s)` : '');

/** The browser's localStorage, or null: with site data blocked, even reading the property throws. */
export function browserStorage(g = globalThis) {
  try {
    return g.localStorage ?? null;
  } catch {
    return null;
  }
}

/** The picture's look: a pref each, -100 to 100 (the radio's look command, in this order) */
export const LOOK = ['brightness', 'contrast', 'saturation'];

export function makePrefs(storage) {
  const unsaved = new Map(); // what the storage would not take: it holds for this page
  const read = (k) => {
    if (unsaved.has(k)) return unsaved.get(k);
    try {
      const v = storage?.getItem(`kepyur.${k}`);
      return v == null ? undefined : JSON.parse(v);
    } catch {
      return undefined;
    }
  };
  const write = (k, v) => {
    try {
      storage.setItem(`kepyur.${k}`, JSON.stringify(v));
      unsaved.delete(k);
    } catch {
      unsaved.set(k, v);
    }
  };
  const bool = (k, d) => (typeof read(k) === 'boolean' ? read(k) : d);
  const look = (k) => { const v = read(k); return typeof v === 'number' ? Math.round(Math.min(Math.max(v, -100), 100)) : 0; };

  // the old web page's last channel (MHz, analog), once
  const old = read('lastMhz');
  if (typeof old === 'number' && read('last_hz') === undefined) {
    write('last_hz', Math.round(old * 1e6));
  }
  if (old !== undefined) try { storage?.removeItem('kepyur.lastMhz'); } catch {}

  return {
    /** Stabilize: a shaking picture (wing, ground vehicle) steadied */
    get stabilize() { return bool('stabilize', false); },
    set stabilize(v) { write('stabilize', !!v); },
    /** Weak signal boost: more of a picture kept on a weak signal (Radio::set_ridge says how) */
    get ridge() { return bool('ridge', false); },
    set ridge(v) { write('ridge', !!v); },
    /** '10' | '20' | '40' | 'auto': the analog watch's rate, MS/s (Auto: 40, down while the link drops data) */
    get analogRate() { const old = read('rate40'); return analogRateFrom(read('analog_rate') ?? null, typeof old === 'boolean' ? old : null); },
    set analogRate(v) { write('analog_rate', v); },
    /** "combine" | "best" */
    get diversity() { return diversityFrom(read('diversity') ?? null, null); },
    set diversity(v) { write('diversity', v); },
    get brightness() { return look('brightness'); },
    set brightness(v) { write('brightness', v); },
    get contrast() { return look('contrast'); },
    set contrast(v) { write('contrast', v); },
    get saturation() { return look('saturation'); },
    set saturation(v) { write('saturation', v); },
    /** the picture's shape: 16:9, not 4:3 (an analog signal does not say which) */
    get wide() { return bool('wide', false); },
    set wide(v) { write('wide', !!v); },
    get readout() { return bool('readout', true); },
    set readout(v) { write('readout', !!v); },
    /** "left" | "right" | "top" | "bottom" */
    get readoutPos() { const v = read('readout_pos'); return ['left', 'right', 'top', 'bottom'].includes(v) ? v : 'left'; },
    set readoutPos(v) { write('readout_pos', v); },
    /** 'grid' | 'focus': how several windows are laid out */
    get layout() { const v = read('layout'); return v === 'focus' ? 'focus' : 'grid'; },
    set layout(v) { write('layout', v); },
    /** 'one' | 'last': start with one window, or the windows of the last session */
    get startWindows() { return read('start_windows') === 'last' ? 'last' : 'one'; },
    set startWindows(v) { write('start_windows', v); },
    /** idle windows take the strongest unwatched pilots by themselves */
    get fillWindows() { return bool('fill_windows', true); },
    set fillWindows(v) { write('fill_windows', !!v); },
    get lowBand() { return bool('low_band', false); },
    set lowBand(v) { write('low_band', !!v); },
    /** the last session's windows: at most 4 hz (null = idle) */
    get session() { const v = read('session'); return Array.isArray(v) ? v.slice(0, 4) : []; },
    set session(v) { write('session', v); },
    get last() {
      const hz = read('last_hz'); // (an older "last_kind" is left unread)
      return typeof hz === 'number' ? { hz } : null;
    },
    get recent() { const v = read('recent'); return typeof v === 'string' ? decodeRecent(v) : []; },
    remember(t) {
      write('recent', encodeRecent(pushRecent(this.recent, t)));
      write('last_hz', Math.round(t.hz));
    },
  };
}
