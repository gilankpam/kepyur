<script>
  // Tune for one window: a panel over that window's area (centred over the picture with one window). Recent row, the
  // band grid (L when the low band is on), the current channel in the accent, and a badge on channels other windows watch.
  import Icon from './widgets/Icon.svelte';
  import { bandGrid, channelLabel, nearestChannel } from './lib/channels.js';
  import { watchersOf } from './lib/windows.js';
  let { n, channels, recent, current, windows, lowBand = false, ontune, onclose } = $props();

  const single = $derived(windows.length <= 1);
  const grid = $derived([...bandGrid(channels), ...(lowBand ? [['L', channels.filter((c) => c.name[0] === 'L')]] : [])]
    .filter(([, cs]) => cs.length));
  const isCurrent = (hz) => current != null && Math.abs(current.hz - hz) <= 1e6;
  const others = (hz) => watchersOf(hz, windows, n);
  const seen = $derived([...new Set(grid.flatMap(([, cs]) => cs.flatMap((c) => others(c.mhz * 1e6))))].sort());
  const name = (hz) => nearestChannel(channels, hz / 1e6)?.name ?? '';
</script>

<section class="panel" aria-label={single ? 'Tune' : `Tune window ${n}`}>
  <header>
    {#if !single}<span class="num">{n}</span>{/if}
    <h1>{single ? 'Tune' : `Tune window ${n}`}</h1>
    <span class="fill"></span>
    <button class="x" aria-label="Close tune" onclick={onclose}>
      <svg width="18" height="18" viewBox="0 0 16 16" fill="none" stroke="currentColor" stroke-width="1.6" aria-hidden="true"><path d="M3.5 3.5l9 9M12.5 3.5l-9 9" /></svg>
    </button>
  </header>
  <div class="rrow">
    <span class="rhead"><Icon name="clock" size={14} />Recent</span>
    {#each recent as t}
      {@const on = isCurrent(t.hz)}
      <button class="rbtn" class:on aria-label="{channelLabel(name(t.hz), t.hz / 1e6)}{on ? ', tuned' : ''}" onclick={() => ontune(t)}>
        {name(t.hz) ? `${name(t.hz)} · ` : ''}{Math.round(t.hz / 1e6)}
      </button>
    {/each}
    <span class="fill"></span>
    {#if seen.length}
      <span class="legend">{#each seen as w}<span class="badge">{w}</span>{/each}{seen.length === 1 ? `in window ${seen[0]}` : 'in other windows'}</span>
    {/if}
  </div>
  <div class="grid" role="grid" aria-label="Channels">
    <div class="grow head"><span></span>{#each [1, 2, 3, 4, 5, 6, 7, 8] as i}<span>{i}</span>{/each}</div>
    {#each grid as [band, cs]}
      <div class="grow" role="row">
        <span class="band">{band}</span>
        {#each cs as c}
          {@const on = isCurrent(c.mhz * 1e6)}
          {@const o = others(c.mhz * 1e6)}
          <button class="cell" class:on class:other={o.length > 0} role="gridcell"
            aria-label="{c.name} · {c.mhz} MHz{on ? ', tuned in this window' : ''}{o.length ? `, in window ${o.join(' ')}` : ''}"
            onclick={() => ontune({ hz: c.mhz * 1e6 })}>
            <span class="cn">{c.name}</span><span class="cm">{c.mhz}</span>
            {#if o.length}<span class="badge tag">{o.join(' ')}</span>{/if}
          </button>
        {/each}
      </div>
    {/each}
  </div>
</section>

<style>
  .panel { position: absolute; inset: 32px 48px; max-width: 760px; max-height: 480px; margin: auto; z-index: 7; display: flex;
    flex-direction: column; background: rgb(15 19 22 / 96%); border: 1px solid var(--button-line); border-radius: 14px;
    overflow: hidden; box-shadow: 0 16px 40px rgb(0 0 0 / 55%); }
  header { flex: none; display: flex; align-items: center; gap: 10px; height: 46px; padding: 0 4px 0 12px; border-bottom: 1px solid var(--line); }
  .num { width: 24px; height: 24px; border-radius: 6px; display: grid; place-items: center; background: var(--accent);
    color: var(--on-accent); font: 600 12px var(--mono); }
  h1 { margin: 0; font: 600 16px var(--sans); }
  .fill { flex: 1; }
  .x { width: 44px; height: 44px; display: grid; place-items: center; border-radius: 10px; border: 0; background: none; color: var(--text2); cursor: pointer; }
  .rrow { flex: none; display: flex; align-items: center; gap: 6px; padding: 8px 12px 4px; }
  .rhead { display: flex; align-items: center; gap: 5px; margin-right: 4px; color: var(--text3); font: 500 12px var(--sans); }
  .rbtn { height: 30px; padding: 0 8px; border-radius: 7px; background: var(--raised); border: 1px solid var(--line); color: var(--text);
    font: 600 12px var(--mono); cursor: pointer; white-space: nowrap; }
  .rbtn.on { background: var(--selected); border-color: var(--accent); color: var(--accent); }
  .legend { display: flex; align-items: center; gap: 5px; font: 400 11px var(--sans); color: var(--text3); white-space: nowrap; }
  .badge { min-width: 16px; height: 16px; border-radius: 4px; display: grid; place-items: center; background: var(--row-line);
    color: var(--text2); font: 600 10px var(--mono); padding: 0 2px; }
  .grid { flex: 1; min-height: 0; display: flex; flex-direction: column; gap: 3px; padding: 4px 12px 10px; }
  .grow { flex: 1; min-height: 0; display: grid; grid-template-columns: 20px repeat(8, minmax(0, 1fr)); gap: 3px; }
  .grow.head { flex: none; height: 14px; font: 400 11px var(--mono); color: var(--text3); text-align: center; }
  .band { display: grid; align-items: center; font: 600 13px var(--mono); color: var(--text2); }
  .cell { position: relative; display: flex; flex-direction: column; align-items: center; justify-content: center; gap: 1px;
    border-radius: 7px; background: var(--raised); border: 1px solid var(--line); color: var(--text); cursor: pointer; padding: 0 2px; min-width: 0; }
  .cell.other { border-color: var(--button-line); }
  .cn { font: 600 13px var(--mono); }
  .cm { font: 500 10px var(--mono); color: #9aa6b1; white-space: nowrap; }
  .cell.on { background: var(--accent); border-color: var(--accent); color: var(--on-accent); }
  .cell.on .cm { color: var(--on-accent); }
  .tag { position: absolute; top: 3px; right: 3px; min-width: 14px; height: 14px; border-radius: 3px; font-size: 9px; }
  .cell:focus-visible, .rbtn:focus-visible, .x:focus-visible { outline: 2px solid var(--accent); outline-offset: 1px; }
</style>
