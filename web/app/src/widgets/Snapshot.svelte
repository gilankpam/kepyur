<script>
  // A listed channel's picture from the scan (app.snapshot), by its number; without one: the plain box
  import { SNAP_W, SNAP_H } from '../lib/panel.js';
  let { app, id, stale } = $props();
  let canvas;

  $effect(() => {
    const want = id;
    if (!want) return;
    let current = true; // an answer after the number changed is an old picture's
    app.snapshot(want).then((px) => {
      if (px && current) canvas.getContext('2d').putImageData(new ImageData(px, SNAP_W, SNAP_H), 0, 0);
    });
    return () => (current = false);
  });
</script>

<canvas bind:this={canvas} width={SNAP_W} height={SNAP_H} class:stale aria-hidden="true"></canvas>

<style>
  canvas { flex: none; box-sizing: border-box; width: 76px; height: 43px; object-fit: cover; border: 1px solid var(--line);
    border-radius: 5px; background: var(--raised); }
  .stale { opacity: 0.35; }
</style>
