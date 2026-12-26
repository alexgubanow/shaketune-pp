# Shake&Tune++

Fast input shaper calibration, belts comparison, vibrations profile, axes map and static frequency tests for
[Klipper](https://www.klipper3d.org/), written in C++.

It runs as its own program next to Klipper and talks to it over the API socket. The sweep is sent as
G-code and the accelerometer samples are collected outside Klipper, so nothing heavy runs inside it.

This is an independent rewrite inspired by [Klippain Shake&Tune](https://github.com/Frix-x/klippain-shaketune)
by Félix Boisselier. It is not affiliated with the original: please report problems here, not there.

![Input shaper graph](docs/input_shaper.png)

*From a simulated printer with a resonance at 60 Hz.*

## Status

**Early version, tested on one real printer so far:** a CoreXY Creality K1C with a BTT CB1 and an ADXL345 on a
CAN toolhead board. Stay near the emergency stop on the first run.

All five tests have run on that printer:

| Test | Macro |
|---|---|
| Input shaper calibration | `AXES_SHAPER_CALIBRATION` |
| Belts comparison (CoreXY) | `COMPARE_BELTS_RESPONSES` |
| Vibrations profile (CoreXY, Cartesian) | `CREATE_VIBRATIONS_PROFILE` |
| Axes map | `AXES_MAP_CALIBRATION` |
| Static frequency | `EXCITATE_AXIS_AT_FREQ` |

## Compared with the original

Measured on a simulated printer:

| | Shake&Tune 6.0.0 | Shake&Tune++ |
|---|---|---|
| Sweep per axis | 130 s | 16 s |
| Klipper memory, peak | 293 MB | 37 MB |
| Longest stall of Klipper | 123 ms | below 10 ms |

On the real printer, Klipper was held up for up to 0.08 s at a time during the sweeps and up to 0.16 s during
the vibrations profile, without harm. Most of that is its own work of planning the moves.

- The sweep runs at 8 Hz/s. To stay accurate at that speed, the spectrum windows overlap by 87.5 %
  instead of 50 %. In simulation the shapers stay within 0.2 Hz of a slow sweep.
- One second at standstill measures the accelerometer noise before anything shakes.
- A test that lost samples, or that Klipper did not move as planned, is rejected.
- A shaper has to leave at least 0.5 percentage points less vibration to replace one that was already chosen.
  Klipper has no such margin, so two nearly equal shapers can swap places from one test to the next. The
  recommendation can therefore differ from the one of Klipper when shapers are nearly equal.
- The macros take the parameters of the original except `ACCEL_CHIP` and `MAX_SCALE`. An unknown parameter is
  an error, so that a typing mistake does not go unnoticed.
- A speed counts as quiet only if X, Y and both diagonals are quiet at it, and every speed to avoid is listed
  with its directions. The original rates the average over all angles, which can call a speed quiet that
  shakes straight walls. The numbers behind it are the same.

On the real printer, eight fast sweeps and four slow ones (130 s) gave the same MZV shaper:

| | Fast, 16 s | Slow, 130 s |
|---|---|---|
| X | 62.2 to 62.6 Hz | 62.4 Hz |
| Y | 55.2 Hz | 55.0 to 55.2 Hz |

## Requirements

- A Klipper from March 2024 or later, with `[resonance_tester]` and an accelerometer set up
- A 64-bit ARM board for the ready-made program, such as the BTT CB1 and CB2

## Install

```sh
git clone https://github.com/alexgubanow/shaketune-pp ~/shaketune-pp
cd ~/shaketune-pp
curl -fLO https://github.com/alexgubanow/shaketune-pp/releases/download/v0.4.1/shaketune-aarch64
curl -fLO https://github.com/alexgubanow/shaketune-pp/releases/download/v0.4.1/shaketune-aarch64.sha256
sha256sum -c shaketune-aarch64.sha256 && install -m 755 shaketune-aarch64 shaketune
./shaketune --version

sudo cp klipper/shaketune@.service /etc/systemd/system/
sudo systemctl daemon-reload
sudo systemctl enable --now shaketune@$USER
cp klipper/shaketune.cfg ~/printer_data/config/
```

Add `[include shaketune.cfg]` to `printer.cfg` and restart Klipper. If you use the original Shake&Tune,
comment out its `[shaketune]` section first, because both have macros with the same names.

### Update

A new version often brings new macros, so replace the program and `shaketune.cfg` together:

```sh
cd ~/shaketune-pp
git pull
curl -fLO https://github.com/alexgubanow/shaketune-pp/releases/download/v0.4.1/shaketune-aarch64
curl -fLO https://github.com/alexgubanow/shaketune-pp/releases/download/v0.4.1/shaketune-aarch64.sha256
sha256sum -c shaketune-aarch64.sha256 && install -m 755 shaketune-aarch64 shaketune
cp klipper/shaketune.cfg ~/printer_data/config/
sudo systemctl restart shaketune@$USER
```

Then restart Klipper. After `git pull`, take the commands from the new README: they name the new version.

### Build it yourself

This needs CMake 3.25, Ninja and g++ 11 or later, for example Debian 12. One compiler process takes
about 530 MB of memory, so keep `-j 1` on a board with 1 GB.

```sh
sudo apt install cmake ninja-build g++
cmake --preset release
cmake --build --preset release -j 1 --target shaketune
cp build/release/shaketune .
```

## Use

Home the printer, then run one of the macros above.

**Run them alone, and wait for `Shake&Tune++: done`.** A macro only asks the service to start the test and
returns at once. Commands that follow it in the same script run *before* the test, for example an `M84` that
takes the homing away. Commands sent during a test disturb its movement.

If your `probe_points` are `-1,-1,-1`, which stands for the middle of the bed, add `Z_HEIGHT`, for example
`AXES_SHAPER_CALIBRATION Z_HEIGHT=20`. Take more if the accelerometer hangs below the nozzle. No test moves
the nozzle lower than 1 mm above the bed.

The graphs are saved in `~/printer_data/config/ShakeTune_results`, in `input_shaper`, `belts`,
`vibrations` and `static_frequency`.

`CREATE_VIBRATIONS_PROFILE` moves the head at 100 speeds in 2 directions, which takes about 12 minutes
with the usual settings, and finds the speeds that shake least.

`AXES_MAP_CALIBRATION` finds the `axes_map` of the accelerometer in a few seconds. It moves the head 30 mm
to the right and back, then 30 mm to the back and back. Z needs no movement, because the gravity shows it.

`EXCITATE_AXIS_AT_FREQ` shakes at one frequency, so that you can touch the printer and find what rattles.
With `CREATE_GRAPH=1` it also draws the vibration over time, which drops while you hold the right part.

| Parameter of the first two | Default | Meaning |
|---|---|---|
| `FREQ_START`, `FREQ_END` | `[resonance_tester]` | Range of the sweep [Hz] |
| `HZ_PER_SEC` | `8` | Speed of the sweep |
| `ACCEL_PER_HZ` | `[resonance_tester]` | Strength of the vibration |
| `Z_HEIGHT` | `[resonance_tester]` | Height of the nozzle [mm] |
| `TRAVEL_SPEED` | `[resonance_tester]` | Speed to the start [mm/s] |

| Only for `AXES_SHAPER_CALIBRATION` | Default | Meaning |
|---|---|---|
| `AXIS` | `all` | `x`, `y` or `all` |
| `SCV` | from the printer | Square corner velocity [mm/s] |
| `MAX_SMOOTHING` | none | Largest smoothing allowed |

| Only for `CREATE_VIBRATIONS_PROFILE` | Default | Meaning |
|---|---|---|
| `SIZE` | `100` | Length of the movements [mm] |
| `Z_HEIGHT` | `20` | Height of the nozzle [mm] |
| `MAX_SPEED` | `200` | Fastest speed tested [mm/s] |
| `SPEED_INCREMENT` | `2` | Step between speeds [mm/s], larger is quicker |
| `ACCEL` | `3000` | Acceleration [mm/s²] |
| `TRAVEL_SPEED` | `120` | Speed between the tests [mm/s] |

| Only for `AXES_MAP_CALIBRATION` | Default | Meaning |
|---|---|---|
| `Z_HEIGHT` | `20` | Height of the nozzle [mm] |
| `SPEED` | `80` | Speed of the movements [mm/s] |
| `ACCEL` | `1500` | Acceleration [mm/s²] |
| `TRAVEL_SPEED` | `120` | Speed to the center of the bed [mm/s] |

| Only for `EXCITATE_AXIS_AT_FREQ` | Default | Meaning |
|---|---|---|
| `AXIS` | `x` | `x`, `y`, or `a` and `b` for the belts of a CoreXY |
| `FREQUENCY` | `25` | Frequency [Hz] |
| `DURATION` | `30` | How long [s], up to 300 with a graph |
| `ACCEL_PER_HZ` | `[resonance_tester]` | Strength of the vibration |
| `Z_HEIGHT` | `[resonance_tester]` | Height of the nozzle [mm] |
| `TRAVEL_SPEED` | `120` | Speed to the start [mm/s] |
| `CREATE_GRAPH` | `0` | `1` records the vibration and draws the graph |

The program also works without the macros. `shaketune measure-shaper`, `measure-belts`, `measure-vibrations`,
`measure-axes-map` and `hold-frequency` run a test. `shaketune shaper`, `belts` and `vibrations` analyse
recordings. Each has a `--help`.

Stopping the program in the middle of a test, with Ctrl+C or `systemctl stop`, puts the input shaper and
the velocity limits back once the movement already sent is done. Only `kill -9` leaves them changed until
Klipper restarts.

## Licence

GPL-3.0. Parts are ported from Shake&Tune and Klipper, see [NOTICE](NOTICE). The libraries in
[third_party](third_party/README.md) keep their own licences, which `shaketune licences` shows.
