# Kepyur: developer notes

Android FPV receiver for spectating: analog video. A TP-Link Archer T4U v3 (RTL8812BU) plugged into the
phone streams 40 MS/s raw IQ through [wifi-sdr](https://github.com/snokvist/wifi-sdr) (fork:
`gilankpam/wifi-sdr`, branch `kepyur-android`) and [devourer](https://github.com/OpenIPC/devourer); kepyur
scans the 5.8 GHz bands for analog video, lists the pilots it finds, and decodes the picked one in colour (NTSC and
PAL; grey when the colour burst is too weak).

Releases: CI (`.github/workflows/release.yml`) builds and signs both APKs when a `v*` tag is pushed; the tag must
equal `v` + `versionName` (`android/app/build.gradle.kts`) and `CHANGELOG.md` must have a `## vX.Y.Z` section.
Bump `versionCode` with every release.

The latest phone and Quest APKs from `main` are the rolling **main** pre-release (tag `main-latest`), rebuilt by CI
(`.github/workflows/android.yml`) on every push to `main`. They are debug builds signed with CI's key: when
switching between it, a release, or a locally built kepyur, uninstall first (`adb uninstall com.kepyur.app`).

The web version is the app's own decoder compiled to WebAssembly, talking to the adapter over WebUSB, at 20 MS/s
(what WebUSB can carry); CI (`.github/workflows/pages.yml`) rebuilds it on every push to `main`.

## Layout

- `third_party/fpvDROID` — the analog decoder (a submodule, as it is); `native/layered/` — our patches on it and what is ours
  around it: `kp::AnalogDecoder`, which the watch, the scan and `kp_replay` use (see "The analog decoder").
- `native/dsp/` — spectrum + pilot finding, the antennas combined, what the decoder's surroundings are made of; and our
  decoder before (`demod.cpp`, `video.cpp`), which only `kp_replay --old` still runs. No hardware.
- `native/radio/` — the adapter (wifi-sdr `Receiver`) + a DSP thread: scan, watch, stream test. `radio.cpp` the
  adapter, scan and status, `watch_analog.cpp` the watch's pipeline, `rules.cpp` the list and what is watched after
  a scan.
- `native/dvr/` — recording what is watched: the encoder, the MP4, the decoder's notes; and the repair after the flight (see "DVR").
- `native/jni/` — the app's native side; frames go straight to the video Surface.
- `native/tools/` — desktop: `kp_replay` (recordings), `kp_live` (adapter on this PC), `kp_sim`
  (kp_live against a recording played back as a tunable adapter).
- `native/tests/` — `ctest -L kp` in `build/desktop`.
- `android/` — the app (Kotlin, plain Views). `web/` — the web version (`kepyur_web.cpp` + `site/`).
  `scripts/` — build and phone helpers.

## Build

Everything comes from `shell.nix`:

```sh
git clone https://github.com/gilankpam/kepyur && cd kepyur
git submodule update --init third_party/libusb third_party/wifi-sdr third_party/fpvDROID
git -C third_party/wifi-sdr submodule update --init external/devourer
nix-shell
scripts/build-desktop.sh      # build/desktop/kp_replay, kp_live, kp_sim
scripts/build-android.sh      # android/app/build/outputs/apk/phone/debug/app-phone-debug.apk
scripts/build-android.sh quest  # the Quest build: .../apk/quest/debug/app-quest-debug.apk
scripts/build-web.sh          # build/web/site; serve it with: node web/serve.mjs (http://localhost:8080)
```

## On the phone

The adapter takes the USB-C port, so adb runs over Wi-Fi (Developer options → Wireless debugging):

```sh
scripts/phone.sh pair 192.168.1.23:37000 123456   # once ("Pair device with pairing code")
scripts/phone.sh connect 192.168.1.23:41000       # the port on the Wireless debugging screen
scripts/phone.sh install
scripts/phone.sh usbtest    # 60 s at 40 MS/s + 60 s at 20 MS/s, then scan/watch; logs -> logs/
scripts/phone.sh run        # normal start
scripts/phone.sh scan       # while it runs: scan
scripts/phone.sh tune 5769  # watch a frequency, found or not
scripts/phone.sh logs NAME  # pull kepyur.log + logcat
scripts/phone.sh dvr rec/home-20.cs16   # that recording through the DVR, without an adapter or the app -> logs/dvr-home-20
scripts/phone.sh enhance DIR            # DIR's video.mp4 and notes, repaired by the phone -> DIR/enhanced.mp4
scripts/phone.sh record2    # while watching: record 5 s of both antennas into rec/ (see Two antennas)
```

### The HUD and the glow

Stats: Settings › About › Developer tools (not saved).

`Hud`, `Glow`, `HudLayout` and the sliders' rows (`SliderRows`) are the phone's and the Quest's. They are laid out on one
sheet of 1440 x 1080 units with the picture in its middle; `Fit` says how the sheet lies on a view. The Quest shows all
of it. On the phone (`phoneFit`) the sheet's picture is the video's size, so a screen shows only the part round it: a
piece that would leave the screen is pushed back in, over the video if need be. The glow (`GLOW_PHONE`,
`GLOW_QUEST`) comes in from the screen's edges on the phone and goes out from the picture on the Quest. The phone's fingers are `HudDrag` (a drag to another side; `sideAt` is
`side_at` of `strip_hands.cpp`) and `PictureSliders`; both count the first finger alone. Changing the ratio changes the
video's surface size, so the front buffer is set up again. Not yet tried on a phone.

## On the Quest 3 / 3S

The `quest` build is an immersive app: the picture goes with the head like goggles or hangs in the room, the readout,
the Stats and a warning glow around it, black behind them or your room (passthrough).
The channel list, manual tune and settings open in a Horizon window over the scene: pinch with the
left hand, palm toward you, or press the left controller's ≡. Picking a channel closes it.

```sh
export KEPYUR_FLAVOR=quest ANDROID_SERIAL=QUEST_IP:5555   # phone.sh drives the Quest build
scripts/phone.sh install
scripts/phone.sh run        # and scan / tune / logs as on the phone
```

The strip by the picture, shown while a raised hand points at the picture, moves it (a pinch on the handle, then the
palm's way seen from the head: along the line a stretched arm goes, 18° down and 10° outward (less down once the head looks more than 20° up), it changes the distance, across that it turns the picture, `Drag`), records (see "DVR"), pins it in the room or lets it follow the
head, recentres it and sets the room's opacity (10-100 %, or off, as it is at first). `placement.hpp` has where the
picture hangs, `strip_hands.cpp` what the hands do; both know nothing of OpenXR and are tested on the PC (`ctest -R
quest`). The picture is 34° wide at 5 m and size 1 (`view_size.hpp`). The mode and the
place and size are saved (`screen_spots`); for the room the angles are from where the head faced, and at the
start the picture is hung there from where the head is. When the headset moves the room's origin (it does by itself after
the boundary, with the room off) it says where to, and the picture stays where it is (`Hang::room_moved`); holding the
Meta button is the same event, so that no longer brings it in front: the strip's button does. "Raised" is `kBelowEyes` and `kReach` in `strip_hands.cpp`:
hands on a radio's sticks must stay under it. The hand and its line are a GL layer of our own (`hand_view.cpp`),
drawn and submitted only while a hand is raised. Hands come only with hand tracking and with the menu window closed.
A pinch on the HUD drags it to another side (`side_at`): while it is held it goes with the hand (`Hud.carry`, the
overlay redrawn each frame until the drop), and the Stats, the pill and the strip are placed as for that side; the drop saves `readout_pos`.

A pinch on the video, or on the strip's sliders button, opens sliders over it for the picture's brightness, contrast and
saturation (`Native.setLook`, `PictureOpts`), and its ratio; the same pinch or one anywhere else closes them (`sliders_` in
`strip_hands.cpp`). There are none while the status card is up. A slider held goes with the palm, 20° of its way for 0
to 100, in steps of 5. The ratio is the picture quad's size alone (`quads`; 16:9 is as high as 4:3, so 44° wide): an
analog signal does not say its shape, and the decoder's frame is the same for both.

A pinch on a corner of the picture resizes it (`Resize` in `placement.hpp`): the corner goes with the palm as the eye sees
it, the middle stays. The size is a factor on the picture and the overlay's sheet, so the HUD, the strip and the sliders
have it too. By size or by distance the 4:3 picture looks 15-60° wide; the size is 0.3 to 2, the distance at most 10 m. A corner
counts 30 units about it, up to 60 when the picture looks small (`corner_reach`); the strip's buttons do not grow like that.
Tried on a Quest 3S, 2026-12-25.

The line a hand points with is the runtime's (`XR_FB_hand_tracking_aim`), turned 10° down (`kLineDown`).

While the room shows, Horizon is asked to hide its boundary (`XR_META_boundary_visibility`), or it minimizes the app where the
user walks out of it. It names the extension only to an app with the permission `com.oculus.permission.BOUNDARY_VISIBILITY`,
and refuses (1000528000) until a frame with passthrough in it has been shown; every session begins with the boundary
shown. `BoundaryAsk` says when to ask (again). Tried on a Quest 3S, 2026-12-25: accepted at 15 to 100 % opacity and not taken
back; the log's `boundary:` lines say what Horizon does. The headset's action button also hides the app: that is not the boundary.

Passthrough costs CPU: with it on the decoder dropped 60 to 150 blocks in most 5 s, with it off none in 35 s (Quest
3S, PAL, two antennas, separate sessions, 2026-12-24). A later session that day, at 40 MS/s with it off, dropped 260 to
720 in most 5 s, and none once at 20 MS/s: the cause is not found, the strip's own code not ruled out. Horizon holds the CPU at 1.65 GHz (level 3) while it is on,
the speed of a flat app; with it off, levels 4-5 (1.92-2.05 GHz) are allowed (`trade_cpu_for_gpu_amount` -1). The
headset's refresh follows the video (60 fps: 120 Hz). The picture and the overlay are Android-surface layers the
compositor reads itself (`native/quest/`). The overlay is a sheet of 1440 x 1080 units, 879 of them from the eye
(`view_size.hpp`), drawn at 1920 x 1440 px; `HudLayout.kt` places the HUD on it and `QuestStrip.kt` the strip, in the same
units. The HUD's cost against the old one is not yet measured on a headset.

The app runs on cpu3-5 alone (the `immersive` cpuset). Unasked, Horizon picks the CPU level by
utilization (`crcs` in logcat: "Clock levels changed"), with dips to 1.65 GHz several times a minute and
to 1.38 GHz during each adapter reopen; so the app asks for `XR_EXT_performance_settings` CPU
sustained-high when the session begins. (`debug.oculus.cpuLevel`, if set over adb, pins the CPU until a
reboot and hides this.)

## Known issues

**On a Quest the picture freezes for about 2.5 s, once every one to four minutes.** The adapter stops
sending samples in the middle of the stream (the "jam"). The app notices after 0.2 s, tries a restart,
then reopens the adapter (1.6-1.9 s) and carries on; the last frame stays up meanwhile. Seen on a
Quest 3S, with both adapters tried (`2357:0138`, `2357:0115`); not on
the desktop (15 minutes without one). How often depends on the USB-C adapter between the headset and
the Wi-Fi adapter: 0.9 a minute with one, 0.26 with another (2026-11-30), so try another one, or a
shorter path. The cause is not confirmed.

## Desktop bench

```sh
build/desktop/kp_replay rec/demo.cs16            # lock numbers
build/desktop/kp_replay rec/r4.cs16 --cnr 8      # with noise added (CNR in an 18 MHz channel)
build/desktop/kp_replay rec/r4.cs16 --stabilize  # the stabilizer's time and corrections (Stabilize, below)
build/desktop/kp_replay rec/r4.cs16 --frames | ffplay -f rawvideo -pixel_format rgb0 -video_size 720x484 -i -
KP_SIM_FILE=rec/r4.cs16 build/desktop/kp_sim --scan   # scan -> watch without hardware
build/desktop/kp_live --scan --frames | ffplay -f rawvideo -pixel_format rgb0 -video_size 720x484 -framerate 60 -fflags nobuffer -i -
```

Measured on bench recordings (R4 NTSC VTX on the bench): 96.5 % of lines locked, no lock losses
over 10 s.

## Weak signal

**This section, and what "Two antennas", "Speed" and "Dots and brightness bands" say of the decoder, is of the one before**
(`kp_replay --old`; its flags below are gone but for `--boost`). What the apps have is in "The analog decoder"; the ideas
are the same in both but for the ridge demodulator, which is no more.

Since 2026-12-04 the analog decoder is [fpvDROID](https://github.com/Auburn/fpvDROID)'s (GPL-2.0, a fork of
kepyur; its picture processing came from [Play RX](https://github.com/scerstt/PlayRX)), taken at its `707d023`.
What it does to keep a picture, each a `DecoderOpts` flag that `kp_replay` turns off to see the others by
themselves:

- `--no-hold`: the line grid held by the fold of many lines when single hsyncs are no longer found
  (`line_hold.h`, `fold.h`; the status line says `held` and counts `holds`), such a signal acquired by that
  fold (`acquire.h`) and its fields found by their half lines (`vert_sync.h`).
- `--no-flywheel`: a field begun where the fields before say when its vertical sync is not found
  (`field_rhythm.h`, `fields coasted`).
- `--no-coast`: through a dropout the lines and fields run on for as long as the lock had lasted, 5 s at most,
  instead of the lock being given up after half a second. The screen shows snow for that long.
- `--no-filter`: a low-pass 7 to 13 MHz wide ahead of the discriminator while the sync is noisy
  (`channel_filter.h`; the status line has `sync snr` and `filter N MHz at` its middle `(levels N spectrum N`: the
  width each rule asks for), and the log a line each time it comes in or changes width), and what it takes of the
  colour given back (`filter_colour.h`).
- `--no-levels`: the sync levels follow a transmitter whose signal jumps or slides with the picture's
  brightness (`sync_levels.h`).

The picture is 720 x 484 (NTSC) / 720 x 576, BT.601's line with a sliver either side (`video_std.h`). The comb
filter (`PictureOpts::comb`, always on: no setting) is the whole-line separator (`line_separator.h`), NTSC and
PAL. `PictureOpts::smooth_lines` came with it and has no setting. A held signal counts as locked for the app
(`watch.locked`, and `video.holding` beside it).

**Lost blocks** (2026-12-24). A block of the stream that never reaches the decoder (the browser or the chip was late, a
stale bank, a queue that was full) moves every hsync after it: a 40 MS/s bank by -12.8 us on PAL. A few in a row and
most lines have no hsync, the hold takes a strong signal for a weak one, and the picture is dark for up to seconds. So
the radio carries how much is missing with the next block (`MBlock::lost`, `DBlock::lost`) and `FrontEnd::lost` moves
the line grid and the count of lines on by as much, up to 0.1 s; over that the grid re-phases as before. A watch no longer
fills gaps with zeros: 4 ms of them are lines without an hsync too, and one such gap was enough. A recording made on a
watch has no zeros for them either. To try it: `kp_replay --burst 25 1 1 cut|zero|told`, `KP_SIM_LOSE=25/1 kp_sim`.
Live, Chrome on a PAL camera at 40 MS/s, a minute each: 19 and 20 dark spells before (783 and 984 banks lost), none in
three runs after (819 to 1248 lost). Quest 3S, the same camera at 40 MS/s, 3 minutes: 250 blocks dropped by the decode
queue, no re-phase (that day before: 853 dropped and 96 re-phases, 3864 and 502).
With Weak signal boost on the stream comes out of `demod` 4800 samples late (the ridge 3488, the clicks' repair 1312), and
so does a hole ahead of it; one the decode queue makes does not. Told at once, the first kind tore the lines still on
their way. So (2026-12-26) `FrontEnd::missing` takes a hole ahead of `demod`, `FrontEnd::hole` says where it comes out, and
`decode` splits the block there; `FrontEnd::lost` is for the decode queue's alone. 25 analog recordings, 10 to 40 MS/s,
up to three start points of 2.5 s, 5 holes of 8192 samples a second, rows that are not those of the same run without
holes: 19014 → 11348 (most of what is left on `home-10` and `far-5770`, where 28 and 61 % of the lines lock), clean ones about 60
a run → 0; boost off, and without holes: the same pictures as before. ctest `a_hole_tears_no_line_with_the_boost`. Not run live.

**Brightness, contrast, saturation** (`PictureOpts`, -100 to 100 each, 0: the picture as sent): `Y' = Y (1 + c/100) +
b/200` and `U', V' = U, V (1 + c/100) (1 + s/100)`, in black-to-white units, where a line becomes pixels and ahead of the
cut to white, so less contrast shows what was brighter than white. `FrontEnd::set_picture` changes them within a line,
with the lock as it was. `kp_replay --brightness N --contrast N --saturation N`; in the apps, the Quest's sliders alone set them.

**The chip's blind spot, and Settings' Analog at 40 MS/s.** The chip takes out what lies at its own centre (its
DC, `dc_restore.h`), and it tunes on a 5 MHz grid: with the centre nearest the channel that hole is in the video's
swing, on one brightness. On a strong signal the repair puts it back; on a weak one the repair is off, and that
brightness is sparkles (recorded 2026-12-16, an R4 VTX about 2 dB over the noise, `rec/spot-5770` against
`rec/spot-5765`, the same spot with the chip one grid step lower and the same 7 MHz filter: 93.4 → 96.4 % of lines,
26 → 1 fields coasted, the noise on the worst brightness 3 dB down). At 40 MS/s a watch tunes the chip beside the
channel (`rules.h analog_centre`: 4.5 to 7.5 MHz, fpvDROID's off-centre tuning; `kp_live --rate 40`), which clears
any transmitter's swing. At 20 MS/s it does not: the stream ends 10 MHz from its centre, and no step serves every
transmitter (the one that clears a shallow sync puts the DC on a deep one's tip).

**Where the band is cut at 10 MS/s** (`dsp/seam.h`). A PAL camera's swing on R4 was 6.8 MHz wide, 5764.8 to 5771.6 MHz,
and neither grid point holds that: with the chip at 5770 the sync tip is 5.2 MHz under it. The chip lets it through, but
sampled at 10 MS/s it comes in at +4.8 MHz, as white (`rec/pal-10`: 437 re-phases in 6 s, 81 % of lines, no colour). The
band is a circle, so the front end cuts it where it is emptiest (a look every 59 ms, at most 2 MHz from +-5, moved only for
half the power there), and the halfband of the x2 lies round the middle of what the stream then stands for. The mixer, the
DC and the timing are as they were. After: no re-phases, 97.6 % of lines, in colour, as at 20 MS/s; the picture 4.0 levels
off the 40 MS/s take's (83 before). `ab-still` cut down to 10 MS/s: 7.4 levels off (7.2 before), and with the chip a grid
step lower 12 (24 before). `home-10`, `r3-g15-10` and `r4-g15-10` with noise added down to 3 dB: lines locked the same to
0.3 %. When the cut moves through the signal (more
than noise lies between the old cut and the new) the decoder acquires anew: acquisition's 60 ms may be over before the first
look, and a lock taken from the folded tip, upside down, did not come right for seconds. The move goes with its block
through the queue to the decoder's thread (`FrontEnd::cuts`, `cut_at`), and a lock older than 0.2 s is left alone.
Three things keep the cut off the tip on a signal that fits: the looks do not keep step with the lines (at 3.2 lines
apart they saw five places of a line, often without the sync), each goes on counting in the ones after it, and the band's
middle goes no higher than 0.7 MHz over the carrier watched (a bright picture leaves no more room between white and the
tip than there is between the tip and black). `rec/pal-40` cut down on channels where it fits, 48 runs: 554 re-phases
before, 10 after. How far it goes, by `rec/pal-40`
cut down with the chip off the grid (the chip's slope past 5 MHz is estimated there): that camera's picture is whole with
its far end up to 5.2 MHz out (R4, B5, L2, L7), and 5.6 out, on R1, R6, B1, B6 and L4, it holds still but its lamps are
black specks and the colour comes and goes. At 20 MS/s all of it fits. The brightest points may show a speck of false
colour on R4 too. The log says where the band runs. Tests: `a_tip_past_the_edge_of_ten_msps`,
`a_bright_picture_keeps_its_tip_at_ten_msps`.

**The colour killer at 10 MS/s.** Blanking lies 4.2 MHz under the chip's centre there, and the 10 MHz channel leaves little
of the burst that rides on it: 9 % of the sync depth on `rec/pal-10`, against 31 at 20 MS/s and 21 at 40. The killer wants
8, so the colour went off for a stretch of rows (it takes 40 good lines to come back): on a Quest the middle third of the
picture was grey now and then. The size wanted is now 8 % of what the channel leaves (`FilterColour::left_by_chip`, from the
table the colour is drawn by); the burst must be as steady as before, which is what keeps noise grey. Pictures with more
than an eighth of their rows grey, 6 s: both antennas 6.5 -> 0.3 %, the weaker one alone 85 -> 5 % (its colours come out
too strong), the other 0.3 both ways. NTSC at 10 MS/s (`home-10`), and 20 and 40 MS/s: the same bytes. Test:
`a_burst_cut_by_the_ten_msps_channel_keeps_the_colour`.

**How wide the filter is.** By the sync depth the decoder has from clean lines, smoothed over 0.3 s, and by that
alone once there is one (2026-12-17). Before, the wider of two: six times the deepest sync seen in the last minute,
and far enough to reach the sync tip where the spectrum shows it. Flights with an R4 VTX whose sync is 1.12 MHz deep
(7 MHz) had the filter at 9 to 11 MHz in a quarter of the weak moments: where a fade ends the clean depth reads 1.4
to 1.6 MHz for a few ms, and the deepest seen kept that. And on `rec/edge-near` with noise added the spectrum had
the tip 1.5 MHz too far out: 10 MHz, against 7 the picture over its noise -2.0 → -0.4 dB at `--cnr 9` and -6.8 →
-4.7 dB at 6 (lines 79.9 → 89.8 % and 39.4 → 50.0 %). The two old rules still size the filter of a watch that has
had no clean lines yet. Flown since, before the smoothing: 7 MHz every time it came in, and four times 9 MHz for 3 to
9 ms; with the smoothing not yet. Below about 60 % the lines figure of one replay
jumps by several points with a start 10 ms later; judge a weak-signal change by the picture over its noise on a still
scene, or over several `--start`s.

Old decoder → this one, frames shown / lock losses / lines that found their hsync, noise added with `--cnr`:

| recording | CNR | before | now |
|---|---|---|---|
| `r4`, 3 s (175 frames) | 8 dB | 173 / 0 / 95.9 % | 175 / 0 / 96.6 % |
| | 6 dB | 151 / 0 / 91.0 % | 175 / 0 / 96.4 % |
| | 4 dB | 50 / 0 / 73.0 % | 176 / 0 / 95.1 % |
| | 3 dB | 9 / 1 / 0 % | 175 / 0 / 91.3 % |
| | 2 dB | 0 / 11 / 0 % | 175 / 0 / 84.9 % |
| `ab-still` antenna A, 5 s (297 frames) | 8 dB | 233 / 2 / 0 % | 296 / 0 / 92.5 % |
| | 4 dB | 150 / 3 / 0 % | 297 / 0 / 82.2 % |
| `ab-still` both combined | 4 dB | 262 / 1 / 0 % | 296 / 0 / 95.6 % |
| `ab-still` Best | 4 dB | 224 / 1 / 0 % | 297 / 0 / 91.7 % |

A frame counted is a picture in its place, not a clean one: at 2 to 3 dB it is mostly snow. With `--no-filter`
the lines locked are the old decoder's (84.1 % at 5 dB on `r4`) and the frames are all still there: the filter
is what finds the hsyncs, the hold and the flywheel what keeps the fields. Not measured: a real weak signal,
a flight, a PAL recording (the tests' PAL is synthetic).

**The ridge demodulator** (`ridge.h`, 2026-12-22; `DecoderOpts::ridge`, off: `kp_replay --ridge`; in the apps behind Weak signal boost).
Under the FM threshold (a carrier less than about 9 dB over the noise in the channel filter) the discriminator's output
is noise before any filter behind it can help: the frames are black and white specks, and a narrower brightness filter
buys 3 dB a halving, not 9. The ridge demodulator takes no phase steps. It takes the short-time spectrum of the stream
(halved in rate, 16 samples under a Hann window every 8, 32 points) and finds the frequency track through it that
collects the most energy, a jump costing in proportion to its size (Viterbi); then again, each step drawn a bounded
way to the first search's lines above and below and its field before; with what is the same in every line (the sync
pulse, the porches) added from a fold of the energies, so the track goes down into sync pulses too weak to pay for
their jumps and the decoder behind keeps its levels. Its output goes to the decoder in place of the discriminator's
where the signal is weak (the strongest bin under 30 times the noise, back out over 45): brightness only, about
0.6 MHz of it. The stream reaches the decoder 0.17 ms later, in or out. Measured on `rec/indoor-night` (a drone
carried indoors, 8 to 16 s a carrier +8 to -5 dB over the noise): pixels at black or white in the three worst seconds
56 / 59 / 50 % → 9 / 7 / 6 %, lines that found their hsync 82.8 → 95.5 %, and the room where there was snow. On the
bench (the take's strong end + noise, picture over noise against its own clean picture, at a carrier 3 / 0 / -3 dB):
discriminator -10 / -14 / -19 dB, ridge +10 / +8 / +6.
Tried and taken out (2026-12-24; in the history up to 19a5f14): the spectrum of each antenna's own stream, the energies
added bin by bin, with nothing combined or demodulated while the ridge was in. On this take it was the better one
(lines 96.6 %), but since the combiner takes the shared noise off it is the worse (`rec/gone-for-good-20` seconds 30 to
34: 18 % of lines against 41), and the watch never used it.
Cost on the PC, demod a second of that take (the ridge looks 20 of its 30 s, is in 7): 60 ms without, 124 with
(254 as first written); of its weakest 2.4 s, the ridge in throughout: 70, 193, the decoder behind 155 → 120 (no colour). What made it cheaper, none of it a change to what is
found: each search's scores go on hop by hop, a hop taken once (the look ahead was searched twice); the bins lie six
rows of four, so a step's two running maxima go down six rows four runs at a time, not along 21 bins one by one; the
way back keeps a bin where nothing better came into it and looks nearest first where it jumped; a pull is the three
bins near the old track, not all 21, written without a test (two or three by a test took a wrong branch every other
time); the second search runs only while the ridge is in; the spectrum is four
hops side by side from the halving on, nothing a float at a time (a vector load of floats just stored one by one
waits for them: `take` once spent half its time so).
Tried and left: a 16-point spectrum (half the bins, half the FFT and the search) loses 1.0 to 1.2 dB of picture over
noise on the bench at a carrier 6 to 0 dB. What is left is on all the time it looks, in or out: the spectra (a third),
the first search, the fold. On a Quest 3S (`BENCH_SKIP=11 BENCH_FLAGS=--ridge scripts/phone.sh bench
rec/indoor-night.cs16`: those weakest 2.4 s, a fast core at 1.92 GHz) demod is 248 ms without, 640 with. A pass for ARM took 30 and 60 ms of that (the FFT compiled into its caller on arrays of its
own, a half finished before the other is begun: as a function given pointers it stored and loaded every value at
every level; the pulls four hops at a time; the output written by fours). Not done: the phone, nothing while the
signal is far over the threshold, the ridge in a thread of its own. What did not work: a pull
to the track's own earlier output (it feeds on itself: a black band below the blanking lines), the mean of the tracks
in place of the best one, lag products summed ahead of the angle, a wide discriminator steering a narrow one. Test:
`the_ridge_reads_what_the_discriminator_cannot`. Bench scripts: `rec/bench-ridge/` (not in git).

**The line PLL, after tinkerglass** (2026-12-22, ideas from [tinkerglass-mod-analog](https://github.com/tinkerglass-org/tinkerglass-mod-analog)'s
`SYNC.md`; AGPL code, none of it copied): each hsync moves the line's start a sixteenth of its error (15 % for the first
64 after the grid is put on the signal), where it moved 60 %, and the line period a share that falls from 0.4 % to
0.025 %. Two hsyncs running off the same way by more than 0.25 us are the signal having moved (a gap in the stream
inside the window), and those are followed at 60 % as before: at a sixteenth a step of 4 us left more than a field out
of place. No lock lost or gained on any recording, lines locked the same to 0.1 %; rows of a still picture off by more
than a pixel sideways, before → after, `--cnr 4`: `r4-g15-10` 2.13 → 0.51 %, `r4-g15-20` 2.14 → 0.42 %, `r3-g15-40`
1.76 → 0.23 %; strong takes 0.18 → 0.12 px rms; a moving picture (`indoor-night`, lines 0.5 to 2 px off the line above
them) 8.2 → 2.1 % where it is strong, 22.5 → 16.0 % where it is weak. While the grid is held the output is byte for
byte the same (`snow20`; `edge-gone` until its hold ends): the hold steers it there. Not taken: their `own_edge` (each
hsync's edge from its own line's porch and tip, for a camera whose level swings within every field). On these
recordings, all of one camera, it gained on `ab-still` alone (3.6 → 2.9 %) and cost a little in noise (`spot-5765`
9.0 → 9.8 %). Nor their limit on the line period, 250 ppm either side of the standard's: it never acted on these
recordings (35 to 51 ppm off, camera and adapter together), and a camera 500 ppm off stood 3 px to the side. Tests:
`hsyncs_off_by_a_sample_leave_the_lines_straight`, `a_step_is_followed_within_a_few_lines`,
`a_camera_off_the_standard_is_drawn_in_place`.

Not fpvDROID's as it was: the front end keeps kepyur's hand-vectorised DC sum and halfband, the channel filter is
four outputs at a time by hand, the luma, colour and sync filters run in one pass a piece ahead of the pulse
tracking (`picture_filters.cpp`, rings twice as long: `rings.h`), with the sync path's low-pass in the picture
filters' spare lane and its median without branches. For that the comb filter is taken when the decoder is made
(fpvDROID switches it while decoding). Same lock counters as fpvDROID's code on eleven replays; picture bytes
0.001 to 0.02 % apart, the comb filter's on a clean signal 4.8 % (by one level), and 6.5 % on a signal with
nothing left of it (sync snr under 2). CPU per second of signal, old → fpvDROID's as it was → now: this PC (GCC) demod 73 → 127 → 73 ms
and decode 92 → 170 → 130 ms; a phone's mid core (vivo V2413 cpu4, the NDK's Clang, `kp_replay` on
`bench.cs16`) demod 141 → 194 → 143 and decode 264 → 318 → 263-270. The channel filter, while in, adds 43 ms
(PC) and 82 ms (that core) to the demod at 40 MS/s. The Quest has not been measured.

Taken from fpvDROID on 2026-12-09 (branch `fpvdroid-backports`), none of it run on hardware here:

- **A signal acquired upside down is acquired again** (a0efd2d): the grey flicker after a VTX power cycle.
  `acquire.h` `UpsideDown`; test `acquired_upside_down_then_upright`.
- **Combine on a weak signal** (f565441): where neither antenna's estimate reads a carrier, the antenna whose weak
  reading is higher, not A alone. `dsp/m2m4.h`; `kp_combine_test`.
- **Auto gain is the app's** (dcb5b75): a fixed 15 dB with the chip's frame detector off, 0 dB while the stream is
  clipped. `radio/rules.h` `AnalogGain`; `kp_radio_unit`. With a fixed gain wifi-sdr gives a 20 MS/s stream the
  chip's 20 MHz receive filter (wifi-sdr #39): until then every 20 MS/s watch had the 40 MHz one and 10 to 20 MHz
  from the centre folded in (fpvDROID measured 2 dB on a weak signal). `set_gain(< 0)` has the chip's control, and
  the folding, back.
- **The adapter's DC filter undone** (Blind spot repair, 3f57a59 as of fpvDROID 565a8b6): `dsp/dc_restore.*` and
  `radio/blind_spot_repair.*` as they are, ahead of the combiner; on by default, off with `--ez undc false`
  (phone), `kp_live --no-undc`; `kp_replay --undc` does it on a recording. ctest `dc`.
  On our own recordings (PC, 2026-12-09): `rec/ab-still` (40 MS/s, both antennas, strong) reads 12.6 dB on each
  antenna's constant-envelope estimate as recorded and 25 dB with `--undc`, the same 176 frames and 96.6 % of
  lines either way; it costs about 77 ms a second of IQ there (two antennas at 40 MS/s; a 20 MS/s watch of one
  antenna has a quarter of the samples). `rec/rec-164411` (20 MS/s) comes out the same with and without. Both
  were recorded with the chip's gain control on, which the repair stands aside for while it steps.

**Taken from fpvDROID on 2026-12-15** (565a8b6..ea1b779, branch `fpvdroid-sync`): each of their commits cherry-picked
with its author and message (`git log --author=Jordan`; what kepyur changed in one is its `kepyur:` paragraph, its
source the last line). Nothing of it run on a phone, a Quest or an adapter; `ctest -L kp` (76), the web, phone and
Quest builds.

- **Analog**: the fold's read before its sums fixed; colour line by line only on clean bursts; the sync low-pass
  four samples a step with the comb filter (`biquad.h` `FourAhead`); the channel filter wide enough for the sync tip
  and placed where the signal lies (`dsp/carrier_span.*`; a weak VTX 2-3 MHz off the tuning now acquires).
- **Analog Auto gain** is theirs (`radio/analog_gain.*`; its numbers: at the end): 30 dB for a weak signal, 15 or 0
  for a strong one (a second at the receiver's ceiling), up at once when it collapses; only banks the chip stamped
  at the pick are read. Their gain owner (`GainControl`, `StampedGain`) is not taken: `watch_analog.cpp`
  `watch_gain_analog` does that part. Their levels are from a Pixel 8 Pro: not checked on the T4U or T3U Plus.
- **Low latency on the phone**: no compositor auto refresh where the swaps are seen to reach it (`front_buffer.h`;
  a Pixel 10 Pro XL's picture froze until a tap); after 8 that do not, it is started again with auto refresh.

Not taken: their analog speed work (4765a41: it meets kepyur's own vectorised demod), the analog DVR (ea1b779), the
USB stream's framing rewrite and the patched wifi-sdr it needs (1b94654, a387d56), the spectrum tab (ac45db5).

fpvDROID syncs take only its analog and shared changes; its HDZero code is left out.

## Picture grade

The glow turns amber when the watch's status says `"picture":"poor"` (`radio/picture_grade.h`): by either of two
measures, each over half a second, poor past one line and ok again past a second one. The Stabilizer lets its roll
correction go by the same word. Lines set on recordings by where a frame turns hard to fly on; not yet checked in the air.

- **Analog, `sync_snr`** (the sync's depth over its noise): poor under 7, ok over 9. `kp_replay` prints it.

  | recording | sync snr (per second) | picture |
  |---|---|---|
  | `rec-164411`, `edge-near`, `ab-still` | 110-270 | clean |
  | `ab-move` | 20-72 | clean |
  | `ab-still --cnr 3` | 15-17 (4.5 the first second) | sparkles, flyable |
  | `edge-snowy`, `spot-5765`, `spot-5770` | 10-14 | snowy, flyable |
  | `edge-gone` (held) | 2.8-5.9 | the room barely there |
  | `snow20`, `snow40` (held) | 1.6-3.5 | snow |

  (`bench1m-*`, `edge1-4-*`, `far-*`: no analog carrier found, read 0, left out.)

- **Torn lines** (`TornGrade`, 2026-12-25): poor over 15 % of the rows drawn, ok under 7 %; a lock's first half second
  does not count, the channel filter comes in then. The rows are those Hold torn lines finds (`dsp/torn_lines.h`), counted
  with it off too. Weak signal boost quiets the sync and not all of the picture: with it on the sync read 8 to 45 on the
  two worst Quest takes, whose picture was torn, and never went under 7. `kp_replay` prints the share per second, the
  app's status line the counts. Seconds with the grade poor, boost on / off:

  | recording | before | now |
  |---|---|---|
  | Quest take `110559` (torn from 5 to 9 s) | none / none | 5.3-9.4 / 5.3-10 |
  | Quest take `110613` (torn from 1.5 to 4 s) | none / 2.4-4.1 | 2.3-4.0 / 1.8-5.8 |
  | the other three Quest takes | none / none | none / none |
  | `home-20`, `home-40` (first 10 s: short fades) | none / none | 5.9-7.6, 5.3-5.8 / the same, and `home-40` from 9.5 (snow) |
  | `edge-gone`, `snow20` | none / all | none, all / all |

  The antennas' dB is no measure of it: with the boost `edge-gone` has a fair picture at -4 dB.

Both tables are of the decoder before (`kp_replay --old`). With the one the apps have now (2026-12-27,
`scripts/decoder-compare.py --grade`: 36 takes, 30 s of each at most, boost on and off) the lines stand: the sync reads
within a few percent of what it did on nearly every take (5 to 15 % higher on the cleanest, over 100), and the share of the
time graded poor is within 10 points but for three rows, all with the boost: `home-10` 0 -> 28 % and `far-5765` 16 -> 82 %, where
the picture is snow now and was soft and grey (the ridge demodulator, which is no more), and `snow40` 56 -> 44 %, the same
picture close to the line.

## Speed

`kp_replay` ends with the CPU each stage took per second of signal, on one core. `scripts/phone.sh bench` builds it
for arm64 and runs it on the phone or headset (no adapter: 1.2 s of `rec/ab-still.cs16`, one antenna and both, on a
core of the fastest class and one of the next, with the core's clock read during the run).

This PC, 5 s of `rec/ab-still.cs16` (R4 NTSC, 40 MS/s), ms of CPU per second of signal, before → after the
2026-11-30 speed work. The device builds are the NDK's Clang, so beside GCC there is an x86-64 build by that
compiler with the Android toolchain's flags, run here:

| build | demod | decode | decode with the colour filter | combine (two antennas) | unpack, one / two antennas |
|---|---|---|---|---|---|
| GCC | 124 → 72 | 226 → 89 | 290 → 156 | 62 | |
| NDK Clang, x86-64 | 63 → 57 | 248 → **75** | 303 → 129 | 44 | 21.6 → 7.9 / 43.1 → 18.6 |

On a Quest 3S (`scripts/phone.sh bench`, 2026-11-30, headset awake, both decoders in one session; by the wall
clock, so with whatever else the headset ran on that core):

| core, clock read during the run | demod | decode | combine (two antennas) |
|---|---|---|---|
| cpu2 at the 1.65 GHz cap | 371–393 → 309 | 1050–1107 → **489–502** | 252 |
| cpu0 at 1.92 GHz | 293 → 255 | 840 → 397 | 199 |

Before, the decode thread needed more than the capped core had (the live run of that morning dropped 35 blocks
a second from its queue); now it needs half of one. The gain is 2.2 × there against 3.3 × on the PC: the
headset's core is held back by the filters' feedback (a biquad's next sample waits for the last one's two
multiply-adds: 9 ns a sample for one section of four alone, 10.9 ns for both, 18 ns for the seven one after
the other; timed there with the loop on its own). Stage times at the cap, of 490 ms: filters 215, their inputs
and the sync median 65, sync tracking with the bursts, levels and frames 80, the picture 125.

What changed (plain loops over straight arrays that the compilers vectorise; `dsp/vec.h`, four floats by the
compilers' vector type, where they do not):

- Decoder filters: the eight biquads a sample (sync, luma × 2 and its notch, chroma × 4) are two sections of
  four side by side, over blocks of 1024 samples into the rings (the notch is the second section's fourth lane,
  one sample behind: luma goes into its ring a sample late); the chroma oscillator is a table of turns from the
  block's start; the sync path's median is a pass of its own.
- Sync tracking goes straight to the next sample under the threshold (or overdue) between pulses: 9 in 10
  samples, tested sixteen at a time.
- Picture: per line, each pixel's place among the samples, then luma, chroma, U/V, PAL averaging and RGB as
  separate passes in float (were double arithmetic, ring masks and range tests per pixel).
- Halfband: even and odd places as straight arrays, six products for each output (the filter is the same from
  both ends), four outputs at a time; the DC sum in four parts.
- Radio: a bank's samples are cut from the 32-bit halves of the adapter's words, each antenna in its own loop.

Output: the same up to rounding. Against the frames of the decoder before, on eleven cases (still and moving
takes, 20 and 40 MS/s, 8 dB CNR, colour filter, woven, two antennas): 99.94–99.99 % of bytes equal, none more than
1 apart (3 on the moving take), frames and locked lines the same. Simulated PAL (`fpv_sim.py`) the same, but for
the first frame, where colour comes on 13 lines earlier in one case and later in the other: which way the first
burst's ±45° is read is decided by rounding. The arm64 build under `qemu-aarch64` draws the same frames.

Not measured: a watch on the Quest with this decoder (the status line's `cpu demod / decode`, drops), anything
on the phone. Not done, by size on the Quest: the filters on a thread of their own (they are over half the
decode), the combiner's sums on every 4th sample (it is the larger
half of what two antennas add to the demod thread), the colour filter's own loop (two fifths of the decode with
it on). Tried there, no gain: the filters in direct form 1 (14.7 ns a sample), their outputs stored whole and
sorted after (11.6 ns).

## Latency

While watching, the app's label ends with the picture's age in ms when it is handed to the screen: the sum of the
radio's stages, each averaged over the last second's frames (`native/radio/radio.h`, `note_display`). The parts
are in the status (`"latency"`) and in the log's `status:` line:

| part | what | how |
|---|---|---|
| usb queue | a bank of samples waiting for the DSP thread | measured |
| demod | unpack, combine, the wait for the demod thread (up to 26 ms when that is behind) and demod of that bank | measured |
| decode queue | its samples waiting for the decode thread (up to 26 ms when that thread is behind) | measured |
| decode | from there to the finished frame | measured |
| field | a field is shown when it is complete: its last line is new, its first most of a field old; the mean | from the standard: NTSC 7.9 ms, PAL 9.4 ms; 1.0 ms where the phone draws straight into the display's buffer: the field then goes up in strips of 32 lines as they are decoded (Settings → Video → Low latency, on by default); the same on the Quest, where every strip is posted to the picture's layer as it comes, the whole picture each time (485 posts a second, never over 0.7 ms for a buffer: the layer keeps the newest) |
| display | copying the frame and posting it to the screen's queue | measured (the app; 0 in `kp_live`) |

Not in it: the camera and VTX, the adapter and USB before a bank arrives (a bank is 0.2 ms long), the screen after
the post (its compositor and refresh). `kp_sim` on this PC: 0.01 + 0.05 + 0.01 + 0.08 + 7.9 = 8.1 ms.

## Stabilize

Settings → Video → Stabilize (`Radio::set_stabilize`, `dsp/stabilize.h`): a shaking picture steadied from the
picture alone, for a camera fixed to a wing or a ground vehicle. Analog video carries no gyro data.

- **Measure.** Phase correlation in eight windows (two rows of four, 64 x 64 of the picture shrunk four times)
  against the field before. A window whose peak is under 0.35 found nothing.
- **Fit.** Shift, roll and zoom over the windows that agree within 2 px, at least three of them: torn lines or an OSD
  redrawn in one window are outvoted. One row alone (the other in sky) gives shift and roll.
- **Correct.** Steady travel (a turn, driving forward) is followed at once; of the rest, what is slower than about
  0.5 s is followed and what is faster is cancelled, within what the 15 % zoom hides and 3 degrees of roll. The
  decoder's picture grade at `poor` lets the roll correction go.
- **Redraw.** One shift, roll and zoom of the field, each pixel from the four around where it comes from.

It needs whole fields: no strips while it is on (the latency's `field` stage is 7.9 / 9.4 ms again) and its own time
is in `decode`. Fields are shown with each line twice, so two fields sit a frame line apart: the stabilizer measures
that too and takes most of it out.

On this PC (Ryzen 9 7900, one core): 1.5 ms a field, about 0.6 ms of it the measure and 0.9 ms the redraw.
`kp_replay REC.cs16 --stabilize` prints it for a recording, with how often nothing could be measured and the largest
corrections; `--frames` then writes the steadied pictures. `kp_live --stabilize` and ctest `stabilize.*`, `sim`.

| recording (camera standing still) | nothing to measure | largest corrections |
|---|---|---|
| `ab-still` | 1 of 296 fields | 2.2 px, 0.06° |
| `ab-still --cnr 3` | 1 of 296 | 1.9 px, 0.16° |
| `ab-still --cnr 1` | 7 of 297 | 9.8 px, 0.33° |
| `edge-near` (snowy at first, a hand moving) | 1 of 295 | 2.5 px, 0.20° |
| `rec-164411` (a flat floor, torn lines) | 1 of 175 | 3.8 px, 0.72° |

(About 1 px of each is the two fields' line apart; the first field's is the rest in a clean one.)

Not known (2026-12-20): everything on a real wing or rover. No recording of one exists; the tests' shake is made up
(`native/tests/stabilize_tests.cpp`: bumps ringing at 8 Hz, a roll wobble at 2.5 Hz, steering, a steady turn, a
picture that is half sky) and takes 75-90 % of the shift shake and 65-75 % of the roll out. Not in any test: near
things sliding past far ones, motion blur, a rolling shutter's wobble inside a field, an OSD (it does not move with
the scene, and the zoom cuts off what is at the picture's very edge). The CPU on the phone and the Quest is not
measured; if the Quest cannot carry the redraw, the way out is to keep the measure and move the Quest's picture
layer (its quad's pose) instead of redrawing the pixels. The lines marked `shortcut:` in
`stabilize.cpp` (the peak line, the agreement) are first guesses from these recordings.

## DVR

On the phone, and on the Quest since 2026-12-27 (see "On the Quest" below). A recording is the picture as
the pilot sees it, one frame a field, and beside it the decoder's notes: what it knew of each part of each field. The notes
are for the repair after the flight (see "Enhancing"); the video is a plain MP4 without them. The raw radio signal
is never saved.

**The way of a field.** `Radio`'s raw tap hands each finished frame to `Recorder::push` on the decode thread, ahead of
Stabilize. That copies it and returns; two threads of the recorder do the rest: one the colours to NV12, the encoder and what comes
out of it into the files, the other a look every 2 s (`fdatasync`, and the room left). With 40 fields waiting the recording drops one,
never the live picture. With the notes on or off the picture is the same bit for bit (40 takes of 3 s compared).

**Files.** The video is in `DCIM/Kepyur` (in `Movies/Kepyur` until 2026-12-27; those stay there and are still found, by their id), pending (hidden from other apps) until it is whole. The rest is in the app's
`no_backup/dvr/ID/` (Android backs up at most 25 MB of an app, by its documentation, and the notes of a few flights are more):

| file | what |
|---|---|
| `meta.json` | channel, frequency, start, length, shape, quality, whether it is done |
| `index` | each picture's size and time while it records; `finish_mp4` makes the MP4's `moov` out of it, then it goes |
| `notes` | `dvr/notes_file.h`, format version 1: chunks of 50 fields, zlib, each with a checksum. Readings to 2 dB, levels to 1/256 MHz, colour noise to 1 % |
| `still.jpg` | for the gallery, from a third of the way in |

Of a line's notes the repair reads the marks, the readings and the dots. The levels (`tip`, `blank`), `colour_noise`, the sliders (`look`) and
`at_s` are kept for later and read by nothing yet: a recording can't be given them afterwards. The first three take 1 to 2.3 MB a minute
(five stretches of 4 s, `home-20`, `home-40` and `pal-20`, clean and weak): 64 and 81 % of a clean picture's notes at 20 MS/s, 10 % of a weak one's.

A video always ends through `finish_mp4`, after a tap or after a kill: at the next start of the app `finishKilled` makes whole
what the app was killed over. It looks for each picture's bytes in the last 30 s only (what is older was synced), so that an
hour does not have to be read through. All work on the files is on a thread of its own (`Dvr.files`), never the radio's: the
picture does not wait for it. One that cannot be made whole for want of room is kept and tried again at each start.

**It ends** on a tap, another channel, a scan, the app hidden, the adapter gone, PAL to NTSC or back, less than 500 MB free, or
an encoder that fails (`EndedBy`). It goes on by itself, as a new video, after the adapter is back on the same channel within a
minute, and after PAL became NTSC. A signal that is lost does not end it.

**Measured**, on a vivo V2413 (`c2.mtk.avc.encoder`) with `scripts/phone.sh dvr`, not with a live signal:

- `push` takes about 0.3 ms, 99 % of them under about 0.6 ms; no field dropped in the final runs of `home-20` (NTSC) and
  `pal-20`. The recorder's threads take 25 to 30 % of a core.
- The notes' readings cost 2.5 % of a core (40 MS/s, two antennas, `indoor-night`, 2.1 GHz).
- Killed at five moments: every video plays, at most 0.4 s are missing.
- Size: 5, 8 and 16 Mbit/s gave 6.6, 9.6 and 18.5 on a weak take: noise is hard to encode, `video-qp-max` 51 keeps it to that
  (without it 5 gave 19). At the same size the picture is 0.4 to 0.8 dB under x264's.
- Notes, a minute: 1 to 3 MB for a good picture, 9 to 14 for the weakest takes.
- The encoder can stall: up to 92 ms seen. In one early run, with a queue of 8, 29 fields were lost at once; why is not known.
  The queue of 40 leaves about 0.7 s, at 65 MB of memory when full.

**Assumptions and limits**

- One phone, one encoder chip. Others may ignore `video-qp-max` or the High profile (it falls back), take longer to start
  (0.6 s here: the recording begins when it is ready), or stall for longer.
- Going on by itself after a replug is tested as a sequence of calls (`RecordFlow`), not with an adapter.
- Live, a vivo V2413 at 40 MS/s: four recordings of 16 to 66 s and one of 17 minutes, no field dropped by the recorder. In the long
  one the adapter's stream stalled twice after 15 minutes and was opened anew, 1.5 s each; the cause is not known. The phone's
  surface was at 45 °C at the end. Not tried: longer.
- Android removes a pending file after about 7 days (its documentation; not tried): after a kill the app has to be started within a week,
  or that video is gone.
- After a reinstall the gallery is empty; the videos are still in `DCIM/Kepyur`, without their notes.
- Stabilize is not in the recording, the sliders (brightness, contrast, saturation) are. There is no sound.
- At 10 MS/s the notes read the brightest parts about 4 dB too low: they lie at the edge of the channel filter.
- The room in Settings counts 10 MB of notes a minute and, with Auto enhance on, the enhanced video.

### Enhancing

2026-12-26. A recording gets a second, repaired video while nobody watches: as many pictures, at the same
times. Each one with Settings → DVR → Auto enhance on (the phone's only, off by default), and those the user asks for with Enhance, in the gallery or the player, with it on or off.

**The repair** (`dvr/repair.h`). Each field is made better from itself and the three either side. How noisy each spot is comes
from the notes and from the picture itself; motion is found on small, noise-weighted copies; then each 8 pixels of a row are
blended with their neighbours, by noise and by how well they fit. Good spots are nearly left alone.
A camera's dark borders at the sides do not move: a block that lies in one is made from the same place of the other fields (since 2026-12-27; before,
where the picture beside it had moved to counted, which is mostly outside, and it was left as it was). **Static** for half a second or
more (`dvr/lost_fields.h`) is passed on as it was recorded: it shows when the picture was lost.

**Pieces** (`dvr/enhance.h`). 500 fields at a time, each with an encoder of its own, appended to the video. `enhanced.state`
says what is safely on the disk; going on cuts the video back to that. So a kill costs one piece, and the file comes out the
same to the last byte. Being killed does not count as an error; the app crashing does
(`ApplicationExitInfo`; before Android 11 both do, there is no telling).

**Errors** (`pauseAfter`). Another app may have the video chip for a while. So after an error everything is closed, and that
recording is tried again a minute later, then half an hour later (`enhanced.tries`; the others go on meanwhile). At the third in
a row it is given up: it stays raw, and what was made of it goes. A piece that comes out starts the count anew. An error in a
piece during which the app stood still for over 2 s is no error: a phone that freezes the app can leave the encoder hanging (seen
once on the vivo V2413, in three freezes), and it goes straight on with a new one. A freeze during the last check still counts.

**Asked for, stopped, given up** are marks in `meta.json`: `asked` (when; 0: not) and `leave` ("failed", "stopped", "deleted"). `wanted`
says what follows: one asked for is enhanced; one with a `leave` is not, whatever Auto enhance says; any other goes by that setting. Enhance
sets `asked`, clears `leave` and gives it all its tries again; Stop does the opposite and throws away what was made of it.
A video that another app deleted is mostly in Android's trash for 30 days: until it is gone Kepyur does not show it, but forgets nothing, and
has it again when it is restored (`Recordings.placeOf`; asked for by its own address Android gives a trashed one like any other).
Those asked for go first, in the order they were asked for, then the oldest. One that is asked for takes the place of what Auto enhance has
in hand, which keeps its pieces.

**When** (`EnhanceRules.kt`, `EnhanceLoop.kt`; `Enhancer` is the thread). Not while the live picture is in front, a
recording is made or two videos are compared, under 20 % battery without a charger (but for one asked for), from Android's thermal status "moderate" on until it is "none", or
without room. Watching stops it: a piece within a field, once the app's poll has said so (every 0.25 s); not while the video chip is
opened (0.5 s on a vivo V2413). `EnhanceService` (foreground, `mediaProcessing`, before Android 15 `dataSync`)
starts as the app is left, or in its gallery. `EnhanceJob` (persisted) starts it again after a kill, a restart of the phone or a
wait; it does the work itself only where Android refuses the service, which needs the app off the battery-optimisation list while
it is hidden: the vivo V2413 stops a job a second after the app is hidden once the phone is warm, and starts none then. While the app is hidden or the gallery is open,
and nothing is recorded, the radio stays on its channel but does not decode (`Radio::set_rest`).

**The end.** The new video stays hidden from other apps until it has been read back: every picture's time must match the
original's, and the first and the last must decode. Then `meta.json` names it, and only then the original goes, if Settings
says so.

**Measured**

- The picture, on ten takes (the nine that `scripts/dvr-score.sh` has, and `rec/fpvDROID-20261225/rec-20261225-110642.zip` from 4 s on, PAL at
  20 MS/s, unpacked to cs16 with `third_party/wifi-sdr/tools/pk48.py`), 10, 20 and 40 MS/s, NTSC and PAL, Weak signal boost on and off, with two
  simulated fades each (against the same stretch without the fade; before the video chip's encoding):
  brightness is better in every clip, whole, worst quarter and cleanest part; whole clip 0.2 to 8.1 dB, half of the 40 clips 3.0 dB
  or more. The gain is large with boost off (up to 8.5 dB in the worst quarter) and smaller with it on: what boost smoothed away in all seven fields does not come back.
- The outermost 16 columns on the same 40 clips: 0.1 to 7.4 dB better at the left and 0.3 to 8.1 at the right, half of the clips 1.9 and 2.4 or more
  (0.8 and 0.5 before the borders were held still, and in some up to 0.5 dB worse than recorded). The rest of the picture did not change.
- The phone's chip encodes a second time, and that costs a sharp, well received picture about 1.2 dB at 8 Mbit/s: it can come
  out slightly softer than its original there. The enhanced video has the recording's own rate, but at least 8 (at 6: 1.6 dB;
  at 12: 0.7 dB, but a noisy take then took 102 MB a minute against its recording's 58).
- Speed, a vivo V2413 asleep, four threads at nice 10: 5 minutes of PAL in 193 s, 1 % of battery, never warm. Decoding,
  repair and encoding overlap; about 35 MB of pictures are in memory.
- Killed eight times on the way (`kp_enhance --kill-after`): the same file as two whole runs, byte for byte. Where pieces meet the
  picture is at most 0.4 dB under a piece's middle.
- The decoder at rest: 0.02 of a core instead of 0.35 (simulator, PC); the picture is back within half a second.

**Assumptions and limits**

- **A phone maker's battery saver can stop it.** The vivo V2413 freezes the app 5 s after the screen goes off, although it
  has a foreground service and a wake lock, and within minutes of lying still it is in deep sleep, where Android holds jobs back
  too. It then goes on when the phone is used. With the app off the battery-optimisation list it works on with the screen
  off: Android's dialog for that is shown once, when Auto enhance is turned on or at the first Enhance by hand, after the one for the notification. Other makers' phones: not tried.
- Takes with boost on that gain little: `r4-g15-20` 0.8 to 1.2 dB. A field that the decoder drew some lines off its place stays there.
  Fast hand-held pictures gain least where they were clean.
- Thin wires can vanish, and streaks in a blown-out sky stay.
- One phone, one video chip. The decoder must give NV12, else the recording stays raw.
- Not tried: a real flight, Android's 6 hours a day, a hot phone, a recording of an hour.

### Gallery, player and Compare

`GalleryScreen` and `PlayerScreen` draw; what they say and offer is in `GalleryRules.kt`, with tests. The player works on a `Video`: `PlainVideo`,
Android's `MediaPlayer`, for one, and `PairVideo` for Compare.

**Compare** (`PairVideo.kt`, `Pairs.kt`). Two decoders of our own, one thread, one drawing: the original left, the enhanced
video right, each whole: on a screen of 20:9 a 4:3 picture is 83 % as high as alone, a 16:9 one 62 %. (Until 2026-12-27 they lay on each other, cut at a line to drag;
that was hard to compare by.) The two are paired by their pictures' times, which the enhancer keeps to the microsecond, not by a clock each. A picture
without its partner is left out, and a pair is shown only when both are there. So a phone that is too slow leaves pairs out or
stands still for a moment; one side never runs ahead. After 10 late pairs in a row the clock is set back instead.
Two `MediaPlayer`s would have been less code, but each keeps its own time.

It needs both videos: with Settings → Original on "Delete when enhanced" there is nothing to compare. It is greyed and ends while something is
recorded (`Dvr.busy`), and enhancing waits for it: else the video chip has three or four codecs at once. When it cannot get its decoders within 3 s, or
one gives no picture for 3 s, it closes with a message and the player goes on. A decoder that refuses is given back before the next try, 0.2 s
later (six refusals made by hand: 2 decoders in use afterwards; 8 before this was so). One that has given nothing yet is started anew
for a seek, not flushed: by Android's documentation a flush that early can lose the format. A place in ms means the picture within that ms, else
each Done and Compare went one NTSC picture back. The surface changes its size when Compare begins, and a picture drawn at the old size is never seen: the first
one is drawn twice, else a paused video stood there stretched over both halves.

**Measured** with the two on each other (the decoding and the pairing are the same now), on a vivo V2413 (Android 17), numbered videos of 60 s with a gap of 1.5 s, PAL and NTSC, read back from a recorded display:

| | pairs | left out | longest stall |
|---|---|---|---|
| PAL, 1× | 2998 | 1 | 32 ms |
| NTSC, 1× | 3595 | 0 | 16 ms |
| ½× and ¼×, both | 110 to 265 | 0 | 15 to 33 ms |

The two sides showed the same number in each of the 10,483 recorded pictures that could be read; also after 20 seeks (into the gap, to both ends), with the line dragged,
after the app was hidden, and after ten times Done and Compare. ½× and ¼× ran at 0.498 to 0.506 and 0.246 to 0.253.

Side by side, 4:3 and 16:9: 435 and 284 pairs at 1×, 0 and 1 left out, longest stall 21 ms; the same number on both sides in ten screenshots, playing, paused,
after a seek and after five times Done and Compare while paused.

Enhance by hand there, with clips of 8 s (one piece each): the asked-for ones take the turn of what Auto enhance has in hand and go on when it is
turned off; Stop leaves no files; killed in a piece, the job goes on with both that were asked for (Android had not started it 49 s after its time, so it was started by hand).

**Assumptions and limits**

- One phone, one maker's video chip, a display of its own at 60 Hz (the phone's own screen was dark). Others may not give two decoders at once; then there is only the message.
- With Auto enhance switched off, an unfinished video that was put aside for an asked-for one stays until the enhancer next looks: 5 s
  while the app is open, else when it is opened again (read in the code; that it is gone then was not looked at).
- A fast drag of the time bar in Compare was tried right after opening, on one phone; that a chip needs the new start was not seen, only read.
- Not tried: Android 10 to 16, a recording of an hour, a phone hot from a flight, TalkBack, a recording that begins while Compare is
  open (tested as a rule, it needs the adapter).
- No picture may be out of order in the file (no B pictures; our encoders make none).
- The gallery reads each still once and keeps it while it is open, 350 to 460 KB each: hundreds of recordings were not tried.

**The testbed**, `scripts/dvr-testbed.sh`: a second app, `com.kepyur.app.test`, with made-up recordings, on a display of its own
(scrcpy 4), so the user's app and recordings are not touched. `scripts/pair_check.py` makes the numbered videos and reads the numbers off a recording or a
screenshot. The phone must be awake for it; its own screen lights up for half a second and is then dark. `clean` removes the app and what it enhanced.

### On the Quest

The same engine and the same screens, in other places:

- **The button** is in the strip by the picture, a red dot at its right end (`kRecord` in `strip_hands.cpp`, `ZONE_RECORD` in
  `QuestStrip.kt`: the same numbers in both). It is there unless the status card is up; with no picture it says "No picture to record".
- **The pill** with the time is right beside that button, on the strip's line, so above or below the picture with it (`REC_PILL_L`). It shows while
  something is recorded or there is something to say (`recPillShown`), also with no hand raised. Else nothing of the DVR is over the picture.
- **Recordings** is a page of the menu window (`QuestMenuActivity.Page.RECORDINGS`), opened from the channel list and from Settings → DVR,
  so also with no adapter. The live picture is not decoded behind it, a recording that runs goes on. Back leads to where it was opened from.
- **Enhance by hand only.** There is no Auto enhance setting, and neither of Android's two questions (notification, battery) is asked.
  The texts that differ are in `Device.kt`, one for each build.

**Measured**, on a Quest 3S (Android 14, `c2.qti.avc.encoder`), 2026-12-27:

- `scripts/phone.sh dvr`, `home-20` and `pal-20` at 5, 8 and 16 Mbit/s: no field dropped, `push` 0.17 to 0.20 ms, 99 % under 0.53; the recorder's
  threads take 13 to 15 % of a core.
- Live, PAL, 40 MS/s, two antennas, Weak signal boost, passthrough at 40 %: 5 minutes without and 5 with a recording at 8 Mbit/s. Neither
  dropped a block, 50 fps in both; decode took 40 and 42 % of a core. 15,660 fields recorded, none dropped. Another of 54 s at 16 Mbit/s, begun and ended with the
  button and with the menu opened in it: none dropped.
- Around the start of the first recording the decoder dropped 3 blocks, once; four later starts dropped none. Why is not known.
- Enhancing: 0.6 s for each second of video with the headset asleep on its charger (`scripts/phone.sh enhance`, 8 s clips), 1.2 s with it worn and the app open.
  With the headset taken off and put down, on its battery, it goes on: 313 s of video in 304 s, the last 2.5 minutes of them asleep. After that the headset left the Wi-Fi.
- The adapter pulled while it recorded and put back 12 s later: the video was whole (24 s), a second one began 2 s after the adapter was back.
  The headset taken off for about 10 s: it did not sleep, and the recording went on.
- Compare, PAL, 1×: 593 pairs, 1 left out, longest stall 42 ms.

**Limits, and what was not tried**

- One headset, one camera (PAL), one place, on a desk. Not tried: a flight, NTSC live, passthrough off, a recording over 5 minutes, the Quest 3.
- Tested as rules only, not on the headset: the headset asleep while it records, another channel or a scan, a kill.
- Share offers what Horizon has: a chat and its gallery, on this one.
- The picture rests as long as the Recordings page is there. When Horizon stops its window (another app over it) the page closes, so the picture goes on:
  written from Android's rules, not seen on the headset. A window covered but not stopped would still leave the picture still, with no warning.

## Scan screen and spectrum

2026-12-20. The phone's and the Quest's Channels screen is a scan screen: the band's spectrum on the left, the
channel list on the right.

- **Survey and scan.** `Radio::survey(low_band)` (phone, Quest and web) is a scan that loops: pass after pass until a
  pick, Stop or leaving, each pass dropping the pilots it did not see. `Radio::scan()` is one pass and then watch: the
  tools use it.
- **One band at a time** (2026-12-26). A survey's pass is the main band or, with Low band on, the low band alone; the
  border is 5635 MHz. A switch takes effect at once: the pass starts over and the other band's pilots leave the list.
  The switch is remembered, so an empty list says when it is on.
- **Steps.** 40 MS/s, 20 MHz apart: 15 steps for the main band (5652 to 5932 MHz), 14 for the low one (5370 to
  5630 MHz); `scan()` takes both, 29. On the simulator a pass of the main band takes 2.8 s with one channel on air.
- **Channel pictures** (2026-12-26). A step with a hump is decoded to tell whether it is video (`check_video`); the last
  whole picture of that decode, 240 x 180, is kept with the pilot. The status has only its number (`"pic"`), and the
  app asks for the picture by it (`Radio::snapshot`), so a picture never lands on another channel's row. The newest one
  wins, also when the sighting is too weak to replace the measurements. Older than 15 s it is dimmed.
  - The capture is 120 ms (180 ms at 10 MS/s), it was 90: the first whole picture is there after 77 to 100 ms, the one
    with all its colour after 94 to 120 ms, at 10 MS/s up to 178 ms (recordings of a few cameras, NTSC and PAL).
  - The check judges at 90 ms and at the end, and either is enough. At the end alone, a signal that faded in the added
    time lost its channel. 40 start points in each of 9 recordings (10, 20 and 40 MS/s): none lost, two recordings
    list one start more.
  - It costs 0.03 s a pass and channel at 40 MS/s, 0.09 s at 10 MS/s (simulator on a PC). The added capture is the
    same everywhere, the decoding is not: a slower CPU takes longer.
  - Limits: a signal too weak for the check is not listed, so has no picture, as before. A picture is one instant: it
    can be torn or grey where the signal dips. The
    capture has no room to spare for the colour: a camera that locks slower than ours can give a grey or tinted one.
- **Band picture.** fpvDROID's `BandMap` (upstream 6f9343c, `native/dsp/spectrum.cpp`): 5300 to 6000 MHz in 0.5 MHz
  bins, each step's 12 ms spectrum fed into it. `Radio::spectrum_json` gives it to the app (`Native.spectrum`); the
  chart rules (axis, peak labels) are in `Spectrum.kt`.
- **Quest.** Opening the menu does not scan; Scan starts it. Closing the menu window (Home included) during a scan
  ends it and goes back to the channel watched before.
- **Test.** `kp_live --survey` and `--low-band-at S` (low band on after S seconds); ctest `sim` has a survey case
  (passes never go down, 15 steps then 14, the band picture peaks at the VTX, the channel has a new picture each pass), `spectrum` the band picture's tests,
  `snapshot` the channel picture's. `kp_live --survey --snapshots PREFIX` writes the channel pictures as files.

Not verified: the channel pictures and the one-band scan were not run on a phone, a Quest or a real adapter; the
simulator's times above are the only ones.

## Two antennas

The RTL8812BU sends both of its antennas in every sample. Settings → Video → Diversity, **Combine** (the default
in the app; one antenna in `kp_live` and the web version; `kp_live --antennas 2`) adds them in phase before the
FM demodulator, each weighted by how clean it is (`native/dsp/combine.h`): the picture holds through fades that
take out one antenna. The scan still listens on antenna A.

How clean an antenna is, and the phase between the two, are measured in the 10 MHz around the carrier, not over the
whole stream (2026-12-16; `combine.h`). Over the whole stream a weak carrier is under the estimate's floor, more so
at 40 MS/s, and whatever else is in the stream counts as carrier: with the chip tuned beside the channel a tone
16.4 MHz over its centre did, and two antennas were worse than one. Recorded R4 VTX at the edge, both antennas under
the noise, lines that find their hsync with an 8 MHz channel filter (the weak start's), before → after: `rec/edge-gone` (20 MS/s)
41.0 → 54.2 %; `rec/snow20` 18.3 → 19.7 % and the picture over its noise -4.2 → -3.8 dB; `rec/snow40` (the same
spot at 40 MS/s, the chip beside the channel) 6.0 → 16.2 % and -6.9 → -2.3 dB. Strong takes decode as before. It
costs the combiner a third more (PC: 30 → 41 ms a second of signal at 20 MS/s, 60 → 85 at 40).

**Combine's weights know the noise the antennas share** (2026-12-23; `antenna_weights.h`, fpvDROID's `AntennaWeights`
of its d134c57, taken as it is, and its two-signal `Fft::run`). An RTL8812BU's USB 3 link radiates into both receive
paths, so part of the two antennas' noise is one and the same; weights that take the noises for unrelated add that
part up as they do the signal. `AntennaWeights` measures the noise beside the carrier (each antenna's and the shared
part) from two 64-sample stretches of each 1024-sample block, and gives the pair of weights with the most signal over
it; `Combiner` moves to them through the next block. The estimate above stays for Best, and for combining where the
stream has no room beside the carrier to measure noise in (10 MS/s). fpvDROID's measuring of the time offset between
the paths is not taken: ours is fixed at none. PC replay, both antennas, Weak signal boost off, lines that find their
hsync: `rec/home-20` 80.6 → 90.7 %, `rec/home-40` 81.1 → 91.2 %, `rec/indoor-night` 82.8 → 93.4 %, `rec/edge-gone`
54.2 → 58.4 %; `rec/home-10` as before (84.0 %); none of the 45 two-antenna recordings has fewer. Frame-to-frame
change over the weak stretch (a moving camera reads about 20 on a strong signal): `home-20` 83 → 51, `home-40`
79 → 48. PC, the combiner's time a second of signal: 39 ms as before at 20 MS/s, 85 → 71 at 40. ctest `combine` has a case with 0.9 of the noise shared (7 dB over antenna A alone). Not
timed on a phone or a Quest, not run live.

**fpvDROID's three for a weak signal's picture** (2026-12-23; behind Weak signal boost, `Radio::set_ridge`; in
`kp_replay`: `--follow --hold-torn --noise-filter`). Taken as they are, hooked in where kepyur's decoder has the same
places:
- *The carrier followed* (`carrier_track.h` with `carrier_lines`, `carrier_strength`, `even_fir`, `discriminator`,
  `history.h`; fpvDROID e1a1f16; `DecoderOpts::follow_carrier`). Behind the channel filter, while that is in and the
  decoder has a line grid, the stream is turned back by where the lines before say the carrier is, goes through a
  filter the narrower the weaker the signal, and the discriminator takes that: `FrontEnd::demod`. The colour stays.
  With it the stream is 23 samples late, always. It also says which stretches are noise more than signal, 32 samples
  at a time, which go with the block to `decode()` for Hold torn lines. At 10 MS/s the boost is the ridge alone,
  which holds more there (`rec/home-10`, lines that find their hsync: follower 88.1 %, ridge 94.1 %); at 20 and 40
  the follower, and the ridge under it (below).
- *Hold torn lines* (`torn_lines.h`, e1a1f16; `PictureOpts::hold_torn`): a line with a stretch of samples beyond
  anything video reaches, or marked as noise, keeps its row of the picture before, two pictures at most.
- *The noise filter* (`noise_filter.h`, `lanes.h`; fpvDROID a03c0bb, as first written, which is the separator kepyur
  has; `PictureOpts::noise_filter`): colour speckle and grain out of the level parts of a row, by how noisy the
  bursts are (`BurstLock::noise`), in `LineSeparator::draw`.

PC replay, both antennas, frame-to-frame change over the weak stretch (a moving camera reads about 20 on a strong
signal): `rec/home-20` 55 without, 43 with Hold torn lines alone, 27 with the follower alone, 21 with both, 18 with
all three (fpvDROID 1.2.0 on the same take: 12; the ridge on the antennas' spectra: 16, without colour); `rec/home-40`
54 → 17 (fpvDROID 12). Lines that find their hsync, off → on as the radio sets it: `home-20` 90.7 → 95.2 %, `home-40`
91.2 → 95.5 %, `indoor-night` 93.4 → 96.1 %, `edge-gone` 58.4 → 95.5 %, `snow20` 19.6 → 95.2 %, `snow40`
16.4 → 95.7 % (looked at: pictures in colour where there were specks), `home-10` (the ridge, with the last two)
84.0 → 94.1 %; none of the 45 two-antenna recordings has fewer, and off they read what they did. PC, demod a second
of signal: 66 → 126 ms at 20 MS/s, 112 → 156 at 40; decode about the same. ctest `weak_signal`: a still scene at
4 dB changes by 6.5 of 255 from picture to picture with the three, 20.6 without; a clean one is the same picture.

**The ridge under the follower** (2026-12-23; `FrontEnd::hand_over` in `demod.cpp`; `kp_replay --follow --ridge`; the
boost at 20 and 40 MS/s). The follower's picture is the better one while it has one (colour, sharp); under that it
has snow where the ridge still has a soft grey picture; and with no signal at all the ridge draws black and white
streaks where snow is what says "no signal". So both are made, the ridge behind the follower: it reads the stream
the follower was given, as late as the follower's output, and its latch is not its own (`Ridge::told`) but the follower's reading of the carrier over the
noise in 10 MHz (`CarrierStrength::db`, as a ratio capped at 6 dB, over 20 ms; measured too while the decoder has no
grid and nothing is followed). In under -1.5 dB, out over 0; not in under -8.5 dB (out of that over -7.7): nothing
there. It looks (spectra and first search, which cost about what the follower does) only under 0 dB, to 1.5; the
follower rests while the ridge is in and the reading under -1.5. The follower's marks go to the decoder as late as
the ridge makes the stream (`Ridge::kDelay`, 109 marks), and none where the ridge's output goes out. At 40 MS/s in
16-bit floats `HalfDemod` hands the stream on in 32-bit ones (`late_r`, `late_q`) where it is wanted.
Measured on `rec/gone-for-good-20` (20 MS/s, both antennas, a signal that fades to nothing over a minute; PC
replay): frame-to-frame change of the follower's picture and the ridge's by the reading: 2 to 4 dB 22 and 19, 0 to 2
dB 28 and 18, -2 to 0 38 and 21, -4 to -2 70 and 34, -6 to -4 106 and 45, -8 to -6 118 and 57; no signal reads -10 to
-11. Lines that find their hsync over the take: off 45.5 %, the follower's three 55.9, with the hand-over 61.4 (the
ridge throughout, streaks and all: 63.1); `rec/far-5770` 11.0 → 49.0 % (looked at: the scene where there was snow,
its levels too bright at first); the other 20 and 40 MS/s recordings read what they did, and with the boost off
all 45 do. PC, demod a second of signal, the follower's three → with the hand-over: where the ridge is never in
(`snow20`, `snow40`, `home-20`, `home-40`) 2 to 8 ms more; `far-5770` (in throughout) 133 → 199;
`gone-for-good-20` 132 → 158 (200 with both always on). Not run live.
Quest 3S (kp_replay on one core at 1.65 GHz, ms a second of signal; combine and demod share a thread: 1000 between
them), the follower's three → with the hand-over:

| | combine | demod | decode |
|---|---|---|---|
| 20 MS/s, the ridge never in (weak 2.4 s) | 150 | 603 → 628 | 840 |
| 40 MS/s, the ridge never in (`home-40` 11 to 13 s) | 300 | 701 → 729 | 825 |
| 20 MS/s, the ridge in (`far-5770`, 2.4 s) | 150 | 479 → 798 (832 in 32-bit floats) | 670 → 535 |
| 40 MS/s, the ridge in (`home-40` 2 to 4.1 s with noise added to a reading of -5 to -8 dB) | 310 | 599 → 832 (1000 in 32-bit) | 677 → 604 |

So at 40 MS/s with the ridge in the shared thread had 1142 to do in 1000 on a Quest, and blocks would have been
dropped there. Since 2026-12-23 demod has a thread of its own (`Radio::demod_analog_loop`, as fpvDROID has it in its
`analog_watch.h`): the DSP thread unpacks and combines (310 of those), the demod thread has the 832, the decode
thread the pictures. The status line has each (`cpu dsp / demod / decode`, `dropped usb / demod / decode`); the
readout's CPU is the busier of the first two, its second DROP the last two together. PC, `kp_sim` on `rec/home-40`
with both antennas and the boost: the same frames, lock and re-phases as before, DSP thread 28 % -> 18 % and 9 % for
demod. Not run on a Quest or a phone: three busy threads on a Quest's three cores (with the USB thread and the
screen's) are what to look at there.
(Before: the follower alone has no grid to follow by on those clips, and little to do.) The 16-bit path's hand-over
(`HalfDemod`) reads the same as the 32-bit one there (lines that find their hsync 32.6 % both, the reading the same).
The
levels are set on one recording of one adapter: a noise floor that is less white (another adapter, 40 MS/s behind
the halfband) may read "no signal" higher or lower than -10 dB, and then kNone wants looking at. ctest
`the_ridge_takes_over_under_the_follower`: a still scene faded to a reading of -5 dB changes by 35 of 255 from
picture to picture with the ridge in, 122 with the follower alone; on a fair signal and on none the ridge is out.
Not taken from fpvDROID: its levels from the camera's own range, its colour that holds, its line clock, its running on
over lost samples (the follower is not told of a dropped block), its demod thread. Not run live.

What the next two assume, and their limits on other hardware: "Dots and brightness bands", at the end.

**Clicks taken out** (2026-12-26; `clicks.h`; `DecoderOpts::clicks`; `kp_replay --clicks`; on with the boost at every
rate). Where noise is for a moment as large as the carrier, the phase goes once round and the discriminator makes a
pulse: a black dot in a bright part, a white one in a dark part. Most came in dips of a few milliseconds, before the
channel filter and the follower are in. Two samples next to each other more than 0.6 of a turn out of line with those
either side are a click, unless the line above and the line below both have it too (a post, by multipath); its six
samples get the middle one of the line above, the line below and what is either side. The stream is 1312 samples late
for it, always. First tried by the envelope, which has to vanish at a click: on carriers with known clicks that found
46 to 80 % of them, two samples 85 to 100 %.
Five PAL takes at 20 MS/s, one antenna, lines that find their hsync (and re-phases), boost without → with: 91.05 → 92.95
% (2 → 0), 91.74 → 93.01 (4 → 3), 94.51 → 96.21 (3 → 0), 95.65 → 96.82 (3 → 0), the strong one 97.55 both. Against
the picture without the noise that was added: 21.8 → 23.2 dB and 24.6 → 24.4 (two ways, two depths of fade), 29.9 →
30.8 at 8 dB, 34.4 → 34.5 at 12. `home-` and `pal-` at 10, 20 and 40 MS/s: within 0.1 dB with noise added, 70 dB and more
or the same without.

**The levels keep their distance** (2026-12-26; `sync_levels.h`). One transmitter's levels slide by 1.7 MHz within every
field (AC coupling: sky over ground), its sync 2.3 MHz deep all the while. In a dip of a few milliseconds one line's porch
or tip was noise, the levels went after it, and a band of the picture came out dark or bright; and out of a hold the two
came too near to each other for good lines to be believed. So the depth is learnt (64 lines), a line off it by a quarter
moves nothing, a good line counts in a hold too, and with the carrier followed the picture is drawn against that depth.
Only drawn: put into the kept levels it lost `gone-for-good-20` 500 to 800 lines a second (the hold finds the sync by them).
And not in a hold without the follower: noise flattens the picture as it does the levels (`home-40`, boost off: 2.7 → 6.4 %
of the rows wrong with it, 2.5 without). Rows in a wrong brightness (two thirds of a row more than 30 of 255 off the
middle of the five pictures around, of both versions), the five PAL takes above, boost on: 0.04 → 0.00 %, 4.0 → 1.1, 3.7 → 1.1, 0.7 → 0.1, 1.0 → 0.3.
`kp_replay` prints that figure beside the lines locked, which say nothing of it.

What the last two and the colour noise by place cost on a Quest 3S (2026-12-26, `kp_replay`, two antennas, one core at
2.36 GHz, the app not running), ms of CPU a second of signal, combine + demod + decode, boost on: main (f9a240b) → colour noise
by place → dots → bands: `home-40` from 12 s 662 → 661 → 681 → 683, `gone-for-good-20` from 22 s 566 → 565 → 589 → 590,
`pal-40` 430 → 435 → 459 → 459. Boost off, main → all: 403 → 404, 372 → 374, 320 → 326 to 342.

**The front end's filters in 16-bit floats** (2026-12-23; `DecoderOpts::half_floats`, on; `kp_replay --no-half` for
32-bit). On an arm64 core with ARMv8.2's FP16 (`half::cpu_has_fp16`; a Quest 3S has it) fpvDROID's 16-bit code runs,
eight values to a register where 32-bit floats are four: the channel filter and the follower's narrower filter at
every rate (`EvenFir`, which is now the channel filter's filter in 32-bit floats too, in place of kepyur's own loop),
and at 40 MS/s the mixer, the halfband and the discriminator as well (`half_demod.h`; not with the ridge, which
reads the 32-bit stream). The decoder's comb in 16-bit floats came after (below). The follower's chain and the combiner
in 16-bit floats came later still (further below). A PC and the web stay 32-bit. Quest 3S, `kp_replay` on a fast core at 1.65 GHz, ms a
second of signal, 32-bit as committed before → 16-bit:

| weak stretch | | combine | demod | decode |
|---|---|---|---|---|
| 20 MS/s (2.4 s) | boost off | 152 | 330 → 245 | 715 |
| | boost on (follower) | 147 | 727 → 612 | 834 |
| | the ridge on the antennas' spectra (20 MS/s, 3c500dc) | 30 | 748 | 571 |
| 40 MS/s (`rec/home-40` 11 to 13 s) | boost off | 300 | 462 → 255 | 720 |
| | boost on (follower) | 300 | 850 → 691 | 825 |

(At 20 MS/s about 58 ms of either gain is `EvenFir`'s 32-bit loop against kepyur's own, the rest the 16-bit one.) The
pictures are the same: on the 40 MS/s stretch 16-bit against 32-bit differ by 0.2 of 255 a frame (median) once both
have acquired, which they do some frames apart. On the PC nothing moves: all 45 two-antenna recordings read the same
lines, off and on. Combine and demod share the DSP thread, so the boost at 40 MS/s on a weak signal is 990 ms a
second of it on a Quest (1150 before): too much for one thread still.

**The comb and the noise filter in 16-bit floats** (2026-12-23; `line_separator.h`, fpvDROID's of its a03c0bb in place
of the one kepyur had, which was its 201f303 with the noise filter hooked in: taken as it is but for the picture's
black and white points and the lost rows, which kepyur's decoder does not have). The separator's passes are written
once over a lane type (`lanes.h`): `Lanes32` on any machine, `Lanes16` on an arm64 core with FP16
(`LineSeparator::make`, by `DecoderOpts::half_floats`; `kp_replay --no-half` for 32-bit), a line being 16-bit from the
pixel grid to its pixels, and the noise filter with it. fpvDROID's separator had also become cheaper in 32-bit since
(its 4765a41), which comes along. Quest 3S, `kp_replay` on cpu2 at 1.92 GHz (the headset awake; not the 1.65 GHz of
the tables above), both antennas, decode ms a second of signal, the comb before -> now in 16-bit (now in 32-bit):

| | boost off | boost on |
|---|---|---|
| 40 MS/s strong (`rec/ab-still`, first 2.1 s) | 485 -> 296 (413) | 507 -> 312 |
| 40 MS/s weak (`rec/home-40` 11 to 13 s) | 562 -> 364 (435) | 647 -> 420 |
| 20 MS/s weak (2.4 s) | 565 -> 356 (445) | 649 -> 415 |
| 40 MS/s, the ridge in (`home-40` 2 to 4.1 s with noise added) | 483 -> 301 (321) | 478 -> 293 |

The same frames and lines that find their hsync in every row. Pictures there, the comb before against 16-bit, boost
on: the strong clip 59.4 dB PSNR, no byte more than 3 of 255 apart; the weak one 60.0 dB, 2. On the PC (32-bit) the
pictures are the ones before to a level (98 to 102 dB PSNR on `ab-still`, `ab-move`, `home-20`, `home-40`,
`gone-for-good-20`, boost off and on) and decode takes 12 to 27 % less (`ab-still` 162 -> 137 ms, `home-20` with
the boost 207 -> 174). Test: ctest `half` (below). Not run live.

**The noise filter on PAL** (2026-12-25). The filter goes by the noise read over the burst, and with PAL's burst read
right (above) that is less: 0.188 to 0.135 of the burst on `pal-20`, 0.116 to 0.026 on flight 110544, where the burst's end
had been taken for noise. Two things follow. PAL's brightness has more noise for that reading than NTSC's, so it has a number
of its own (`kDetailNoisePal`, 1.25; fpvDROID has 0.8 for both): a flat colour at 20 dB keeps 0.41 of its grain in either,
and flat parts of `pal-20` and `pal-40` are as calm as before the new comb (1.49 to 1.47 and 1.76 to 1.70 of 255; with 0.8
1.72 and 2.06). And on a clean PAL signal the filter is off, as on NTSC ones that read the same: flight 110544's flat
parts have a grain of 1.9 of 255 where they had 0.85, which the eye hardly finds in a still.

**Colour noise by place** (2026-12-26; `ColourCells::look`). Weak PAL flights (110613, 110628) had bands of rainbow snow in
short dips. Whether a row's colour is smoothed went by the noise over the burst alone, and there the burst read 0.16 where
the picture had up to 0.4: a signal that comes by several ways is noisy at some brightnesses and clean at others, blanking
among them. So the noise is now also measured in the picture, cell by cell: the lines the comb takes above and below have
the subcarrier the same way round, so that colour cancels in their difference and noise does not. What a cell shows over
0.1 of black to white (in power: its reading squared, less 0.1 squared) counts as its noise, where that is more than the
burst's. A row whose burst is clean is smoothed once a cell of it reads 0.14, where what is over is itself 0.1. No number
in it is a camera's: U and V are in the burst's measure.
Checked against each scene's own clean decode, with noise and with a made second path, on takes of PAL and NTSC at 10, 20
and 40 MS/s, some of them (`pal-10`, `pal-40`, `home-10`, `home-40`, `r3-g15-20`, `r4-g15-20`, `indoor-night`) not looked at
while it was made: with the second path the pixels of plainly wrong colour from one to the next are down by a fifth to three
fifths on PAL and by 7 to 60 % on NTSC. Plain noise: about the same. Clean takes at 20 and 40 MS/s: the same but for busy detail.
The price is colour up to 8 points paler on a noisy signal (11 to 16 at worst, 10 and 40 MS/s PAL by several ways).
`pal-10` is noisy as it is: 9.6 to 7.3 levels off the mean of its pictures, colour at 0.94. Locks and pictures are as many as
before. Decode on the PC takes 0 to 3 % more. On the phone (vivo V2413, 20 MS/s, both antennas, 1.4 s takes, `simpleperf`
cycles, as its clock wanders) combining, demodulating and decoding together went from 936-1025 to 979-1060 million cycles
a second on weak PAL (+3 to 5 %), and by 2 to 2.5 % on strong PAL and NTSC: 21 to 43 million. The sums
over a cell were then made in the comb's vectors, eight 16-bit entries at a time, in `measure` too: 35 to 49 % of the extra
instructions gone (58 to 93 million a second to 33 to 60, on the phone), the pictures the same: at most 1 of 255 apart in
32-bit floats (16 recordings, boost off and on), 2 in 16-bit ones (8), but for three lines of `pal-40` that are right at the
threshold and are smoothed in the one and not in the other. Not measured on a Quest. The green tint of 110544's clouds and the last
faint rings around bright sky are not this: the first is the camera's (both kinds of PAL line agree on it), the second the
adapter's tone at its centre frequency. Test: `noise_at_one_brightness_is_calmed_there_alone`.

**A lock beside the signal** (2026-12-25; `stuck_lock.h`, only with Weak signal boost). In a fade the channel filter and the
decoder's levels can end up beside the signal and hold each other there when it is back: 43 s on a Quest. It takes a signal
that comes by several ways, its sync stronger than its picture: on `rec/pal-20` 22 of 40 fades made with noise (0.3 to 1.3 s)
had no good picture 2.5 s after, on `pal-40`, `r3-g15-20` and `ab-still` none, and without the boost none at all. fpvDROID
3ecd7f4 does it too. Only the filter out and the decoder starting over, both at once, end it every time. So while more than a
fifth of the lines are missing, for 0.25 s in all, 60 ms of the stream go through a second, plain front end and are scored as
acquisition would; at 0.8 both are done. All 160 fades on the four recordings are then back within a second. Steady noise of 2
to 16 dB on five recordings, 40 runs: four resets, each with more lines found after. 25 recordings and five flights, boost off
and on: the same pictures, bit for bit. How even the carrier's envelope is was tried first and does not do: such a signal's is
as ragged as noise. Test: `a_fade_leaves_no_lock_beside_the_signal`.
Flown once (Quest, 20 MS/s, PAL, some five fades to -5 to +3 dB): no long loss, and one reset, locked again in 64 ms, with
the filter already out, so not this fault. The fault itself has not been seen live with the fix.

**The comb on a grid of 1.5 samples a pixel** (2026-12-25; fpvDROID's ac388bc, `line_separator.h` as of its 3ecd7f4). A line
of 720 pixels is 54 us, 1080 samples at 20 MS/s, to the digit (54.10 us before). So a line needs two sets of
resampler weights in place of one a pixel, and the colour and what goes with it are kept at every second pixel, in the
colour cells and the noise filter too. The grid is right for 20 MS/s and 720 pixels alone, which are constants now
(`video_std.h`; `DecoderOpts::width` is gone, and `kp_replay` takes 10, 20 and 40 MS/s only). Not taken: the comb over
frames, PAL's own white, the black edge lines and the new Smooth lines. ARM instructions (qemu, M a second of video, one
antenna): the comb 643 -> 320 on `rec/pal-40`, 650 -> 330 on `rec/home-40`, its colour cells 208 -> 154. Decode on the PC,
ms a second, boost off / on: `home-20` 128 -> 87 / 135 -> 95, `ab-still` 127 -> 86 / 130 -> 92, `home-40` 136 -> 93 /
146 -> 104, `pal-40` 134 -> 93 / 160 -> 115. 90 stretches of 25 recordings and three seconds each of five PAL flights: as
many pictures, locks and losses as before in all.
*Where the burst is read* is by the standard. fpvDROID's 5.55 to 7.2 us after the hsync reads every NTSC recording's burst
right, but the PAL recordings' runs from 6.0 to 7.5 us, and came out at 0.85 of its size: colours a sixth too strong. PAL's
is read from 6.0 to 7.4 (1.00 on the clean flights; 0.97 before the port). Test: `a_bursts_edges_are_no_noise`.
On a Quest 3S, ms a second, boost off / on: strong PAL at 40 MS/s 255 -> 179 / 309 -> 233, weak NTSC at 40 336 -> 254 /
357 -> 277, weak NTSC at 20 297 -> 212 / 328 -> 248. Live there five minutes with PAL; the colours were not compared live.

**The follower's chain and the combiner in 16-bit floats** (2026-12-23). Two more stretches of the stream stay in
16-bit floats on an arm64 core with FP16, both off with `kp_replay --no-half`:

- *The carrier follower, from the turning back to the output* (`CarrierTrack::turn_back16`, kepyur's own; then
  `EvenFir::run16` and `half_demod.cpp`'s discriminator, shared as `discriminate_halves`), at 20 and 40 MS/s. The
  strength's measure and the line's frequencies stay 32-bit: they add up many small products. The angle is the phase's
  top 16 bits, folded to a quarter turn while they are whole numbers, so right to 4e-4 rad. At 20 MS/s the stream
  comes to the follower in 32-bit floats and is made 1 / 32 as large on the way in (`scale16`), as `HalfDemod` has
  it at 40, so that the discriminator's products fit.
- *The combiner at 40 MS/s* (fpvDROID's loop, `combine_half.h`, on kepyur's `Combiner`: `process()` of the ADC's
  integers, `halves()`): the bank's words go to four arrays of integers (`unpack_both`, fpvDROID's), are combined
  into 16-bit floats and reach `HalfDemod` as they are (`FrontEnd::demod_halves`). The weights are worked out as
  before, in 32-bit. Only where nothing else wants the samples as 32-bit floats (`Radio::watch_analog`): Combine (not
  Best), the chip tuned 5 MHz or more beside the carrier (the blind spot repair is off there and the gain's pick
  held) and no recording (the live SNR takes the few samples it needs of either: `live_snr.h`); a bank that is not a
  multiple of 8 samples goes the 32-bit way. The two kinds take turns freely.

Quest 3S, `kp_replay` on cpu2 at 1.65 GHz, both antennas, ms a second of signal, b955e37 -> the follower's chain ->
the combiner too:

| 40 MS/s | combine | demod |
|---|---|---|
| weak (`rec/home-40` 11 to 13 s), boost on | 310 -> 300 -> 234 | 750 -> 653 -> 626 |
| the same, boost off (b955e37 not run: no follower there) | 306 -> 224 | 262 -> 218 |
| strong (`rec/ab-still`), boost on | 300 -> 298 -> 235 | 217 -> 227 -> 184 |
| the ridge in (`home-40` 2 to 4.1 s with noise added), boost on | 306 -> 308 -> 240 | 835 -> 825 -> 787 |

(At 20 MS/s, the weak 2.4 s with the boost on, the follower's chain alone: demod 323 -> 285 at 2.36 GHz, where the
40 MS/s weak stretch is 368 -> 332.)

The pictures, checked on the Quest (a PC does not run any of this). The follower's two chains on the same samples
(a build that runs both, 78 to 115 M samples of each of `home-40` 8 to 14 s, `home-20` 8 to 14 s, `gone-for-good-20`
24 to 32 s): where it reads over 5 dB they are 0.001 to 0.007 MHz rms apart (the output's own swing is 0.9 to 1 MHz);
under 0 dB 0.04 MHz, most of it from 2 to 4 samples in a million that are a whole turn apart (which way round a
sample of no size the phase is taken to go, which is noise in either); and the two outputs' own rms is the same to
0.06 %. As pictures, with the boost on, the 16-bit chain's against the 32-bit one's are 0.14 to 0.32 of 255 apart
(mean; `home-20`, the 20 MS/s stretch, `home-40`) with the same lines locked, where +-0.003 MHz of noise added to
the 32-bit chain's output moves them by 0.23 to 0.50. How many frames a decoder draws of a stretch with no signal in
it jumps by itself (`gone-for-good-20`: 460 with the 32-bit chain, 476 with the 16-bit one, 475 and 479 with the
noise); on the ridge clip the 16-bit chain drew 86 for 119, in its second second at 5 % of lines locked, not traced.
The combiner in 16-bit against 32-bit: the strong clip 54.0 dB PSNR (99.7 % of bytes within 2, the most 26), the
weak `home-40` stretch with the boost on the same frames and lines locked, 0.50 of 255 apart. The radio's own part
(the words unpacked, the queue's blocks) is not run by `kp_replay`: `unpack_both` gives `Radio::unpack`'s numbers on
random words (a one-off under qemu-aarch64), the rest is built for the Quest and not run live.

Test: ctest `half` (`scripts/test-half.sh`, `native/tests/half_tests.cpp`) builds the arm64 code with the NDK and runs it
under `qemu-aarch64` (both from `shell.nix`; skipped without them), 16-bit against 32-bit on the same samples: the
combiner 0.97 ADC steps apart at most; the front end at 20 and 40 MS/s, strong and weak with the boost, 0.0008 to
0.0033 MHz rms, and its pictures (the comb, the noise filter) under 0.06 of 255. Not in it: `unpack_both` and the queue,
and the ridge in.

Diversity **Best** (`kp_live --antennas best`, `kp_replay --select`; debug: `--es diversity best|combine`, and
`--ei antennas 1` for antenna A alone, which the settings no longer offer) receives on one antenna at a time,
for about one antenna's CPU: the cleaner one (the combiner's select mode: its sums over an eighth of the
samples, a change of antenna carries the carrier's phase through, so it is free). The status then has
`ant_active` (0 = A, 1 = B) and the readout marks that antenna.
Measured on this PC (2026-12-01): analog, combine 58 ms per second of signal, best 16 ms; `ab-move` frames of
600: A 489, B 558, best 584, combined 585, and with noise added best gets about a third of what combining adds
over the better antenna (348 against 315 and 413); picture noise on the still take with noise added: combined
2.0 to 2.3 dB cleaner than the better antenna, best 0.1 to 0.5 dB. Not measured on a phone or a Quest.

While watching with both, the app's label ends with `A x B y dB` (status `ant_snr_db`): each antenna's carrier
over its noise as the combiner measures it, mean power over mean power for the last second. Combining at 20 and
40 MS/s it is `AntennaWeights`' reading (the carrier's band over the noise beside it, as powers over the whole
stream): `rec/ab-still`, a clean signal, reads 25 to 31 dB, a weak one what it read before to within 1 to 5 dB. Best, and
combining at 10 MS/s, have the reading before, which is for telling the antennas apart and seeing a fade, not a CNR
to quote: a clean signal on the bench reads 12-14 dB (the video's fast edges are not constant in amplitude after
the receiver's filter and count as noise), the moving take 6-10 dB (A) and 8-12 dB (B), the still take with noise
added to 8 dB CNR 4-6 dB. (The apps' 15 dB line for a weak signal, `WEAK_DB_ANALOG`, was a first guess against the
reading before and is not looked at again.)

```sh
build/desktop/kp_live --watch 5769 --antennas 2 --record 5 rec/take   # rec/take.cs16 + take-b.cs16 + take.json
scripts/antennas.sh rec/take.cs16          # antenna A alone, B alone, both combined: frames and lines locked
build/desktop/kp_replay rec/take.cs16 --b rec/take-b.cs16 --frames | ffplay ...
ctest --test-dir build/desktop -L kp       # the combiner's self-check (ninja -C build/desktop kp_combine_test first)
```

Measured on the PC (T3U Plus, R4 NTSC VTX, 2026-11-30; `scripts/antennas.sh`):

| take | antenna A | antenna B | combined |
|---|---|---|---|
| 10 s, VTX moved around | 489 frames, 3 lock losses, 89.4 % lines | 558, 0, 91.9 % | 585, 0, 95.8 % |
| 5 s still, + noise to 8 dB CNR (`--cnr 8`) | 233, 2, 0 % | 268, 0, 92.4 % | 295, 0, 96.0 % |
| the same at 6 dB CNR | 211, 4, 0 % | 247, 5, 0 % | 285, 0, 94.4 % |

On these adapters antenna B does not lead A (0.4 samples or less; `Combiner::kLeadNs`). The combiner costs
half as much again as the demodulator (61 ms per second of IQ on a Ryzen 9 7900). Not yet measured on the phone.

## Dots and brightness bands: assumptions and limits

What the two repairs assume, and where they stop working. How they were built and measured: "Clicks taken out" and "The
levels keep their distance", above.

**Tried on recordings and simulated signals only (2026-12-26), not live. The speed is measured on a Quest 3S, not on a phone.** The recordings are
about one kind of NTSC transmitter (sync depth about 1.15 MHz) and one or two of PAL (2.1 to 2.3 MHz), all received with
RTL8812BU adapters.

### Black and white dots (`native/dsp/clicks.h`)

On with Weak signal boost only, then on strong signals too. A noise spike is found by its jump, over two samples, and
filled with the middle value of the line above, the line below and what is beside it.

Assumes:

- Real detail jumps less than a noise spike. The limit is fixed: 0.6 of a turn, measured on carriers with known spikes.
- The lines above and below look much like this one.
- What both of those lines have too is real (a post, an edge), and stays.

Limits:

- **Black to white of more than 6 MHz**: bright details up to 0.2 us wide that are on one line only are taken out, on a
  clean signal too. Simulated: all of them stay at 6.0 MHz, none at 6.5. The widest camera measured has 4.8.
- Dense dots are thinned out, not gone: the lines they are filled from have dots too.
- Behind a narrow channel filter most spikes are too smooth to be found (52 % found at +-3.5 MHz, 12 % at +-2.8).
- The picture comes one line (0.07 ms) later, and it costs 20 to 24 ms of CPU a second of signal on a
  Quest 3S (3 to 6 %), about 10 on the PC.
- After one kind of simulated fade (ctest `a_fade_leaves_no_lock_beside_the_signal`) the picture is back after 1.0 to
  1.4 s instead of 0.7 to 0.9. Not seen in 48 fades made on two recordings.

If a wider transmitter turns up: make the limit follow the sync depth, which the decoder now learns.

### Dark and bright bands (`native/dsp/sync_levels.h`)

Always on; most of the gain is with Weak signal boost. The distance between a line's two reference levels (sync tip and
blanking: the sync depth) is learnt, and a line that does not have it no longer moves the brightness.

Assumes:

- The transmitter's sync depth stays the same, however much its levels drift or jump together.
- The signal is good enough for the depth to be learnt: 64 lines (4 ms) after the levels have settled. It is learnt anew
  after a lost lock, or when 64 lines in a row are more than 25 % off it. (15 and 35 % gave the same result.)

Limits:

- With the boost off, a signal held through a fade is drawn against its own levels, as before: noise flattens the picture
  as well as the levels, and the learnt depth would leave it too flat.
- Deep fades still have some bands, and single pictures can be worse (4 of about 1960).
- A transmitter whose sync depth itself changes with the picture has not been tried.

Simulated, boost on, dips of 3 ms: sync depths of 0.8 to 3.5 MHz, drifts of 0 to 1.3 depths a field, NTSC and PAL. Fewer
rows in a wrong brightness in 47 of the 48 cases. The other: 3.0 MHz, PAL, no drift, 1.5 -> 1.7 %. The weakest result: 3.5
MHz without drift, 4 to 5 % still wrong (6 before).

### Checking other hardware

Record it flying until the picture breaks up, then compare:

    kp_replay rec.cs16 --undc --boost

(`--b rec-b.cs16` for the second antenna.) It prints the lines locked and the rows in a wrong brightness. A camera that turns fast
raises the second number a little.
Tests: `clicks_go_and_posts_stay`, `a_weak_picture_has_fewer_clicks`, `the_marks_wait_for_the_clicks_repair`,
`short_dips_leave_the_brightness`, `another_sync_depth_is_learnt`,
`a_weak_signal_keeps_its_contrast_without_the_boost`. The simulations of other hardware above are not among them.

## Analog Auto gain: how its numbers were chosen

The rule is in `native/radio/analog_gain.h`, with the hardware measurements behind each number: the receiver's
noise at each gain, the limiter's ceiling, the colour it costs. This section keeps what the test traces gave for the
choices between candidate numbers (PR 95, December 2026). The traces are `native/tests/gain_tests.cpp`:
`kp_gain_tests --show` prints each one's steps and its time too low and too high. The figures are as measured
then, and a change to the traces or the rule moves them.

### The quick step up (kUpReadings, 0.15 s)

A strong signal with short dips steps up with each of them, and the rung above then has it over the ceiling until
the wait down has run. On the tests' model with 25 dB dips of 0.3 s:

- a dip every 6 s takes 2 steps a dip (the wait down backed off to kDownMaxMs: over the ceiling 4 s of every 6);
- a dip every 3 or 4 s holds the gain a rung too high (each dip starting the wait down again: over the ceiling some
  90 % of the time).

That is colour noise, never a picture left at a low rung. A wait of a second there took 1 or 2 steps in all, but
stepped up 0.85 s later on the laps and swings. The user kept 0.15 s (2026-12-13).

### The up line (kUp, 50 counts)

A higher line keeps more fade margin at a lower rung, but the glance already gives a collapse its step. On the test
traces a line of 70, 100 or 140 cuts no time too low and only adds steps and time over the ceiling:

- a strong signal (+9) with 20 dB fades: 24 steps and 86 s over the ceiling in 2 min at 70, against 1 step and 1 s
  at 50;
- a level swinging -8 / +8 dB (at 100): 4 to 50 steps in 10 min, against 1.

### The wait down (kDownMs 1 s, kDownMaxMs 4 s, kBounceMs 5 s)

Against the 3 s that doubled to 48 s (30 s to count as held), on the test traces:

- 55 % less time over the ceiling (2125 -> 961 s on the 79 traces of the rule);
- the same time too low (0.4 s: the chip's late writes and the glances);
- twice the steps (153 -> 326: passes, laps, swings and strong signals with deep fades step where they waited).

The candidates around it:

- 0.5 s takes another 9 % off the time over the ceiling for 5 % more steps (6 to 8 for the laps, against 4 to 5);
- 2 s keeps 28 % more of it;
- a ceiling of 8 s has 11 % fewer steps and 1 % more time over it, one of 2 s steps for every lap;
- 10 or 30 s to count as held keep 7 or 19 % more.

## The analog decoder

fpvDROID's (`third_party/fpvDROID`, v1.3.1), its Weak signal boost too, in place of ours since 2026-12-28; not flown yet. The
submodule stays as it is. `native/layered/module.cmake` puts `layered/patches/*.patch` on a copy of its `native/dsp`, in the
order of their names, and builds that with `kp` renamed to `fpvdroid`, so that both decoders can be in one program.
`layered/analog_decoder.h` is all the rest sees of it, and has what is ours around it: 10 MS/s brought up to 20 (`dsp/seam.h`),
the repair of dots (`dsp/clicks.h`) and the check for a lock beside the signal (`dsp/stuck_lock.h`), both with the boost, and
the DVR's notes (`dsp/field_notes.h`). The antennas are combined by ours (`dsp/combine.h`).

**To a newer release:** check the submodule out at it and configure. A patch that does not apply stops the build: mend it or,
if they have taken the change, delete it. Then `ctest -R 'patches|layered'`, `ctest -R half`, their own tests with the patches
and `layered/their_tests.patch` on a checkout of theirs (cmake on its `native/dsp`), and against the decoder in use
`scripts/decoder-compare.py`, `--grade` too, and `scripts/dvr-score.sh`.

Measured on a PC, 1.5 to 2.6 s a run, with Weak signal boost ("as it comes": no patch; `scripts/decoder-compare.py`):

| Lines locked, mean (worst) | Ours | fpvDROID as it comes | With the patches and ours on top |
|---|---|---|---|
| PAL 20 MS/s, noise added (15 runs) | 97.6 % (96.7) | 81.8 % (15.9) | 97.7 % (96.5) |
| PAL 40 MS/s, noise added (9) | 92.3 % (81.4) | 90.5 % (78.8) | 93.2 % (85.8) |
| NTSC, noise added (12) | 95.1 % (91.2) | 94.7 % (88.5) | 95.0 % (90.0) |
| Weak, two antennas (7) | 93.5 % (87.9) | 92.7 % (87.7) | 93.5 % (88.9) |
| Very weak, two antennas (10) | 54.6 % (22.4) | 20.4 % (0.3) | 19 to 23 % (0.0; it locks or not by chance) |
| 10 MS/s (5) | 95.5 % (89.3) | does not take it | 89.3 % (58.7) |

- After a fade the picture is back in 0.11 s on average, 0.47 at worst (ours 0.09 and 0.31; as it comes 0.82 and 1.60).
- CPU on a PC with the boost on: PAL at 20 MS/s 1 % more than ours, 10 MS/s 5 % more, all else 9 to 19 % less. With it off: PAL at
  20 MS/s 6 % more, 10 MS/s the same, all else 6 to 13 % less. (Without the notes.)
- With the boost off as many lines are locked as with ours, to 3 % (PAL 20 MS/s with noise 89.2 for 91.3, PAL 40 70.4 for 67.6).
- **Very weak signals have no picture** where our ridge demodulator has one (far-5765, far-5770). Given up on purpose.
- **At 10 MS/s a weak signal is lost earlier**: home-10 from 9 to 13 s has the picture under the noise (-1 to -19 dB) where
  ours has it over (2 to 8 dB). Auto comes down to 10 MS/s only where the USB link cannot carry more. fpvDROID's carrier
  follower is on there: at every start where that made a difference more lines were locked with it than without.
- **The patches**, each with a test that fails without it (ctest `patches.`, `layered.`, `layered_notes.`; 11 by the build;
  those of 1 to 6 are our own decoder's tests of the same things):
  1. the sync's depth is learnt, and the channel filter goes by it;
  2. three numbers of `colour_cells.h`, three times theirs (#60);
  3. colour noise by place (#64). Unlike ours, noise counts at a place where two rows running show it: one torn line had the 7 to
     12 rows after it smoothed on a clean signal (3.5 levels off for 2.4 in NTSC, 3.1 for 1.9 in PAL). On weak recordings it
     costs 0 to 6 % more change of the colour from frame to frame;
  4. torn rows, and rows drawn, counted with Hold torn lines off too, for the yellow warning (#63);
  5. a wrong field rhythm is unlearnt (67 fps on PAL, #60);
  6. the noise filter's own number for PAL (#60);
  7. brightness, contrast and saturation (#50);
  8. facts of each row, of which `layered/analog_decoder.cpp` makes the DVR's notes (`dsp/field_notes.h`, #68);
  9. PAL's burst read from 6.0 us on, where the one PAL camera we have has it at full size;
  10. where the carrier goes, told to whoever places the stream's centre;
  11. samples taken where they lie, whoever keeps them;
  12. the colour the adapter's 10 MHz channel takes, given back at 10 MS/s (`filter_colour.h`, as ours). Without it `home-10`
     had 1.48 times the colour of ours and `pal-10` 1.09, with it 1.00 and 0.98; 20 and 40 MS/s are the same to the byte. With
     the carrier 1 MHz off the channel's middle a test signal has 0.74 to 0.9 of its colour, ours likewise. Our lower size for
     the colour killer there is not needed: theirs lets smaller bursts through (`pal-10`, the weaker antenna alone: no picture
     with an eighth of its rows grey, where ours had 5 % and before that 85).
- **On an arm64 core** it counts in 16-bit floats at 20 and 40 MS/s, 10 MS/s is brought up in 32-bit ones. Against 32-bit
  throughout the pictures are 0.12 of 255 apart at most on the mean (0.23 with contrast and saturation at 100), and no
  reading for the notes differs (ctest `half`: 10, 20 and 40 MS/s, 20 and 5 dB, boost on and off, the sliders at both ends).
  ARM instructions, counted in an emulator over 0.4 s of six takes, one antenna and two, boost on and off, with notes and
  without: 14 % fewer to 3 % more than ours, most of them fewer. 
- **On a Quest 3S**, `kp_replay` on one core (2026-12-28, headset worn; the clock not caught, the same in every run by the
  combiner's constant 112 ms, and 2.36 GHz at most), ms a second of signal, old > new, two runs each (home-40 with two
  antennas: one), with the notes as while recording:

  | | demod | decode | all, with combine |
  |---|---|---|---|
  | `ab-still`, one antenna, boost off | 95 > 98 | 174 > 161 | 269 > 259 |
  | `ab-still`, two, boost on, notes | 142 > 105 | 189 > 171 | 443 > 387 |
  | `home-40` from 8 s (weak), one, boost off | 126 > 142 | 234 > 210 | 360 > 352 |
  | `home-40`, one, boost on, notes | 391 > 344 | 242 > 218 | 634 > 563 |
  | `home-40`, two, boost on, notes | 310 > 288 | 237 > 216 | 659 > 615 |

  Less in each of the 12 combinations, 2 to 13 %. At the 1.65 GHz the headset caps that core at, the heaviest thread would
  have 490 of its 1000 ms at most. Not measured: a phone, 10 MS/s on a device, and how long a new front end takes to make
  there (4 ms on a PC, on the demod thread, whose queue holds 26 ms at 40 MS/s).
- **The scan** checks channels with it: 1008 starts on a carrier in 66 takes, found 435 for 434, with a picture 435 for 434, in
  colour 433 for 434; none in 60 of noise. One check alone 6.7 ms for 7.7 on a PC.
- **Two antennas:** fpvDROID wants to know that a stream is combined, to leave the adapter's lines alone. Told so, with our
  combiner, the weakest take lost 8.2 +- 2.4 points of lines locked and five others changed by nothing (143 starts), so it is not told.
  That is for 32-bit samples: with 16-bit ones (arm64, 40 MS/s off the centre, not recording) the lines are left in, as our
  decoder before left them. What that costs on a device was not measured.
- **Enhance** on its recordings (`scripts/dvr-score.sh`, 36 clips made weak, 4 s each, against `OLD=1`; 2026-12-28): of the
  carrier over the noise the notes say the same cell by cell, so its table stays as it was fitted. Where there is a picture (the cleanest
  40 % of each clip) it gains as much as before: 2.35 dB for 2.36, SSIM 0.090 for 0.082. Over whole clips 2.6 dB for 3.4 and
  SSIM 0.094 for 0.091. The dB are lost where there is only snow: against levels held from better times it is drawn some 60
  levels darker than ours was (`home-10`), and in many clips the recording is the better one before it is enhanced. With the
  boost on, home and indoors, the enhanced picture is 1 to 5 dB worse, most at 10 MS/s: the ridge held those longer.
  `home-10` with the boost off lost 3 dB too, where no ridge was: snow again.
- **PAL at 10 MS/s has more colour noise**: on `pal-10`, one antenna, boost off, the colour of a still place moves 1.7 times as
  much from picture to picture as with ours (3.9 levels for 2.3), its mean is the same. At 20 MS/s it moves a little less than
  with ours, and NTSC at 10 the same. Not looked into.
- With 2 and 3 the colour of a weak signal with two antennas changes 0.97 to 1.12 times as much from frame to frame as ours
  (8 starts, 6 recordings; 1.5 to 1.7 times without them). The picture over its noise is 0 to 1.2 dB under ours there.
- Colours after lost samples stay right without a patch: their decoder counts the lost samples in (`patches.missing_samples_...`).
- fpvDROID's own tests pass on the patched decoder, 237 of 237 (again with all twelve, 2026-12-28), with two expectations changed (`layered/their_tests.patch`):
  torn rows are counted with the switch off, and after a change of the light the colour is 0.89 of the way there by the second
  field, not 0.91. To run them: v1.3.1 with `patches/*` and that file put on with `patch -p1`, then cmake on its `native/dsp`.
- **PAL is brighter than with ours**, 1.08 to 1.12 times (pal-20, pal-40, pal-10: one camera): they have PAL's own white, 700 mV
  over a sync of 300, where ours has NTSC's. Kept. The colour's strength is 0.96 to 1.09 of ours, NTSC's 1.00 to 1.01.
- **With the boost off a weak signal loses contrast** that ours keeps: 113 of 153 levels between dark and bright at -2 dB, 141 at
  1 dB, 152 at 4 dB (ours at -2 dB: 150). With the boost on it keeps all of it. (Made signal, NTSC.)
- Outside the decoder, so not affected: Stabilize, the scan's pictures and spectrum, the live signal reading, our combiner.
- Holes inside a bank are not taken. A stuck lock makes a new front end, which forgets the levels it had learnt; the counts
  go on (`layered.a_fade_leaves_no_lock_beside_the_signal`), or the picture is called torn for half a second.
- Not tried: live reception, a phone, the browser, a flight; other cameras than those of the recordings.
