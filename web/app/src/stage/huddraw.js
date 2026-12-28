// Hud.kt's drawing on a 2D canvas, call for call, with the phone's shadows and no plate but the pill's. In the sheet's units
// (lib/hudlayout.js); inside a piece, in the sizes of the canvas it was designed on, scaled by Fit.hud. A change goes in both.
import { SHEET_W, batteryBox, batteryTone, heading, hudLayout, stageStats, sysStats, valueUnit } from '../lib/hudlayout.js';
import { Tone } from '../lib/tone.js';

export const HUD_FONTS = ['600 20px "Plex Mono"', '600 20px "Plex Sans"', '500 20px "Plex Sans"'];
const PLATE = 'rgb(4 6 8 / 84%)';
const POS = ['left', 'right', 'top', 'bottom'];

let tokens;
const colors = () => (tokens ??= Object.fromEntries(['text', 'text2', 'text3', 'line', 'accent', 'caution', 'critical', 'on-accent', 'on-light', 'void']
  .map((n) => [n, getComputedStyle(document.documentElement).getPropertyValue(`--${n}`).trim()])));

/**
 * s: {video, pill, fit, pos, wide, readout, stats (the status) | null, battery | null, aside, pillMin (units kept free over
 * the pill), held: {from, x, y} | null (the HUD in the hand, its middle at x, y), slide: {k, x, y} | null (let go there, k
 * of the way still to go)}. dpr: the canvas's pixels in one CSS px.
 */
export function drawHud(c, s, dpr) {
  const K = colors();
  const { video: v, fit, pos, wide } = s;
  const unit = dpr * fit.px; // canvas pixels in a sheet unit
  const toneColor = (t) => (t === Tone.MUTED ? K.text3 : t === Tone.ACCENT ? K.accent : t === Tone.CAUTION ? K.caution : t === Tone.CRITICAL ? K.critical : K.text);
  const layout = (at) => hudLayout(at, v.antennas.length, wide, fit, s.aside);
  const l = layout(pos);

  c.setTransform(1, 0, 0, 1, 0, 0);
  c.clearRect(0, 0, c.canvas.width, c.canvas.height);
  c.setTransform(unit, 0, 0, unit, -fit.visible.l * unit, -fit.visible.t * unit);
  c.textAlign = 'left';

  if (s.held) {
    for (const p of POS) if (p !== pos) outline(layout(p).readout, K.text, 0.31);
  } else if (s.readout) readoutAt(pos, s.slide?.k ?? 0, s.slide);
  if (s.stats) piece(l.stats, stats);
  if (s.readout && s.battery != null) {
    const b = batteryBox(fit);
    c.save();
    c.translate(b.r, b.t); c.scale(l.scale, l.scale);
    battery(s.battery);
    c.restore();
  }
  if (s.pill) pill(s.pill);
  if (s.held) {
    outline(l.readout, K.accent, 1);
    c.globalAlpha = 0.78; // see-through
    readoutAt(s.held.from, 1, s.held);
    c.globalAlpha = 1;
  }

  /** The readout as it is at `at`, k of the way from there to the hand. */
  function readoutAt(at, k, hand) {
    const b = layout(at).readout;
    c.save();
    if (k > 0) c.translate(k * (hand.x - (b.l + b.r) / 2), k * (hand.y - (b.t + b.b) / 2));
    piece(b, at === 'left' || at === 'right' ? (w, h) => meters(w, h, at) : (w, h) => lines(w, h, at));
    c.restore();
  }

  function outline(b, color, alpha) {
    c.save();
    c.globalAlpha = alpha; c.strokeStyle = color; c.lineWidth = 2;
    c.beginPath(); c.roundRect(b.l - 7, b.t - 7, b.r - b.l + 14, b.b - b.t + 14, 10); c.stroke();
    c.restore();
  }

  function piece(b, draw) {
    c.save();
    c.translate(b.l, b.t); c.scale(l.scale, l.scale);
    draw((b.r - b.l) / l.scale, (b.b - b.t) / l.scale);
    c.restore();
  }

  function box(x0, y0, x1, y1, color, radius = 0) {
    c.shadowColor = 'transparent';
    c.fillStyle = color;
    c.beginPath(); c.roundRect(x0, y0, x1 - x0, y1 - y0, radius); c.fill();
  }

  // ---- text: a line of `size` units is that high, its baseline 7/8 down

  function pen(size, color, { tight = false, face = '600', family = 'Plex Mono' } = {}) {
    c.font = `${face} ${size}px "${family}"`;
    c.letterSpacing = tight ? '-1px' : '0px'; // a unit less between big figures
    c.fillStyle = color;
    if (family === 'Plex Mono') { // (the pill has its own ground; a shadow's sizes do not follow the transform)
      c.shadowColor = K.void; c.shadowBlur = 4 * unit * l.scale; c.shadowOffsetY = 1.5 * unit * l.scale;
    } else c.shadowColor = 'transparent';
  }
  function widthOf(t) { return c.measureText(t).width; }

  /** Draws t with the pen from x, or up to it with right; returns the other end. */
  function put(t, x, base, right = false) {
    const w = widthOf(t);
    c.fillText(t, right ? x - w : x, base);
    return right ? x - w : x + w;
  }

  /** A figure and its smaller unit on one baseline, from x or up to it. */
  function figure(text, size, unitSize, gap, color, x, base, right, tight = false) {
    const [value, unitText] = valueUnit(text);
    if (right) {
      pen(unitSize, color);
      const vx = unitText ? put(unitText, x, base, true) - gap : x;
      pen(size, color, { tight }); put(value, vx, base, true);
    } else {
      pen(size, color, { tight });
      const ux = put(value, x, base) + gap;
      pen(unitSize, color); put(unitText, ux, base);
    }
  }
  function fps() { return v.fps === '—' ? v.fps : `${v.fps} fps`; }

  // ---- the readout

  /** An icon as full as the battery, and the figure, up to 0. */
  function battery(pct) {
    const color = toneColor(batteryTone(pct)), text = `${pct}%`, base = 16;
    pen(24, color);
    const x = -widthOf(text) - 34;
    put(text, x + 34, base);
    const t = base - 16, r = x + 24;
    c.shadowColor = 'transparent';
    c.strokeStyle = color; c.lineWidth = 2;
    c.beginPath(); c.roundRect(x + 1, t, r - x - 1, 14, 3); c.stroke();
    box(r + 1.5, t + 4, r + 4, t + 10, color, 1);
    box(x + 3.5, t + 2.5, x + 3.5 + ((r - x - 6) * pct) / 100, t + 11.5, color, 1);
  }

  function chip(a, x, y) {
    const on = a.active && a.tone !== Tone.CRITICAL; // (lost: neither receives)
    if (on) box(x, y, x + 24, y + 24, K.accent, 4);
    pen(18, on ? K['on-accent'] : toneColor(a.tone));
    if (on) c.shadowColor = 'transparent';
    put(a.letter, x + 12 - widthOf(a.letter) / 2, y + 18.75);
  }

  /** Left and right: the bars standing beside the picture, the texts outside them, down at their foot. */
  function meters(w, h, at) {
    const textW = 102, mid = 28, small = 20;
    const right = at === 'left'; // the texts end at the bars
    const x = right ? textW : w - textW;
    let y = h - 2; // each line's foot, going up
    figure(v.lat, mid, 16, 6, toneColor(v.latTone), x, y - mid / 8, right);
    y -= mid + 14;
    figure(fps(), mid, 16, 6, toneColor(v.fpsTone), x, y - mid / 8, right);
    y -= mid + 30;
    const [big, under] = heading(v.channel);
    pen(small, K.text2); put(under, x, y - small / 8, right);
    y -= small + 8;
    const head = /^\d/.test(big) ? 40 : 48; // no name: a longer word
    pen(head, K.text, { tight: true }); put(big, x, y - head / 8, right);

    const colW = 50, gap = 6, n = v.antennas.length;
    const x0 = right ? w - n * colW - (n - 1) * gap : 0;
    v.antennas.forEach((a, i) => {
      const cx = x0 + i * (colW + gap) + colW / 2;
      const color = toneColor(a.tone);
      const [value, unitText] = valueUnit(a.text);
      const size = value === 'lost' ? 17 : 38;
      pen(size, color, { tight: true }); put(value, cx - widthOf(value) / 2, 56 - (unitText ? 19 : 3) - size / 8);
      pen(16, color); put(unitText, cx - widthOf(unitText) / 2, 54);
      const top = 64, foot = h - 32;
      box(cx - 7, top, cx + 7, foot, K.line, 3);
      if (a.fraction > 0) box(cx - 7, foot - (foot - top) * a.fraction, cx + 7, foot, color, 3);
      chip(a, cx - 12, h - 24);
    });
  }

  /** Above and under: a line of text, and the bars lying between it and the picture. */
  function lines(w, h, at) {
    const gap = 14;
    const textT = at === 'top' ? 0 : h - 38;
    const barsT = at === 'top' ? 38 + gap : 0;
    const base = textT + (38 * 7) / 8;
    const [big, under] = heading(v.channel);
    pen(38, K.text, { tight: true });
    const x = put(big, 0, base) + 10;
    pen(20, K.text2); put(under, x, base);
    figure(v.lat, 28, 18, 6, toneColor(v.latTone), w, base, true);
    // the fps keep their place while the latency changes: "100 ms" and the gap
    figure(fps(), 28, 18, 6, toneColor(v.fpsTone), w - 102, base, true);

    v.antennas.forEach((a, i) => {
      const y = barsT + i * 38, cy = y + 18;
      const color = toneColor(a.tone);
      chip(a, 0, cy - 12);
      const x0 = 34, x1 = w - 88;
      box(x0, cy - 7, x1, cy + 7, K.line, 3);
      if (a.fraction > 0) box(x0, cy - 7, x0 + (x1 - x0) * a.fraction, cy + 7, color, 3);
      figure(a.text, a.text === 'lost' ? 28 : 36, 18, 5, color, w, y + 31.5, true, true);
    });
  }

  // ---- the Stats

  function stats(w) {
    let y = 0;
    const row = ([k, val]) => {
      pen(18, K.text3); put(k, 0, y + 15.75);
      pen(18, K.text); put(val, w, y + 15.75, true);
      y += 29;
    };
    sysStats(s.stats).forEach(row);
    const stages = stageStats(s.stats);
    if (!stages.length) return;
    box(0, y + 6, w, y + 8, K.line);
    y += 25;
    stages.forEach(row);
  }

  // ---- the pill: filled when it warns

  function pill(p) {
    const warns = p.tone === Tone.CRITICAL || p.tone === Tone.CAUTION;
    const big = 24, small = 19;
    const TITLE = { family: 'Plex Sans' }, DETAIL = { family: 'Plex Sans', face: '500' };
    pen(big, '', TITLE);
    const titleW = widthOf(p.title);
    pen(small, '', DETAIL);
    const words = cut(p.detail, (l.picture.r - l.picture.l) / l.scale - titleW - 56);
    const w = 44 + titleW + (words ? 12 + widthOf(words) : 0);
    const h = l.pillH / l.scale, x = -w / 2, r = h / 2;
    c.save();
    c.translate(SHEET_W / 2, pos === 'top' ? l.pillTop : Math.max(l.pillTop, fit.visible.t + s.pillMin)); c.scale(l.scale, l.scale);
    box(x, 0, x + w, h, warns ? toneColor(p.tone) : PLATE, r);
    if (!warns) {
      c.strokeStyle = K.line; c.lineWidth = 1.5;
      c.beginPath(); c.roundRect(x, 0, w, h, r); c.stroke();
    }
    pen(big, warns ? K['on-light'] : toneColor(p.tone), TITLE); put(p.title, x + 22, r + big * 0.35);
    pen(small, warns ? K['on-light'] : K.text2, DETAIL); put(words, x + 34 + titleW, r + small * 0.35);
    c.restore();
  }

  /** As much of t as fits in w, with the pen. */
  function cut(t, w) {
    if (widthOf(t) <= w) return t;
    while (t && widthOf(`${t}…`) > w) t = t.slice(0, -1).trimEnd();
    return t && `${t}…`;
  }
}
