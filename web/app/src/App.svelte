<script>
  // The page: the windows (Shell), and over them the start-up card while no window runs, the driver guide, ?debug.
  import Shell from './Shell.svelte';
  import StatusCard from './StatusCard.svelte';
  import DriverGuide from './DriverGuide.svelte';
  import Debug from './Debug.svelte';
  import { createRadio } from './lib/radio.js';
  import { createShell } from './lib/shell.svelte.js';
  import { makePrefs, browserStorage } from './lib/prefs.js';
  import { AppState } from './lib/signal.js';
  import { fakeSite } from './lib/fakeworker.js';
  import { startupMode } from './lib/startup.js';

  const q = new URLSearchParams(location.search);
  const FAKE = q.has('fake');
  const DEBUG = q.has('debug');
  const mode = FAKE ? 'run' : startupMode({ isolated: globalThis.crossOriginIsolated === true, serviceWorker: 'serviceWorker' in navigator,
    secure: globalThis.isSecureContext === true, usb: !!navigator.usb });
  // ?fake=N: N fake adapters (1 to 4); the radio, a path per build, is not started while it could not run (no isolation yet)
  const fake = FAKE ? fakeSite(Math.min(Math.max(Number(q.get('fake')) || 1, 1), 4)) : null;
  globalThis.__fake = fake; // ?fake: its workers and usb (unplug(i) / replug()) from the console
  const makeWorker = fake?.makeWorker ?? (() => new Worker(`./r/${__BUILD__}/worker.js`, { type: 'module' }));
  const makeRadio = () => {
    const w = makeWorker();
    return { radio: createRadio(w), terminate: () => w.terminate() };
  };
  const shell = mode === 'run' ? createShell({ usb: fake?.usb ?? navigator.usb, prefs: makePrefs(browserStorage()), makeRadio }) : null;
  globalThis.kpShell = shell; // the console and the headless checks
  shell?.start();

  let guide = $state(false);
  // the card's app: the first window's, else the add in flight or the one that failed (Connect / Try again add a window)
  const addApp = (a) => new Proxy(a ?? { state: AppState.NO_ADAPTER }, {
    get: (t, k) => (k === 'connect' || k === 'retry' ? () => shell?.addWindow(true) : t[k]) });
  const cardApp = $derived(shell?.windows[0]?.app ?? addApp(shell?.lastAdd));
  const showCard = $derived(!shell || !shell.windows.some((w) => w.app.state === AppState.RUNNING || w.app.unplugged));

  // the guide is on top: Esc closes it, and no other key reaches the windows
  function keydown(e) {
    if (!guide) return;
    if (e.key === 'Escape') guide = false;
    e.stopPropagation();
  }
</script>

<svelte:window onkeydowncapture={keydown} />

{#if shell}<Shell {shell} debug={DEBUG} onguide={() => (guide = true)} />{/if}
{#if showCard}<StatusCard app={cardApp} {mode} onguide={() => (guide = true)} />{/if}
{#if guide}<DriverGuide onback={() => (guide = false)} />{/if}
{#if DEBUG && shell?.windows[0]}<Debug app={shell.windows[0].app} />{/if}
