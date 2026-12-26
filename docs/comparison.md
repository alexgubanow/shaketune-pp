# Compared with the original

This compares Shake&Tune++ with [Klippain Shake&Tune](https://github.com/Frix-x/klippain-shaketune) 6.0.0, whose
tests and analysis it is built on. Both have the same five tests with the same macro names, so you can switch
between them by changing which one `printer.cfg` includes.

**Take the original** if you want the version that many printers have proven, if you use Klippain, or if you
need something from the list "Only in the original".

**Take Shake&Tune++** if the original stops your print host with `Timer too close`, runs out of memory, or
takes longer than you like.

## How they work

| | Shake&Tune 6.0.0 | Shake&Tune++ |
|---|---|---|
| Where it runs | Python plugin inside Klipper, analysis in a second process | Its own program, talks to Klipper over the API socket |
| Written in | Python, with NumPy, SciPy and Matplotlib | C++, one file without dependencies |
| Ready-made for | Every host that runs Klipper | 64-bit ARM, other hosts build it themselves |
| Tested on | Many printers | One printer |

## Speed and load

| | Shake&Tune 6.0.0 | Shake&Tune++ | Measured |
|---|---|---|---|
| Sweep of one axis | 130 s | 16 s | default settings |
| Memory of Klipper, peak | 293 MB | 37 MB | simulated printer |
| Longest stall of Klipper | 123 ms | below 10 ms | simulated printer |
| Analysis of 8 vibrations profiles | 20 s | 1 s | on a PC |

On a real printer with a BTT CB1, both input shapers take 48 s with Shake&Tune++, both belts 43 s, the axes map
6 s and the vibrations profile 12 minutes. Klipper was held up for up to 0.08 s at a time during the sweeps
and up to 0.16 s during the vibrations profile, without harm. Most of that is its own work of planning the
moves.

## Do they give the same results?

With the windows of the spectrum set as in the original (`--window-steps 2`), the same recordings give the same
spectra, peaks and energies, apart from the deliberate differences below. This was checked with 40 generated
recordings for the input shaper, 30 pairs of belts and 8 vibrations profiles.

The faster sweep was checked on a real printer. Eight fast sweeps and four slow ones gave the same MZV shaper:

| | Fast, 16 s | Slow, 130 s |
|---|---|---|
| X | 62.2 to 62.6 Hz | 62.4 Hz |
| Y | 55.2 Hz | 55.0 to 55.2 Hz |

## Deliberate differences

- **Sweep:** 8 Hz/s instead of 1. To stay accurate, the windows of the spectrum overlap by 87.5 % instead of 50 %.
- **Choice of the shaper:** a shaper has to leave at least 0.5 percentage points less vibration to replace one
  that was already chosen. Without that margin, two nearly equal shapers can swap places from one test to the
  next.
- **Quiet speeds:** a speed counts as quiet only if X, Y and both diagonals are quiet at it, and every speed to
  avoid is listed with its directions. The original rates the average over all angles, which can call a speed
  quiet that shakes straight walls.
- **Motor profile:** the combined curve weighs each motor by the energy at its own angle. In 6.0.0 the angle is
  used as a position in a table of 720 points, so the weights come from other angles.
- **Axes map:** the gravity shows the direction of Z, so Z does not move.
- **Checks:** the noise is measured at standstill before a sweep, and a test that lost samples or did not move
  as planned is rejected.
- **Unknown parameters** of a macro are an error.
- **Stopping** a test puts the input shaper and the velocity limits back.

## Only in the original

- `ACCEL_CHIP` to pick an accelerometer, and `MAX_SCALE` for the belts graph.
- Belts comparison on CoreXZ.
- A graph of the axes map.
- The settings of the motor drivers on the vibrations graph.
- Deleting old results by itself, and settings for that in `printer.cfg`.
- Long explanations of how to read each graph, in [its documentation](https://github.com/Frix-x/klippain-shaketune/tree/main/docs).
  Most of them help with the graphs of Shake&Tune++ too.
