<script>
  // MainActivity's video view: the picture as large as fits (AspectFrame), centred; over it the static; over the whole
  // window the glow and the HUD. It fills the nearest box that makes a containing block (a window's transform). pill: what
  // the window says (Window.svelte); single: the only window; inStrip: a small one beside Focus's big one, which has the
  // glow and the pill alone; aside: px the buttons take at the Stats' side; sliders: the picture's are open (onclose);
  // onset(key, value): a setting changed here.
  import { onMount } from 'svelte';
  import Glow from './Glow.svelte';
  import StaticView from './StaticView.svelte';
  import Hud from './Hud.svelte';
  import Sliders from './Sliders.svelte';
  import { hudLayout, phoneFit, pictureBox, readoutShown, PHONE_HUD, PIP_HUD } from '../lib/hudlayout.js';
  import { watchBattery } from '../lib/battery.js';
  import { AppState } from '../lib/signal.js';

  let { app, pill, single = true, inStrip = false, aside = 0, sliders = false, onset, onclose } = $props();
  let w = $state(0), h = $state(0);
  let canvas;
  let battery = $state(null);
  $effect(() => watchBattery((v) => (battery = v)));

  const set = $derived(app.settings);
  const fit = $derived(phoneFit(w, h, set.wide, inStrip ? PIP_HUD : PHONE_HUD));
  const picture = $derived(pictureBox(set.wide));
  const pw = $derived(fit ? (picture.r - picture.l) * fit.px : 0);
  const ph = $derived(fit ? (picture.b - picture.t) * fit.px : 0);
  const readout = $derived(app.video != null && readoutShown(app.video, set.readout, inStrip));
  const running = $derived(app.state === AppState.RUNNING || app.unplugged);

  // the worker draws the frames on this canvas: it is handed over once, sized by CSS here
  onMount(() => {
    if (canvas.transferControlToOffscreen) app.attachCanvas(canvas);
  });
</script>

<div class="stage" bind:clientWidth={w} bind:clientHeight={h}>
  <div class="layer">
    <canvas bind:this={canvas} width="720" height="480" class="video" style:width="{pw}px" style:height="{ph}px"></canvas>
    <div class="picture" style:width="{pw}px" style:height="{ph}px">
      {#if running && fit && app.video?.showStatic}<StaticView width={pw} height={ph} />{/if}
    </div>
  </div>
  {#if running && app.video && fit}
    <Glow tone={app.video.edge} pulse={app.video.pulse} px={fit.px} />
    <!-- pillMin: under the window's number and channel (Window.svelte's tag) -->
    <Hud video={app.video} {pill} {fit} pos={set.readoutPos} wide={set.wide} {readout}
      stats={app.statsOn && !inStrip ? app.status : null} battery={single ? battery : null} {aside} pillMin={single ? 0 : 46} state={app.state} onpos={(pos) => onset('readoutPos', pos)} />
    {#if sliders}
      <Sliders {fit} pos={set.readoutPos} settings={set} {onset} {onclose}
        readout={readout ? hudLayout(set.readoutPos, app.video.antennas.length, set.wide, fit).readout : null} />
    {/if}
  {/if}
</div>

<style>
  .stage { position: fixed; inset: 0; background: var(--void); overflow: hidden; }
  .layer { position: absolute; inset: 0; display: grid; place-items: center; }
  .layer > * { grid-area: 1 / 1; }
  .video { background: var(--void); display: block; }
  .picture { position: relative; pointer-events: none; }
</style>
