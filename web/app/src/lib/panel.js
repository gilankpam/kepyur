// ChannelPanel.kt's rules: whether a row's picture is an old one, its label
import { channelLabel, nearestChannel } from './channels.js';

export const LIVE_S = 15; // heard this lately: live

export const SNAP_W = 240, SNAP_H = 180; // dsp/snapshot.h

/** The channel was not heard lately (the scan stopped): its picture is an old one, and dimmed. */
export const isStale = (p) => p.ageS > LIVE_S;

// The row's key: the measured carrier moves by some 10 kHz from pass to pass, and a new key is a new row with an empty
// picture. Listed channels are 4 MHz apart or more (rules.cpp merge_pilots).
// shortcut: a carrier right at a half MHz can still change its key, give pilots an ID in the radio if that is seen
export const rowKey = (p) => Math.round(p.mhz);

// a pilot's own name, else the channel table's
export const pilotLabel = (p, channels) => channelLabel(p.name.trim() ? p.name : nearestChannel(channels, p.mhz)?.name ?? '', p.mhz);
