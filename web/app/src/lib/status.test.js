// ported from android/app/src/test/java/com/kepyur/app/StatusTest.kt, case for case
import { test, expect } from 'vitest';
import { parseStatus } from './status.js';

test('parse_watching_analog_two_antennas', () => {
  const s = parseStatus(`{"mode":"watch","freq_hz":5695000000,"antennas":2,"dsp_load":0.4,"gain_db":30,"chip":"x","usb3":true,
    "watch":{"mhz":5695,"name":"R2","locked":true,"fps":59.9,"bars":4,"antennas":2,"latency_ms":38,"dropped":0,"usb":"ok"},
    "ant_snr_db":[24,18],"snr_db":21,"latency":{"usb_q":1.5,"total":38},
    "pilots":[{"mhz":5658,"name":"R1","std":"PAL","bars":3,"snr":12,"age_s":2}]}`);
  const w = s.watch;
  expect(w.mhz).toBe(5695); expect(w.name).toBe('R2');
  expect(w.locked).toBe(true); expect(w.fps).toBe(59.9); expect(w.bars).toBe(4); expect(w.antennas).toBe(2);
  expect(w.latencyMs).toBe(38); expect(w.dropped).toBe(0); expect(w.usb).toBe('ok');
  expect(s.antSnrDb).toEqual([24, 18]); expect(s.snrDb).toBe(21);
  expect(s.latency.total).toBe(38); expect(s.usb3).toBe(true);
  expect(s.pilots.length).toBe(1); expect(s.pilots[0].mhz).toBe(5658); expect(s.pilots[0].ageS).toBe(2);
});

test('a_pilots_id', () => { // the row's key
  expect(parseStatus('{"mode":"scan","pilots":[{"mhz":5658,"id":3}]}').pilots[0].id).toBe(3);
});

test('a_pilots_picture_number', () => { // none yet, or a radio that takes none: 0
  expect(parseStatus('{"mode":"scan","pilots":[{"mhz":5658,"pic":7},{"mhz":5800}]}').pilots.map((p) => p.pic)).toEqual([7, 0]);
});

test('picture_poor_parsed', () => {
  expect(parseStatus('{"mode":"watch","watch":{"locked":true,"picture":"poor"},"pilots":[]}').watch.poor).toBe(true);
});

test('picture_missing_reads_ok', () => {
  expect(parseStatus('{"mode":"watch","watch":{"locked":true},"pilots":[]}').watch.poor).toBe(false);
});

test('video_standard_parsed', () => {
  expect(parseStatus('{"mode":"watch","watch":{"locked":true},"video":{"std":"PAL"},"pilots":[]}').watch.std).toBe('PAL');
  expect(parseStatus('{"mode":"watch","watch":{"locked":true},"pilots":[]}').watch.std).toBe('');
});

test('parse_ant_active', () => {
  expect(parseStatus('{"mode":"watch","ant_snr_db":[24,17],"ant_active":1}').antActive).toBe(1);
  expect(parseStatus('{"mode":"watch","ant_snr_db":[24,17],"ant_active":0}').antActive).toBe(0);
  expect(parseStatus('{"mode":"watch","ant_snr_db":[24,17]}').antActive).toBeNull();
});

test('parse_idle_without_optional_keys', () => {
  const s = parseStatus('{"mode":"idle","pilots":[]}');
  expect(s.watch).toBeNull(); expect(s.antSnrDb).toEqual([]); expect(s.snrDb).toBeNull();
  expect(s.scanSteps).toBe(0);
});

test('parse_accepts_an_object', () => {
  // the page gets status already parsed from the worker's event
  expect(parseStatus({ mode: 'scan', scan_step: 3, scan_steps: 9 }).scanStep).toBe(3);
});

test('parse_rate_in_use', () => { // the analog rate: Auto or not, and the rate the watch is at
  const s = parseStatus('{"mode":"watch","watch_msps":20,"rate_auto":true,"pilots":[]}');
  expect([s.rateAuto, s.watchMsps]).toEqual([true, 20]);
  const old = parseStatus('{"mode":"idle","pilots":[]}');
  expect([old.rateAuto, old.watchMsps]).toEqual([false, 0]);
});
