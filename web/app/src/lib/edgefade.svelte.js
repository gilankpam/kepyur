// EdgeFade.kt: how the glow comes and goes: in over 150 ms, held 2 s after its cause is gone, then out over 600 ms. "Picture
// back" is not held (it is 1.5 s already). A warning pulses until it is gone. CSS does the fading (stage/Glow.svelte).
import { Tone } from './tone.js';

export function createFade() {
  let timer = 0;
  const f = $state({ tone: Tone.NONE, on: false, ms: 150, pulse: false, show, stop: () => clearTimeout(timer) });

  function out() {
    Object.assign(f, { on: false, ms: 600 });
    timer = setTimeout(() => (f.tone = Tone.NONE), 600);
  }

  let clearing = false;
  function show(tone, pulse) {
    if (tone !== Tone.NONE) {
      clearTimeout(timer);
      clearing = false;
      Object.assign(f, { tone, pulse, on: true, ms: 150 });
    } else if (f.tone !== Tone.NONE && !clearing) {
      clearing = true;
      if (f.tone === Tone.ACCENT) out(); else timer = setTimeout(out, 2000);
    }
  }
  return f;
}
