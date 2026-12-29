# Changelog

## Unreleased

- **The web app has the phone's HUD**: antenna bars beside the picture with the dB at their end, larger channel, fps and
  latency. Drag it to any of the picture's four sides, or move it with the arrow keys once it has the focus. It is
  half the phone's size, larger in small windows so that it can be read; there it lies partly over the video. With several windows each has its own and they move together; the
  small ones beside a focused window have none. With one window open the computer's battery is in the top right corner.
  Settings → Link status → Position is gone; the HUD starts where that was set. The Stats button is now HUD (key H);
  Stats moved to Settings → About → Developer tools (key S still works). Tried with a simulated adapter only.
- **A soft warning glow in the web app** in place of the stripes: it comes in from the window's edges, over the video. Yellow
  (a poor picture) pulses as red does. Tried with a simulated adapter only.
- **Brightness, contrast, saturation and 16:9 in the web app**: Picture, among the buttons, opens sliders over the video. Drag one
  sideways: only that one shows while you do. Click beside them, or press Esc, to close them. Each
  window has its own and they are kept for the next start; a window you add starts plain. Not yet tried on a live picture.

## v0.3.0 — 2026-12-28

- **Record your flights** (phone): tap REC at the top of the live picture; it shows for how long it has been going. Menu →
  Recordings plays, shares and deletes them, and they are in DCIM/Kepyur for every other app. If the phone kills Kepyur in
  mid-flight the video is finished at the next start. Quality is in Settings → DVR. Tried on one phone, live for up
  to 17 minutes.
- **Recordings repair themselves** (phone): while you are not watching, Kepyur makes a second, cleaner video of each
  recording: noise and torn spots are filled from the frames around them, using what the decoder knew of the signal. It goes on
  where it was if Android closes the app. Or tap Enhance on a recording. Compare plays the original and the enhanced
  video side by side, always at the same picture.
  Turn it on in Settings → DVR → Auto enhance, older recordings are done too; originals can be deleted once they are
  enhanced. Some phones stop it while the screen is off: Android asks once whether Kepyur may go on. A
  notification shows how far it is. Tried on one phone.
- **Recording on the Quest too**: raise a hand and pinch the red dot at the right end of the strip by the picture; the time shows beside it while it
  records. Recordings is in the menu window, next to the settings, with the player, Enhance and Compare. Enhancing there is by hand
  only. Tried on a Quest 3S at a desk, live for up to 5 minutes, not on a flight.
- **Smoother, better exposed picture** (phone, Quest and web): slanted edges no longer look like stairs and the picture no longer
  shimmers up and down, and black and white follow your camera: a bright sky keeps its detail, a dull picture gets more
  contrast. Always on. Recordings and Enhance have it too. Tried on recordings, and for about two minutes live on a Quest 3S
  with one PAL camera. Not tried with an OSD, on a flight, or live on a phone or in the web app.
- **A new analog decoder** (phone, Quest and web): fpvDROID's, with our changes on top. In a bench
  decoding took 9 to 14 % less processor time than before on a Quest 3S and 6 to 19 % less on one phone, the smoother
  picture included. PAL pictures are 8 to 12 % brighter, and a signal that drops into noise gives dimmer snow. Weak
  signal boost is fpvDROID's too: on a signal so weak that it used to go soft and grey you now see snow, and at 10 MS/s
  a weak signal is lost earlier and PAL's colours are noisier. Tried live with one PAL camera: a 3.5-minute flight on a Quest 3S,
  and one phone on the ground. Not tried live: NTSC, and the web app.

## v0.2.0 — 2026-12-26

- **See who is on a channel before you pick it** (phone, Quest and web): each channel the scan finds shows a picture from
  its camera, a new one on every pass, dimmed when it is old. Tried on recordings, not live.
- **Low band scans the low band only** (phone, Quest and web): it used to add it to the main one. Off, the scan takes the
  main band only, and a switch takes effect at once. It is remembered, and an empty list tells you when it is on.
- **No more rainbow snow on a weak signal** (phone, Quest and web): in short dips parts of the picture filled with specks of
  every colour, because the decoder judged the colour's noise at the edge of each line only. It now looks in the picture
  itself, and smooths the colour just where it is noisy. PAL and NTSC, all sample rates. Colours are a little paler there.
  Tried on recordings of several cameras, not live.
- **The yellow warning sees a torn picture** (phone, Quest and web): with Weak signal boost on it did not come however bad
  the picture was, as it went by the sync alone, which the boost cleans up. It now also comes when more than 15 % of the
  picture's lines are torn for half a second. Set on recordings, not flown.
- **Fewer black dots on a weak signal** (phone, Quest and web, with Weak signal boost on): when the signal drops for a
  moment, noise painted black dots in the sky and on roads, and white ones in dark places. They are now found, and filled
  in from the lines above and below. Dense noise is thinned out, not gone. The picture comes a line (0.07 ms) later. Tried
  on recordings, not live.
- **Fewer torn lines where radio data goes missing** (phone, Quest and web, with Weak signal boost on): each gap left a few
  lines of the picture shifted sideways. Tried on recordings, not live.
- **Fewer dark and bright bands on a weak signal** (phone, Quest and web): with a video transmitter whose signal moves
  with the brightness of the scene, a short dropout left a band of the picture too dark or too bright. Bands are down by
  about 70 to 80 % on recordings of one, with Weak signal boost on. Tried on recordings, not live.
- **Walk around with the room on** (Quest): leaving the headset's boundary no longer minimizes the app while your room
  shows, however faint: get up, change the battery and come back. With the room off the boundary works as before. Tried
  on a Quest 3S.
- **Resize the picture by its corner** (Quest): point at a corner, pinch and drag. It grows and shrinks from its middle,
  with the HUD around it; the strip's handle still sets the distance. The size is kept for the next start.
  It can look smaller than before (15° wide, was 25°) and go farther away
  (10 m, was 7). Tried on a Quest 3S.
- **The bottom of the picture is easier to point at** (Quest): the line from your hand points 10° lower, so the hand can
  stay higher. Tried on a Quest 3S.
- **Moving the picture and setting its distance feel right** (Quest): stretch your arm straight out with the handle
  pinched and the picture goes straight away; it used to climb at an angle. Pull in and it comes back, sideways, up or
  down it moves with your hand, and it can do both in one go. The distance answers at once and evenly, near and far.
  Tried on a Quest 3S.
- **The picture stays where you see it when it starts to follow your head** (Quest): the strip's button used to put it back
  where it was the last time it followed. If you look away from it, it comes to that side of your view.
- **A picture kept in place stays there** (Quest) when you cross the boundary with the room off and come back. Holding the
  Meta button no longer brings it in front of you: use the strip's button. Not yet tried on a headset.
- **With Weak signal boost on, the picture comes back after a fade** (phone, Quest and web): where the signal reached the
  antenna by several ways at once (indoors, behind walls), the decoder could stay locked beside it once it was good again,
  43 seconds in one walk with a Quest. It now looks at the plain signal while lines are missing, and starts over when
  that is fine. Of 40 fades made on such a recording 22 had no good picture 2.5 seconds later, now all have within one.
  Tried on recordings; one flight with a Quest went well, but the fault itself did not come up in it.
- **No more 67 pictures a second from a 50 Hz camera after a fade** (phone, Quest and web): the decoder could learn a wrong
  rhythm of the fields while the signal was bad and never drop it, and then drew four fields for the camera's three on a
  perfect signal, until the stream was started again. Three good vertical syncs in a row now put it right. Seen twice on
  a Quest with PAL. Tried on every rhythm it can learn wrong and on recordings, not live.
- **The analog picture takes less CPU** (phone, Quest and web): the comb filter, which tells colour from brightness, does
  the same with half the work. The decoder takes 22 to 30 % less time on a Quest 3S. The picture looks the same; a PAL one's
  colours are 3 to 4 % paler, which is nearer to what the camera sends. Ported from fpvDROID. With
  Weak signal boost, a clean PAL picture is no longer smoothed: its noise was read too high before. Run live on a Quest,
  not on a phone or in the web app.
- **Reading the signal strength holds the video up less** (phone, Quest and web): twice a second it kept the radio's
  thread busy for some 30 ms on a Quest 3S at 40 MS/s, while blocks of the video piled up behind it and some were thrown
  away. It is now a little work in each block, about a twentieth in all, and reads the same to about half a dB. A PAL
  recording played as a 40 MS/s watch on a Quest 3S: up to 23 blocks lost in five of six runs before, none in six now.
  Live on the Quest, PAL at 40 MS/s with both antennas: none lost in the decoder in seven minutes. Not tried live on a
  phone or in the web app.
- **PAL keeps its colour on a weak signal** (phone, Quest and web): it went grey as soon as the sync got noisy. On the two
  weakest of five recorded PAL flights a half and two fifths of the picture were grey; now 5 and 7 %. A noisy NTSC picture
  has less colour noise and fewer bands of wrong colour, and is a little paler at times. Ported from fpvDROID. On a Quest
  3S the decoder takes half as much CPU again on weak PAL, which was grey before (0.19 to 0.30 of a core), up to 11 % more
  on weak NTSC, and about 1 % more on strong PAL. Tried on recordings, not flown.
- **No more false yellow warning** (phone, Quest and web): after a short stall one fps reading could come out above the
  camera's own rate, and a good picture then counted as slow, in yellow, until the next lock. Not yet tried on hardware.
- **Picture in picture on the phone**: press Home while watching and the video goes on in a small window, with the glow and
  short messages. Tap it to go back; plugging the adapter in also does. Tried once on a phone.
- **The phone has the Quest's HUD**: antenna bars beside the picture with the dB at their end, larger channel, fps and
  latency. Drag it to any of the picture's four sides: outlines show where it can go. At the top and bottom, and beside a
  16:9 picture, it lies over the video. The Stats are opposite it, and the phone's battery is in the screen's top right
  corner. Settings → Link status → Position is gone; the HUD starts where that was set. The Stats button is now HUD, which
  shows or hides it; Stats moved to Settings → About → Developer tools. Tried on a phone, not flown.
- **A soft warning glow on the phone** in place of the stripes: it comes in from the screen's edges on all four sides, and
  so lies over the top and bottom of the video. Yellow (a poor picture) pulses as red does.
- **Brightness, contrast, saturation and 16:9 on the phone**: tap the video, then Picture, and sliders open over it. Drag
  one sideways: only that one shows while you do, and the video changes with it. Tap beside them to close them. All of
  it is kept for the next start. Not yet tried on a phone.
- **The app is there without the adapter** (phone and Quest): with none plugged in it shows static, the red glow and
  "Adapter unplugged", and the menu works, all but Channels (on the Quest it opens Settings). It was a full-screen message.
  Unplugged while watching it is the same, over the last picture. Plug it in and "Starting the radio…" shows until the
  video is there. An error still gets its own screen.
- **A new HUD on the Quest**: antenna bars around the picture with the dB at their end and a mark where a signal
  is weak, with the channel, fps, latency and the headset's battery, and the Stats to its left or right.
  The warning is a wide neon glow around the picture (yellow, pulsing: a poor picture; red, pulsing: signal lost; blue: it is back)
  in place of the stripes, and nothing of it covers the video.
- **Move the HUD on the Quest**: point at it, pinch and drag it to another side of the picture. It goes with your hand,
  outlines show the four places it can go and the one it would drop into, and the Stats and the strip make room. Settings → Link status → Position is gone.
- **Move the picture on the Quest**: point at the picture with a raised hand and a strip shows by it. Pinch its
  handle and drag to move the picture, push or pull to have it farther or nearer; one button keeps the picture in
  place in your room or has it follow your head, one brings it back in front, and one sets how strongly your room
  shows around it (10 to 100 %, or off; with the room on, frames may drop). While your hand is raised you see it,
  and the line it points with. The picture is where you left it at the next start. It needs hand tracking;
  controllers do not work on the strip. Settings → Quest view is gone: the picture now starts 34° wide, following
  your head (it was 40°, and an older size or distance setting is not kept), and Stats moved to Settings → About →
  Developer tools. Tried on a Quest 3S, not flown.
- **Brightness, contrast, saturation and 16:9 on the Quest**: pinch the video, or the new button on its strip, and
  sliders open over the picture. Pinch one and move your hand sideways: only that one shows while you do, and the video
  changes with it. Under them, pick 4:3 or 16:9 (for a camera set to 16:9: the picture gets wider, not lower).
  Pinch the video again, or anywhere else, to close them. All of it is kept for the next start. It needs hand
  tracking. Tried on a Quest 3S, not flown.
- **Analog at 10 MS/s holds a transmitter that swings wide** (phone, Quest and web): with a PAL camera on R4 the picture
  tore, jumped and lost its colour at 10 MS/s, though it was fine at 20. Its sync lay just past the edge of what the
  adapter sends at that rate and came in at the wrong end, as white. It is now put back where it belongs. On the
  recording: 437 jumps of the picture in 6 s before, none now, in colour. On R1, R6, B1, B6 and L4 such a camera holds
  still, but bright lamps show as black specks and the colour comes and goes: use 20 MS/s there. Watched on a Quest 3S;
  not yet tried on a phone.
- **No more grey bands on analog at 10 MS/s** (phone, Quest and web): with that camera part of the rows, often the middle
  third, lost their colour. The narrow band leaves little of the signal's colour reference, and the decoder took it for
  too weak to go by. It now allows for the band. On a Quest 3S there is less grey, though some still shows; not yet
  tried on a phone.
- **No more black screens on analog when data is lost on the way from the adapter** (phone, Quest and web): a browser at
  40 MS/s loses short stretches of the signal, and after them the picture could go dark for up to a few seconds. The
  decoder is now told how much is missing and carries on where the signal is. In Chrome at 40 MS/s: 19 and 20 dark
  spells a minute before, none now. On a Quest at 40 MS/s the picture now
  stays in place when the headset drops blocks. Not yet tried on a phone.
- **A driver problem is named as one** (web): with the system's own Wi-Fi driver on the adapter (Windows or Linux) the
  app blamed a USB 2 port. It now says it could not open the adapter and offers the driver guide. The guide's button on
  the start card works too: the guide used to open hidden behind the card. Not yet tried with a real adapter.
- **BUFFALO WI-U3-866DHP** (`0411:03d0`) is taken as a supported adapter (phone, Quest and web). A user streamed raw
  samples with it on a Mac; analog video on it is not yet tried.
- **Two antennas hold a weak signal longer** (Diversity on Combine, at 20 and 40 MS/s; phone, Quest and web): part of
  the noise is the same on both antennas, and the combiner now takes that part off instead of adding it up. On our weak
  recordings about half of the lost lines come back. The antenna dB figures read higher on a strong signal than they
  did (about 30 where they showed 12 to 18). From fpvDROID. Not yet tried on a phone, a Quest or a real adapter.
- **Weak signal boost** (Settings → Video, off by default; phone, Quest and web): keeps a picture on a signal weak enough
  to go to black and white specks. At 20 and 40 MS/s the picture stays in colour: the signal is followed under the
  noise, lines torn by interference are held from the picture before, and colour noise is smoothed (the three are
  from fpvDROID). At the very edge of range, where that picture is gone too, a soft picture without colour is kept
  for a little longer before the snow; at 10 MS/s that soft picture is all the boost gives. The usual picture comes
  back as the signal does. Uses more CPU on a weak signal. Flown once so far, on a
  Quest; not yet tried on a phone or in the web app.
- **Less CPU for analog on a Quest and on recent phones**: the receiver's filters, the colour (comb) filter, the
  noise filter, combining two antennas at 40 MS/s and following a weak signal (Weak signal boost) count in 16-bit
  floats where the processor has them (mostly from fpvDROID). On a Quest 3S the demodulator takes a quarter less
  time at 20 MS/s and half less at 40 MS/s, drawing the picture a third less and combining at 40 MS/s a quarter
  less. The picture is the same.
- **Analog keeps up on a weak signal with the boost on** (phone, Quest and web): demodulating now has a processor
  core of its own, apart from combining the antennas. On a Quest 3S the two together needed more than one core gives
  at 40 MS/s with Weak signal boost on. Not yet tried on a phone, a Quest or a real adapter.
- **Spectrum scales to the strongest signal** (scan screen, phone and Quest): a transmitter close by is no longer cut
  off flat at 45 dB; the chart grows in 15 dB steps to fit its peak. Weak bands keep the 45 dB scale.
- **Colour filter always on** (the setting is gone, phone, Quest and web): analog pictures always get the fewer
  rainbow fringes on fine detail and OSD text. It costs some decode CPU; a saved "off" no longer applies.
- **Scan screen** (phone and Quest, the Channels screen is now a scan screen): a live spectrum of the band on the left, the
  channel list on the right. The scan runs pass after pass until you pick a channel, tap Stop or leave; a transmitter
  that powers on shows up in the list and as a peak you can tap. A pass takes about 2 s; **Low band** adds the
  5370 to 5630 MHz channels and about 5 s. On the Quest, opening the menu does not scan, Scan does; closing the menu
  window (Home too) ends it and goes back to the channel you watched. The watch screen's control is now "Channels"
  (was "Tune"). Not yet tried on a phone, a Quest or a real adapter.
- **Web version on Windows: no more constant stutter.** Chrome on Windows can report USB reads out of order, and keeps
  old ones after a stop; both made the stream restart every few seconds.
- **Shorter picture break-ups after lost USB data.** A short USB hiccup (about 6 to 100 ms) could keep the picture
  broken for seconds on a strong signal; it now nearly always comes back at once. Seen on Windows.
- **Stabilize** (Settings → Video, off by default): a shaking picture from a wing or a ground vehicle is steadied
  on the receiving side, from the picture alone. The picture is zoomed in 15 %; Low latency is greyed out while it is on;
  uses more CPU. Not yet tried on a real wing or rover.

## v0.1.0 — 2026-12-17

- **HDZero support removed.** Kepyur is analog only.
