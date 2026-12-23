// ChannelPanel.kt's rules: each row's state, its label
import { Tone } from './tone.js';
import { channelLabel, nearestChannel } from './channels.js';

export const LIVE_S = 15; // heard this lately: live

export const rowState = (p) => p.ageS <= LIVE_S ? ['Live', Tone.MUTED] : [`seen ${p.ageS}s ago`, Tone.CAUTION];

// a pilot's own name, else the channel table's
export const pilotLabel = (p, channels) => channelLabel(p.name.trim() ? p.name : nearestChannel(channels, p.mhz)?.name ?? '', p.mhz);
