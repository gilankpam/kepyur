// Channels.kt: the radio's channel table, labels, Recent, the tune grid
/** @typedef {{name: string, mhz: number}} Channel  @typedef {{hz: number}} Tuned */

export const parseChannels = (json) => JSON.parse(json).map((c) => ({ name: String(c.name ?? ''), mhz: Number(c.mhz) || 0 }));

export function nearestChannel(list, mhz) {
  let best = null;
  for (const c of list) if (!best || Math.abs(c.mhz - mhz) < Math.abs(best.mhz - mhz)) best = c;
  return best && Math.abs(best.mhz - mhz) <= 4 ? best : null;
}

export const channelLabel = (name, mhz) => (name.trim() ? `${name} · ` : '') + `${Math.round(mhz)} MHz`;

/** The label of a frequency: its channel in the table, if any */
export const labelAt = (channels, hz) => channelLabel(nearestChannel(channels, hz / 1e6)?.name ?? '', hz / 1e6);

export const pushRecent = (list, t) =>
  [t, ...list.filter((x) => Math.abs(x.hz - t.hz) > 1e6)].slice(0, 3);

export const encodeRecent = (list) => list.map((t) => `${Math.round(t.hz)}`).join(',');

// (an older version wrote "hz:kind", kind its video system: the frequency is what is kept, each once)
export function decodeRecent(s) {
  const out = [];
  for (const part of s.split(',')) {
    const [a, b = '0'] = part.split(':');
    const hz = Number(a);
    if (a && Number.isFinite(hz) && Number.isInteger(Number(b)) && b !== '' && !out.some((t) => t.hz === hz)) out.push({ hz });
  }
  return out;
}

// Rows of the channel table in the order pilots read them; other bands (L) have no row.
export const bandGrid = (channels) =>
  [...'RFEBA'].map((b) => [b, channels.filter((c) => c.name[0] === b)
    .sort((x, y) => (parseInt(x.name.slice(1)) || 0) - (parseInt(y.name.slice(1)) || 0))])
    .filter(([, cs]) => cs.length);
