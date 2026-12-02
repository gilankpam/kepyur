<script>
  // The shell, bottom to top: the video stage, the channel panel, the sheets (tune, settings), the status card, the guide.
  import Stage from './stage/Stage.svelte';
  import StatusCard from './StatusCard.svelte';
  import DriverGuide from './DriverGuide.svelte';
  import ChannelPanel from './ChannelPanel.svelte';
  import TuneScreen from './TuneScreen.svelte';
  import { createRadio } from './lib/radio.js';
  import { createApp, ours } from './lib/app.svelte.js';
  import { makePrefs } from './lib/prefs.js';
  import { AppState } from './lib/signal.js';
  import { fakeWorker, fakeUsb, fakeScenario } from './lib/fakeworker.js';

  const q = new URLSearchParams(location.search);
  const FAKE = q.has('fake');
  let worker, usb;
  if (FAKE) {
    worker = fakeWorker();
    fakeScenario(worker);
    usb = fakeUsb(1);
  } else {
    worker = new Worker('./worker.js', { type: 'module' });
    usb = navigator.usb;
  }
  const radio = createRadio(worker);
  const app = createApp({ radio, usb, prefs: makePrefs(globalThis.localStorage) });
  globalThis.kpApp = app; // the console and the headless checks

  let guide = $state(false);
  let tune = $state(false);
  let settings = $state(false);
  let winW = $state(1280);
  const panelWidth = $derived(Math.max(260, (winW * 340) / 880));
  const running = $derived(app.state === AppState.RUNNING);
  $effect(() => { if (!running) { tune = false; settings = false; } });
  const showCard = $derived(!usb || (app.state !== AppState.RUNNING && !app.unplugged));

  if (usb) usb.getDevices().then((ds) => ds.filter(ours).length === 1 && app.connect(false)); // one paired adapter: no click

  function keydown(e) {
    if (e.key !== 'Escape') return;
    if (guide) guide = false;
    else if (tune) { tune = false; app.panelShown = true; }
    else if (app.panelShown && !app.panelHeld) app.panelShown = false;
  }
</script>

<svelte:window onkeydown={keydown} bind:innerWidth={winW} />

<Stage {app} />
{#if running}
  <ChannelPanel {app} width={panelWidth} ontune={() => (tune = true)} onsettings={() => (settings = true)} />
{/if}
{#if tune && running}
  <TuneScreen channels={app.channels} recent={app.recent} current={app.watched}
    ontune={(t) => { tune = false; app.pick(t); }} onback={() => { tune = false; app.panelShown = true; }} />
{/if}
{#if showCard}<StatusCard {app} webusb={!!usb} onguide={() => (guide = true)} />{/if}
{#if guide}<DriverGuide onback={() => (guide = false)} />{/if}
