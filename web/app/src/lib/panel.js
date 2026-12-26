// ChannelPanel.kt's rules: whether a row's picture is an old one, its label
import { channelLabel, nearestChannel } from './channels.js';

export const LIVE_S = 15; // heard this lately: live

export const SNAP_W = 240, SNAP_H = 180; // dsp/snapshot.h

/** The channel was not heard lately (the scan stopped): its picture is an old one, and dimmed. */
export const isStale = (p) => p.ageS > LIVE_S;

/** What the list says while it is empty. Low band is remembered, so it may be on from another day. */
export const emptyText = (scanning, lowBand) => lowBand ? 'Only the low band is scanned. Turn off Low band for the usual channels.'
  : scanning ? 'Looking across the 5.8 GHz band…' : 'Nothing found';

// a pilot's own name, else the channel table's
export const pilotLabel = (p, channels) => channelLabel(p.name.trim() ? p.name : nearestChannel(channels, p.mhz)?.name ?? '', p.mhz);
