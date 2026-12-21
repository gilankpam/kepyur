import { describe, expect, it } from 'vitest';
import { axisChannels, isLive, mhzAt, parseSpectrum, peakLabels, spectrumAxis, spectrumTop } from './spectrum.js';

const raceband = [5658, 5695, 5732, 5769, 5806, 5843, 5880, 5917].map((m, i) => ({ name: `R${i + 1}`, mhz: m }));
const low = Array.from({ length: 8 }, (_, i) => ({ name: `L${i + 1}`, mhz: 5300 + (i + 1) * 20 }));
const pilot = (mhz) => ({ mhz, name: 'R1' });
const spec = (first, bin, at, db) => ({ firstMhz: first, binMhz: bin, atMhz: at, db });

describe('spectrum', () => {
  it('parse_spectrum', () => {
    const s = parseSpectrum('{"first_mhz":5630.0,"bin_mhz":0.5,"at_mhz":5652.0,"db":[1.5,null]}');
    expect(s.db.length).toBe(2);
    expect(s.db[0]).toBe(1.5);
    expect(s.db[1]).toBeNaN();
    expect(mhzAt(s, 1)).toBe(5630.5);
    expect(s.atMhz).toBe(5652);
  });

  it('parse_all_null', () => {
    const s = parseSpectrum('{"first_mhz":5630.0,"bin_mhz":0.5,"at_mhz":0,"db":[null,null,null]}');
    expect(s.db.every(Number.isNaN)).toBe(true);
  });

  it('parse_bad_json', () => {
    expect(parseSpectrum('{}')).toBeNull();
    expect(parseSpectrum('x')).toBeNull();
  });

  it('live_part_of_the_pass', () => {
    expect(isLive(5500, 0)).toBe(true);
    expect(isLive(5635, 5700)).toBe(true); expect(isLive(5750, 5700)).toBe(false);
    expect(isLive(5500, 5700)).toBe(false);
    expect(isLive(5400, 5450)).toBe(true); expect(isLive(5500, 5450)).toBe(false);
    expect(isLive(5800, 5450)).toBe(true);
    expect(isLive(5620, 5630)).toBe(true); expect(isLive(5900, 5630)).toBe(true);
  });

  it('axis_ranges', () => {
    expect(spectrumAxis(false)).toEqual([5630, 5955]);
    expect(spectrumAxis(true)).toEqual([5340, 5955]);
  });

  it('labels_at_highest_bin_near_pilot', () => {
    const db = Array(40).fill(1); db[18] = 20;
    const l = peakLabels([pilot(5658)], spec(5650, 0.5, 0, db), spectrumAxis(false), raceband);
    expect(l.length).toBe(1);
    expect(l[0].mhz).toBe(5659);
    expect(l[0].db).toBe(20);
    expect(l[0].text).toBe('R1 5658');
  });

  it('labels_named_as_the_list_row', () => {
    const db = Array(40).fill(1); db[10] = 20;
    const s = spec(5800, 0.5, 0, db);
    expect(peakLabels([{ mhz: 5805, name: 'A4' }], s, spectrumAxis(false), raceband)[0].text).toBe('A4 5805');
    expect(peakLabels([{ mhz: 5806, name: '' }], s, spectrumAxis(false), raceband)[0].text).toBe('R5 5806');
  });

  it('labels_skip_out_of_axis_and_unseen', () => {
    const s = spec(5630, 0.5, 0, Array(100).fill(NaN));
    expect(peakLabels([pilot(5436)], s, spectrumAxis(false), [...raceband, ...low])).toEqual([]);
    expect(peakLabels([pilot(5700)], s, spectrumAxis(false), raceband)).toEqual([]);
  });

  it('axis_channels_low_band', () => {
    const all = [...raceband, ...low];
    expect(axisChannels(true, all).length).toBe(16);
    expect(axisChannels(true, all)[0].name).toBe('L1');
    expect(axisChannels(false, all).length).toBe(8);
  });

  it('top_follows_the_peak_in_15_db_steps_never_under_45', () => {
    const top = (...db) => spectrumTop(spec(5630, 1, 0, db), spectrumAxis(false));
    expect(top()).toBe(45);
    expect(top(10, NaN, 30)).toBe(45);
    expect(top(10, 46)).toBe(60);
    expect(top(60)).toBe(60);
    expect(top(61)).toBe(75);
    expect(spectrumTop(spec(5000, 1, 0, [80]), spectrumAxis(false))).toBe(45);
  });
});
