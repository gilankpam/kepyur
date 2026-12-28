// HudLayout.kt: where the HUD (stage/Hud.svelte) puts its pieces, and the words in them. In units: a sheet of 1440 x 1080
// with the picture in its middle; a window shows the part of it round the picture. The same numbers as the Kotlin: a
// change goes in both. (Left out: the plate, which only the Quest has.) A box is {l, t, r, b}.
import { Tone } from './tone.js';

export const SHEET_W = 1440, SHEET_H = 1080;
const FOCAL = 879;
const PICTURE_DEG = 34; // the picture's width on the sheet at 4:3

// The HUD's scale against the canvas it was drawn on: half the phone's 0.6, whose screen is small and far more of it is the
// HUD's; in a small window as much more, up to the phone's, as its smallest words (16 units) need to be 9 px.
const pageHud = (px) => Math.min(0.6, Math.max(0.3, 9 / (16 * px)));
export const PIP_HUD = 1.4; // the pill alone, in a small window (Focus's strip)
/** How far the glow comes in from a window's edges, units: at the sides, at the top and bottom. */
export const GLOW = { x: 110, y: 56 };

/** wide: 16:9, as high as at 4:3. */
export function pictureBox(wide) {
  const h = (2 * FOCAL * Math.tan((PICTURE_DEG * Math.PI) / 360) * 3) / 4;
  const w = wide ? (h * 16) / 9 : (h * 4) / 3;
  return { l: (SHEET_W - w) / 2, t: (SHEET_H - h) / 2, r: (SHEET_W + w) / 2, b: (SHEET_H + h) / 2 };
}

/** How the sheet lies on a window of w x h px, the picture as large as fits. px: a unit's size; visible: the part of the
 *  sheet in the window (it can be larger than the sheet); hud: the HUD's scale (null: the page's own). null: the window
 *  has no size yet. */
export function phoneFit(w, h, wide, hud = null) {
  if (!(w > 0 && h > 0)) return null;
  const p = pictureBox(wide);
  const px = Math.min(w / (p.r - p.l), h / (p.b - p.t));
  const halfW = w / px / 2, halfH = h / px / 2;
  return { px, visible: { l: SHEET_W / 2 - halfW, t: SHEET_H / 2 - halfH, r: SHEET_W / 2 + halfW, b: SHEET_H / 2 + halfH }, hud: hud ?? pageHud(px) };
}

/** Moved, never resized, to lie in v with a margin (its outline is drawn up to 8 outside it); one larger than that starts
 *  at its left and top. */
export function within(box, v, margin = 9) {
  const w = box.r - box.l, h = box.b - box.t;
  const l = Math.max(Math.min(box.l, v.r - margin - w), v.l + margin);
  const t = Math.max(Math.min(box.t, v.b - margin - h), v.t + margin);
  return { l, t, r: l + w, b: t + h };
}

/** pos: the side of the picture the readout is on. bars: antennas in it. What would leave the window is pushed back in,
 *  over the picture if need be. aside: units kept free at the window's edge on the Stats' side (the buttons). */
export function hudLayout(pos, bars, wide, fit, aside = 0) {
  const p = pictureBox(wide);
  const gap = 26;
  const beside = pos === 'left' || pos === 'right';
  const cx = SHEET_W / 2, cy = SHEET_H / 2;

  // a box at the middle of a side of the picture, `deep` outward from it and `long` beside it
  function dock(side, deep, long) {
    const half = long / 2;
    if (side === 'left') return { l: p.l - gap - deep, t: cy - half, r: p.l - gap, b: cy + half };
    if (side === 'right') return { l: p.r + gap, t: cy - half, r: p.r + gap + deep, b: cy + half };
    if (side === 'top') return { l: cx - half, t: p.t - gap - deep, r: cx + half, b: p.t - gap };
    return { l: cx - half, t: p.b + gap, r: cx + half, b: p.b + gap + deep };
  }
  const long = fit.hud * (beside ? p.b - p.t : p.r - p.l);
  const readoutDeep = fit.hud * (beside
    ? 102 + (bars === 0 ? 0 : 14 + bars * 50 + (bars - 1) * 6)
    : 38 + (bars === 0 ? 0 : 14 + bars * 36 + (bars - 1) * 2));
  const pillH = fit.hud * 48;
  const v = fit.visible;
  const free = aside === 0 ? v : pos === 'right' ? { ...v, l: v.l + aside + 2 } : { ...v, r: v.r - aside - 2 };
  return {
    picture: p,
    readout: within(dock(pos, readoutDeep, long), v),
    stats: within(dock(pos === 'right' ? 'left' : 'right', fit.hud * 176, fit.hud * 304), free),
    pillTop: within(dock(pos === 'top' ? 'bottom' : 'top', pillH, long), v).t,
    pillH,
    scale: fit.hud,
  };
}

/** Whether the readout shows (on: the setting). Without a channel, idle or scanning, it has nothing to say. */
export const readoutShown = (video, on, inStrip) => on && !inStrip && video.channel !== '';

/** "31 dB" -> "31", "dB"; "lost" -> "lost", "". */
export function valueUnit(text) {
  const i = text.indexOf(' ');
  return i < 0 ? [text, ''] : [text.slice(0, i), text.slice(i + 1)];
}

/** The channel's label (channelLabel): what is big and what is small under it. Without a name the frequency is big. */
export function heading(channel) {
  const i = channel.indexOf(' · ');
  return i < 0 ? valueUnit(channel) : [channel.slice(0, i), channel.slice(i + 3)];
}

export const sysStats = (s) => [
  ['CPU', `${Math.round(s.dspLoad * 100)} %`], ['DROP', `${s.dropped} / ${s.decodeDropped}`], ['GAIN', `${Math.round(s.gainDb)} dB`]];

/** The latency's stages; not their total, which the readout shows. */
export const stageStats = (s) => Object.entries(s.latency).filter(([k]) => k !== 'total').map(([k, v]) => [k, `${Math.round(v)} ms`]);

/** The battery in the window's top right corner: its icon, as high as the box, and a figure of up to "100%". */
export function batteryBox(fit) {
  const r = fit.visible.r - 20, t = fit.visible.t + 14;
  return { l: r - (34 + 4 * 14.4) * fit.hud, t: t + 5 * fit.hud, r, b: t + 19 * fit.hud };
}

/** The device's battery, %. */
export const batteryTone = (pct) => (pct <= 10 ? Tone.CRITICAL : pct <= 20 ? Tone.CAUTION : Tone.TEXT);
