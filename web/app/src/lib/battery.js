// The computer's battery for the HUD, where the browser tells it (Chrome and Edge do).

/** The %, or null: not shown. A full one on its charger is not: a PC without a battery says exactly that. */
export const batteryShown = ({ level, charging }) => (charging && level >= 1 ? null : Math.round(level * 100));

/** cb: batteryShown's, now and at each change. Returns what stops it. */
export function watchBattery(cb, nav = navigator) {
  let battery = null, stopped = false;
  const tell = () => cb(batteryShown(battery));
  const EVENTS = ['levelchange', 'chargingchange'];
  nav.getBattery?.().then((b) => {
    if (stopped) return;
    battery = b;
    for (const e of EVENTS) b.addEventListener(e, tell);
    tell();
  }).catch(() => {});
  return () => {
    stopped = true;
    for (const e of EVENTS) battery?.removeEventListener(e, tell);
  };
}
