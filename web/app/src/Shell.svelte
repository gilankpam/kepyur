<script>
  // The windows: one fills the page with its button column; 2+ in a grid (gridLayout) with the toolbar, or Focus.
  // Opens Tune (per window), Scan (per window, shell.openScan) and Settings; keys: Esc, F, H, S.
  import Window from './Window.svelte';
  import SideColumn from './SideColumn.svelte';
  import GridToolbar from './GridToolbar.svelte';
  import Icon from './widgets/Icon.svelte';
  import TunePanel from './TunePanel.svelte';
  import ScanDialog from './ScanDialog.svelte';
  import SettingsDialog from './SettingsDialog.svelte';
  import { gridLayout } from './lib/windows.js';
  import { keyAction } from './lib/keys.js';
  import { AppState } from './lib/signal.js';
  let { shell, debug = false } = $props();

  const COLUMN = 168 + 12; // SideColumn's width and its margin, px: the Stats make room for it
  let tuneId = $state(null); // the TunePanel over this window
  let settingsPage = $state(null); // the SettingsDialog at this page ('video' | 'link' | 'windows' | 'about')
  let slidersId = $state(null); // the picture's sliders are open over this window
  let hoverId = $state(null); // the window under the mouse: S toggles its stats
  let idle = $state(false);
  let idleTimer = 0;
  let note = $state(''); // why Add window added nothing, for a few seconds
  let noteTimer = 0;
  let fs = $state(false);

  const byId = (id) => shell.windows.find((w) => w.id === id);
  const count = $derived(shell.windows.length);
  const focusIndex = $derived.by(() => {
    const i = shell.windows.findIndex((w) => w.id === shell.focusId);
    return count >= 2 && i >= 0 ? i : null;
  });
  const grid = $derived(gridLayout(Math.max(count, 1), shell.free, focusIndex));
  const tuneWin = $derived(byId(tuneId));
  const running = $derived(shell.windows.some((w) => w.app.state === AppState.RUNNING || w.app.unplugged)); // (the last frame, with its HUD)
  const dialogOpen = $derived(tuneWin != null || settingsPage != null || shell.scanId != null);

  // Tune goes when its window stops running: hidden but still open, it would hold F and S and come back after a replug
  $effect(() => { if (tuneWin && tuneWin.app.state !== AppState.RUNNING) tuneId = null; });

  // the sliders go when anything else opens, and with their window: closed, no longer running, or a small one in the strip
  $effect(() => {
    if (slidersId == null) return;
    const i = shell.windows.findIndex((w) => w.id === slidersId);
    if (dialogOpen || shell.windows[i]?.app.state !== AppState.RUNNING || (focusIndex != null && focusIndex !== i)) slidersId = null;
  });

  // Settings › Windows › Layout = Focus: the first window is focused when a second one opens
  let many = false;
  $effect(() => {
    const now = count >= 2;
    if (now && !many && shell.prefs.layout === 'focus') shell.focusId = shell.windows[0].id;
    many = now;
  });

  function say(text) {
    note = text;
    clearTimeout(noteTimer);
    noteTimer = setTimeout(() => (note = ''), 4000);
  }

  // a click: the chooser may open for an adapter not yet paired; nothing added says why
  async function add() {
    if (await shell.addWindow(true).catch(() => null)) return;
    const a = shell.lastAdd;
    // an error body that repeats its title says it all ("did not come back after switching to USB 3. Unplug it ...")
    say(a?.state === AppState.ERROR ? (a.errorBody.startsWith(a.errorTitle) ? a.errorBody : a.driverHint ? `${a.errorTitle}. ${a.errorBody}` : a.errorTitle) : a?.state === AppState.USB2 ? 'USB 2 · replug the adapter, or use another port or cable' : 'No free adapter');
  }

  const openTune = (id) => (tuneId = id);
  const openScan = (id) => shell.openScan(id); // the ScanDialog shows while shell.scanId is set
  const openSettings = (page = 'video') => (settingsPage = page);
  const toggleFullscreen = () => (document.fullscreenElement ? document.exitFullscreen() : document.documentElement.requestFullscreen());

  function closeTop() {
    if (slidersId != null) slidersId = null;
    else if (settingsPage) settingsPage = null;
    else if (tuneId != null) tuneId = null;
    else if (shell.scanId != null) shell.closeScan(null);
  }

  // one setting for all windows, so any window's has it
  const toggleHud = () => shell.setPref('readout', !shell.windows[0].app.settings.readout);

  function keydown(e) {
    if (e.target.closest?.('input, textarea')) return;
    const a = keyAction(e, { dialogOpen, running });
    if (a === 'close') closeTop();
    else if (a === 'fullscreen') toggleFullscreen();
    else if (a === 'hud') toggleHud();
    else if (a === 'stats') {
      const w = byId(hoverId) ?? (count === 1 ? shell.windows[0] : null);
      if (w) w.app.statsOn = !w.app.statsOn;
    }
  }

  // a mouse move or a tap brings the controls back for a while
  function wake() {
    idle = false;
    clearTimeout(idleTimer);
    idleTimer = setTimeout(() => (idle = true), 3000);
  }
  wake();
</script>

<svelte:window onkeydown={keydown} onpointermove={wake} onpointerdown={wake} />
<svelte:document onfullscreenchange={() => (fs = !!document.fullscreenElement)} />

<div class="grid" style:grid-template-columns={grid.cols} style:grid-template-rows={grid.rows}>
  {#each shell.windows as win, i (win.id)}
    <div class="cell" style:grid-column={grid.cells[i].col} style:grid-row={grid.cells[i].row}
      onpointerenter={() => (hoverId = win.id)} onpointerleave={() => hoverId === win.id && (hoverId = null)} role="presentation">
      <Window {shell} {win} n={i + 1} focused={focusIndex === i} inStrip={focusIndex != null && focusIndex !== i}
        aside={count === 1 && !idle && slidersId == null ? COLUMN : 0} sliders={slidersId === win.id}
        onpicture={() => (slidersId = win.id)} onslidersclose={() => (slidersId = null)}
        ontune={() => openTune(win.id)} onscan={() => openScan(win.id)} />
      {#if tuneId === win.id && win.app.state === AppState.RUNNING}
        <TunePanel n={i + 1} channels={win.app.channels} recent={shell.prefs.recent} current={win.app.watched} lowBand={shell.prefs.lowBand}
          windows={shell.windows.map((w, j) => ({ n: j + 1, hz: w.app.watched?.hz ?? null }))}
          ontune={(t) => { tuneId = null; win.app.pick(t); }} onclose={() => (tuneId = null)} />
      {/if}
    </div>
  {/each}
  {#if grid.slot}
    <div class="cell slot">
      <button class="addcard" onclick={add}>
        <span class="plus"><Icon name="plus" size={22} /></span>
        <b>Add window</b>
        <span class="sub">An adapter is free.</span>
      </button>
    </div>
  {/if}
</div>

{#if count === 1}
  <SideColumn {shell} app={shell.windows[0].app} idle={idle || slidersId != null} ontune={() => openTune(shell.windows[0].id)}
    onscan={() => openScan(shell.windows[0].id)} onhud={toggleHud} onsettings={() => openSettings()}
    onpicture={() => (slidersId = shell.windows[0].id)} onadd={add} />
{:else if count >= 2 && focusIndex == null}
  <GridToolbar {shell} idle={idle || slidersId != null} onsettings={() => openSettings()} onadd={add} onwindows={() => openSettings('windows')} />
{/if}

{#if note}<div class="note" role="status">{note}</div>{/if}

<button class="fs" class:idle title={fs ? 'Exit full screen (F)' : 'Full screen (F)'} aria-label="Full screen" onclick={toggleFullscreen}>
  <svg width="16" height="16" viewBox="0 0 16 16" fill="none" stroke="currentColor" stroke-width="1.6">
    <path d={fs ? 'M5.5 1.5v4h-4M14.5 5.5h-4v-4M10.5 14.5v-4h4M1.5 10.5h4v4' : 'M1.5 5.5v-4h4M10.5 1.5h4v4M14.5 10.5v4h-4M5.5 14.5h-4v-4'} />
  </svg>
</button>

{#if shell.scanId != null}
  <ScanDialog {shell} onpick={(hz) => shell.closeScan(hz)} onclose={() => shell.closeScan(null)} onsettings={() => openSettings()}
    ontune={() => { const id = shell.scanId; shell.closeScan(null); openTune(id); }} />
{/if}

{#if settingsPage}<SettingsDialog {shell} {debug} page={settingsPage} onclose={() => (settingsPage = null)} />{/if}

<style>
  .grid { position: fixed; inset: 0; display: grid; gap: 2px; background: var(--row-line); }
  .cell { position: relative; min-width: 0; min-height: 0; background: var(--void); }
  .slot { display: grid; place-items: center; }
  .addcard { width: 260px; padding: 24px; border-radius: 14px; border: 1.5px dashed var(--button-line); background: none; display: flex;
    flex-direction: column; align-items: center; gap: 10px; color: var(--text); cursor: pointer; text-align: center; }
  .addcard:hover { border-color: var(--accent); }
  .addcard:focus-visible { outline: 2px solid var(--accent); }
  .plus { width: 48px; height: 48px; border-radius: 12px; display: grid; place-items: center; background: var(--selected);
    border: 1px solid var(--accent); color: var(--accent); }
  .addcard b { font: 600 16px var(--sans); }
  .sub { font: 400 13px/1.4 var(--sans); color: var(--text2); }
  .note { position: fixed; left: 50%; bottom: 96px; transform: translateX(-50%); z-index: 8; padding: 8px 14px; border-radius: 10px;
    background: var(--surface); border: 1px solid var(--caution); color: var(--caution); font: 600 13px var(--sans); }
  .fs { position: fixed; right: 12px; bottom: 12px; z-index: 6; width: 40px; height: 40px; display: grid; place-items: center;
    border-radius: 10px; border: 1px solid var(--line); background: rgb(4 6 8 / 70%); color: var(--text2); cursor: pointer; transition: opacity 300ms; }
  .fs.idle { opacity: 0; }
  .fs:focus-visible { outline: 2px solid var(--accent); opacity: 1; }
</style>
