// Spectrum.kt: the band picture's rules (the radio's spectrum JSON; NaN where the scan has not seen a bin)
import { nearestChannel } from './channels.js';

/** @typedef {{firstMhz: number, binMhz: number, atMhz: number, db: number[]}} Spectrum */

export const mhzAt = (s, i) => s.firstMhz + i * s.binMhz;

export function parseSpectrum(json) {
  try {
    const o = JSON.parse(json);
    if (!o || !Array.isArray(o.db)) return null;
    const num = (v) => (typeof v === 'number' ? v : NaN);
    return { firstMhz: num(o.first_mhz), binMhz: num(o.bin_mhz), atMhz: num(o.at_mhz), db: o.db.map(num) };
  } catch {
    return null;
  }
}

export const spectrumAxis = (lowBand) => (lowBand ? [5340, 5955] : [5630, 5955]);

const inAxis = (mhz, [lo, hi]) => mhz >= lo && mhz <= hi;

/** Whether the bin at mhz holds this pass's data (drawn bright) with the sweep at `at`: a pass runs the main band up from
 *  its axis edge, then the low band up to 5630; at <= 0 means no sweep. */
export function isLive(mhz, at) {
  const main = spectrumAxis(false)[0];
  return at <= 0 || (at < 5640 ? mhz <= at || mhz >= main : mhz >= main && mhz <= at);
}

export function peakLabels(pilots, s, axis, channels) {
  const out = [];
  for (const p of pilots) {
    if (!inAxis(p.mhz, axis)) continue;
    let best = -1;
    s.db.forEach((v, i) => {
      if (!Number.isNaN(v) && Math.abs(mhzAt(s, i) - p.mhz) <= 4 && (best < 0 || v > s.db[best])) best = i;
    });
    if (best < 0) continue;
    const name = (p.name ?? '').trim() ? p.name : nearestChannel(channels, p.mhz)?.name ?? ''; // as the list row names it
    out.push({ pilot: p, mhz: mhzAt(s, best), db: s.db[best], text: (name ? `${name} ` : '') + Math.round(p.mhz) });
  }
  return out;
}

export const axisChannels = (lowBand, channels) => [
  ...(lowBand ? channels.filter((c) => c.name.startsWith('L')) : []),
  ...channels.filter((c) => c.name.startsWith('R')),
];

/** The chart's top, dB over the floor: the highest bin on the axis rounded up to the next 15 dB, never under 45 (a weak
 *  band keeps the fixed scale, its noise not blown up). */
export function spectrumTop(s, axis) {
  let pk = 0;
  if (s) s.db.forEach((v, i) => { if (inAxis(mhzAt(s, i), axis) && v > pk) pk = v; }); // NaN compares false
  return Math.max(45, Math.ceil(pk / 15) * 15);
}
