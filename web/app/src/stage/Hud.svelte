<script>
  // Hud.kt, the phone's: around the picture the edge meters, the Stats opposite them, the status pill and the battery (drawn
  // by huddraw.js), over the video where the window has no room beside it. The canvas is drawn only when something changes.
  // Dragged to another side of the picture (onpos): it goes with the pointer, and slides into its place when let go.
  import { onDestroy, untrack } from 'svelte';
  import { drawHud, HUD_FONTS } from './huddraw.js';
  import { hudLayout } from '../lib/hudlayout.js';
  import { HudDrag } from '../lib/huddrag.js';
  // state: the app's: a drag does not outlive a change of it
  let { video, pill = null, fit, pos, wide, readout, stats = null, battery = null, aside = 0, pillMin = 0, state: appState, onpos } = $props();
  let canvas;
  // a canvas draws with what is loaded: wait for Plex, then draw again
  let fontsReady = $state(false);
  Promise.all(HUD_FONTS.map((f) => document.fonts.load(f))).then(() => (fontsReady = true), () => {});

  const words = $derived(`Link status: ${video.channel}, ${video.antennas.map((a) => `${a.letter} ${a.text}`).join(', ')}, ${video.fps} fps, latency ${video.lat}`);
  const place = $derived(hudLayout(pos, video.antennas.length, wide, fit).readout);

  const SLIDE_MS = 150;
  const drag = new HudDrag();
  let pointer = null; // the one that came down on the HUD; another counts for nothing
  let start = null, grip = null; // where it came down, and from there to the HUD's middle
  let held = $state.raw(null); // {from, x, y}: in the hand, its middle there
  let to = $state(null); // the side it would be dropped at
  let slide = $state.raw(null); // {k, x, y}: let go there, k of the way still to go
  let frame = 0;

  const at = (e) => {
    const r = canvas.getBoundingClientRect();
    return [fit.visible.l + (e.clientX - r.left) / fit.px, fit.visible.t + (e.clientY - r.top) / fit.px];
  };

  function down(e) {
    if (pointer != null || e.button) return;
    pointer = e.pointerId;
    e.currentTarget.setPointerCapture(pointer);
    start = at(e);
    grip = [(place.l + place.r) / 2 - start[0], (place.t + place.b) / 2 - start[1]];
    drag.down(...start, place, pos);
  }

  function move(e) {
    if (e.pointerId !== pointer) return;
    const [x, y] = at(e);
    if (!drag.move(x, y, (e.pointerType === 'mouse' ? 4 : 10) / fit.px, wide)) return;
    held = { from: drag.from, x: x + grip[0], y: y + grip[1] };
    to = drag.to;
  }

  function up(e) {
    if (e.pointerId !== pointer) return;
    const hand = held, side = drag.up();
    cancel();
    if (side == null) return;
    onpos?.(side);
    if (!matchMedia('(prefers-reduced-motion: reduce)').matches) slideFrom(hand);
  }

  function slideFrom({ x, y }) {
    const t0 = performance.now();
    cancelAnimationFrame(frame);
    const step = () => {
      const left = 1 - (performance.now() - t0) / SLIDE_MS;
      slide = left > 0 ? { k: left * left, x, y } : null;
      if (slide) frame = requestAnimationFrame(step);
    };
    step();
  }

  /** Back where it was taken from. */
  function cancel() {
    drag.cancel();
    pointer = null; held = null; to = null;
  }
  const gone = (e) => e.pointerId === pointer && cancel();
  $effect(() => { appState; readout; untrack(cancel); });
  onDestroy(() => cancelAnimationFrame(frame));

  const SIDES = { ArrowLeft: 'left', ArrowRight: 'right', ArrowUp: 'top', ArrowDown: 'bottom' };
  function key(e) {
    if (!SIDES[e.key] || e.ctrlKey || e.metaKey || e.altKey) return;
    e.preventDefault();
    cancel();
    onpos?.(SIDES[e.key]);
  }

  $effect(() => {
    fontsReady;
    const dpr = devicePixelRatio || 1;
    const W = Math.round((fit.visible.r - fit.visible.l) * fit.px * dpr), H = Math.round((fit.visible.b - fit.visible.t) * fit.px * dpr);
    if (canvas.width !== W || canvas.height !== H) { canvas.width = W; canvas.height = H; }
    drawHud(canvas.getContext('2d'), { video, pill, fit, pos: to ?? pos, wide, readout, stats, battery, aside: aside / fit.px, pillMin: pillMin / fit.px, held, slide }, dpr);
  });
</script>

<svelte:window onkeydown={(e) => e.key === 'Escape' && held && cancel()} />

<canvas bind:this={canvas} aria-hidden="true"></canvas>
{#if readout}
  <div class="handle" class:held={held != null} role="button" tabindex="0" aria-label="{words}. Arrow keys move it"
    style:left="{(place.l - 8 - fit.visible.l) * fit.px}px" style:top="{(place.t - 8 - fit.visible.t) * fit.px}px"
    style:width="{(place.r - place.l + 16) * fit.px}px" style:height="{(place.b - place.t + 16) * fit.px}px"
    onpointerdown={down} onpointermove={move} onpointerup={up} onpointercancel={gone}
    onlostpointercapture={gone} onkeydown={key}></div>
{/if}
<span class="words" role="status">{pill ? `${pill.title} ${pill.detail}` : ''}</span>

<style>
  canvas { position: absolute; inset: 0; width: 100%; height: 100%; pointer-events: none; }
  .handle { position: absolute; cursor: grab; touch-action: none; border-radius: 10px; }
  .handle.held { cursor: grabbing; }
  .handle:focus { outline: none; }
  .handle:focus-visible { outline: 2px solid var(--accent); }
  .words { position: absolute; width: 1px; height: 1px; overflow: hidden; clip-path: inset(50%); white-space: nowrap; }
</style>
