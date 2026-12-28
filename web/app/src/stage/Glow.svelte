<script>
  // Glow.kt, the phone's: a soft light in from the window's four edges, over the video. Only opacity is animated: the
  // browser's compositor does that alone, and nothing is drawn again while it pulses. px: a sheet unit's size.
  import { onDestroy, untrack } from 'svelte';
  import { Tone, toneVar } from '../lib/tone.js';
  import { GLOW } from '../lib/hudlayout.js';
  import { createFade } from '../lib/edgefade.svelte.js';
  let { tone, pulse, px } = $props();

  const fade = createFade();
  $effect(() => { const t = tone, p = pulse; untrack(() => fade.show(t, p)); });
  onDestroy(fade.stop);
</script>

<div class="fade" style:opacity={fade.on ? 1 : 0} style:transition-duration="{fade.ms}ms">
  <div class="glow" class:pulse={fade.pulse && fade.tone !== Tone.NONE} style:--c={toneVar(fade.tone)} style:--x="{GLOW.x * px}px" style:--y="{GLOW.y * px}px"></div>
</div>

<style>
  .fade { position: absolute; inset: 0; pointer-events: none; transition-property: opacity; }
  /* the four sides cross in the corners: brighter there */
  .glow { position: absolute; inset: 0;
    --fall: color-mix(in srgb, var(--c) 90%, transparent), color-mix(in srgb, var(--c) 55%, transparent),
      color-mix(in srgb, var(--c) 26%, transparent), color-mix(in srgb, var(--c) 8%, transparent), color-mix(in srgb, var(--c) 0%, transparent);
    background: linear-gradient(to right, var(--fall)) left / var(--x) 100% no-repeat, linear-gradient(to left, var(--fall)) right / var(--x) 100% no-repeat,
      linear-gradient(to bottom, var(--fall)) top / 100% var(--y) no-repeat, linear-gradient(to top, var(--fall)) bottom / 100% var(--y) no-repeat; }
  .pulse { animation: pulse 1s linear infinite; }
  @keyframes pulse { 0%, 100% { opacity: 0.8; } 25% { opacity: 1; } 75% { opacity: 0.6; } }
</style>
