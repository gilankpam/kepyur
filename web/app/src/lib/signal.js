// Signal.kt: what the video view says about the link (the readout's rows and tones, the glow, the pill,
// the static), from each status. A port, kept in step with the Kotlin by signal.test.js.
import { Tone } from './tone.js';
import { channelLabel } from './channels.js';

export { Tone };

// shortcut: first guess, tune on hardware (all of these)
export const WEAK_DB_ANALOG = 15; // the 2-bar line
export const BAR_FULL_DB = 40;
export const LAT_RISE_MS = 30; // over the lowest latency since this lock
export const FPS_DROP = 0.9; // of the highest fps since this lock, but no more than the video standard has
export const BACK_MS = 1500;
export const TUNING_MS = 2000;

// a camera's own rate: after a stall the fields that waited come at once, and one reading is higher
const fpsOf = (std) => (std === 'PAL' ? 50 : std === 'NTSC' ? 59.94 : Infinity);

const row = (letter, text, fraction, tone, active = false) => ({ letter, text, fraction, tone, active });

export class SignalTracker {
  #tunedAt = null;
  #lockedSinceTune = false;
  #wasLocked = false;
  #backUntil = -Infinity;
  #minLat = Infinity;
  #maxFps = 0;
  #lastDropped = 0;

  tuned(nowMs) {
    this.#tunedAt = nowMs;
    this.#lockedSinceTune = false;
    this.#wasLocked = false;
    this.#backUntil = -Infinity;
  }

  update(s, nowMs, unplugged) {
    const w = s.watch;
    const locked = !unplugged && w?.locked === true;
    if (locked && !this.#wasLocked) { // a new lock: fresh baselines
      if (this.#lockedSinceTune) this.#backUntil = nowMs + BACK_MS;
      this.#lockedSinceTune = true; this.#minLat = Infinity; this.#maxFps = 0; this.#lastDropped = w.dropped;
    }
    this.#wasLocked = locked;
    const waiting = w != null && !locked && !unplugged;
    const tuning = waiting && this.#tunedAt != null && nowMs - this.#tunedAt < TUNING_MS;
    const searching = waiting && !tuning && !this.#lockedSinceTune;
    const lost = waiting && !tuning && this.#lockedSinceTune;

    const dbs = s.antSnrDb.length ? s.antSnrDb : s.snrDb != null ? [s.snrDb] : [];
    const antennas = dbs.map((db, i) => {
      const letter = String.fromCharCode(65 + i);
      let r;
      if (lost || unplugged) r = row(letter, 'lost', 0, Tone.CRITICAL);
      else if (!locked && !searching) r = row(letter, '—', 0, Tone.MUTED);
      else if (Number.isNaN(db)) r = row(letter, '—', 0, Tone.CAUTION); // a dead antenna on a live link is a warning
      else r = row(letter, `${db.toFixed(0)} dB`, Math.min(Math.max(db / BAR_FULL_DB, 0), 1),
        searching || db < WEAK_DB_ANALOG ? Tone.CAUTION : Tone.TEXT);
      r.active = s.antActive === i;
      return r;
    });

    let edge = Tone.NONE; // all four edges: the picture, not the antennas (their rows say those)
    const both = (t) => { edge = Math.max(edge, t); };
    let fpsTone = Tone.MUTED, latTone = Tone.MUTED;
    if (locked) {
      fpsTone = Tone.TEXT; latTone = Tone.TEXT;
      if (w.poor) both(Tone.CAUTION); // the decoder calls the picture hard to fly on
      if (w.latencyMs > 0) { // 0: not measured yet
        if (w.latencyMs > this.#minLat + LAT_RISE_MS) latTone = Tone.CAUTION;
        this.#minLat = Math.min(this.#minLat, w.latencyMs);
      }
      const fpsDrop = w.fps < FPS_DROP * Math.min(this.#maxFps, fpsOf(w.std));
      if (fpsDrop || w.dropped > this.#lastDropped) fpsTone = Tone.CAUTION; // a dropped frame alone: the readout, not the edges
      this.#maxFps = Math.max(this.#maxFps, w.fps); this.#lastDropped = w.dropped;
      if (fpsDrop || latTone === Tone.CAUTION) both(Tone.CAUTION);
      if (nowMs < this.#backUntil) both(Tone.ACCENT);
    }
    // "unstable": faulting now
    const usbBad = w != null && w.usb === 'unstable' && !unplugged;
    if (usbBad) { both(Tone.CRITICAL); fpsTone = Tone.CAUTION; }
    if (lost || unplugged) both(Tone.CRITICAL);

    const ch = w ? channelLabel(w.name, w.mhz) : '';
    const pill =
      unplugged ? { title: 'Adapter unplugged', detail: 'plug it back in', tone: Tone.CRITICAL }
        : s.mode === 'scan' ? { title: 'Scanning…', detail: `step ${s.scanStep} of ${s.scanSteps}`, tone: Tone.TEXT }
          : usbBad ? { title: 'USB link unstable', detail: '', tone: Tone.CRITICAL }
            : tuning ? { title: 'Tuning', detail: ch, tone: Tone.TEXT }
              : searching ? { title: 'Searching', detail: ch, tone: Tone.CAUTION }
                : lost ? { title: 'Signal lost', detail: 'picture returns by itself', tone: Tone.CRITICAL }
                  : s.mode === 'idle' && s.pilots.length === 0 ? { title: 'No signal', detail: '', tone: Tone.TEXT }
                    : null;
    return {
      channel: ch, antennas,
      fps: locked ? w.fps.toFixed(1) : '—', fpsTone,
      lat: locked ? `${w.latencyMs.toFixed(0)} ms` : '—', latTone,
      edge, pulse: edge === Tone.CRITICAL || edge === Tone.CAUTION, pill, lost,
      // static only until this channel's first picture: after a loss the last frame stays (where it went down)
      showStatic: !locked && !this.#lockedSinceTune,
    };
  }
}

export const AppState = { NO_ADAPTER: 'no-adapter', PERMISSION: 'permission', SWITCHING: 'switching', OPENING: 'opening',
  RUNNING: 'running', USB2: 'usb2', ERROR: 'error' };
export const Sheet = { STATUS_CARD: 'card', PANEL: 'panel', NONE: 'none' }; // PANEL: the channel panel held open as the start screen

// Unplugged mid-flight keeps the video view (last frame, red edges, pill) instead of the start-up card.
export function sheetFor(state, mode, flying) {
  if (state === AppState.NO_ADAPTER && flying) return Sheet.NONE;
  if (state !== AppState.RUNNING) return Sheet.STATUS_CARD;
  if (mode === 'idle') return Sheet.PANEL;
  return Sheet.NONE;
}
