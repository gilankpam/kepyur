// Reactive state + WebSocket client for a single adapter feed served by kepyur-host.exe.
import { parseStatus, pictureAspect } from './status.js';
import { ANALOG, HDZERO, DIV_ONE, DIV_COMBINE, DIV_BEST } from './kinds.js';

export function createHostFeed(adapter, slotIndex) {
  let ws = null;
  let canvas = null;
  let ctx = null;
  let imgData = null;
  let imgW = 0, imgH = 0;
  const waiting = new Map();
  let destroyed = false;
  let paintedCount = 0;
  let paintedTimer = null;

  const storageKey = () => `kepyur-host:last:${feed.bus}:${feed.port}`;

  const feed = $state({
    slot: slotIndex,
    bus: adapter.bus,
    port: adapter.port ?? '',
    id: adapter.id ?? '',
    model: adapter.model ?? 'RTL8812BU',
    usb: adapter.usb ?? 3,
    mac: '',
    state: 'idle', // 'connecting' | 'opening' | 'running' | 'error' | 'closed'
    error: '',
    status: null,
    raw: null,
    osd: null,
    osdVisible: false,
    aspect: 4 / 3,
    watched: null, // { hz, kind }
    pilots: [],
    diversity: 'best', // 'one' | 'best' | 'combine'
    comb: false,
    paintedFps: 0,
    testLine: null,
    attachCanvas,
    connect,
    disconnect,
    watch,
    scan,
    stopScan,
    setDiversity,
    setComb,
    streamTest,
    destroy,
  });

  function attachCanvas(c) {
    canvas = c;
    ctx = c ? c.getContext('2d', { alpha: false }) : null;
    imgData = null;
    imgW = 0;
    imgH = 0;
  }

  function sendCmd(text, timeoutMs = 20000) {
    if (!ws || ws.readyState !== WebSocket.OPEN) {
      return Promise.reject(new Error('not connected'));
    }
    const op = text.split(' ')[0];
    return new Promise((resolve, reject) => {
      const entry = { resolve, reject, timer: 0 };
      entry.timer = setTimeout(() => {
        const q = waiting.get(op);
        if (q) {
          const idx = q.indexOf(entry);
          if (idx >= 0) q.splice(idx, 1);
        }
        reject(new Error(`timeout: ${op}`));
      }, timeoutMs);
      if (!waiting.has(op)) waiting.set(op, []);
      waiting.get(op).push(entry);
      ws.send(text);
    });
  }

  function rejectPending(msg) {
    for (const q of waiting.values()) {
      for (const w of q) {
        clearTimeout(w.timer);
        w.reject(new Error(msg));
      }
    }
    waiting.clear();
  }

  function paintBinaryFrame(buf) {
    if (buf.byteLength < 16) return;
    const dv = new DataView(buf);
    // Magic 'K','P','F','R'
    if (dv.getUint8(0) !== 0x4b || dv.getUint8(1) !== 0x50 || dv.getUint8(2) !== 0x46 || dv.getUint8(3) !== 0x52) return;
    const w = dv.getUint16(4, true);
    const h = dv.getUint16(6, true);
    const expected = 16 + w * h * 4;
    if (w === 0 || h === 0 || buf.byteLength < expected) return;

    const t0 = performance.now();
    if (canvas && ctx) {
      if (canvas.width !== w || canvas.height !== h) {
        canvas.width = w;
        canvas.height = h;
        imgData = null;
      }
      const pixels = new Uint8ClampedArray(buf, 16, w * h * 4);
      if (!imgData || imgW !== w || imgH !== h) {
        imgData = ctx.createImageData(w, h);
        imgW = w;
        imgH = h;
      }
      imgData.data.set(pixels);
      ctx.putImageData(imgData, 0, 0);
      paintedCount++;
    }
    const ms = Math.max(0.1, performance.now() - t0);
    if (ws && ws.readyState === WebSocket.OPEN) {
      ws.send(`ack ${ms.toFixed(2)}`);
    }
  }

  function onMessage(ev) {
    if (ev.data instanceof ArrayBuffer) {
      paintBinaryFrame(ev.data);
      return;
    }
    if (typeof ev.data !== 'string') return;
    let msg;
    try {
      msg = JSON.parse(ev.data);
    } catch {
      return;
    }
    if (msg.ev === 'reply') {
      const q = waiting.get(msg.cmd);
      const w = q?.shift();
      if (w) {
        clearTimeout(w.timer);
        w.resolve(msg);
      }
    } else if (msg.ev === 'status' && msg.st) {
      const st = msg.st;
      feed.raw = st;
      if (st.mac) feed.mac = st.mac;
      if (st.bus != null) feed.bus = st.bus;
      if (st.port) feed.port = st.port;
      feed.usb = st.usb3 ? 3 : 2;
      const rs = parseStatus(st);
      feed.status = rs;
      feed.pilots = rs.pilots ?? [];
      feed.aspect = pictureAspect(rs, feed.aspect);
      const watching = rs.mode === 'watch' && rs.watch ? { hz: st.watch_hz || rs.watch.mhz * 1e6, kind: rs.watch.kind } : null;
      feed.watched = watching;
      feed.osdVisible = rs.mode === 'watch' && watching?.kind === HDZERO && rs.watch?.locked === true;
      const t = st.test;
      feed.testLine = rs.mode === 'test' && t
        ? `${(t.rate_msps ?? 0).toFixed(0)} MS/s · ${t.banks}/${t.expected} banks · gaps ${t.seq_gaps} · restarts ${t.restarts}`
        : null;
      if (st.rx_state === 'error' && feed.state === 'running') {
        feed.state = 'error';
        feed.error = st.rx_error || 'adapter error';
      }
    } else if (msg.ev === 'osd') {
      feed.osd = msg;
    }
  }

  async function connect() {
    if (destroyed) return;
    disconnect();
    feed.state = 'connecting';
    feed.error = '';

    const proto = location.protocol === 'https:' ? 'wss' : 'ws';
    const url = `${proto}://${location.host}/ws/adapter?bus=${encodeURIComponent(feed.bus)}&port=${encodeURIComponent(feed.port)}`;
    ws = new WebSocket(url);
    ws.binaryType = 'arraybuffer';
    ws.onmessage = onMessage;

    if (!paintedTimer) {
      paintedTimer = setInterval(() => {
        feed.paintedFps = paintedCount;
        paintedCount = 0;
      }, 1000);
    }

    try {
      await new Promise((resolve, reject) => {
        ws.onopen = () => resolve();
        ws.onerror = () => reject(new Error('WebSocket connection failed'));
      });
      if (destroyed) return;
      ws.onclose = () => {
        rejectPending('connection closed');
        if (!destroyed && feed.state !== 'closed') {
          feed.state = 'error';
          feed.error = 'connection to kepyur-host closed';
        }
      };
      feed.state = 'opening';
      const op = await sendCmd('open', 25000);
      if (destroyed) return;
      if (!op.ok) {
        feed.state = 'error';
        feed.error = op.text || 'failed to open adapter';
        return;
      }
      if (op.bus != null) feed.bus = op.bus;
      if (op.port) feed.port = op.port;
      feed.usb = op.text === 'USB 3' ? 3 : 2;
      await sendCmd(`diversity ${feed.diversity === 'best' ? DIV_BEST : feed.diversity === 'combine' ? DIV_COMBINE : DIV_ONE}`);
      await sendCmd(`comb ${feed.comb ? 1 : 0}`);
      feed.state = 'running';

      // Restore last watched channel for this adapter port if saved
      try {
        const saved = localStorage.getItem(storageKey());
        if (saved) {
          const { hz, kind } = JSON.parse(saved);
          if (hz > 5e9) await watch(hz, kind ?? ANALOG);
        }
      } catch {}
    } catch (e) {
      if (!destroyed) {
        feed.state = 'error';
        feed.error = e?.message || String(e);
      }
    }
  }

  function disconnect() {
    rejectPending('disconnected');
    if (ws) {
      ws.onclose = null;
      ws.onmessage = null;
      try {
        if (ws.readyState === WebSocket.OPEN) ws.send('close');
        ws.close();
      } catch {}
      ws = null;
    }
    feed.state = 'closed';
    feed.watched = null;
    feed.osdVisible = false;
  }

  async function watch(hz, kind = ANALOG) {
    if (feed.state !== 'running') return;
    feed.watched = { hz, kind };
    try {
      localStorage.setItem(storageKey(), JSON.stringify({ hz, kind }));
    } catch {}
    await sendCmd(`watch ${Math.round(hz)} ${kind}`);
  }

  async function scan(systems = 3) {
    if (feed.state !== 'running') return;
    await sendCmd(`scan ${systems} 0 0`);
  }

  async function stopScan() {
    if (feed.state !== 'running') return;
    await sendCmd('stop');
  }

  async function setDiversity(d) {
    feed.diversity = d;
    if (feed.state !== 'running') return;
    await sendCmd(`diversity ${d === 'best' ? DIV_BEST : d === 'combine' ? DIV_COMBINE : DIV_ONE}`);
    if (feed.watched) await watch(feed.watched.hz, feed.watched.kind);
  }

  async function setComb(on) {
    feed.comb = !!on;
    if (feed.state !== 'running') return;
    await sendCmd(`comb ${on ? 1 : 0}`);
    if (feed.watched) await watch(feed.watched.hz, feed.watched.kind);
  }

  async function streamTest(rate = 1, secs = 15) {
    if (feed.state !== 'running') return;
    await sendCmd(`test ${rate} ${secs}`);
  }

  function destroy() {
    destroyed = true;
    if (paintedTimer) {
      clearInterval(paintedTimer);
      paintedTimer = null;
    }
    disconnect();
  }

  return feed;
}
