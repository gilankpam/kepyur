<script>
  // MainActivity's video view: the 4:3 picture as large as fits (AspectFrame), centred; over it the OSD, static,
  // pill and stutter border; over the whole window the edge stripes, the readout and the stats. The picture layer
  // slides into its left letterbox while the channel panel is open.
  import { onMount } from 'svelte';
  import EdgeStripes from './EdgeStripes.svelte';
  import StaticView from './StaticView.svelte';
  import VideoChrome from './VideoChrome.svelte';
  import Readout from './Readout.svelte';
  import OsdView from './OsdView.svelte';
  import Stats from './Stats.svelte';
  import Button from '../widgets/Button.svelte';
  import { placeReadout, Placement } from '../lib/readout.js';
  import { AppState } from '../lib/signal.js';

  let { app, onpointer = () => {} } = $props();
  let w = $state(0), h = $state(0);
  let canvas;
  let readoutH = $state(0);

  const pw = $derived(Math.min(w, (h * 4) / 3));
  const ph = $derived((pw * 3) / 4);
  const letterbox = $derived((w - pw) / 2);
  const placement = $derived(placeReadout(app.settings.readoutPos, letterbox));
  const running = $derived(app.state === AppState.RUNNING || app.unplugged);
  const showReadout = $derived(running && app.settings.readout && !app.panelShown && app.video != null);
  $effect(() => { app.letterbox = letterbox; app.placement = placement; });

  // frames from the worker: the newest one painted on the next animation frame, then acked
  onMount(() => {
    const ctx = canvas.getContext('2d', { alpha: false, desynchronized: true });
    let pending = null;
    function paint() {
      const m = pending;
      pending = null;
      try {
        if (canvas.width !== m.w || canvas.height !== m.h) { canvas.width = m.w; canvas.height = m.h; }
        ctx.putImageData(new ImageData(new Uint8ClampedArray(m.buf), m.w, m.h), 0, 0);
        app.lastFrameAt = performance.now();
      } finally {
        app.ackFrame(Date.now() - m.ts);
      }
    }
    app.frameSink = (m) => {
      if (!pending) requestAnimationFrame(paint);
      else app.ackFrame(0); // the one it replaces is dropped
      pending = m;
    };
    return () => (app.frameSink = null);
  });
</script>

<div class="stage" bind:clientWidth={w} bind:clientHeight={h} onpointerdown={onpointer} role="presentation">
  <div class="layer" style:transform={app.panelShown ? `translateX(${-letterbox}px)` : 'none'}>
    <canvas bind:this={canvas} width="720" height="480" class="video" style:width="{pw}px" style:height="{ph}px"></canvas>
    {#if app.osdVisible && app.osd}
      <OsdView osd={app.osd} width={w} height={h} pictureHeight={ph} />
    {/if}
    <div class="picture" style:width="{pw}px" style:height="{ph}px">
      {#if running && app.video?.showStatic}<StaticView width={pw} height={ph} />{/if}
      {#if app.unplugged && app.needsPick}
        <div class="pick"><Button label="Connect" icon="usb" primary onclick={() => app.connect(true)} /></div>
      {/if}
      {#if running}<VideoChrome pill={app.video?.pill} stutterMs={app.video?.stutterMs ?? 0} lineAbove={showReadout && placement === Placement.TOP_LINE} />{/if}
    </div>
  </div>
  {#if running && app.video}
    <EdgeStripes left={app.video.left} right={app.video.right} pulse={app.video.pulse} />
  {/if}
  {#if showReadout}
    <Readout video={app.video} {placement} bind:height={readoutH} />
  {/if}
  {#if running && app.statsOn && !app.panelShown && app.status}
    <Stats status={app.status} top={showReadout && placement === Placement.LEFT_STACK ? 14 + readoutH + 8 : 14} />
  {/if}
</div>

<style>
  .stage { position: fixed; inset: 0; background: var(--void); overflow: hidden; }
  .layer { position: absolute; inset: 0; display: grid; place-items: center; transition: transform 240ms cubic-bezier(0, 0, 0.2, 1); }
  .layer > * { grid-area: 1 / 1; }
  .video { background: var(--void); display: block; }
  .picture { position: relative; pointer-events: none; }
  .pick { position: absolute; left: 50%; top: 52px; transform: translateX(-50%); pointer-events: auto; }
</style>
