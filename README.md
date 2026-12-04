# Range Buddy (M5Stack Cardputer-ADV)

Pocket range companion: acoustic **shot timer** plus a **ballistic calculator**, running on the
Cardputer-ADV (ESP32-S3, ES8311 mic/speaker, BMI270 IMU, 240×135 LCD, keyboard, microSD).

The original plan is in [docs/PLAN.md](docs/PLAN.md); the gap analysis and release plan toward a full app is in [docs/ROADMAP.md](docs/ROADMAP.md).

## Status: phase 0 + MVP (phase 1)
- Shot timer: Instant / Fixed / Random start, Spy mode, up to 4 par beeps, live splits, string review, live
  sensitivity (1–10), echo delay, level meter, and CSV log to SD (`/rangebuddy/strings.csv`).
- Ballistics: 3-DOF point-mass RK4 solver with G1/G7, humid-air density, station or baro pressure, density
  altitude, wind (clock), shot angle (typed or from the IMU), spin drift (Litz), aerodynamic jump, optional
  Coriolis, MV temperature sensitivity, and a MIL/MOA + clicks readout. The DOPE card can be exported to SD
  (`/rangebuddy/dope.csv`).
- Bullet library: about 28 factory loads (Hornady, Federal/Sierra, Berger) from .22 LR to .338 Lapua, grouped by caliber.
  Picking one fills in the drag model, BC, weight, diameter, length and factory MV. Editing any of those marks the profile
  "Custom load". BCs and MVs are published factory figures; lengths are approximate. Verify them and chronograph your rifle.
- Zero: set Zero range in the rifle form (`z`). With "Zero air = Current" (default) the zero range always needs 0.0
  elevation and windage (with no wind), because spin drift at the zero is absorbed like a real windage zero. Choose "Custom"
  and enter the temperature and pressure you zeroed in to model the zero shift between conditions; the solve screen then shows `Zero 100yd*`.
- Level/inclinometer screen with zeroing.
- Settings persist in NVS. Imperial or metric.

## Build / flash
```
python -m platformio run -e cardputer            # build
python -m platformio run -e cardputer -t upload  # flash (USB-C)
```

## Tests
The pure logic lives in `lib/rb_core` (solver, shot detector, timer engine) and has host unit tests in
`test/test_core`:
```
tools\host_test.cmd                 # MSVC (Visual Studio Build Tools), no gcc needed
python -m platformio test -e native # needs host gcc/g++ on PATH
```
The solver is checked against Hornady's published 6.5 CM 140 gr ELD-M data (within about 1% on velocity at
500 and 1000 yd) and against the Didion lag-time wind rule.

## Keys
| Where | Key | Action |
|---|---|---|
| Everywhere | `` ` `` (or fn+`` ` ``) | Back / Esc |
| Lists/forms | `;` / `.` (arrow keys, fn optional) or Tab | Up / down, always |
| Forms | Enter, or type a digit / `-` | Enter edits the current value (typing replaces it, Del trims it). Typing starts a new value. While editing, `.` is a decimal point, Enter saves, `` ` `` cancels, `;` saves and moves up |
| Forms (measurements) | Tab while editing | Switch that measurement between imperial and metric. It is remembered per kind (e.g. twist in inches while using metric), and the footer shows the hint |
| Forms (choices) | Enter / Space / `,` `/` | Cycle the option |
| Home (tiles) | arrows (bare `;` `.` `,` `/` work too), `1`–`6`, Enter | Select / open a tile |
| Timer | Enter / Space | Start, or stop the string |
| Timer | `m` | Cycle start mode |
| Timer | `p` | Timer settings (delays, pars, beep, sensitivity, latency) |
| Timer | `+` / `-` | Sensitivity |
| Timer | `r` | Review the string |
| Timer | `l` | Listen-only level meter (for tuning sensitivity) |
| Ballistics | `l` | Bullet library: caliber, then factory load |
| Ballistics | `e` / `p` / `d` | Environment / rifle and load profile / DOPE card |
| Ballistics | `z` | Rifle form at Zero range |
| Ballistics | `i` | Take the shot angle from the IMU |
| DOPE | `s` | Save CSV to SD |
| Level | `z` / `c` | Zero on a flat surface / clear offsets |

## Known limitations (MVP)
- On the Cardputer the speaker and mic share one I2S port in M5Unified, so the mic is **off while a beep
  plays** (about 350 ms at the start, and during par beeps). Shot times are anchored to the mic sample
  counter. The remaining fixed offset is adjustable as "Latency comp us" in Timer Settings; calibrate it
  against a reference timer. Phase 2 plans a raw ES8311 full-duplex driver that removes this gap.
- IMU axis signs are an assumption: check that the angle reads positive nose-up on your unit, and zero it
  on a flat surface.
- There is no RTC, so logs use session and string numbers rather than timestamps.

## Disclaimer
The ballistic output is a calculated prediction. Confirm your DOPE on paper at known distances, and true
the muzzle velocity, before relying on it.
