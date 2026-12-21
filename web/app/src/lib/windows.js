// The window rules: pure, so the shell and the grid just apply them. Windows' hz are Hz, pilots' mhz MHz (as parseStatus gives).
export const MAX_WINDOWS = 4;

/** Two or more windows share the USB link: every stream is 10 MS/s. */
export const effectiveRate = (prefRate, count) => (count >= 2 ? '10' : prefRate);

/** Settings' Analog rate: with 2+ windows it reads 10, greyed out with a note; the stored rate is left as it is. */
export const rateControl = (prefRate, count) =>
  count >= 2 ? { disabled: true, value: '10', note: '10 MS/s while 2 or more windows are open' } : { disabled: false, value: prefRate, note: null };

const fr = 'minmax(0, 1fr)';

/** CSS grid strings for count windows; free > 0 leaves the 4th place of three as an add slot. */
export function gridLayout(count, free, focusIndex) {
  if (focusIndex != null && count >= 2) {
    let r = 0;
    const cells = Array.from({ length: count }, (_, i) => (i === focusIndex ? { col: '1', row: '1 / ' + count } : { col: '2', row: String(++r) }));
    return { cols: 'minmax(0, 3fr) minmax(0, 1fr)', rows: `repeat(${count - 1}, ${fr})`, cells, slot: false };
  }
  if (count <= 1) return { cols: fr, rows: fr, cells: [{ col: '1', row: '1' }], slot: false };
  const two = `${fr} ${fr}`;
  if (count === 2) return { cols: two, rows: fr, cells: [{ col: '1', row: '1' }, { col: '2', row: '1' }], slot: false };
  const cells = [{ col: '1', row: '1' }, { col: '2', row: '1' }, { col: '1', row: '2' }, { col: '2', row: '2' }].slice(0, count);
  if (count === 3 && free <= 0) cells[2] = { col: '1 / 3', row: '2' };
  return { cols: two, rows: two, cells, slot: count === 3 && free > 0 };
}

/** Each idle window, in order, takes the first pilot (best first) not within 4 MHz of a watched channel or of one handed out. */
export function fillAssignments(pilots, windows) {
  const taken = windows.filter((w) => w.hz != null).map((w) => w.hz / 1e6);
  const out = [];
  for (const w of windows) {
    if (!w.idle) continue;
    const p = pilots.find((p) => taken.every((t) => Math.abs(t - p.mhz) >= 4));
    if (!p) break;
    taken.push(p.mhz);
    out.push({ id: w.id, hz: p.mhz * 1e6 });
  }
  return out;
}

/** The window numbers (not selfN) watching within 1 MHz of hz. */
export const watchersOf = (hz, windows, selfN) => windows.filter((w) => w.n !== selfN && w.hz != null && Math.abs(w.hz - hz) <= 1e6).map((w) => w.n);

/** The Scan dialog's header: pilots on air, and how many windows watch something. */
export const scanHeader = (pilots, windows) =>
  ({ onAir: pilots.length, filled: `${windows.filter((w) => w.hz != null).length} of ${windows.length} windows filled` });
