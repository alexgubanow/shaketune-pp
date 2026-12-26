# Shake&Tune++

Fast input shaper calibration for [Klipper](https://www.klipper3d.org/), written in C++.

It runs as its own program next to Klipper and talks to it over the API socket. The sweep is sent as
G-code and the accelerometer samples are collected outside Klipper, so nothing heavy runs inside it.

This is an independent rewrite inspired by [Klippain Shake&Tune](https://github.com/Frix-x/klippain-shaketune)
by Félix Boisselier. It is not affiliated with the original: please report problems here, not there.

![Input shaper graph](docs/input_shaper.png)

*From a simulated printer with a resonance at 60 Hz.*

## Status

**Early version. So far tested only on a simulated printer.** Stay near the emergency stop on the first run.

| Test | State |
|---|---|
| Input shaper calibration | done |
| Belts comparison, vibrations, axes map, static frequency | not yet, use the original Shake&Tune |

## Compared with the original

Measured on a simulated printer:

| | Shake&Tune 6.0.0 | Shake&Tune++ |
|---|---|---|
| Sweep per axis | 130 s | 16 s |
| Klipper memory, peak | 293 MB | 37 MB |
| Longest stall of Klipper | 123 ms | below 10 ms |

- The sweep runs at 8 Hz/s. To stay accurate at that speed, the spectrum windows overlap by 87.5 %
  instead of 50 %. In simulation the shapers stay within 0.2 Hz of a slow sweep.
- One second at standstill measures the accelerometer noise before anything shakes.
- A test that lost samples, or that Klipper did not move as planned, is rejected.

## Requirements

- A Klipper from March 2024 or later, with `[resonance_tester]` and an accelerometer set up
- A 64-bit ARM board for the ready-made program, such as the BTT CB1 and CB2

## Install

```sh
git clone https://github.com/alexgubanow/shaketune-pp ~/shaketune-pp
cd ~/shaketune-pp
curl -fL -o shaketune https://github.com/alexgubanow/shaketune-pp/releases/download/v0.1.0/shaketune-aarch64
chmod +x shaketune
./shaketune --help

sudo cp klipper/shaketune@.service /etc/systemd/system/
sudo systemctl daemon-reload
sudo systemctl enable --now shaketune@$USER
cp klipper/shaketune.cfg ~/printer_data/config/
```

Add `[include shaketune.cfg]` to `printer.cfg` and restart Klipper. If you use the original Shake&Tune,
comment out its `[shaketune]` section first, because both have a macro with the same name.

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

Home the printer, then run:

```
AXES_SHAPER_CALIBRATION
```

The graphs are saved in `~/printer_data/config/ShakeTune_results/input_shaper`.

| Parameter | Default | Meaning |
|---|---|---|
| `AXIS` | `all` | `x`, `y` or `all` |
| `FREQ_START`, `FREQ_END` | `[resonance_tester]` | Range of the sweep [Hz] |
| `HZ_PER_SEC` | `8` | Speed of the sweep |
| `ACCEL_PER_HZ` | `[resonance_tester]` | Strength of the vibration |
| `SCV` | from the printer | Square corner velocity [mm/s] |
| `MAX_SMOOTHING` | none | Largest smoothing allowed |

The program also works without the macro: see `shaketune measure-shaper --help` to run a test, and
`shaketune shaper --help` to analyse a recording of Klipper.

If the program is killed in the middle of a test, the input shaper stays off and the velocity limits
stay changed until Klipper restarts.

## Licence

GPL-3.0. Parts are ported from Shake&Tune and Klipper, see [NOTICE](NOTICE). The libraries in
[third_party](third_party/README.md) keep their own licences.
