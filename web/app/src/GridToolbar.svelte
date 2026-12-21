<script>
  // 2+ windows: Settings, Add window, "N/M windows" (Settings › Windows), floating at the bottom centre: a row for two
  // windows, a column for three or four (bottom left when the third window spans the bottom row). Hidden on idle.
  import Icon from './widgets/Icon.svelte';
  import { MAX_WINDOWS } from './lib/windows.js';
  let { shell, idle, onsettings, onadd, onwindows } = $props();

  const used = $derived(shell.windows.length);
  const column = $derived(used >= 3);
  const corner = $derived(used === 3 && shell.free === 0);
</script>

<div class="bar" class:up={!idle} class:column class:corner inert={idle} aria-hidden={idle}>
  <button onclick={onsettings}><Icon name="gear" />Settings</button>
  <!-- none free: the chooser can still add an adapter not yet paired -->
  {#if used < MAX_WINDOWS}<button class="add" class:none={shell.free === 0} onclick={onadd}><Icon name="plus" />Add window</button>{/if}
  <span class="rule"></span>
  <button class="count" aria-label="{used} of {Math.max(shell.paired, used)} windows open" onclick={onwindows}>
    <b>{used}/{Math.max(shell.paired, used)}</b><span>windows</span>
  </button>
</div>

<style>
  .bar { position: fixed; left: 50%; bottom: 12px; transform: translateX(-50%); display: flex; align-items: stretch; gap: 2px; padding: 5px;
    border-radius: 14px; background: rgb(15 19 22 / 94%); border: 1px solid var(--button-line); z-index: 5;
    opacity: 0; transition: opacity 300ms; pointer-events: none; }
  .bar.up { opacity: 1; transition-duration: 150ms; pointer-events: auto; }
  .bar.column { flex-direction: column; width: 104px; }
  .bar.corner { left: 24px; transform: none; }
  button { min-width: 92px; height: 60px; display: flex; flex-direction: column; align-items: center; justify-content: center; gap: 4px;
    border: 0; border-radius: 10px; background: none; color: var(--text); font: 600 12px var(--sans); cursor: pointer; }
  button:hover { background: var(--raised); }
  button:focus-visible { outline: 2px solid var(--accent); outline-offset: -2px; }
  .add { color: var(--accent); }
  .add.none { color: var(--text3); }
  .rule { flex: none; width: 1px; height: 40px; background: var(--line); margin: 4px 6px; align-self: center; }
  .column .rule { width: auto; height: 1px; align-self: stretch; }
  .count { height: 64px; color: var(--text2); font-weight: 500; }
  .count b { font: 600 15px var(--mono); color: var(--text); }
  .count span { font-size: 11px; line-height: 1.25; }
</style>
