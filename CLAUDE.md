# Kepyur: rules for changes

How it works, builds and is tested: `docs/DEVELOPMENT.md`.

## Improvements must work on other hardware

Don't over-optimize for one recording. Our recordings are of a few cameras, transmitters and adapters; users have others.

- Learn a value from the signal being received where that is possible. Where a fixed number is needed, say in its comment
  what it was measured on and how much room it leaves.
- Don't tune on one recording. Check every analog recording in `rec/`, NTSC and PAL, 10, 20 and 40 MS/s, with Weak signal
  boost on and off, and from several start points where the signal is weak. A gain on one that costs another is not a gain.
- Simulate what the recordings don't have: a weaker and a stronger modulation, other levels and drifts, noise, dips.
- A picture improvement needs a number that shows the fault, and a test that fails without the fix.
- Write down what it assumes, its limits, and what it was not tried on, in `docs/DEVELOPMENT.md`. Don't claim more than was measured.
