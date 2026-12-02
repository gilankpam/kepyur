<script>
  // The shell, bottom to top: the video stage, the channel panel, the sheets (tune, settings), the status card, the guide.
  import Stage from './stage/Stage.svelte';
  import StatusCard from './StatusCard.svelte';
  import DriverGuide from './DriverGuide.svelte';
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
  const showCard = $derived(!usb || (app.state !== AppState.RUNNING && !app.unplugged));

  if (usb) usb.getDevices().then((ds) => ds.filter(ours).length === 1 && app.connect(false)); // one paired adapter: no click

  function keydown(e) {
    if (e.key === 'Escape' && guide) guide = false;
  }
</script>

<svelte:window onkeydown={keydown} />

<Stage {app} />
{#if showCard}<StatusCard {app} webusb={!!usb} onguide={() => (guide = true)} />{/if}
{#if guide}<DriverGuide onback={() => (guide = false)} />{/if}
