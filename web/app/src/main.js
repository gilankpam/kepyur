import { mount } from 'svelte';
import './theme.css';
import App from './App.svelte';
import HostView from './HostView.svelte';

async function boot() {
  const q = new URLSearchParams(location.search);
  const isLocal = location.hostname === '127.0.0.1' || location.hostname === 'localhost';
  let useHost = false;
  if (isLocal && !q.has('webusb') && !q.has('fake')) {
    try {
      const r = await fetch('./api/info', { cache: 'no-store', signal: AbortSignal.timeout(800) });
      if (r.ok) {
        const info = await r.json();
        if (info?.host === 'kepyur-host') useHost = true;
      }
    } catch {}
  }
  mount(useHost ? HostView : App, { target: document.getElementById('app') });
}

boot();
