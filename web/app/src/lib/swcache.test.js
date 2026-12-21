// The service worker's rules (public/swcache.js, imported by public/sw.js as it is served)
import { test, expect } from 'vitest';
import { cacheName, shouldCache, isOurs, cachesToDelete, inPreview } from '../../public/swcache.js';

// the main site's worker scope and a PR preview's, on the same origin
const MAIN = 'https://example.github.io/kepyur/';
const PR = 'https://example.github.io/kepyur/preview/pr-42/';

test('cache_name_follows_build_and_scope', () => {
  expect(cacheName('abc123', MAIN)).not.toBe(cacheName('def456', MAIN));
  expect(cacheName('abc123', MAIN)).not.toBe(cacheName('abc123', PR));
});

test('only_same_origin_get_cached', () => {
  const origin = 'https://example.github.io';
  expect(shouldCache({ url: 'https://example.github.io/kepyur/assets/index.js', method: 'GET' }, origin)).toBe(true);
  expect(shouldCache({ url: 'https://zadig.akeo.ie/', method: 'GET' }, origin)).toBe(false);
  expect(shouldCache({ url: 'https://example.github.io/kepyur/x', method: 'POST' }, origin)).toBe(false);
});

test('legacy_caches_dropped_by_main_only', () => {
  expect(isOurs('kepyur-old1', MAIN)).toBe(true);
  expect(isOurs('kepyur-old1', PR)).toBe(false);
  expect(isOurs('some-other-app', MAIN)).toBe(false);
});

test('preview_never_deletes_main_caches', () => {
  const keys = [cacheName('a', MAIN), cacheName('b', PR), cacheName('c', PR)];
  expect(cachesToDelete(keys, cacheName('c', PR), 1, PR)).toEqual([cacheName('b', PR)]);
  expect(cachesToDelete(keys, cacheName('d', MAIN), 1, MAIN)).toEqual([cacheName('a', MAIN)]);
});

test('old_caches_kept_while_another_window_runs_them', () => {
  const [a, b] = [cacheName('a', MAIN), cacheName('b', MAIN)];
  const keys = [a, b, 'other'];
  // the new build's own page and an old tab: the old tab still loads its fonts from a
  expect(cachesToDelete(keys, b, 2, MAIN)).toEqual([]);
  // only the new page (or none): the old copies go
  expect(cachesToDelete(keys, b, 1, MAIN)).toEqual([a]);
  expect(cachesToDelete(keys, b, 0, MAIN)).toEqual([a]);
});

test('main_worker_leaves_previews_alone', () => {
  expect(inPreview('https://example.github.io/kepyur/preview/pr-42/assets/x.js', MAIN)).toBe(true);
  expect(inPreview('https://example.github.io/kepyur/assets/x.js', MAIN)).toBe(false);
  expect(inPreview('https://example.github.io/kepyur/preview/pr-42/assets/x.js', PR)).toBe(false);
});
