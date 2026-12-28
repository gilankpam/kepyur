// ported from android/app/src/test/java/com/kepyur/app/HudLayoutTest.kt, case for case (no plate here), then the page's own sizes
import { test, expect } from 'vitest';
import { SHEET_W, SHEET_H, PIP_HUD, pictureBox, phoneFit, within, hudLayout, batteryTone, heading, valueUnit, readoutShown, sysStats, stageStats } from './hudlayout.js';
import { parseStatus } from './status.js';
import { Tone } from './tone.js';

const POS = ['left', 'right', 'top', 'bottom'];
const QUEST = { px: 1, visible: { l: 0, t: 0, r: SHEET_W, b: SHEET_H }, hud: 0.5 }; // the Quest's: its numbers prove the port
const w = (b) => b.r - b.l, h = (b) => b.b - b.t;
const over = (a, b) => a.l < b.r && b.l < a.r && a.t < b.b && b.t < a.b;
const pillBox = (l) => ({ l: l.picture.l, t: l.pillTop, r: l.picture.r, b: l.pillTop + l.pillH });
const near = (got, want, d = 1) => expect(Math.abs(got - want), `${got} is not ${want}`).toBeLessThanOrEqual(d);

test('picture_sizes', () => {
  const p = pictureBox(false);
  near(w(p), 537); near(h(p), 403); near(p.l, 451); near(p.t, 338);
  const wide = pictureBox(true);
  near(w(wide), 717); near(h(wide), 403);
});

test('everything_fits_and_nothing_overlaps', () => {
  for (const pos of POS) for (const bars of [0, 1, 2]) for (const wide of [false, true]) {
    const l = hudLayout(pos, bars, wide, QUEST), at = `${pos} bars ${bars} wide ${wide}`;
    const pieces = [l.readout, l.stats, pillBox(l)];
    for (const b of pieces) {
      expect(b.l >= 0 && b.t >= 0 && b.r <= SHEET_W && b.b <= SHEET_H, at).toBe(true);
      expect(over(b, l.picture), at).toBe(false);
    }
    pieces.forEach((a, i) => pieces.slice(0, i).forEach((b) => expect(over(a, b), at).toBe(false)));
  }
});

test('stats_are_beside_the_picture', () => {
  for (const pos of POS) {
    const l = hudLayout(pos, 2, false, QUEST);
    expect(pos === 'right' ? l.stats.r < l.picture.l : l.stats.l > l.picture.r, pos).toBe(true);
  }
});

test('left_readout', () => { // half the board's size, at the middle of the picture's side
  const r = hudLayout('left', 2, false, QUEST).readout;
  near(r.r, 425); near(w(r), 111, 0.1); near(r.t, 439); near(h(r), 202);
});

test('top_readout', () => {
  const r = hudLayout('top', 2, false, QUEST).readout;
  near(r.l, 586); near(w(r), 269); near(r.b, 312); near(h(r), 63, 0.1);
});

test('one_antenna_is_narrower', () => near(w(hudLayout('left', 2, false, QUEST).readout) - w(hudLayout('left', 1, false, QUEST).readout), 28, 0.1));

test('pill_goes_under_only_for_top', () => {
  for (const pos of POS) {
    const l = hudLayout(pos, 2, false, QUEST);
    expect(l.pillTop > l.picture.b, pos).toBe(pos === 'top');
  }
});

test('headings', () => {
  expect(heading('R7 · 5880 MHz')).toEqual(['R7', '5880 MHz']);
  expect(heading('5880 MHz')).toEqual(['5880', 'MHz']);
  expect(heading('')).toEqual(['', '']);
});

test('battery_warns_when_low', () =>
  expect([100, 21, 20, 11, 10, 0].map(batteryTone)).toEqual([Tone.TEXT, Tone.TEXT, Tone.CAUTION, Tone.CAUTION, Tone.CRITICAL, Tone.CRITICAL]));

test('values', () => {
  expect(valueUnit('31 dB')).toEqual(['31', 'dB']); expect(valueUnit('lost')).toEqual(['lost', '']); expect(valueUnit('—')).toEqual(['—', '']);
});

test('stats_without_total', () => {
  const s = parseStatus({ mode: 'watch', dsp_load: 0.42, dropped: 3, decode_dropped: 1, gain_db: 20, latency: { usb_q: 1.2, demod: 4, total: 38 } });
  expect(stageStats(s)).toEqual([['usb_q', '1 ms'], ['demod', '4 ms']]);
  expect(sysStats(s)).toEqual([['CPU', '42 %'], ['DROP', '3 / 1'], ['GAIN', '20 dB']]);
});

test('stats_before_any_latency', () => expect(stageStats(parseStatus({ mode: 'idle' }))).toEqual([]));

// ---- on a phone's screen

const SCREENS = [[880, 400], [800, 360], [640, 360], [1280, 800], [640, 480]];

test('phone_picture_is_the_sheets', () => { // 880 x 400: 4:3 fills the height
  const f = phoneFit(880, 400, false), p = pictureBox(false);
  near(h(p) * f.px, 400, 0.5); near(f.visible.t, p.t, 0.5); near(f.visible.b, p.b, 0.5);
  near(w(f.visible) * f.px, 880, 0.5);
  near(h(pictureBox(true)) * phoneFit(640, 480, true).px, 360, 0.5); // 16:9 on 4:3: as wide as fits
});

function staysIn(sizes) {
  for (const [sw, sh] of sizes) for (const pos of POS) for (const bars of [0, 1, 2]) for (const wide of [false, true]) {
    const f = phoneFit(sw, sh, wide), l = hudLayout(pos, bars, wide, f), v = f.visible, at = `${sw} x ${sh} ${pos} ${bars} ${wide}`;
    for (const b of [l.readout, l.stats]) expect(b.l >= v.l + 5.9 && b.r <= v.r - 5.9 && b.t >= v.t + 5.9 && b.b <= v.b - 5.9, at).toBe(true);
    expect(l.pillTop >= v.t + 5.9 && l.pillTop + l.pillH <= v.b - 5.9, at).toBe(true);
    expect(over(l.readout, l.stats), at).toBe(false);
  }
}
test('phone_pieces_stay_on_the_screen', () => staysIn(SCREENS));

function wholeOutlines(sizes) { // drawn 7 outside a place, 2 wide
  for (const [sw, sh] of sizes) for (const pos of POS) for (const wide of [false, true]) {
    const f = phoneFit(sw, sh, wide), b = hudLayout(pos, 2, wide, f).readout, v = f.visible;
    expect(b.l - 8 >= v.l && b.t - 8 >= v.t && b.r + 8 <= v.r && b.b + 8 <= v.b, `${sw} x ${sh} ${pos} ${wide}`).toBe(true);
  }
}
test('outlines_are_whole_on_a_phone', () => wholeOutlines(SCREENS));

test('phone_left_is_in_the_black_bar', () =>
  expect(hudLayout('left', 2, false, phoneFit(880, 400, false)).readout.r).toBeLessThan(pictureBox(false).l));

test('a_small_windows_pill_can_be_read_and_is_in_it', () => {
  for (const [sw, sh, wide] of [[240, 180, false], [320, 180, true]]) {
    const f = phoneFit(sw, sh, wide, PIP_HUD), l = hudLayout('left', 0, wide, f);
    expect(l.pillTop >= f.visible.t && l.pillTop + l.pillH <= f.visible.b).toBe(true);
    expect(24 * l.scale * f.px).toBeGreaterThanOrEqual(12); // its words, px
  }
});

test('a_tiny_window_does_not_crash', () => { for (const pos of POS) hudLayout(pos, 2, true, phoneFit(90, 300, true)); });

test('a_box_larger_than_the_screen_is_at_its_corner', () =>
  expect(within({ l: 50, t: 50, r: 350, b: 350 }, { l: 0, t: 0, r: 100, b: 100 })).toEqual({ l: 9, t: 9, r: 309, b: 309 }));

test('stats_make_room_for_the_buttons', () => {
  const f = phoneFit(880, 400, false);
  expect(hudLayout('left', 2, false, f, 165).stats.r).toBeLessThanOrEqual(f.visible.r - 165);
  expect(hudLayout('right', 2, false, f, 165).stats.l).toBeGreaterThanOrEqual(f.visible.l + 165);
});

// ---- in a laptop's windows: a whole screen, half and a quarter of one

const WINDOWS = [[1920, 1080], [1280, 800], [960, 1080], [640, 800], [960, 540], [640, 400]];

test('pieces_stay_in_a_laptops_windows', () => { staysIn(WINDOWS); wholeOutlines(WINDOWS); });

test('stats_make_room_for_the_button_column', () => {
  const f = phoneFit(1280, 800, false), aside = 180 / f.px;
  expect(hudLayout('left', 2, false, f, aside).stats.r).toBeLessThanOrEqual(f.visible.r - aside);
  expect(hudLayout('right', 2, false, f, aside).stats.l).toBeGreaterThanOrEqual(f.visible.l + aside);
});

test('no_size_yet_no_fit', () => { // a window before its first layout
  expect(phoneFit(0, 0, false)).toBeNull(); expect(phoneFit(640, 0, true)).toBeNull(); expect(phoneFit(0, 400, true)).toBeNull();
});

test('no_channel_no_readout', () => { // idle or scanning it would be two dashes and nothing else
  expect(readoutShown({ channel: 'R1 · 5658 MHz' }, true, false)).toBe(true);
  expect(readoutShown({ channel: '' }, true, false)).toBe(false);
  expect(readoutShown({ channel: 'R1 · 5658 MHz' }, false, false)).toBe(false); // turned off
  expect(readoutShown({ channel: 'R1 · 5658 MHz' }, true, true)).toBe(false); // Focus's strip
});

test('the_hud_is_half_the_phones_and_can_be_read', () => {
  for (const [sw, sh] of [[1920, 1080], [1280, 800], [2560, 1440]]) expect(phoneFit(sw, sh, false).hud).toBe(0.3);
  for (const [sw, sh] of WINDOWS) for (const wide of [false, true]) {
    const f = phoneFit(sw, sh, wide), at = `${sw} x ${sh} ${wide}`;
    expect(f.hud, at).toBeLessThanOrEqual(0.6);
    if (f.hud < 0.6) expect(16 * f.hud * f.px, at).toBeGreaterThan(8.99); // "dB", px
  }
  expect(phoneFit(320, 180, false).hud).toBe(0.6); // no larger than the phone's, however small the window
});

test('on_a_16_9_screen_it_is_beside_the_picture', () => {
  const f = phoneFit(1920, 1080, false), p = pictureBox(false);
  expect(hudLayout('left', 2, false, f).readout.r).toBeLessThan(p.l);
  expect(hudLayout('right', 2, false, f).readout.l).toBeGreaterThan(p.r);
});
