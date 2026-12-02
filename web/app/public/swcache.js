// The service worker's rules (sw.js imports this as served; src/lib/swcache.test.js checks it)
export const cacheName = (build) => `kepyur-${build}`;
export const isOurs = (name) => name.startsWith('kepyur-');
/** Same-origin GETs only: the site's own files. */
export const shouldCache = (req, origin) => req.method === 'GET' && new URL(req.url).origin === origin;
