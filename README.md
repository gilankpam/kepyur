# Kepyur

**Watch analog FPV video on your phone or Meta Quest with a USB Wi-Fi adapter.**

<img src="docs/settings.jpg" width="49%" alt="Settings: video options, each marked if it costs more CPU">

Plug a TP-Link Archer T4U v3 into your phone or headset, hit Scan, and Kepyur finds every analog
video signal in the air and shows you the one you pick. Spectate a race, follow a friend's flight, or keep an
eye on your own quad, with no goggles and no receiver module.

## What it does

- **Analog video.** The scan looks across the 5.8 GHz band, or the low band, and shows a picture of each
  channel it finds; NTSC and PAL, in colour.
- **Meta Quest 3 / 3S.** An immersive mode with the picture in front of you like goggles, or fixed in place in your room,
  over black or your room (passthrough, as strong or faint as you like). Move it, resize it and bring it nearer by hand,
  and walk around with it while your room shows.
- **Two antennas.** The adapter's two antennas are combined for a cleaner picture that holds through fades
  (Settings → Video → Diversity → Combine). Best is there if you want less CPU: it receives on the better
  antenna alone.
- **Built for spectating.** Your last-used channels on the start screen, a manual tune grid, signal and
  latency at a glance, a warning glow at the edges when the signal fades, and the last frame kept on screen after a
  signal loss, so you can see where the drone went down.
- **Your picture.** Brightness, contrast, saturation and 4:3 or 16:9, set over the live video (phone and Quest).
- **Low latency.** Measured and shown on screen.
- **Record your flights** (phone and Quest). REC at the top of the live picture starts and ends it, on the Quest the red dot in the strip by the
  picture; Recordings, in the menu, plays, shares and deletes them. They are plain MP4 files in DCIM/Kepyur, 5, 8 or 16 Mbit/s (Settings → DVR). No sound. New.
- **Repaired recordings** (phone and Quest). Tap Enhance on a recording for a second video with less noise and fewer torn spots, frame for
  frame like the first; Compare plays both side by side. On the phone it can happen by itself while you are not watching (Settings → DVR → Auto
  enhance). New, and not tried on a flight yet.
- **Stabilize.** For a camera fixed to a wing or a ground vehicle: bumps and wobble are taken out of the picture
  on the receiving side, turns are followed (Settings → Video → Stabilize, off by default). The picture is zoomed
  in 15 %, so an OSD at its very edge is cut off; Low latency is off while it is on.
- **Weak signal boost.** Keeps a picture, in colour, on a signal weak enough to go to black and white specks: the
  signal is followed under the noise, lines torn by interference are held from the picture before, and colour noise
  is smoothed (Settings → Video → Weak signal boost, off by default). At the very edge of range,
  and at 10 MS/s, the picture goes soft and without colour instead of to snow. The three at 20 and 40 MS/s are from
  fpvDROID. Flown once so far, on a Quest.
- **In the browser too.** The [web version](https://gilankpam.github.io/kepyur/) runs the same receiver in
  Chrome or Edge on a computer, with the phone app's screens: a laptop ground station
  with nothing to install. It also works offline and can be installed as an app.

## What you need

- A supported **USB Wi-Fi adapter** (see below).
- An **Android phone** (Android 10 or newer, 64-bit) with a USB-C OTG adapter, or a **Meta Quest 3 / 3S**.

## Supported Wi-Fi adapters

| Adapter | USB ID | Status |
|---|---|---|
| TP-Link Archer T4U v3 | `2357:0115` | Tested |
| TP-Link Archer T3U | `2357:012d` | Tested |
| TP-Link Archer T3U Plus | `2357:0138` | Tested |
| BUFFALO WI-U3-866DHP | `0411:03d0` | Streaming tested by a user on macOS, video untested |
| Other RTL8812BU adapters with Realtek's own ID | `0bda:b812` | Should work, untested |

Have another USB 3 adapter that [devourer](https://github.com/OpenIPC/devourer) supports? It can be supported
too: [open an issue](https://github.com/gilankpam/kepyur/issues) with the adapter's name and USB ID.

## Get it

Download the latest APK from the [Releases page](https://github.com/gilankpam/kepyur/releases):

- `kepyur-vX.Y.Z-android.apk` for Android phones
- `kepyur-vX.Y.Z-quest.apk` for the Meta Quest 3 / 3S (sideload it with developer mode on)

Newer releases install over older ones. See what changed in the [changelog](CHANGELOG.md).

On the Quest, open the channel list and settings by pinching with your left hand, palm toward you, or by
pressing the left controller's ≡ button. To move the picture, raise a hand and point at it: a strip shows by
the picture. Pinch its handle and drag to move it; stretch your arm out or pull it in for the distance. To resize it, pinch a corner of the
picture and drag. The strip's buttons record, set how strongly your room shows, keep the picture in place or have it
follow your head, and bring it back in front. Pinch the HUD itself to drag it to another side of the
picture. Pinch the video, or the strip's sliders button, to set brightness, contrast, saturation and 4:3 or
16:9 over the picture; pinch again to close them. All of this needs hand tracking. While your room shows, at
any strength, you can walk anywhere: the headset's boundary stays away. With the room off it is there as
usual.

## Web version

**https://gilankpam.github.io/kepyur/**: plug the adapter into your computer, click Connect, and use your
monitor as the video receiver. Works in Chrome and Edge (Firefox and Safari have no WebUSB). It is the phone
app in a browser window: both antennas, the channel panel, manual tune,
Settings and the readout.

- **At the field without internet:** open the page once at home. After that it loads offline, and Chrome or
  Edge can install it as an app (the install icon in the address bar).
- **Keys:** `C` the channel list, `S` stats, `F` full screen, `Esc` closes. Move the mouse over the picture for
  Tune, Stats and Settings.
- **Windows:** swap the adapter's driver for WinUSB once with [Zadig](https://zadig.akeo.ie/) (Options → List All
  Devices → the adapter, e.g. "802.11ac NIC" with USB ID 2357 0115 → WinUSB → Replace Driver). The page walks
  you through it under "First time on Windows?". Untested so far: reports welcome (see
  [Reporting a problem](#reporting-a-problem)).
- **Linux:** keep the `rtw88_8822bu` driver off the adapter and give your user access to it (a udev rule).
- **macOS:** nothing to set up.

## Known issues

- **Quest:** the picture freezes for about 2.5 s once every one to four minutes while the app restarts the
  adapter. How often depends on the USB-C adapter between the headset and the Wi-Fi adapter, so try another
  one or a shorter path.

## Reporting a problem

1. In Kepyur, open **Settings → About → Report a problem** and tap **Copy log**. On the Quest, open Settings
   from the menu (pinch with your left hand, palm toward you, or the left controller's ≡ button). If an error
   card is showing, its **Copy details** button does the same.
2. [Open an issue](https://github.com/gilankpam/kepyur/issues/new/choose) and paste it in.
3. Say what you did, what you expected, which phone, headset or computer you used, and which adapter.

The log is plain text: your device model, the adapter, frequencies, signal levels and errors from the last few
minutes. You can paste it anywhere else too.

## Building and technical notes

How it works, how to build it, and the measurements behind it are in [docs/DEVELOPMENT.md](docs/DEVELOPMENT.md).

The analog decoder's weak-signal work and comb filter, the analog gain, the repair of the adapter's blind spot,
and the choice of antenna on a weak signal are [fpvDROID](https://github.com/Auburn/fpvDROID)'s, a fork of kepyur; its picture processing came from [Play RX](https://github.com/scerstt/PlayRX).

Kepyur stands on [wifi-sdr](https://github.com/snokvist/wifi-sdr) and [devourer](https://github.com/OpenIPC/devourer),
which turn the adapter's Wi-Fi chip into a software-defined radio.

## License

GPL-2.0 (wifi-sdr is GPL-2.0-only): see [LICENSE](LICENSE). The fonts included from other projects are listed
with their licenses in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

Kepyur is an independent project, not affiliated with or endorsed by TP-Link or Meta.
