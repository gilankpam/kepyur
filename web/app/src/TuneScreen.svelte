<script>
  // TuneScreen.kt: pick a channel by hand. Recent on the left, the band grid on the right.
  import Sheet from './widgets/Sheet.svelte';
  import SourceBadge from './widgets/SourceBadge.svelte';
  import Icon from './widgets/Icon.svelte';
  import { bandGrid, channelLabel, nearestChannel } from './lib/channels.js';
  let { channels, recent, current, ontune, onback } = $props();

  const grid = $derived(bandGrid(channels));
  const isCurrent = (hz) => current != null && Math.abs(current.hz - hz) <= 1e6;
</script>

<Sheet back="Channels" title="Tune manually" {onback}>
  <div class="body">
    <div class="recent">
      <div class="rhead"><Icon name="clock" size={15} /><span>Recent</span></div>
      {#each recent as t}
        {@const on = isCurrent(t.hz)}
        {@const name = channelLabel(nearestChannel(channels, t.hz / 1e6)?.name ?? '', t.hz / 1e6)}
        <button class="tile" class:on onclick={() => ontune(t)}
          aria-label="{name}{on ? ', tuned' : ''}">
          <span class="tname">{name}</span><SourceBadge std="Analog" />
        </button>
      {/each}
    </div>
    <div class="grid" role="grid" aria-label="Channels">
      <div class="grow head"><span></span>{#each [1, 2, 3, 4, 5, 6, 7, 8] as i}<span>{i}</span>{/each}</div>
      {#each grid as [band, cs]}
        <div class="grow" role="row">
          <span class="band">{band}</span>
          {#each cs as c}
            {@const on = isCurrent(c.mhz * 1e6)}
            <button class="cell" class:on role="gridcell"
              aria-label="{c.name} · {c.mhz} MHz{on ? ', tuned' : ''}"
              onclick={() => ontune({ hz: c.mhz * 1e6 })}>
              <span class="cn">{c.name}</span><span class="cm">{c.mhz} MHz</span>
            </button>
          {/each}
        </div>
      {/each}
    </div>
  </div>
</Sheet>

<style>
  .body { flex: 1; display: flex; gap: 16px; padding: 0 16px 16px; overflow: auto; }
  .recent { width: 176px; flex: none; display: flex; flex-direction: column; gap: 8px; padding-top: 8px; }
  .rhead { display: flex; align-items: center; gap: 6px; height: 18px; color: var(--text3); font: 500 13px var(--sans); }
  .tile { min-height: 62px; display: flex; flex-direction: column; align-items: flex-start; justify-content: center; gap: 6px;
    padding: 0 12px; border-radius: 10px; background: var(--raised); border: 1px solid var(--line); color: var(--text); cursor: pointer; }
  .tile.on { background: var(--selected); border-color: var(--accent); }
  .tname { font: 600 14px var(--mono); }
  .on .tname { color: var(--accent); }
  .grid { flex: 1; min-width: 0; display: flex; flex-direction: column; gap: 4px; padding-top: 8px; }
  .grow { display: grid; grid-template-columns: 24px repeat(8, 1fr); gap: 4px; min-height: 50px; }
  .grow.head { min-height: 18px; font: 400 12px var(--mono); color: var(--text3); text-align: center; }
  .band { display: grid; align-items: center; font: 600 15px var(--mono); color: var(--text2); }
  .cell { display: flex; flex-direction: column; align-items: center; justify-content: center; border-radius: 8px;
    background: var(--raised); border: 1px solid var(--line); color: var(--text); cursor: pointer; padding: 0 4px; min-width: 0; }
  .cn { font: 600 15px var(--mono); }
  .cm { font: 500 11px var(--mono); color: #9aa6b1; white-space: nowrap; }
  .cell.on { background: var(--accent); border-color: var(--accent); color: var(--on-accent); }
  .cell.on .cm { color: var(--on-accent); }
  .cell:focus-visible, .tile:focus-visible { outline: 2px solid var(--accent); outline-offset: 1px; }
</style>
