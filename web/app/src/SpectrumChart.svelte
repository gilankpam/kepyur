<script>
  // SpectrumPane.kt's chart: the looping scan's band picture (dB over the floor), the pass under way bright and filled,
  // the rest dim, the sweep line, a label per listed pilot that picks it, and the MHz / race-band rows under it.
  // SVG in a 1000 x 100 box stretched to the chart; the labels are HTML placed in percent.
  import { spectrumAxis, isLive, peakLabels, axisChannels, spectrumTop, mhzAt } from './lib/spectrum.js';
  let { spectrum, pilots, channels, lowBand, onpick, watched = [] } = $props(); // watched: MHz other windows show (accent labels)

  let width = $state(600); // the plot's px width: MHz labels that would touch are left out
  const axis = $derived(spectrumAxis(lowBand));
  const top = $derived(spectrumTop(spectrum, axis));
  const x = (mhz) => ((mhz - axis[0]) / (axis[1] - axis[0])) * 1000;
  const y = (db) => 100 - (Math.min(Math.max(db, 0), top) / top) * 100;
  const marks = $derived(Array.from({ length: Math.floor(top / 15) }, (_, k) => 15 * (k + 1)));
  const at = $derived(spectrum?.atMhz ?? 0);
  const sweep = $derived(at > 0 && at >= axis[0] && at <= axis[1]);
  const labels = $derived(spectrum ? peakLabels(pilots, spectrum, axis, channels) : []);
  const on = (mhz) => watched.some((w) => Math.abs(w - mhz) <= 4);

  // the axis channels; a MHz label within ~30 px of the last one shown is left out
  const ticks = $derived.by(() => {
    const gap = (30 / Math.max(width, 1)) * (axis[1] - axis[0]);
    let last = -Infinity;
    return axisChannels(lowBand, channels).sort((a, b) => a.mhz - b.mhz).map((c) => {
      const show = c.mhz - last >= gap;
      if (show) last = c.mhz;
      return { ...c, pct: x(c.mhz) / 10, show };
    });
  });

  // NaN (never seen) breaks a line; live bins (isLive) bright with a fill under them, the others dim
  const paths = $derived.by(() => {
    let live = '', fill = '', old = '';
    const s = spectrum;
    if (!s) return { live, fill, old };
    let liveOn = false, oldOn = false, lastX = 0;
    s.db.forEach((v, i) => {
      const mhz = mhzAt(s, i);
      if (mhz < axis[0] || mhz > axis[1]) return;
      const l = isLive(mhz, s.atMhz);
      if (liveOn && (Number.isNaN(v) || !l)) { fill += `L${lastX} 100Z`; liveOn = false; }
      if (Number.isNaN(v) || l) oldOn = false;
      if (Number.isNaN(v)) return;
      const p = `${x(mhz).toFixed(1)} ${y(v).toFixed(1)}`;
      if (l) {
        if (liveOn) { live += `L${p}`; fill += `L${p}`; }
        else { live += `M${p}`; fill += `M${x(mhz).toFixed(1)} 100L${p}`; liveOn = true; }
        lastX = x(mhz).toFixed(1);
      } else if (oldOn) old += `L${p}`;
      else { old += `M${p}`; oldOn = true; }
    });
    if (liveOn) fill += `L${lastX} 100Z`;
    return { live, fill, old };
  });
</script>

<div class="chart">
  <span class="unit db">dB</span>
  <div class="plot" bind:clientWidth={width}>
    {#each marks as m}<span class="dbmark" style:top="{y(m)}%">{m}</span>{/each}
    <svg viewBox="0 0 1000 100" preserveAspectRatio="none" role="img"
      aria-label="Band spectrum, {axis[0]} to {axis[1]} MHz{labels.length ? `: peaks at ${labels.map((l) => Math.round(l.pilot.mhz)).join(', ')} MHz` : ''}">
      {#each marks as m}<path d="M0 {y(m)}H1000" class="grid" />{/each}
      <path d="M0 100H1000" class="base" />
      <path d={paths.fill} class="fill" />
      <path d={paths.old} class="old" />
      <path d={paths.live} class="live" />
      {#if sweep}<path d="M{x(at)} 0V100" class="sweep" />{/if}
    </svg>
    {#each labels as l (l.pilot.mhz)}
      <button class="peak" class:on={on(l.pilot.mhz)} style:left="{x(l.mhz) / 10}%" style:top="{y(l.db)}%"
        aria-label="Watch {l.text} MHz" onclick={() => onpick(l.pilot.mhz * 1e6)}><span>{l.text}</span></button>
    {/each}
  </div>
  <div class="row mhz">
    <span class="unit">MHz</span>
    {#each ticks as c}{#if c.show}<span class="tick" style:left="{c.pct}%">{c.mhz}</span>{/if}{/each}
  </div>
  <div class="row race">
    <span class="unit">Race</span>
    {#each ticks as c}<span class="mark" style:left="{c.pct}%"></span><span class="name" style:left="{c.pct}%">{c.name}</span>{/each}
  </div>
</div>

<style>
  .chart { position: absolute; inset: 0; font: 400 10px var(--mono); color: var(--text3); }
  .unit { position: absolute; left: -40px; top: 0; }
  .db { left: 12px; top: 8px; }
  .plot { position: absolute; left: 52px; right: 16px; top: 30px; bottom: 46px; }
  .dbmark { position: absolute; right: calc(100% + 6px); transform: translateY(-50%); }
  svg { position: absolute; inset: 0; width: 100%; height: 100%; overflow: visible; }
  path { fill: none; vector-effect: non-scaling-stroke; }
  .grid { stroke: var(--row-line); stroke-width: 1; }
  .base { stroke: var(--line); stroke-width: 1; }
  .fill { fill: rgb(92 200 255 / 10%); }
  .old { stroke: var(--button-line); stroke-width: 1.5; stroke-linejoin: round; }
  .live { stroke: var(--accent); stroke-width: 1.75; stroke-linejoin: round; }
  .sweep { stroke: rgb(238 243 246 / 55%); stroke-width: 1; }
  .peak { position: absolute; transform: translate(-50%, -100%); min-width: 44px; min-height: 44px; display: flex; align-items: flex-end;
    justify-content: center; padding: 0 0 4px; background: none; border: 0; cursor: pointer; }
  .peak span { padding: 2px 6px; border-radius: 5px; background: var(--raised); border: 1px solid var(--button-line); color: var(--text);
    font: 600 11px var(--mono); white-space: nowrap; }
  .peak.on span { background: var(--accent); border-color: var(--accent); color: var(--on-accent); }
  .peak:hover span { filter: brightness(1.15); }
  .peak:focus-visible { outline: none; }
  .peak:focus-visible span { outline: 2px solid var(--accent); outline-offset: 2px; }
  .row { position: absolute; left: 52px; right: 16px; }
  .mhz { bottom: 30px; height: 12px; }
  .race { bottom: 6px; height: 22px; border-top: 1px dashed var(--line); }
  .race .unit { top: 4px; }
  .tick, .name { position: absolute; top: 0; transform: translateX(-50%); white-space: nowrap; }
  .mark { position: absolute; top: 0; width: 1px; height: 5px; background: var(--text3); }
  .name { top: 5px; font-weight: 600; color: var(--text2); }
</style>
