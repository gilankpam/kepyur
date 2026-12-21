<script>
  // One window: Tune (with the channel), Scan, Stats, Settings, then Add window with its "N of M free" dots, in the
  // letterbox opposite the readout. Hidden on idle; a mouse move or a tap brings it back (Shell).
  import Icon from './widgets/Icon.svelte';
  import { controlsSide, Side } from './lib/readout.js';
  import { channelLabel, nearestChannel } from './lib/channels.js';
  let { shell, app, idle, ontune, onscan, onsettings, onadd } = $props();

  const side = $derived(controlsSide(app.placement));
  const channel = $derived(app.watched ? channelLabel(nearestChannel(app.channels, app.watched.hz / 1e6)?.name ?? '', app.watched.hz / 1e6) : '');
  const used = $derived(shell.windows.length);
  const paired = $derived(Math.max(shell.paired, used));
</script>

<div class="col" class:up={!idle} class:left={side === Side.LEFT} inert={idle} aria-hidden={idle}>
  <button class="item tall" aria-label="Tune{channel ? `, now ${channel}` : ''}" onclick={ontune}>
    <Icon name="grid" /><span class="two"><span class="small">Tune</span><span class="ch">{channel || '—'}</span></span>
  </button>
  <button class="item" onclick={onscan}><Icon name="spectrum" /><span class="word">Scan</span></button>
  <button class="item" aria-label="Stats, {app.statsOn ? 'on' : 'off'}" onclick={() => (app.statsOn = !app.statsOn)}>
    <Icon name={app.statsOn ? 'eye' : 'eye_off'} /><span class="word">Stats</span>
  </button>
  <button class="item" onclick={onsettings}><Icon name="gear" /><span class="word">Settings</span></button>
  <div class="rule"></div>
  <!-- none free: the chooser is the only way (an adapter not yet paired), so it still opens it -->
  <button class="item add" class:none={shell.free === 0} onclick={onadd}>
    <Icon name="add_window" />
    <span class="two"><span class="word">Add window</span>
      <span class="free"><span class="dots" aria-hidden="true">{#each { length: paired } as _, i}<span class="dot" class:on={i < used}></span>{/each}</span>{shell.free} of {paired} free</span>
    </span>
  </button>
</div>

<style>
  .col { position: fixed; right: 12px; top: 50%; transform: translateY(-50%); width: 168px; display: flex; flex-direction: column; gap: 8px;
    z-index: 5; opacity: 0; transition: opacity 300ms; pointer-events: none; }
  .col.left { right: auto; left: 12px; }
  .col.up { opacity: 1; transition-duration: 150ms; pointer-events: auto; }
  .item { height: 52px; display: flex; align-items: center; gap: 10px; padding: 0 12px; border-radius: 12px; background: var(--raised);
    border: 1px solid var(--button-line); color: var(--text); cursor: pointer; text-align: left; }
  .item.tall { height: 60px; }
  .item:hover { filter: brightness(1.12); }
  .item:focus-visible { outline: 2px solid var(--accent); }
  .two { display: flex; flex-direction: column; min-width: 0; }
  .small { font: 500 12px var(--sans); color: var(--text3); }
  .ch { font: 600 12px var(--mono); white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
  .word { font: 600 15px var(--sans); }
  .rule { height: 1px; background: var(--line); margin: 4px 6px; }
  .add { height: auto; min-height: 60px; padding: 8px 12px; background: var(--selected); border-color: var(--accent); color: var(--accent); }
  .add .word { color: var(--accent); }
  .add.none { background: var(--raised); border-color: var(--button-line); color: var(--text3); }
  .add.none .word { color: var(--text2); }
  .free { display: flex; align-items: center; gap: 6px; margin-top: 3px; font: 500 12px var(--sans); color: var(--text2); }
  .dots { display: flex; gap: 3px; }
  .dot { width: 7px; height: 7px; border-radius: 50%; border: 1.5px solid var(--text3); }
  .dot.on { background: var(--accent); border-color: var(--accent); }
</style>
