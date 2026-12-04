# Range Buddy (M5Stack Cardputer-ADV)

Pocket range companion: acoustic **shot timer** with drills and scoring, dry-fire trainer, and a **ballistic
calculator**, running on the Cardputer-ADV (ESP32-S3, ES8311 mic/speaker, BMI270 IMU, 240×135 LCD, keyboard,
microSD). Version 0.5.0.

The original plan is in [docs/PLAN.md](docs/PLAN.md). The gap analysis and release plan, with the status of each
item, is in [docs/ROADMAP.md](docs/ROADMAP.md).

Press **`?`** (or fn+h) on any screen for its keys.

## Features
**Shot timer**
- Full-duplex audio. The mic keeps listening while beeps play: the ES8311 is driven directly on one I2S stream,
  so shots under a par beep count. Time zero is found acoustically from the device's own start beep.
- If the duplex path fails, the timer falls back to M5Unified ("compat" engine).
- Start modes: Instant, Fixed, Random and Spy, with up to 4 par beeps.
- Auto-stop after N shots, after silence, or at the par of a fixed-time drill.
- White "GO" flash on the beep.
- Optional voice range commands: `/rangebuddy/voice/ready.wav` and `standby.wav` play before the random delay.
- Review and edit the string: delete false shots. Splits are labelled draw, transition or reload; the review shows the standard deviation.
- Calibration: fire 3 shots to set the sensitivity. Detection presets for outdoor, indoor, rifle, rimfire and dry fire.
- Drills: 22 built-in drills (Bill, El Prez, FAST, 5×5, Blake, all 8 Steel Challenge stages …) plus 8 custom drills.
  Each string is scored after you enter its hits:
  - Time, or time + penalties
  - USPSA Comstock, Virginia Count or Fixed Time, Major/Minor
  - IDPA points-down
  - Steel Challenge: 30 s cap, worst string dropped
- Drill results show your personal best, the recent trend and pass/fail.
- Session statistics: first-shot mean, standard deviation and best, split averages, and a trend chart.
- Optional WAV capture of each string.
- Logs go to `strings.csv` and `drills.csv`, with timestamps once the clock is set.

**Dry fire:** par loop, progressive par shift, cadence metronome and a reaction trainer. The mic stays off.

**Ballistics**
- Solver:
  - 3-DOF point-mass RK4 with G1/G7
  - Humid-air density, station or baro pressure, density altitude
  - Spin drift and aero jump (Litz), Coriolis
  - Two wind zones and a gust bracket
- Load modelling:
  - MV temperature sensitivity or an MV-temperature table
  - Velocity-banded BCs, a DSF table (transonic truing), and custom drag model support in the core
- 8 profile slots, plus a bullet library: 28 built-in loads and your own `bullets.csv` on SD.
- Zeroing and truing:
  - Zero in current or custom air
  - Truing of MV or DSF
  - Zeroing assistant (group offset to clicks) and zero conversion
- Holds and ranging:
  - Turret revolutions and a max-elevation warning
  - Rangefinder (mil/MOA, SFP aware) and moving-target lead
  - Reticle holdover view
- Targets and range card:
  - Saved targets and a stage card
  - DOPE card with custom ranges and 5/10/15 wind columns, CSV export
- Hunting and stability:
  - MPBR with optimal zero, and hunting energy/velocity limits
  - Miller stability with twist recommendation
- Live IMU cant correction and IMU shot angle.

**Platform**
- Settings menu with display, units, timer and audio, ballistics options, backup/restore and factory reset.
- Day and night (red) themes, auto-dim, and a low-battery warning.
- JSON backup and restore on SD.
- **Wi-Fi companion**: an AP with a per-session password. From a browser at http://192.168.4.1 you can edit the
  JSON, download logs and WAVs, upload `bullets.csv`, flash firmware over the air, and set the clock.
- USB serial CLI (115200 baud; type `help`).

## Build / flash / release
```
python -m platformio run -e cardputer            # build
python -m platformio run -e cardputer -t upload  # flash (USB-C)
python tools/make_release.py                     # dist/*-merged.bin (M5Burner, offset 0x0) + *-ota.bin (companion)
```
GitHub Actions (`.github/workflows/release.yml`) builds on every push and attaches the binaries to `v*` tags.

## Tests
The pure logic lives in `lib/rb_core` (solver, field tools, drills and scoring, shot detector, timer engine, CSV
parser) and has host unit tests in `test/test_core`:
```
tools\host_test.cmd                 # MSVC (Visual Studio Build Tools), no gcc needed
python -m platformio test -e native # needs host gcc/g++ on PATH
```
The solver is checked against Hornady's published data:
- 6.5 CM 140 gr ELD-M (G7): within about 1% at 500 and 1000 yd.
- .308 168 gr ELD Match (G1): velocities within 1% from 100 to 500 yd, and drops.

It is also checked against the Didion lag-time wind rule.

## SD card layout (`/rangebuddy`)
| File | Content |
|---|---|
| `strings.csv`, `drills.csv` | Timer and drill logs |
| `dope.csv` | Last exported DOPE card |
| `backup.json` | Settings, profiles, targets, custom drills (Settings > Backup) |
| `bullets.csv` | Your loads: `caliber,name,G1\|G7,bc,grains,diameter_in,length_in,mv_fps` |
| `voice/ready.wav`, `voice/standby.wav` | Optional range commands (16-bit PCM, mono or stereo, ≤ 4 s) |
| `wav/sNNN_NNN.wav` | Recorded strings (24 kHz mono) |

## Main keys (`?` shows the rest)
| Where | Key | Action |
|---|---|---|
| Everywhere | `` ` `` | Back / Esc |
| Everywhere | `?` or fn+h | Help for this screen |
| Lists/forms | `;` `.` `,` `/` (fn optional) | Arrows |
| Forms | Enter, or type a digit / `-` | Edit the value; Tab while editing switches imperial/metric |
| Home | arrows, `1`–`8`, Enter | Open a tile |
| Timer | Enter / Space | Start, or stop the string |
| Timer | `m` `p` `c` `r` `h` `d` `+`/`-` | Mode, settings, calibrate, review/edit, session stats, drills, sensitivity |
| Drills | Enter, `n`, `c`, `e`, `t`, Del | Run, new, copy, edit, rename, delete |
| Hit entry | `a c d s m n p`, `0 1 3`, `f`, Del | USPSA / IDPA hits, all-A, undo |
| Solver | `t` `f` `l` `p` `e` `d` `r` `g` `w` `i` | Tools, profiles, library, rifle, environment, DOPE, reticle, targets, wind, IMU angle |
| DOPE | `s` `w` `c` | Save CSV, wind columns, custom ranges |

## Known limitations
- The full-duplex engine, timing accuracy, keyboard feel and display layouts were built without hardware
  verification of every screen. Compare split times against a reference timer. The compat engine still needs "Latency comp us".
- IMU axis signs (shot angle, cant direction) are an assumption: check them on your unit.
- There is no RTC. The clock is set from the companion page or the `time` CLI command, and lasts until power-off.
- Dry-fire settings are not persisted.

## Disclaimer
The ballistic output is a calculated prediction. Confirm your DOPE on paper at known distances, and true
the muzzle velocity, before relying on it.
