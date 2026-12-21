<script>
  // The Scan dialog (artboard 3), over the grid: the looping scan of shell.scanId's window. Left the live spectrum, right
  // the channels it hears and who watches each; with 2+ windows "Fill windows as found". A row or a peak picks.
  import Icon from './widgets/Icon.svelte';
  import Button from './widgets/Button.svelte';
  import Toggle from './widgets/Toggle.svelte';
  import SignalBars from './widgets/SignalBars.svelte';
  import SourceBadge from './widgets/SourceBadge.svelte';
  import SpectrumChart from './SpectrumChart.svelte';
  import { rowState, pilotLabel } from './lib/panel.js';
  import { spectrumAxis } from './lib/spectrum.js';
  import { scanHeader, watchersOf } from './lib/windows.js';
  import { Tone, toneVar } from './lib/tone.js';
  import { AppState } from './lib/signal.js';
  let { shell, onpick, onclose, ontune, onsettings } = $props();

  const i = $derived(shell.windows.findIndex((w) => w.id === shell.scanId));
  const n = $derived(i + 1);
  const app = $derived(shell.windows[i]?.app);
  const many = $derived(shell.windows.length >= 2);
  const pilots = $derived(app?.status?.pilots ?? []);
  const scanning = $derived(app?.status?.mode === 'scan');
  // the other windows (the scanning one watches nothing while it scans)
  const others = $derived(shell.windows.map((w, j) => ({ n: j + 1, hz: w.app.watched?.hz ?? null })).filter((w) => w.n !== n));
  const head = $derived(scanHeader(pilots, others));

  let lowBand = $state(shell.prefs.lowBand);
  let fill = $state(shell.prefs.fillWindows);
  let spectrum = $state(null);

  // a failure with no status after it (the silence watchdog, the radio's fatal) leaves RUNNING: the scan ends with it
  $effect(() => {
    if (app && app.state !== AppState.RUNNING) onclose();
  });

  // the band picture, 4 a second; a slow reply is not stacked on (a missed frame keeps the last picture)
  $effect(() => {
    const a = app;
    if (!a) return;
    let busy = false;
    const t = setInterval(async () => {
      if (busy) return;
      busy = true;
      const [lo, hi] = spectrumAxis(lowBand);
      const s = await a.spectrum(lo * 1e6, hi * 1e6).catch(() => null);
      busy = false;
      if (s) spectrum = s;
    }, 250);
    return () => clearInterval(t);
  });

  // the low band from the next pass of a running scan; a stopped one takes it when Scan starts it again
  function toggleLow() {
    lowBand = shell.prefs.lowBand = !lowBand;
    if (scanning) app.survey(lowBand);
  }

  function row(p) {
    const ws = watchersOf(p.mhz * 1e6, others, n);
    const [word, tone] = ws.length ? [`Watching · window ${ws.join(', ')}`, Tone.ACCENT] : rowState(p, false);
    return { on: ws.length > 0, word, tone };
  }
</script>

<div class="scrim" onclick={onclose} role="presentation"></div>
<div class="dialog" role="dialog" aria-modal="true" aria-label={many ? `Scanning with window ${n}` : 'Scan'}>
  <section class="left" aria-label="Spectrum">
    <div class="bar">
      <Icon name="spectrum" size={16} />
      <span class="title">Spectrum</span>
      {#if many}<span class="num">{n}</span><span class="with">Scanning with window {n}</span>{/if}
      <span class="fill"></span>
      <button class="low" class:on={lowBand} aria-pressed={lowBand} onclick={toggleLow}>Low band</button>
    </div>
    <div class="chart">
      <SpectrumChart {spectrum} {pilots} channels={app?.channels ?? []} {lowBand} {onpick} watched={others.filter((w) => w.hz != null).map((w) => w.hz / 1e6)} />
    </div>
  </section>

  <aside aria-label="Channels">
    <header>
      <h2>Channels</h2>
      <span class="count">{head.onAir} on air</span>
      <button class="icon" aria-label="Settings" onclick={onsettings}><Icon name="gear" size={22} /></button>
      <button class="icon" aria-label="Close scan" onclick={onclose}><Icon name="close" size={20} /></button>
    </header>
    <div class="rule"></div>
    {#if many}
      <div class="fillrow">
        <span class="fcol"><span class="ftitle">Fill windows as found</span><span class="fsub">{head.filled}</span></span>
        <Toggle bind:checked={fill} label="Fill windows as found" onchange={(v) => (shell.prefs.fillWindows = v)} />
      </div>
    {/if}
    <div class="list">
      {#each pilots as p (p.mhz)}
        {@const r = row(p)}
        <button class="row" class:on={r.on} onclick={() => onpick(p.mhz * 1e6)}>
          <span class="mark"></span>
          <span class="rcol">
            <span class="name">{pilotLabel(p, app?.channels ?? [])}</span>
            <span class="meta"><SourceBadge std={p.std || 'Analog'} /><span class="state" style:color={toneVar(r.tone)}>{r.word}</span></span>
          </span>
          <SignalBars level={p.bars} />
        </button>
      {:else}
        <p class="empty">{scanning ? 'Looking across the 5.8 GHz bands…' : 'Nothing found'}</p>
      {/each}
    </div>
    <div class="rule"></div>
    <div class="foot">
      {#if scanning}<Button label="Stop" small onclick={() => app.stopScan()} />
      {:else}<Button label="Scan" icon="refresh" primary small onclick={() => app.survey(lowBand)} />{/if}
      <span class="grow"><Button label="Tune manually" icon="grid" small onclick={ontune} /></span>
    </div>
  </aside>
</div>

<style>
  .scrim { position: fixed; inset: 0; z-index: 12; background: rgb(0 0 0 / 62%); }
  .dialog { position: fixed; left: 50%; top: 50%; transform: translate(-50%, -50%); z-index: 13; width: min(1060px, calc(100% - 48px));
    height: min(660px, calc(100% - 48px)); display: flex; border-radius: 16px; overflow: hidden; border: 1px solid var(--button-line);
    box-shadow: 0 24px 64px rgb(0 0 0 / 60%); }
  .left { flex: 1; min-width: 0; position: relative; background: var(--card-ground); }
  .bar { position: absolute; left: 12px; right: 16px; top: 8px; height: 44px; display: flex; align-items: center; gap: 8px; color: var(--text); }
  .bar > :global(svg) { margin-left: 4px; }
  .title { font: 600 16px var(--sans); }
  .num { width: 22px; height: 22px; margin-left: 6px; border-radius: 6px; display: grid; place-items: center; background: var(--accent);
    color: var(--on-accent); font: 600 12px var(--mono); }
  .with { font: 500 13px var(--sans); color: var(--text2); white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
  .fill { flex: 1; }
  .low { height: 44px; min-width: 44px; padding: 0 12px; border-radius: 8px; background: var(--raised); border: 1px solid var(--line);
    color: var(--text2); font: 500 13px var(--mono); cursor: pointer; flex: none; }
  .low.on { background: var(--selected); border-color: var(--accent); color: var(--accent); }
  .chart { position: absolute; left: 0; right: 0; top: 52px; bottom: 0; }
  aside { width: 410px; flex: none; display: flex; flex-direction: column; background: var(--surface); border-left: 1px solid var(--line); }
  header { display: flex; align-items: center; padding: 6px 6px 4px 16px; }
  h2 { margin: 0; font: 600 18px var(--sans); }
  .count { flex: 1; margin-left: 10px; font: 500 12px var(--mono); color: var(--text3); }
  .icon { width: 48px; height: 48px; display: grid; place-items: center; border: 0; background: none; color: var(--text2); cursor: pointer; border-radius: 10px; }
  .rule { height: 1px; background: var(--line); flex: none; }
  .fillrow { flex: none; display: flex; align-items: center; gap: 12px; min-height: 52px; padding: 0 10px 0 16px; border-bottom: 1px solid var(--row-line); }
  .fcol { flex: 1; min-width: 0; display: flex; flex-direction: column; gap: 2px; }
  .ftitle { font: 600 14px var(--sans); }
  .fsub { font: 500 12px var(--sans); color: var(--text3); }
  .list { flex: 1; min-height: 0; overflow-y: auto; }
  .empty { margin: 24px 16px; font: 400 13px var(--sans); color: var(--text3); text-align: center; }
  .row { width: 100%; display: flex; align-items: center; min-height: 62px; border: 0; border-bottom: 1px solid var(--row-line);
    background: none; color: var(--text); cursor: pointer; padding: 0; text-align: left; }
  .row.on { background: var(--selected); }
  .row:hover { background: var(--raised); }
  .mark { width: 3px; align-self: stretch; }
  .on .mark { background: var(--accent); }
  .rcol { flex: 1; display: flex; flex-direction: column; gap: 6px; margin-left: 13px; min-width: 0; }
  .name { font: 600 15px var(--mono); white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
  .on .name { color: var(--accent); }
  .meta { display: flex; align-items: center; gap: 8px; }
  .state { font: 500 12px var(--sans); }
  .row :global(.bars) { margin: 0 16px 0 10px; }
  .foot { flex: none; display: flex; gap: 8px; padding: 10px 12px; }
  .grow { flex: 1; display: grid; }
  .icon:focus-visible, .low:focus-visible { outline: 2px solid var(--accent); }
  .row:focus-visible { outline: 2px solid var(--accent); outline-offset: -2px; }
</style>
