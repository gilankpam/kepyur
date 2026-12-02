// The service worker's rules (public/swcache.js, imported by public/sw.js as it is served)
import { test, expect } from 'vitest';
import { cacheName, shouldCache, isOurs } from '../../public/swcache.js';

test('cache_name_follows_build', () => {
  expect(cacheName('abc123')).toBe('kepyur-abc123');
  expect(cacheName('abc123')).not.toBe(cacheName('def456'));
});

test('only_same_origin_get_cached', () => {
  const origin = 'https://example.github.io';
  expect(shouldCache({ url: 'https://example.github.io/kepyur/assets/index.js', method: 'GET' }, origin)).toBe(true);
  expect(shouldCache({ url: 'https://zadig.akeo.ie/', method: 'GET' }, origin)).toBe(false);
  expect(shouldCache({ url: 'https://example.github.io/kepyur/x', method: 'POST' }, origin)).toBe(false);
});

test('old_caches_are_ours_to_delete_others_are_not', () => {
  expect(isOurs('kepyur-old1')).toBe(true);
  expect(isOurs('some-other-app')).toBe(false);
});
