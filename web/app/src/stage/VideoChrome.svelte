<script>
  // VideoChrome.kt: the status pill (top centre of the picture).
  import { toneVar } from '../lib/tone.js';
  let { pill, gap = 0 } = $props(); // gap: what sits over the picture's top edge (the readout's top line, a window's tag)
</script>

{#if pill}
  <div class="pill" style:top="{8 + gap}px" style:--c={toneVar(pill.tone)} role="status">
    <span class="dot"></span><span class="title">{pill.title}</span>
    {#if pill.detail}<span class="detail">{pill.detail}</span>{/if}
  </div>
{/if}

<style>
  .pill { position: absolute; left: 50%; transform: translateX(-50%); display: flex; align-items: center; max-width: 70%;
    padding: 4px 11px 5px; background: rgb(4 6 8 / 84%); border: 1px solid var(--line); border-radius: 999px; white-space: nowrap; }
  .dot { width: 7px; height: 7px; border-radius: 50%; background: var(--c); margin-right: 7px; flex: none; }
  .title { font: 600 12px var(--sans); color: var(--c); overflow: hidden; text-overflow: ellipsis; }
  .detail { font: 500 11px var(--mono); color: var(--text2); margin-left: 7px; overflow: hidden; text-overflow: ellipsis; }
</style>
