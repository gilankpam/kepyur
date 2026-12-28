<script>
  // PictureSliders.kt: brightness, contrast, saturation and the picture's ratio over the live video. A drag sideways anywhere
  // on a row moves its value from where it was, and that row alone shows meanwhile. The layer takes every press; one beside
  // the rows closes it. The rows lie in the sheet's units, scaled (lib/sliders.js).
  import { onMount } from 'svelte';
  import { LOOK } from '../lib/prefs.js';
  import { SLIDER_L, SLIDER_R, SLIDER_STEP, SliderDrag, rowsAt } from '../lib/sliders.js';
  // readout: the HUD's box, null: not shown; settings: the app's; onset(key, value)
  let { fit, pos, readout, settings, onset, onclose } = $props();
  let group;

  const at = $derived(rowsAt(pos, fit, readout));
  const k = $derived(fit.px * at.scale); // a row's unit, px
  const words = (v) => (v > 0 ? `+${v}` : v < 0 ? `\u2212${-v}` : '0');
  const NAMES = LOOK.map((key) => key[0].toUpperCase() + key.slice(1));

  let held = $state(null); // the row in the hand
  let pointer = null, drag = null;
  const x = (e) => (e.clientX - group.getBoundingClientRect().left) / k;

  function down(e, i) {
    if (pointer != null || e.button) return;
    pointer = e.pointerId;
    e.currentTarget.setPointerCapture(pointer);
    drag = new SliderDrag(i, settings[LOOK[i]], x(e));
    held = i;
  }
  function move(e) {
    if (e.pointerId === pointer) set(drag.i, drag.at(x(e), (e.pointerType === 'mouse' ? 4 : 10) / k));
  }
  function up(e) {
    if (e.pointerId === pointer) pointer = held = drag = null;
  }
  function set(i, v) {
    if (v !== settings[LOOK[i]]) onset(LOOK[i], v);
  }

  const STEPS = { ArrowRight: 5, ArrowUp: 5, ArrowLeft: -5, ArrowDown: -5 };
  function key(e, i) {
    if (!STEPS[e.key] || e.ctrlKey || e.metaKey || e.altKey) return;
    e.preventDefault();
    set(i, Math.min(Math.max(settings[LOOK[i]] + STEPS[e.key], -100), 100));
  }

  onMount(() => group.firstElementChild.focus({ preventScroll: true })); // the arrow keys work at once
</script>

<!-- the keyboard closes it with Esc (Shell) -->
<!-- svelte-ignore a11y_click_events_have_key_events -->
<div class="layer" role="group" aria-label="Picture" onclick={(e) => e.target === e.currentTarget && onclose()} ondblclick={(e) => e.stopPropagation()}>
  <div class="rows" bind:this={group} style:left="{(at.l - fit.visible.l) * fit.px}px" style:top="{(at.t - fit.visible.t) * fit.px}px"
    style:width="{SLIDER_R - SLIDER_L}px" style:transform="scale({k})">
    {#each LOOK as name, i}
      {@const v = settings[name]}
      <div class="row slider" class:hot={held === i} class:away={held != null && held !== i} role="slider" tabindex="0" aria-label={NAMES[i]}
        aria-valuemin="-100" aria-valuemax="100" aria-valuenow={v} aria-valuetext={words(v)}
        onpointerdown={(e) => down(e, i)} onpointermove={move} onpointerup={up} onpointercancel={up} onlostpointercapture={up} onkeydown={(e) => key(e, i)}>
        <span class="name">{NAMES[i]}</span>
        <span class="track"></span><span class="zero"></span>
        <span class="fill" style:left="{250 + Math.min(v, 0) * SLIDER_STEP}px" style:width="{Math.abs(v) * SLIDER_STEP}px"></span>
        <span class="knob" style:left="{250 + v * SLIDER_STEP}px"></span>
        <span class="value">{words(v)}</span>
      </div>
    {/each}
    <div class="row" class:away={held != null} role="group" aria-label="Ratio">
      <span class="name">Ratio</span>
      {#each ['4:3', '16:9'] as ratio, i}
        <button style:left="{140 + i * 146}px" aria-pressed={settings.wide === (i === 1)} onclick={() => onset('wide', i === 1)}>{ratio}</button>
      {/each}
    </div>
  </div>
</div>

<style>
  .layer { position: absolute; inset: 0; }
  .rows { position: absolute; transform-origin: 0 0; font: 600 18px/48px var(--sans); }
  .row { position: relative; height: 48px; margin-bottom: 6px; border-radius: 24px; background: color-mix(in srgb, var(--surface) 75%, transparent); user-select: none; }
  .row > * { position: absolute; }
  .slider { cursor: ew-resize; touch-action: none; }
  .hot { background: color-mix(in srgb, var(--line) 91%, transparent); }
  .away { visibility: hidden; }
  .name { left: 22px; }
  .track, .fill { top: 21px; height: 6px; border-radius: 3px; }
  .track { left: 140px; width: 220px; background: color-mix(in srgb, var(--text) 38%, transparent); }
  .zero { left: 249px; top: 16px; width: 2px; height: 16px; background: color-mix(in srgb, var(--text) 38%, transparent); }
  .fill { background: var(--accent); border-radius: 0; }
  .knob { top: 15px; width: 18px; height: 18px; margin-left: -9px; border-radius: 50%; background: color-mix(in srgb, var(--text) 85%, var(--void)); }
  .hot .knob { transform: scale(1.22); background: var(--text); }
  .value { left: 368px; width: 68px; text-align: center; }
  button { top: 7px; width: 138px; height: 34px; padding: 0; border: 0; border-radius: 17px; background: color-mix(in srgb, var(--text) 25%, transparent);
    color: var(--text); font: 600 18px/34px var(--sans); cursor: pointer; }
  button[aria-pressed='true'] { background: var(--accent); color: var(--on-accent); }
  .slider:focus { outline: none; }
  .slider:focus-visible, button:focus-visible { outline: 2px solid var(--accent); outline-offset: 2px; }
</style>
