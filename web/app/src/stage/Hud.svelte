<script>
  // Hud.kt, the phone's: around the picture the edge meters, the Stats opposite them, the status pill and the battery (drawn
  // by huddraw.js), over the video where the window has no room beside it. The canvas is drawn only when something changes.
  import { drawHud, HUD_FONTS } from './huddraw.js';
  let { video, pill = null, fit, pos, wide, readout, stats = null, battery = null, aside = 0, pillMin = 0 } = $props();
  let canvas;
  // a canvas draws with what is loaded: wait for Plex, then draw again
  let fontsReady = $state(false);
  Promise.all(HUD_FONTS.map((f) => document.fonts.load(f))).then(() => (fontsReady = true), () => {});

  const words = $derived(`Link status: ${video.channel}, ${video.antennas.map((a) => `${a.letter} ${a.text}`).join(', ')}, ${video.fps} fps, latency ${video.lat}`);

  $effect(() => {
    fontsReady;
    const dpr = devicePixelRatio || 1;
    const W = Math.round((fit.visible.r - fit.visible.l) * fit.px * dpr), H = Math.round((fit.visible.b - fit.visible.t) * fit.px * dpr);
    if (canvas.width !== W || canvas.height !== H) { canvas.width = W; canvas.height = H; }
    drawHud(canvas.getContext('2d'), { video, pill, fit, pos, wide, readout, stats, battery, aside: aside / fit.px, pillMin: pillMin / fit.px }, dpr);
  });
</script>

<canvas bind:this={canvas} aria-hidden="true"></canvas>
{#if readout}<span class="words" role="img" aria-label={words}></span>{/if}
<span class="words" role="status">{pill ? `${pill.title} ${pill.detail}` : ''}</span>

<style>
  canvas { position: absolute; inset: 0; width: 100%; height: 100%; pointer-events: none; }
  .words { position: absolute; width: 1px; height: 1px; overflow: hidden; clip-path: inset(50%); white-space: nowrap; }
</style>
