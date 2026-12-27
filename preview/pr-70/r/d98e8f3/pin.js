// The worker's {t:'only', index} pin (worker.js): the index-th of the page's adapters, held as its USBDevice, so it
// stays that adapter while others are unplugged or re-enumerated (libusb lists the devices again on every open).

// The page's adapters (app.svelte.js ADAPTERS; src/lib/pin.test.js keeps the two equal): the index counts these on
// both sides.
export const OURS = [[0x2357, 0x0115], [0x2357, 0x012d], [0x2357, 0x0138], [0x0411, 0x03d0], [0x0bda, 0xb812]];

/** The pinned device: null (index null: all shown), or the index-th of ours in `all` (undefined: no such one). */
export const pinOf = (all, index) =>
  index === null ? null : all.filter((d) => OURS.some(([v, p]) => d.vendorId === v && d.productId === p))[index];

/** What libusb is shown: all while nothing is pinned, else the pinned device while the browser still lists it. */
export const shown = (all, pinned) => (pinned === null ? all : all.filter((d) => d === pinned));
