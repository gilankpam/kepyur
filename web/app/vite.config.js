// kepyur web: the page (Svelte). scripts/build-web.sh builds it into build/web/site, then adds the radio
// (kepyur.js + kepyur.wasm, emscripten's, loaded by public/worker.js by URL, so never bundled) and build.js.
import { defineConfig } from 'vite';
import { svelte } from '@sveltejs/vite-plugin-svelte';
import { execSync } from 'node:child_process';

const build = (() => {
  try {
    return execSync('git rev-parse --short HEAD').toString().trim();
  } catch {
    return 'dev';
  }
})();

export default defineConfig({
  plugins: [svelte()],
  base: './', // GitHub Pages serves the site under /kepyur/
  define: { __BUILD__: JSON.stringify(build) },
  build: { outDir: '../../build/web/site', emptyOutDir: true, target: 'es2022' },
  test: { environment: 'node', include: ['src/**/*.test.js'] },
});
