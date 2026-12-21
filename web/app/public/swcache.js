// The service worker's rules (sw.js imports this as served; src/lib/swcache.test.js checks it)
// Caches are per origin, shared by the main site and every PR preview (preview/pr-N/): each worker names its
// caches by its scope and only ever deletes its own.
const prefix = (scope) => `kepyur:${new URL(scope).pathname}:`;
export const cacheName = (build, scope) => prefix(scope) + build;
/** This scope's caches; the main site also owns the names from before scopes (kepyur-<build>). */
export const isOurs = (name, scope) =>
  name.startsWith(prefix(scope)) || (!new URL(scope).pathname.includes('/preview/') && name.startsWith('kepyur-'));
/** Same-origin GETs only: the site's own files. */
export const shouldCache = (req, origin) => req.method === 'GET' && new URL(req.url).origin === origin;
/** Old builds' caches to drop now: none while another window may still run an old build (it loads its fonts
 *  lazily, under names only its own cache has); they go at a later activation with one window or none. */
export const cachesToDelete = (keys, current, windows, scope) =>
  windows > 1 ? [] : keys.filter((k) => isOurs(k, scope) && k !== current);
/** A PR preview's file, under the main site's scope: the preview's own worker handles it, not this one. */
export const inPreview = (url, scope) => new URL(url).pathname.startsWith(new URL('preview/', scope).pathname);
