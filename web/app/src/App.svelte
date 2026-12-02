<script>
  // The shell: the video stage, then (Tasks 8-10) the channel panel, the sheets, the status card and the guide.
  import Stage from './stage/Stage.svelte';
  import { createRadio } from './lib/radio.js';
  import { createApp, ours } from './lib/app.svelte.js';
  import { makePrefs } from './lib/prefs.js';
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

  if (usb) usb.getDevices().then((ds) => ds.filter(ours).length === 1 && app.connect(false)); // one paired adapter: no click
</script>

<Stage {app} />
