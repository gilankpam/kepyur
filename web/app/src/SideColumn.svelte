<script>
  // One window: Tune (with the channel), Scan, HUD, Settings, Picture, then Add window, in the
  // letterbox opposite the HUD. Hidden on idle; a mouse move or a tap brings it back (Shell).
  import Icon from './widgets/Icon.svelte';
  import { AppState } from './lib/signal.js';
  import { labelAt } from './lib/channels.js';
  let { shell, app, idle, ontune, onscan, onhud, onsettings, onpicture, onadd } = $props();

  const channel = $derived(app.watched ? labelAt(app.channels, app.watched.hz) : '');
</script>

<div class="col controls" class:up={!idle} class:left={app.settings.readoutPos === 'right'} inert={idle} aria-hidden={idle}>
  <button class="item tall" aria-label="Tune{channel ? `, now ${channel}` : ''}" onclick={ontune}>
    <Icon name="grid" /><span class="two"><span class="small">Tune</span><span class="ch">{channel || '—'}</span></span>
  </button>
  <button class="item" onclick={onscan}><Icon name="spectrum" /><span class="word">Scan</span></button>
  <button class="item" aria-label="HUD, {app.settings.readout ? 'on' : 'off'}" onclick={onhud}>
    <Icon name={app.settings.readout ? 'eye' : 'eye_off'} /><span class="word">HUD</span>
  </button>
  <button class="item" onclick={onsettings}><Icon name="gear" /><span class="word">Settings</span></button>
  <button class="item" disabled={app.state !== AppState.RUNNING} onclick={onpicture}><Icon name="sliders" /><span class="word">Picture</span></button>
  <div class="rule"></div>
  <button class="item add" onclick={onadd}>
    <Icon name="add_window" /><span class="word">Add window</span>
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
  .item:disabled { opacity: 0.5; cursor: default; }
  .item:hover { filter: brightness(1.12); }
  .item:focus-visible { outline: 2px solid var(--accent); }
  .two { display: flex; flex-direction: column; min-width: 0; }
  .small { font: 500 12px var(--sans); color: var(--text3); }
  .ch { font: 600 12px var(--mono); white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
  .word { font: 600 15px var(--sans); }
  .rule { height: 1px; background: var(--line); margin: 4px 6px; }
  .add { height: auto; min-height: 60px; padding: 8px 12px; background: var(--selected); border-color: var(--accent); color: var(--accent); }
  .add .word { color: var(--accent); }
</style>
