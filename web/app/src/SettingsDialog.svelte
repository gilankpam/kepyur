<script>
  // Settings (artboards 5, 6): one dialog for all windows, over the grid. Video, Link status, Windows, About; a change
  // is saved and sent to every window's app at once. SettingsScreen.kt's pages, plus Windows (layout, start, adapters).
  import Toggle from './widgets/Toggle.svelte';
  import Segmented from './widgets/Segmented.svelte';
  import Button from './widgets/Button.svelte';
  import Icon from './widgets/Icon.svelte';
  import { AppState } from './lib/signal.js';
  import { analogRateLabel } from './lib/prefs.js';
  import { rateControl } from './lib/windows.js';
  import { channelLabel, nearestChannel } from './lib/channels.js';
  let { shell, debug = false, page = 'video', onclose, onguide } = $props();

  let dev = $state(false);
  const PAGES = [['video', 'Video'], ['link', 'Link status'], ['windows', 'Windows'], ['about', 'About']];
  const modes = ['combine', 'best'];
  const positions = ['left', 'right', 'top', 'bottom'];
  const rates = ['10', '20', '40', 'auto'];
  // prefs are not reactive: the dialog keeps what it shows
  const s = $state(stored());
  function stored(p = shell.prefs) {
    return { stabilize: p.stabilize, analogRate: p.analogRate, diversity: p.diversity, readout: p.readout, readoutPos: p.readoutPos,
      layout: p.layout, startWindows: p.startWindows };
  }

  const count = $derived(shell.windows.length);
  const many = $derived(count >= 2);
  const rc = $derived(rateControl(s.analogRate, count));
  const rateNow = $derived(many ? '' : analogRateLabel(s.analogRate, shell.windows[0]?.app.status?.watchMsps ?? 0));
  const linux = /Linux/.test(navigator.userAgentData?.platform ?? navigator.platform ?? '');
  // About's per-window parts (adapter, log, USB test): the picked window, else the first
  let pickId = $state(null);
  const pickN = $derived(Math.max(0, shell.windows.findIndex((w) => w.id === pickId)));
  const app = $derived(shell.windows[pickN]?.app);
  const adapter = $derived(app?.status ? `${app.status.chip || 'Adapter'} · USB ${app.status.usb3 ? 3 : 2}` : '');
  const build = typeof __BUILD__ === 'string' ? __BUILD__ : 'dev';
  let copied = $state(false);

  /** A video or link status setting: stored once, sent to every window (one window's failure does not stop the rest). */
  function set(key, v) {
    shell.prefs[key] = v;
    s[key] = shell.prefs[key];
    for (const w of shell.windows) w.app.setPref(key, v).catch(() => {});
  }

  function setLayout(v) {
    shell.prefs.layout = s.layout = v;
    if (many) shell.focusId = v === 'focus' ? shell.windows[0].id : null;
  }

  const chLabel = (a, hz) => channelLabel(nearestChannel(a.channels, hz / 1e6)?.name ?? '', hz / 1e6).replace(' MHz', '');

  async function copyLog() {
    try {
      await navigator.clipboard.writeText(app.report());
      copied = true;
      setTimeout(() => (copied = false), 1500);
    } catch {}
  }
</script>

<div class="scrim" onclick={onclose} role="presentation"></div>
<div class="dialog" role="dialog" aria-modal="true" aria-label="Settings">
  <header>
    <h1>Settings</h1>
    {#if many}<span class="all">all windows</span>{/if}
    <button class="x" aria-label="Close settings" onclick={onclose}><Icon name="close" size={18} /></button>
  </header>
  <div class="body">
    <nav>
      {#each PAGES as [id, name]}
        <button class:on={page === id} aria-current={page === id ? 'page' : undefined} onclick={() => (page = id)}><span class="bar"></span>{name}</button>
      {/each}
    </nav>
    <div class="scroll">
      {#if page === 'video'}
        <h2>Video</h2><p class="sub">Settings that cost CPU or add latency say so.</p>
        {#if many}
          <div class="all-note">
            <Icon name="tiles" size={20} />
            <div><b>Applies to all {count} windows.</b><p>Each window decodes its own video, so CPU costs add up.</p></div>
          </div>
        {/if}
        <div class="row">
          <div class="col"><div class="head"><b>Stabilize</b><span class="tag"><Icon name="chip" size={12} />More CPU{many ? ` ×${count}` : ''}</span></div>
            <p>Steadies a shaking picture from a wing or ground vehicle. The picture is zoomed in slightly. Uses more CPU.</p></div>
          <Toggle label="Stabilize" checked={s.stabilize} onchange={(v) => set('stabilize', v)} />
        </div>
        <div class="row">
          <div class="col"><div class="head"><b>Diversity</b><span class="tag"><Icon name="chip" size={12} />More CPU{many ? ` ×${count}` : ''}</span></div>
            <p>Combine adds both antennas (A and B) together: the steadiest picture through fades, more CPU. Best receives on the better one alone: less CPU.</p></div>
          <div class="w200"><Segmented options={['Combine', 'Best']} selected={Math.max(modes.indexOf(s.diversity), 0)} label="Diversity"
            onselect={(i) => set('diversity', modes[i])} /></div>
        </div>
        <div class="row">
          <div class="col"><div class="head"><b>Analog rate</b><span class="tag"><Icon name="chip" size={12} />More CPU{many ? ` ×${count}` : ''}</span></div>
            <p>Analog only. How much the adapter sends over USB, MS/s. 10 halves 20's load; 40 doubles it and keeps the adapter's blind spot out of the picture, with more CPU. Auto starts at 40 and steps down while the link drops data, until the adapter is plugged in again.</p>
            {#if rc.note || rateNow}<p class="now">{rc.note ?? rateNow}</p>{/if}</div>
          <div class="w240"><Segmented options={['10', '20', '40', 'Auto']} selected={rates.indexOf(rc.value)} disabled={rc.disabled}
            label="Analog rate" onselect={(i) => set('analogRate', rates[i])} /></div>
        </div>
        <p class="sub foot">If the readout shows dropped frames, turn these off first.</p>
      {:else if page === 'link'}
        <h2>Link status</h2><p class="sub">Channel · frequency, signal A and B, FPS and latency.</p>
        <div class="row">
          <div class="col"><div class="head"><b>Show on video</b></div><p>Shown on the video view at all times.</p></div>
          <Toggle label="Show link status on video" checked={s.readout} onchange={(v) => set('readout', v)} />
        </div>
        <div class="row">
          <div class="col"><div class="head"><b>Position</b></div>
            <p>Left and right sit in the black bars beside a 4:3 picture, stacked. Top and bottom run along the screen edge in one line.</p></div>
          <div class="w300"><Segmented options={['Left', 'Right', 'Top', 'Bottom']} selected={Math.max(positions.indexOf(s.readoutPos), 0)}
            label="Position" onselect={(i) => set('readoutPos', positions[i])} /></div>
        </div>
      {:else if page === 'windows'}
        <h2>Windows</h2><p class="sub">One window per adapter. Plug in another adapter to add a window.</p>
        <div class="row">
          <div class="col"><div class="head"><b>Layout</b></div>
            <p>Grid gives every window the same size. Focus makes one window big, with the others in a strip; double-click a window to focus it.</p></div>
          <div class="cards" role="radiogroup" aria-label="Layout">
            <button class="card" role="radio" aria-checked={s.layout === 'grid'} class:on={s.layout === 'grid'} onclick={() => setLayout('grid')}>
              <span class="mini grid4" aria-hidden="true"><i></i><i></i><i></i><i></i></span><span>Grid</span></button>
            <button class="card" role="radio" aria-checked={s.layout === 'focus'} class:on={s.layout === 'focus'} onclick={() => setLayout('focus')}>
              <span class="mini focus" aria-hidden="true"><i></i><i></i><i></i><i></i></span><span>Focus</span></button>
          </div>
        </div>
        <div class="row">
          <div class="col"><div class="head"><b>Windows at start</b></div>
            <p>One opens a single window. Last session brings back every window and its channel.</p></div>
          <div class="w220"><Segmented options={['One', 'Last session']} selected={s.startWindows === 'last' ? 1 : 0} label="Windows at start"
            onselect={(i) => (shell.prefs.startWindows = s.startWindows = i ? 'last' : 'one')} /></div>
        </div>
        <h3>Adapters</h3>
        <p class="sub ad">{shell.paired} detected. Identify flashes the window an adapter feeds.</p>
        <div class="list">
          {#each shell.windows as w, i (w.id)}
            {@const st = w.app.status}
            <div class="ad-row">
              <span class="ad-icon"><Icon name="usb" size={18} /></span>
              <span class="ad-col">
                <span class="ad-name">Adapter in window {i + 1}</span>
                {#if st && !st.usb3}<span class="ad-sub usb2">USB 2 · move it to a USB 3 port for video</span>
                {:else}<span class="ad-sub">{st?.chip || 'RTL8812BU'}{st ? ' · USB 3' : ''}</span>{/if}
              </span>
              <span class="ad-ch"><span class="num">{i + 1}</span>{w.app.watched ? chLabel(w.app, w.app.watched.hz) : 'No channel'}</span>
              <Button label="Identify" small onclick={() => shell.identify(w.id)} />
            </div>
          {/each}
          {#each { length: shell.free } as _}
            <div class="ad-row">
              <span class="ad-icon"><Icon name="usb" size={18} /></span>
              <span class="ad-col"><span class="ad-name">Free</span><span class="ad-sub">RTL8812BU · not in a window</span></span>
            </div>
          {/each}
        </div>
        {#if linux && many}
          <p class="linux"><Icon name="warning" size={16} /><span>On Linux, several adapters can hit the system's USB memory limit. If windows
            restart now and then, <button class="link" onclick={onguide}>see the help</button>.</span></p>
        {/if}
      {:else}
        <h2>About</h2>
        <div class="row"><div class="col"><div class="head"><b>Kepyur</b></div><p>Version</p></div><span class="mono">{build}</span></div>
        {#if many}
          <div class="row">
            <div class="col"><div class="head"><b>Window</b></div><p>The adapter, log and USB test below are this window's.</p></div>
            <div class="w200"><Segmented options={shell.windows.map((_, i) => String(i + 1))} selected={pickN} label="Window"
              onselect={(i) => (pickId = shell.windows[i].id)} /></div>
          </div>
        {/if}
        <div class="row">
          <div class="col"><div class="head"><b>Adapter</b></div><p class="mono2">{adapter}</p></div>
          {#if app?.state === AppState.RUNNING}<span class="ready"><Icon name="check" size={18} />Ready</span>{/if}
        </div>
        <div class="row">
          <div class="col"><div class="head"><b>Report a problem</b></div><p>Copies the app's log. Paste it into your report.</p></div>
          <Button label={copied ? 'Copied' : 'Copy log'} small disabled={!app} onclick={copyLog} />
        </div>
        <button class="dev" aria-expanded={dev} onclick={() => (dev = !dev)}>
          <span class="chev" class:open={dev}><Icon name="back" size={18} /></span>Developer tools
        </button>
        {#if dev}
          <div class="devbody">
            <div class="row">
              <div class="col"><div class="head"><b>USB test</b><span class="tag"><Icon name="warning" size={12} />Stops video</span></div>
                <p>Measures adapter throughput for bug reports. For developers.</p>
                {#if app?.testLine}<p class="mono2">{app.testLine}</p>{/if}</div>
              <Button label="Run test" small disabled={!app || app.testLine != null} onclick={() => app.startUsbTest()} />
            </div>
          </div>
        {/if}
      {/if}
    </div>
  </div>
</div>

<style>
  .scrim { position: fixed; inset: 0; z-index: 14; background: rgb(0 0 0 / 62%); }
  .dialog { position: fixed; left: 50%; top: 50%; transform: translate(-50%, -50%); z-index: 15; width: min(900px, calc(100% - 48px));
    height: min(640px, calc(100% - 48px)); display: flex; flex-direction: column; border-radius: 16px; overflow: hidden;
    border: 1px solid var(--button-line); background: var(--surface); box-shadow: 0 24px 64px rgb(0 0 0 / 60%); }
  header { height: 60px; flex: none; display: flex; align-items: center; gap: 12px; padding-right: 6px; border-bottom: 1px solid var(--line); }
  h1 { flex: 1; margin: 0; padding-left: 16px; font: 600 18px var(--sans); }
  .all { font: 500 12px var(--mono); color: var(--text3); }
  .x { width: 44px; height: 44px; display: grid; place-items: center; border: 0; border-radius: 10px; background: none; color: var(--text2); cursor: pointer; }
  .x:focus-visible { outline: 2px solid var(--accent); }
  .body { flex: 1; min-height: 0; display: flex; }
  nav { width: 168px; flex: none; border-right: 1px solid var(--line); padding-top: 8px; display: flex; flex-direction: column; }
  nav button { height: 48px; display: flex; align-items: center; gap: 12px; border: 0; background: none; color: var(--text2);
    font: 500 15px var(--sans); cursor: pointer; padding: 0; text-align: left; }
  nav button.on { background: #1a222a; color: var(--text); font-weight: 600; }
  nav .bar { width: 3px; align-self: stretch; }
  nav .on .bar { background: var(--accent); }
  nav button:focus-visible { outline: 2px solid var(--accent); outline-offset: -2px; }
  .scroll { flex: 1; min-width: 0; overflow-y: auto; padding: 12px 24px 16px; }
  h2 { margin: 0; font: 600 20px var(--sans); }
  h3 { margin: 22px 0 0; font: 600 16px var(--sans); }
  .sub { margin: 3px 0 0; font: 400 13px var(--sans); color: var(--text3); }
  .sub.foot { margin-top: 12px; }
  .sub.ad { margin-bottom: 8px; }
  .all-note { margin-top: 14px; display: flex; align-items: center; gap: 14px; padding: 12px 14px; border-radius: 10px; background: var(--selected);
    border: 1px solid #2a4a5e; color: var(--accent); }
  .all-note b { font: 600 14px var(--sans); color: var(--text); }
  .all-note p { margin: 2px 0 0; font: 400 12px var(--sans); color: var(--text2); }
  .row { display: flex; align-items: center; gap: 16px; padding: 12px 0; border-bottom: 1px solid var(--row-line); }
  .col { flex: 1; min-width: 0; }
  .head { display: flex; align-items: center; gap: 8px; }
  .head b { font: 600 16px var(--sans); }
  .col p { margin: 5px 0 0; font: 400 13px/1.3 var(--sans); color: var(--text2); }
  .tag { display: inline-flex; align-items: center; gap: 4px; height: 22px; padding: 0 7px; border-radius: 6px; border: 1px solid var(--caution);
    color: var(--caution); font: 600 11px var(--mono); }
  .w200 { width: 200px; flex: none; }
  .w220 { width: 220px; flex: none; }
  .w240 { width: 240px; flex: none; }
  .w300 { width: 300px; flex: none; }
  .now { font-weight: 600; }
  .cards { display: flex; gap: 8px; flex: none; }
  .card { width: 112px; padding: 8px; border-radius: 10px; background: var(--raised); border: 1px solid var(--line); color: var(--text); cursor: pointer;
    display: flex; flex-direction: column; gap: 8px; align-items: stretch; font: 600 14px var(--sans); text-align: left; }
  .card.on { background: var(--selected); border-color: var(--accent); }
  .card:focus-visible { outline: 2px solid var(--accent); outline-offset: 1px; }
  .mini { height: 60px; display: grid; gap: 3px; }
  .mini i { background: var(--button-line); border-radius: 3px; }
  .grid4 { grid-template-columns: 1fr 1fr; }
  .focus { grid-template-columns: 3fr 1fr; grid-template-rows: repeat(3, minmax(0, 1fr)); }
  .focus i:first-child { grid-row: 1 / 4; }
  .list { border: 1px solid var(--line); border-radius: 10px; overflow: hidden; }
  .ad-row { display: flex; align-items: center; gap: 14px; min-height: 64px; padding: 8px 14px; border-bottom: 1px solid var(--row-line); background: var(--card-ground); }
  .ad-row:last-child { border-bottom: 0; }
  .ad-icon { width: 32px; height: 32px; flex: none; border-radius: 8px; display: grid; place-items: center; background: var(--raised);
    border: 1px solid var(--button-line); color: var(--text2); }
  .ad-col { flex: 1; min-width: 0; display: flex; flex-direction: column; gap: 3px; }
  .ad-name { font: 600 14px var(--sans); }
  .ad-sub { font: 400 12px var(--mono); color: var(--text3); }
  .ad-sub.usb2 { color: var(--caution); }
  .ad-ch { display: flex; align-items: center; gap: 6px; font: 600 12px var(--sans); color: var(--text2); white-space: nowrap; }
  .num { width: 20px; height: 20px; border-radius: 5px; display: grid; place-items: center; background: var(--accent); color: var(--on-accent); font: 600 11px var(--mono); }
  .linux { display: flex; gap: 10px; align-items: flex-start; margin: 14px 0 0; font: 400 13px/1.4 var(--sans); color: var(--caution); }
  .linux span { color: var(--text2); }
  .link { border: 0; background: none; padding: 0; color: var(--accent); font: inherit; text-decoration: underline; cursor: pointer; }
  .mono { font: 600 15px var(--mono); color: var(--text2); }
  .mono2 { font: 400 12px var(--mono) !important; color: var(--text2); }
  .ready { display: inline-flex; align-items: center; gap: 6px; color: var(--accent); font: 600 14px var(--sans); }
  .dev { display: flex; align-items: center; gap: 8px; height: 52px; border: 0; background: none; color: var(--text2); font: 600 14px var(--sans); cursor: pointer; padding: 0; }
  .chev { display: grid; transform: rotate(180deg); transition: transform 150ms; }
  .chev.open { transform: rotate(-90deg); }
  .devbody { border: 1px solid var(--button-line); border-radius: 10px; padding: 0 14px; }
  .devbody .row:last-child { border-bottom: 0; }
</style>
