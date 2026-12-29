<script>
  // One window: its Stage, the number + channel tag, what it says (lost, unplugged, scanning, no channel, an error)
  // and, with 2+ windows, on hover or tap: a border, Tune / Scan / Picture / Focus and Close. The box's transform makes
  // it the containing block of Stage's position: fixed parts, so they lay out inside the window.
  import Stage from './stage/Stage.svelte';
  import Icon from './widgets/Icon.svelte';
  import Button from './widgets/Button.svelte';
  import { AppState, Tone } from './lib/signal.js';
  import { labelAt } from './lib/channels.js';
  let { shell, win, n, focused = false, inStrip = false, aside = 0, sliders = false, ontune, onscan, onpicture, onslidersclose } = $props();

  const app = $derived(win.app);
  const single = $derived(shell.windows.length === 1);
  const running = $derived(app.state === AppState.RUNNING);
  const scanning = $derived(shell.scanId === win.id);
  const noChannel = $derived(running && !scanning && !app.watched && (app.status?.mode ?? 'idle') === 'idle');
  const label = (hz) => labelAt(app.channels, hz).replace(' MHz', '');
  const lost = $derived(!!app.video?.lost || app.unplugged);

  let lockedAt = 0; // when the last status had a picture
  $effect(() => { if (app.status?.watch?.locked) lockedAt = Date.now(); });
  const ago = $derived((app.status, Math.round((Date.now() - lockedAt) / 1000))); // a status every 250 ms
  const said = $derived(scanning ? null
    : app.video?.lost && !app.unplugged ? { title: lockedAt ? `Signal lost · last frame ${ago} s ago` : 'Signal lost', detail: '', tone: Tone.CRITICAL }
      : app.video?.pill);
  // a small window has room for a few words
  const pill = $derived(said && inStrip ? { ...said, title: said.title.split(' · ')[0], detail: '' } : said);

  // not running and not the unplugged video view: the window's own card
  const card = $derived.by(() => {
    if (running || app.unplugged) return null;
    // an add in flight (the chooser may be open): no Retry or Close until it has opened or gone
    if (win.opening) return { title: app.state === AppState.SWITCHING ? 'Switching the adapter to USB 3…' : 'Opening adapter…', body: '', busy: true };
    if (app.state === AppState.ERROR) return { title: app.errorTitle, body: app.errorBody };
    if (app.state === AppState.USB2) return { title: 'The adapter is running at USB 2', body: 'Video needs USB 3. Unplug it and plug it back in. If it still says USB 2, use another port or cable.' };
    if (app.state === AppState.NO_ADAPTER) return { title: app.errorDetail === 'No free adapter' ? 'No free adapter' : 'No adapter', body: '' };
    return { title: app.state === AppState.SWITCHING ? 'Switching the adapter to USB 3…' : 'Starting the radio…', body: '', busy: true };
  });

  // hover (mouse) or tap (touch) shows the buttons; they go when the pointer leaves or after a while
  let shown = $state(false);
  let timer = 0;
  function wake() {
    shown = true;
    clearTimeout(timer);
    timer = setTimeout(() => (shown = false), 3000);
  }
  function down(e) {
    if (e.pointerType !== 'mouse' && shown && !e.target.closest('button')) { clearTimeout(timer); shown = false; } else wake();
  }
  const hover = $derived(shown && !single && !sliders);
  const toggleFocus = () => (shell.focusId = focused || single ? null : win.id);
</script>

<div class="box" class:hover class:identify={win.identify} class:lost role="group" aria-label="Window {n}"
  onpointermove={(e) => e.pointerType === 'mouse' && wake()} onpointerdown={down} onpointerleave={() => (shown = false)}
  ondblclick={(e) => !e.target.closest('button') && toggleFocus()}>
  <Stage {app} {pill} {single} {inStrip} {aside} {sliders} 
    onpos={(pos) => shell.setPref('readoutPos', pos)} onset={(key, v) => shell.setPicture(win.id, key, v)} onclose={onslidersclose} />

  {#if scanning}
    <div class="dim"><span class="say"><Icon name="spectrum" size={18} />Scanning</span></div>
  {/if}

  {#if !single}
    <div class="tag">
      <span class="num">{n}</span>{#if app.watched}<span class="ch">{label(app.watched.hz)}</span>{/if}
    </div>
  {/if}

  {#if card}
    <div class="center">
      <div class="card" role="alert">
        <h3>{card.title}</h3>
        {#if card.body}<p>{card.body}</p>{/if}
        {#if !card.busy}
          <div class="row">
            <Button label="Retry" icon="refresh" small onclick={() => app.retry()} />
            {#if !single}<Button label="Close" small onclick={() => shell.closeWindow(win.id)} />{/if}
          </div>
        {/if}
      </div>
    </div>
  {:else if app.unplugged}
    <!-- the shell does not reopen it by itself: Retry once it is back in -->
    <!-- low, but not over the HUD or the pill, which is at the bottom when the HUD is at the top -->
    <div class="center" class:low={['left', 'right'].includes(app.settings.readoutPos)}><div class="row">
      <Button label="Retry" icon="refresh" small onclick={() => app.retry()} />
      {#if !single}<Button label="Close" small onclick={() => shell.closeWindow(win.id)} />{/if}
    </div></div>
  {:else if noChannel && !sliders}
    <div class="center">
      <div class="choice">
        <div class="row">
          <Button label="Scan" icon="spectrum" onclick={onscan} />
          <Button label="Tune" icon="grid" onclick={ontune} />
        </div>
        {#if app.last}
          <button class="last" onclick={() => app.pick(app.last)}><Icon name="clock" size={16} />Last used: <b>{label(app.last.hz)}</b></button>
        {/if}
      </div>
    </div>
  {:else if hover && running && !scanning}
    <div class="center">
      <div class="btns controls">
        <button aria-label="Tune window {n}{app.watched ? `, now ${label(app.watched.hz)}` : ''}" onclick={ontune}><Icon name="grid" /><span>Tune</span></button>
        <button aria-label="Scan with window {n}" onclick={onscan}><Icon name="spectrum" /><span>Scan</span></button>
        {#if !inStrip}<button aria-label="Picture: brightness, contrast, saturation and ratio" onclick={onpicture}><Icon name="sliders" /><span>Picture</span></button>{/if}
        <button aria-label={focused ? 'Back to grid' : `Focus window ${n}: make it big, others in a strip`} onclick={toggleFocus}>
          <Icon name="focus" /><span>Focus</span></button>
      </div>
    </div>
  {/if}

  {#if !single && (hover || focused)}
    <div class="corner">
      {#if focused}<button class="back" onclick={toggleFocus}><Icon name="tiles" size={18} />Back to grid</button>{/if}
      {#if hover && !win.opening}<button class="x" aria-label="Close window {n}" onclick={() => shell.closeWindow(win.id)}><Icon name="close" size={14} /></button>{/if}
    </div>
  {/if}
</div>

<style>
  .box { position: absolute; inset: 0; overflow: hidden; transform: translateZ(0); background: var(--void); container-type: size; }
  /* the border over everything, the glow included */
  .box::after { content: ''; position: absolute; inset: 0; border: 2px solid transparent; pointer-events: none; z-index: 3; }
  .box.hover::after { border-color: var(--accent); }
  .box.identify::after { border-color: var(--accent); animation: blink 0.5s ease-in-out infinite alternate; }
  @keyframes blink { from { opacity: 1; } to { opacity: 0.2; } }
  .dim { position: absolute; inset: 0; background: rgb(0 0 0 / 60%); display: grid; place-items: center; }
  .say { display: flex; align-items: center; gap: 8px; height: 36px; padding: 0 14px; border-radius: 18px; background: rgb(4 6 8 / 86%);
    border: 1px solid var(--line); font: 600 13px var(--sans); color: var(--text); }
  .tag { position: absolute; left: 10px; top: 10px; display: flex; align-items: center; gap: 8px; height: 30px; padding: 0 10px 0 4px;
    border-radius: 8px; background: rgb(4 6 8 / 82%); border: 1px solid var(--line); z-index: 2; }
  .num { width: 22px; height: 22px; border-radius: 6px; display: grid; place-items: center; background: var(--accent); color: var(--on-accent);
    font: 600 12px var(--mono); }
  .lost .num { background: var(--critical); }
  .lost :global(canvas.video) { filter: brightness(0.45); } /* the last frame, dimmed */
  .tag:not(:has(.ch)) { padding-right: 4px; }
  .ch { font: 600 13px var(--mono); white-space: nowrap; }
  .center { position: absolute; inset: 0; display: grid; place-items: center; pointer-events: none; z-index: 2; }
  .center.low { align-items: end; padding-bottom: 48px; }
  .center > * { pointer-events: auto; }
  .card { width: min(380px, calc(100% - 32px)); padding: 18px 20px; border-radius: 14px; background: var(--surface); border: 1px solid var(--critical);
    text-align: center; }
  .card h3 { margin: 0; font: 600 16px var(--sans); }
  .card p { margin: 8px 0 0; font: 400 13px/1.4 var(--sans); color: var(--text2); }
  .row { display: flex; gap: 10px; justify-content: center; margin-top: 14px; }
  .choice .row { margin: 0; }
  .choice { display: flex; flex-direction: column; align-items: center; gap: 12px; }
  .last { display: flex; align-items: center; gap: 6px; height: 36px; padding: 0 12px; border-radius: 10px; border: 1px solid var(--line);
    background: rgb(4 6 8 / 70%); color: var(--text2); font: 500 13px var(--sans); cursor: pointer; }
  .last b { font: 600 13px var(--mono); color: var(--accent); }
  .btns { display: flex; gap: 8px; }
  .btns button { min-width: 104px; height: 64px; display: flex; flex-direction: column; align-items: center; justify-content: center; gap: 4px;
    padding: 0 12px; border-radius: 12px; background: var(--raised); border: 1px solid var(--button-line); color: var(--text);
    font: 600 13px var(--sans); cursor: pointer; }
  /* a small window (Focus's strip, a quarter of a laptop screen): icons only */
  @container (max-width: 480px) {
    .btns button { min-width: 44px; width: 44px; height: 44px; padding: 0; }
    .btns span { display: none; }
  }
  .corner { position: absolute; right: 10px; top: 10px; display: flex; gap: 6px; z-index: 4; }
  .back { height: 40px; display: flex; align-items: center; gap: 8px; padding: 0 12px; border-radius: 10px; background: rgb(15 19 22 / 90%);
    border: 1px solid var(--button-line); color: var(--text); font: 600 13px var(--sans); cursor: pointer; }
  .x { width: 36px; height: 36px; display: grid; place-items: center; border-radius: 9px; background: rgb(15 19 22 / 90%);
    border: 1px solid var(--button-line); color: var(--text2); cursor: pointer; }
  button:focus-visible { outline: 2px solid var(--accent); outline-offset: 1px; }
  .btns button:hover, .x:hover, .back:hover, .last:hover { filter: brightness(1.15); }
</style>
