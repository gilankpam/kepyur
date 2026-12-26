// Status.kt: the radio's status JSON (Radio::status_json) as the UI reads it
const num = (v, d = 0) => (typeof v === 'number' && Number.isFinite(v) ? v : d);

/** json: the status text, or the object already parsed */
export function parseStatus(json) {
  const o = typeof json === 'string' ? JSON.parse(json) : json;
  const w = o.watch;
  const watch = w ? {
    mhz: num(w.mhz), name: w.name ?? '', locked: w.locked === true, fps: num(w.fps),
    bars: num(w.bars), antennas: num(w.antennas, 1), latencyMs: num(w.latency_ms), dropped: num(w.dropped), usb: w.usb ?? 'ok',
    poor: w.picture === 'poor', // the decoder calls the picture hard to fly on; missing (an older radio): no
    std: o.video?.std ?? '', // 'PAL', 'NTSC'; else not known
  } : null;
  return {
    mode: o.mode ?? 'idle', freqHz: num(o.freq_hz), scanStep: num(o.scan_step), scanSteps: num(o.scan_steps), watch,
    antSnrDb: Array.isArray(o.ant_snr_db) ? o.ant_snr_db.map((x) => (typeof x === 'number' ? x : NaN)) : [],
    snrDb: 'snr_db' in o && o.snr_db != null ? num(o.snr_db, NaN) : null,
    pilots: (o.pilots ?? []).map((p) => ({ id: num(p.id), mhz: num(p.mhz), name: p.name ?? '', std: p.std ?? '', bars: num(p.bars), ageS: num(p.age_s), pic: num(p.pic) })),
    dspLoad: num(o.dsp_load), dropped: num(o.dropped), decodeDropped: num(o.decode_dropped), gainDb: num(o.gain_db),
    latency: o.latency ?? {}, chip: o.chip ?? '', usb3: o.usb3 === true,
    antActive: typeof o.ant_active === 'number' ? o.ant_active : null, // Diversity "Best": the antenna receiving now (0 = A)
    rateAuto: o.rate_auto === true, watchMsps: num(o.watch_msps), // the analog rate: Auto, and the watch's now
  };
}
