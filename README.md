# Range Buddy — shot timer & ballistic calculator for the M5Stack Cardputer-ADV

Range Buddy turns an [M5Stack Cardputer-ADV](https://docs.m5stack.com/en/core/Cardputer-Adv) into a pocket range
companion. It does two jobs:

- **Shot timer.** It listens for shots with its microphone and times them from a start beep. It has 22 built-in
  drills, custom drills, scoring, a dry-fire trainer and session statistics.
- **Ballistic calculator.** A point-mass trajectory solver with rifle profiles, a bullet library, DOPE cards,
  truing and field tools (rangefinder, wind, lead, reticle holds, MPBR, stability).

Everything runs on the device: no phone and no internet. A Wi-Fi companion page and a USB serial CLI are optional.

![Home screen](docs/screenshots/home.png)

> Version 0.5.0. Every screenshot below was captured from a real device, over USB with `tools/screenshots.py`.

---

## Contents
- [Hardware](#hardware)
- [Screenshots](#screenshots)
- [Features](#features)
- [Getting started](#getting-started)
- [Using it](#using-it)
- [SD card layout](#sd-card-layout)
- [Wi-Fi companion and serial CLI](#wi-fi-companion-and-serial-cli)
- [Architecture](#architecture)
- [Accuracy and tests](#accuracy-and-tests)
- [Troubleshooting](#troubleshooting)
- [Known limitations](#known-limitations)
- [Roadmap](#roadmap)
- [License](#license)
- [Disclaimer](#disclaimer)

## Hardware
| Part | Used for |
|---|---|
| ESP32-S3FN8 (240 MHz dual core, 8 MB flash, no PSRAM) | Audio on core 0; UI and solver on core 1 |
| ES8311 codec + MEMS mic + 1 W speaker | Shot detection and start/par beeps over one full-duplex I2S stream |
| BMI270 IMU | Shot angle (inclinometer) and live cant correction |
| 1.14" 240×135 ST7789 LCD | UI: big timer digits, tables, vector icons |
| TCA8418 56-key keyboard | Data entry and hotkeys |
| microSD | Logs, DOPE export, backups, your own bullet list, WAV captures, voice clips |
| Wi-Fi | Optional companion web page and OTA updates |

It only uses what is built into the device. External sensors (weather meter, GPS, wireless steel targets) are
on the roadmap.

## Screenshots

### Shot timer
| Timer | Timer settings | Drill library |
|---|---|---|
| ![Timer](docs/screenshots/timer.png) | ![Timer settings](docs/screenshots/timer_settings.png) | ![Drills](docs/screenshots/drills.png) |

| Dry-fire par loop | Help overlay (`?` on any screen) |
|---|---|
| ![Dry fire](docs/screenshots/dryfire.png) | ![Help](docs/screenshots/help.png) |

### Ballistics
| Solver | DOPE card | DOPE with wind columns |
|---|---|---|
| ![Solver](docs/screenshots/solver.png) | ![DOPE](docs/screenshots/dope.png) | ![DOPE wind](docs/screenshots/dope_wind.png) |

| Rifle profile | Bullet library | Ballistic tools |
|---|---|---|
| ![Rifle profile](docs/screenshots/rifle_profile.png) | ![Library](docs/screenshots/bullet_library.png) | ![Tools](docs/screenshots/tools.png) |

| Rangefinder (mil/MOA) | Reticle holdover | Level / cant |
|---|---|---|
| ![Rangefinder](docs/screenshots/rangefinder.png) | ![Reticle](docs/screenshots/reticle.png) | ![Level](docs/screenshots/level.png) |

### System
| Settings | Info |
|---|---|
| ![Settings](docs/screenshots/settings.png) | ![Info](docs/screenshots/info.png) |

## Features

### Shot timer
- **Full-duplex audio.** The ES8311 is driven directly on one I2S stream, so the mic keeps listening while the
  speaker beeps. Shots fired under a par beep still count.
  - Time zero is found acoustically, from the device's own start beep in the mic signal. That calibrates DMA,
    codec and acoustic delay on every string.
  - If the duplex path fails, the timer falls back automatically to M5Unified ("compat" engine), with a
    configurable latency compensation.
- **Shot detection:**
  - Processing: a high-pass filter, a peak envelope against an adaptive noise floor, a rise-ratio test that
    rejects voices and steel ring, then an echo lockout.
  - Sensitivity runs 1–10. Presets cover outdoor, indoor, rifle, rimfire and dry fire.
  - Calibration: fire 3 shots and the sensitivity is set from them.
- **Start modes:** Instant, Fixed delay, Random (min/max) and Spy (no beep, times others from their first
  shot). Up to 4 par beeps.
- **Auto-stop** after N shots, after a silence, or at the par of a fixed-time drill. A full-screen "GO" flash
  shows on the beep.
- **Voice range commands** (optional): "make ready" and "standby" clips are played from SD before the random
  delay.
- **Review and edit:**
  - Each shot shows its time and split, and each split is labelled draw, transition or reload.
  - You can delete false triggers.
  - The string shows its first shot, average and best split, and the standard deviation.
- **Drills:** 22 built-in drills plus 8 of your own.
  - Built-ins include Bill Drill, El Presidente, FAST, Mozambique, 5×5, Blake, Doubles, reload drills, and all
    8 Steel Challenge stages.
  - The drill builder sets strings, rounds, par, start mode and scoring, and has name entry.
- **Scoring:** after each string you enter hits with single keys (`a c d m n p`, IDPA `0 1 3`). Supported
  methods:
  - time, or time + penalties
  - USPSA Comstock, Virginia Count and Fixed Time, with Major/Minor power factor
  - IDPA points-down
  - Steel Challenge: 30 s cap, worst of 5 strings dropped
- **History:** personal best, recent trend and pass/fail for each drill. Session statistics give first-shot mean,
  standard deviation and best, split averages, and a trend chart.
- **Dry-fire trainer:** par loop, progressive par shift, cadence metronome, and a reaction trainer. The mic stays
  off.
- **Logging and capture:** CSV logs (`strings.csv`, `drills.csv`) and optional 24 kHz WAV capture of each string.

### Ballistic calculator
- **Solver:**
  - 3-DOF point mass with RK4 integration and G1/G7 drag tables
  - Atmosphere: humid-air density, station or barometric pressure, density altitude
  - Corrections: spin drift and aerodynamic jump (Litz), Coriolis (latitude and azimuth)
  - Wind: two zones (near and far), plus a gust bracket
- **Zero.** The zero range gives exactly 0 adjustment, because spin drift at the zero is absorbed into it. You
  can zero in the current air or in a custom zero atmosphere.
- **Load modelling:**
  - Muzzle velocity temperature sensitivity, or an MV-vs-temperature table
  - BCs banded by velocity
  - A drag scale factor (DSF) table for transonic truing
  - Custom drag-model support in the core
- **Profiles and library:**
  - 8 rifle/load profile slots.
  - A bullet library of 28 factory loads, entered from manufacturers' published data.
  - Your own `bullets.csv` on SD extends the library.
- **Outputs:**
  - Elevation and windage in MIL or MOA, as scope clicks and turret revolutions
  - Time of flight, velocity, energy and Mach
  - Warnings when the bullet nears transonic speed, when the turret's elevation limit is exceeded, and when the
    bullet falls below your hunting energy or velocity limits
- **DOPE card:**
  - Range rows come from start/step/rows or a custom list such as `100,250,400`.
  - A wind-hold view gives holds for 5/10/15 mph (or 2/4/6 m/s) full-value wind.
  - The card exports to CSV.
- **Field tools:**
  - Truing of MV (supersonic) or DSF (transonic) from the drop you observed
  - Zeroing assistant (group offset → clicks), and zero conversion (for example 25 m → 100 m)
  - Rangefinder from a mil/MOA reading of a target of known size, SFP aware
  - Moving-target lead, reticle holdover view
  - Saved targets with a stage card
  - Maximum point-blank range with the optimal zero, and Miller stability with a twist recommendation
- **IMU:** measured shot angle and live cant correction. The level screen can be zeroed on a flat surface.
- **Units:** each kind of measurement switches imperial/metric on its own. For example, barrel length can stay in
  inches while everything else is metric. Press Tab while editing a value to flip its unit.

### Platform
- **Settings menu:** display, units, timer and audio, ballistics options, IMU, Wi-Fi, backup and restore, factory
  reset.
- **Display:** day theme and night theme (red, to keep dark adaptation), auto-dim, and a low-battery warning.
- **Backup:** settings, profiles, targets and custom drills back up to JSON on SD.
- **Wi-Fi companion:** a web app for editing settings and downloading logs, plus firmware updates over the air
  (OTA). See [below](#wi-fi-companion-and-serial-cli).
- **USB serial CLI**, including remote key presses and screen capture.
- **Robustness:**
  - The internal I2C bus, shared by the keyboard, codec and IMU, is locked so the two cores can't collide.
  - A keyboard watchdog recovers from a missed interrupt.
  - A main-loop watchdog restarts the device instead of letting it freeze.
  - The codec is put in standby at boot and whenever it is idle.

## Getting started

### Prerequisites
- Python 3 and PlatformIO: `pip install platformio`. There's no need for a `pio` on PATH; every command uses
  `python -m platformio`.
- A Cardputer-ADV, a USB-C data cable and, optionally, a FAT32 microSD card.

### Build and flash
```sh
git clone https://github.com/mmeaily/cardputer-range-buddy.git
cd cardputer-range-buddy
python -m platformio run -e cardputer                 # build
python -m platformio run -e cardputer -t upload       # flash (USB-C)
```
If the device stays on a frozen screen after flashing, it may be waiting in ROM download mode. Boot it with:
```sh
python tools/flash.py [PORT]              # flash the app image + reliable watchdog boot
python tools/flash.py [PORT] --boot-only  # just boot a board stuck in download mode
```

### Release images
```sh
python tools/make_release.py   # dist/*-merged.bin (M5Burner / esptool at 0x0) and *-ota.bin (companion OTA)
```
GitHub Actions (`.github/workflows/release.yml`) builds and tests every push, and attaches the binaries to
`v*` tags.

## Using it

Press **`?`** (or **fn+h**) on any screen for its own key list. `` ` `` (top-left key) always goes back.

| Where | Key | Action |
|---|---|---|
| Everywhere | `` ` `` | Back / Esc |
| Everywhere | `?` or fn+h | Help for this screen |
| Lists/forms | `;` `.` `,` `/` (fn optional) | Up / down / left / right |
| Forms | Enter, or type a digit / `-` | Edit the value; **Tab** while editing switches imperial/metric |
| Home | arrows, `1`–`8`, Enter | Open a tile |
| Timer | Enter / Space | Start, or stop the string |
| Timer | `m` `p` `c` `r` `h` `d` `+`/`-` | Mode, settings, calibrate, review/edit, session stats, drills, sensitivity |
| Drills | Enter, `n`, `c`, `e`, `t`, Del | Run, new, copy, edit, rename, delete |
| Hit entry | `a c d s m n p`, `0 1 3`, `f`, Del | USPSA / IDPA hits, all-A, undo |
| Solver | `t` `f` `l` `p` `e` `d` `r` `g` `w` `i` | Tools, profiles, library, rifle, environment, DOPE, reticle, targets, wind, IMU angle |
| DOPE | `s` `w` `c` | Save CSV, wind columns, custom ranges |
| Rangefinder | `u` | Use the computed range in the solver |

### First run checklist
1. **Units:** Settings › Units, globally or per measurement kind.
2. **Rifle:** Solver › `p`. Set the sight height, twist, zero range and scope click value. Pick a load from the
   library (`l`), or enter BC and MV yourself.
3. **Environment:** Solver › `e`. Set temperature, pressure, humidity and altitude.
4. **Timer:** Timer › `c` and fire 3 shots to calibrate the sensitivity. Compare a few strings against a
   reference timer.
5. **IMU:** Level › place the device flat and press `z` to zero.

## SD card layout (`/rangebuddy`)
| File | Content |
|---|---|
| `strings.csv`, `drills.csv` | Timer and drill logs (timestamped once the clock is set) |
| `dope.csv` | Last exported DOPE card |
| `backup.json` | Settings, profiles, targets, custom drills (Settings › Backup / Restore) |
| `bullets.csv` | Your loads: `caliber,name,G1\|G7,bc,grains,diameter_in,length_in,mv_fps` |
| `voice/ready.wav`, `voice/standby.wav` | Optional range commands (16-bit PCM, mono or stereo, ≤ 4 s) |
| `wav/sNNN_NNN.wav` | Recorded strings (24 kHz mono) |

## Wi-Fi companion and serial CLI

**Companion (Settings › Wi-Fi companion).** The device starts its own access point with a fresh 8-digit password,
shown on screen. Join it and open `http://192.168.4.1` to:
- edit all settings, profiles and drills as JSON;
- download logs, the DOPE card and WAV captures;
- upload `bullets.csv`;
- flash an `*-ota.bin` firmware update;
- set the clock, so logs get timestamps (there is no RTC).

**Serial CLI (115200 baud, USB).** Type `help`. Available commands:

| Command | Does |
|---|---|
| `version` | Firmware, audio engine, SD and heap |
| `backup` / `restore <json>` | Settings as one-line JSON |
| `solve <range_m>`, `dope` | Solutions for the current profile and environment |
| `ls [dir]`, `cat <path>` | Browse the SD card |
| `time <unix_seconds>` | Set the clock |
| `beep` | Test beep |
| `key <k> [k...]` | Inject key presses: a character, or `up down left right enter esc tab del space` |
| `shot` | Dump the screen: a `SHOT w h` line, then w×h RGB565 big-endian bytes |
| `restart` | Reboot |

`python tools/screenshots.py [PORT]` uses `key` and `shot` to regenerate every image in `docs/screenshots/`.

## Architecture
```
lib/rb_core/        pure C++17, no Arduino: host-testable
  rb_ballistics.*   solver, G1/G7, atmosphere, spin drift, aero jump, Coriolis, truing, banded BC, DSF
  rb_shot_detector.* HPF -> envelope vs noise floor -> rise ratio -> echo lockout, ducking during beeps
  rb_timer.*        TimerEngine state machine (clock injected in us), ShotString stats/editing
  rb_drills.*       drill definitions, built-in library, scoring
  rb_tools.*        ranging, lead, cant, clicks, turret turns, MPBR, twist
  rb_presets.*      factory load library + bullets.csv parser
src/                device code
  audio_hal.*       core-0 audio task: duplex ES8311 engine, compat fallback, clips, WAV capture, I2C bus lock
  ui.*              keys, screen stack, FormView, menus, text input, help overlay, themes, key injection
  screen_*.cpp      timer, drills, dry fire, solver, tools, level, settings
  settings.*        versioned NVS blob with migrations; profile_store / drill_store: extra NVS namespaces
  storage.*         SD logs, WAV, CSV; backup.* JSON; companion.cpp Wi-Fi AP + OTA; cli.* serial
test/test_core/     host unit tests (Unity)
tools/              host_test.cmd, flash.py, screenshots.py, make_release.py
```
Design notes:
- **Shot times come from the audio sample clock, not `millis()`.** In duplex mode, beep and shot timestamps share
  one stream, so time zero is exact to the sample.
- **Units are SI everywhere inside `rb_core`.** Conversion happens only in the UI.
- **Settings are a versioned binary blob** (currently v7). New fields are appended and migrated.

## Accuracy and tests
The core logic runs on the host:
```sh
tools\host_test.cmd                  # Windows, MSVC (Visual Studio Build Tools)
python -m platformio test -e native  # Linux/macOS/CI with gcc
```
43 tests cover the solver, detector, timer engine, drills and scoring, tools and the CSV parser. The solver is
checked against published data:
- **Hornady 6.5 CM 140 gr ELD-M** (G7 .326 @ 2710 fps): within about 1% at 500 and 1000 yd.
- **Hornady .308 168 gr ELD Match** (G1 .523 @ 2700 fps): velocities within 1% from 100 to 500 yd; drops within 5%.
- **Wind:** checked against the Didion lag-time rule.
- **Zero:** the zero range always needs exactly 0 adjustment.

## Troubleshooting
| Symptom | Fix |
|---|---|
| Screen frozen right after flashing; keys do nothing | The board is waiting in ROM download mode. Press reset once, or run `python tools/flash.py --boot-only`. |
| Upload fails with "Wrong boot mode detected (0x2b)" | Use `python tools/flash.py`, or hold **G0** while plugging in USB. |
| Continuous low hum | The codec was left powered across a reset. Current firmware puts it in standby at boot; power-cycle once if it persists. |
| "SD card: not found" | Use FAT32 and reseat the card; logs, backup, voice clips and `bullets.csv` need it. |
| Shots missed or false triggers | Calibrate (Timer › `c`), adjust sensitivity with `+`/`-`, or pick a detection preset. |
| Timer engine shows "C" | Duplex audio failed and it fell back to compat; set "Latency comp us" in Timer settings. |

## Known limitations
- **Hardware testing so far:** the full-duplex engine, timing accuracy and every layout were developed without a
  side-by-side comparison against a commercial timer. Compare split times against a reference timer before
  relying on them.
- **IMU axis signs** (shot angle, cant direction) are an assumption; check them on your unit.
- **Clock:** there is no RTC. The clock is set from the companion page or the `time` command, and lasts until
  power-off.
- **Dry-fire settings** are not saved between sessions.
- **Chronographs:** there is no open BLE protocol for Garmin Xero or LabRadar, so muzzle velocity is entered by
  hand.

## Roadmap
[docs/ROADMAP.md](docs/ROADMAP.md) has the full gap analysis and the status of each item. The original plan is in
[docs/PLAN.md](docs/PLAN.md). Next up:
- a split histogram
- a UI for importing a custom drag model
- type-to-search in the bullet library
- light sleep between strings
- a TinyML shot classifier trained on WAV captures
- ESP-NOW remote start and steel hit sensors
- optional sensors: weather and GPS

## License
MIT. See [LICENSE](LICENSE).

## Disclaimer
Ballistic output is a calculated prediction. Confirm your DOPE on paper at known distances, and true the muzzle
velocity, before relying on it. Always follow your range's safety rules.
