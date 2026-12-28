<script>
  // MainActivity's video view: the 4:3 picture as large as fits (AspectFrame), centred; over it the static and the
  // pill; over the whole window the edge stripes, the readout and the stats. It fills the nearest box that makes a
  // containing block (a window's transform). pill: what the window says (Window.svelte); compact: a window of several
  // (the readout along the bottom, the stats under the window's tag); readout false: hidden (Focus's strip).
  import { onMount } from 'svelte';
  import Glow from './Glow.svelte';
  import StaticView from './StaticView.svelte';
  import VideoChrome from './VideoChrome.svelte';
  import Readout from './Readout.svelte';
  import Stats from './Stats.svelte';
  import { phoneFit } from '../lib/hudlayout.js';
  import { placeReadout, Placement } from '../lib/readout.js';
  import { AppState } from '../lib/signal.js';

  let { app, pill, compact = false, readout = true } = $props();
  let w = $state(0), h = $state(0);
  let canvas;
  let readoutH = $state(0);

  const pw = $derived(Math.min(w, h * app.aspect));
  const ph = $derived(pw / app.aspect);
  const fit = $derived(phoneFit(w, h, false));
  const letterbox = $derived((w - pw) / 2);
  const placement = $derived(compact ? Placement.BOTTOM_LINE : placeReadout(app.settings.readoutPos, letterbox));
  const running = $derived(app.state === AppState.RUNNING || app.unplugged);
  const showReadout = $derived(running && readout && app.settings.readout && app.video != null);
  $effect(() => { app.placement = placement; });

  // the worker draws the frames on this canvas (Task 12): it is handed over once, sized by CSS here
  onMount(() => {
    if (canvas.transferControlToOffscreen) app.attachCanvas(canvas);
  });
</script>

<div class="stage" bind:clientWidth={w} bind:clientHeight={h}>
  <div class="layer">
    <canvas bind:this={canvas} width="720" height="480" class="video" style:width="{pw}px" style:height="{ph}px"></canvas>
    <div class="picture" style:width="{pw}px" style:height="{ph}px">
      {#if running && app.video?.showStatic}<StaticView width={pw} height={ph} />{/if}
      {#if running}<VideoChrome {pill} gap={compact ? 40 : showReadout && placement === Placement.TOP_LINE ? 28 : 0} />{/if}
    </div>
  </div>
  {#if running && app.video && fit}
    <Glow tone={app.video.edge} pulse={app.video.pulse} px={fit.px} />
  {/if}
  {#if showReadout}
    <!-- compact: along the picture's bottom edge, clear of the window's letterbox (where the grid toolbar floats) -->
    <div class="frame" style:width={compact ? `${pw}px` : null} style:height={compact ? `${ph}px` : null}>
      <Readout video={app.video} {placement} bind:height={readoutH} />
    </div>
  {/if}
  {#if running && app.statsOn && app.status}
    <Stats status={app.status} top={compact ? 50 : showReadout && placement === Placement.LEFT_STACK ? 14 + readoutH + 8 : 14} />
  {/if}
</div>

<style>
  .stage { position: fixed; inset: 0; background: var(--void); overflow: hidden; }
  .layer { position: absolute; inset: 0; display: grid; place-items: center; }
  .layer > * { grid-area: 1 / 1; }
  .video { background: var(--void); display: block; }
  .picture { position: relative; pointer-events: none; }
  .frame { position: absolute; inset: 0; margin: auto; pointer-events: none; }
</style>
