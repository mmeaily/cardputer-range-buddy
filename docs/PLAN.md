# Range Buddy for M5Stack Cardputer-ADV — Plan

## Context
The goal is a pocket range companion on the Cardputer-ADV that does two jobs: (1) an acoustic **shot timer** with par times, random start and a drill library with scoring, and (2) a **ballistic calculator** with rifle/load profiles and DOPE cards. The project folder is empty (greenfield). Decisions so far: **PlatformIO + Arduino (M5Cardputer/M5Unified)**, an **MVP with a thin version of both features**, and **built-in hardware only** (add-ons stay optional, for a future phase).

## What the hardware allows (research summary)
| Hardware | What it enables | Limits and risks |
|---|---|---|
| ESP32-S3FN8, 240 MHz dual core, 8 MB flash (no PSRAM on Stamp-S3A) | Run audio DSP on core 0 and UI on core 1. A point-mass solver finishes 1500 m in a few ms. | About 320 KB of RAM: no big audio buffers, so stream audio and use ring buffers. The FPU is single-precision only, so keep the hot loops in `float`. |
| ES8311 codec + MEMS mic (65 dB SNR) + NS4150B 1 W speaker + 3.5 mm jack | Shot detection, a start beep that is loud enough on a range, WAV recording for tuning | The M5Unified examples cannot run mic and speaker at the same time. The ES8311 *can* run full duplex on one I2S port (spike needed). The mic will clip on gunshots: fine for spotting an onset, but it rules out "loudness" features. |
| BMI270 6-axis IMU (no magnetometer) | Shot inclination angle (lay the device on the rail or scope), a cant/level bubble, double-tap to start | **No compass**, so the user enters azimuth for Coriolis by hand |
| 1.14" 240×135 ST7789 LCD | Big 7-segment-style timer digits, compact tables | Small and hard to read in sunlight: use high contrast and large fonts, and keep each screen to one idea. |
| 56-key keyboard | Fast data entry (profiles, hit entry A/C/D/M/NS), hotkeys | Gloves: give the main actions large single-key shortcuts (Enter / Space / Esc). |
| microSD | Profiles (JSON), session logs (CSV), drill definitions, WAV clips | — |
| Wi-Fi / BLE | A web companion from Wi-Fi AP mode: edit profiles, download logs, OTA updates | Chronographs (Garmin Xero, LabRadar) have **no open BLE protocol**, so muzzle velocity is entered by hand. |
| 1750 mAh battery | A full range day | Dim the backlight and use light sleep between strings |

Not in scope for built-in-only: live weather (would need the Grove ENV unit), GPS latitude and altitude (would need the LoRa/GNSS Cap), and wireless target hit sensors (would need extra ESP32s over ESP-NOW). These go into the last phase, behind a driver interface.

## Architecture
```
platformio.ini              env: m5stack-stamps3 (Arduino), plus env: native for host tests
src/
  main.cpp                  boot, task creation, app loop
  app/                      screen stack + router (Home, Timer, Drills, Ballistics, Settings, Log)
  ui/                       widgets on M5GFX sprites (double-buffered): BigDigits, List, Form, Table, Meter
  input/                    keyboard wrapper → key events, hotkey map
  audio/
    i2s_duplex.*            ES8311 full-duplex I2S (tx beep + rx mic, shared clock)
    beeper.*                tone generator (start beep, par beep), writes into the tx stream
    shot_detector.*         pure DSP, platform-independent (unit-tested on host)
  timer/                    TimerEngine state machine: Idle→Armed→Delay→Beep→Listening→Par→Done
  drills/                   Drill model, built-in library, scoring (time, time+penalty, hit factor)
  ballistics/               (pure C++, host-tested)
    drag_tables.h           G1 + G7 Cd-vs-Mach tables (public BRL data)
    atmosphere.*            density, speed of sound, density altitude from T/P/RH/alt
    solver.*                3-DOF point-mass, RK4, fixed time step, zero-angle search
    corrections.*           spin drift (Litz), Coriolis, aerodynamic jump, MV temp sensitivity
    truing.*                solve MV (or a BC scale factor) from observed drop
  storage/                  SD: profiles/*.json, drills/*.json, logs/*.csv, rec/*.wav (ArduinoJson)
  sensors/imu.*             BMI270 via M5Unified: inclination, cant, double-tap
  web/                      AsyncWebServer AP mode: profile editor, log download, OTA
test/                       Unity tests (native): solver vs reference tables, detector vs WAV fixtures
```
Concurrency: an **audio task pinned to core 0** at high priority owns I2S and the detector, and sends `ShotEvent{sample_index}` over a FreeRTOS queue. The UI and app loop run on core 1.

### Key design point: timing accuracy
Measure **all times in audio-sample counts** of the full-duplex stream (at 48 kHz, 1 sample = 20.8 µs). Time zero is the sample at which the beep is written to tx (plus a fixed, calibrated codec latency). That gives timing well under 1 ms with no jitter from `millis()`. The detector stays enabled during the beep, but uses a beep-gate window and subtracts the known beep tone (or ignores the band near it).
**Fallback if full duplex fails** in the spike: play the beep, then switch to the mic with a measured and compensated switch latency. In that case shots in roughly the first 50 ms cannot be detected, which is acceptable because no human draws that fast.

### Shot detector (v1, classic DSP; ML is optional later)
1. High-pass at ~1 kHz (biquad) to remove wind and handling thumps.
2. A fast envelope (peak hold plus about 1 ms attack) and a slow noise-floor tracker.
3. Trigger when the envelope exceeds max(the absolute threshold for the sensitivity level, noise floor × ratio) **and** the rise is steep: amplitude jumps by N× within about 1–2 ms (gunshot transients are sharp; voices and steel ringing are not).
4. **Echo/dead time** (default 110 ms, adjustable 30–300 ms) after each shot. The timestamp goes to the onset sample, not the peak.
5. Sensitivity 1–10 maps to a threshold and a rise ratio. A **calibration screen** shows a live peak meter, the last detected levels and false triggers.
6. A **"record WAV" mode** captures real range audio to SD. Those clips become host test fixtures for tuning.

## Feature set
### Shot timer
- Start modes: instant, fixed delay, random delay (min/max), and spy mode (no beep; it times others from the first shot).
- Par times: single par, multiple pars (for example draw par plus reload par), and par-only dry-fire mode (beeps only, mic off).
- A live display shows the shot count, the last time, the split and the first-shot time in big digits.
- String review: scroll through shots (#, time, split). Each string has its total, first shot, average split and best split.
- Repeat/"Next string" on one key. Strings are grouped into a session and logged to CSV on SD.
- Settings: sensitivity, echo delay, beep frequency, volume and length, and the random-delay range.

### Drills and scoring
- Drill model: name, strings, rounds per string, par(s), start mode, scoring type, and notes. Built-ins are Bill Drill (6 rds, 2 s par goal), El Presidente (12 rds, 10 s par, +10 s per miss), FAST (Fundamentals, Accuracy and Speed Test), Mozambique/Failure, 1-Reload-1, 5×5, Doubles, Draw-to-first-shot and Reload test. Users can add their own drills from the keyboard or the web UI.
- After each string, the user enters hits by keyboard (A/C/D/M/NS/Proc). The device computes **time + penalties** or the USPSA **hit factor** (Major/Minor points ÷ time).
- Drill history: best, average and trend of the last N attempts, with pass/fail against the par.

### Ballistic calculator
- Profiles: rifle (sight height, twist rate and direction, zero range, zero atmosphere, click value MOA/MIL), and load (bullet weight, diameter, length, BC with G1/G7, muzzle velocity, MV temperature table).
- Atmosphere: temperature, station or barometric pressure, humidity and altitude, entered by hand. The screen shows the computed density altitude.
- Inputs: range, wind speed with clock direction, shot angle (typed, or **measured with the IMU**), and latitude/azimuth for Coriolis.
- Outputs: elevation and windage in MIL, MOA and clicks, plus time of flight, velocity, energy and transonic warnings.
- **DOPE card**: a table across a range of distances with a set step, scrollable, saved to SD.
- **Wind bracket**: holds at 5/10/15 mph for the current range.
- Advanced (phase 3): spin drift, Coriolis, aerodynamic jump, MV temperature sensitivity, and truing (solve MV or BC from an observed drop).
- IMU tools: an inclinometer and a cant bubble.

### Companion (Wi-Fi AP)
A captive page served from flash: edit rifles, loads and drills as forms, download session CSVs and WAV clips, and upload firmware (OTA).

## Phases
0. **Bring-up spike**: PlatformIO project, display, keyboard, SD, IMU read. **Verify ES8311 full-duplex I2S**, measure the beep-to-mic loopback latency with the speaker's sound picked up by its own mic, and check that the CPU keeps up with 48 kHz DSP. Decide between full duplex and the fallback.
1. **MVP**: the UI framework (screen stack, BigDigits, list, form), a basic shot timer (instant/random/par, string review), a basic ballistics solver (one profile, G1/G7, manual atmosphere, single-range solution plus DOPE card), and SD storage for profiles and logs.
2. **Timer depth**: the drill library and scoring, session history and stats, the calibration screen, WAV recording, spy mode and par-only dry-fire.
3. **Ballistics depth**: spin drift, Coriolis, aero jump, MV temperature table, truing, the IMU inclinometer and cant, the wind bracket, and multiple profiles.
4. **Companion**: the Wi-Fi AP web editor, CSV/WAV export and OTA.
5. **Optional add-ons**, behind a `sensors/` interface: Grove ENV IV for live atmosphere, the LoRa/GNSS Cap for latitude and altitude, ESP-NOW steel hit sensors or a remote start, and a TinyML shot classifier trained on the WAV clips collected in phase 2.

## Verification
- **Solver**: native Unity tests compare against published reference trajectories, for example a .308 175 gr SMK with G7 BC 0.243 at 2600 fps in the standard atmosphere, out to 1000 yd. Pass if drop is within ±0.1 mil and time of flight within 1%. Further tests: the zero-angle search returns 0 drop at the zero range, and density altitude matches the standard-atmosphere tables.
- **Detector**: native tests on WAV fixtures (synthetic impulses plus clips recorded on the range). Check the shot count, onset error under 1 ms against hand-labelled onsets, and no triggers from speech, steel ring or handclaps at the default sensitivity.
- **Timing on device**: a loopback test (the device's own beep plus a clap or electronic click at a known delay). Compare split times against a reference timer (a phone app or a commercial timer) side by side over 10 or more shots.
- **Range test**: rimfire and centerfire, indoor and outdoor, with neighbouring lanes active. Tune the sensitivity defaults.
- **UX/battery**: readability in daylight, gloved key use, and a full-charge runtime test with the timer in continuous listening.

## Sources
- Cardputer-ADV docs and specs: https://docs.m5stack.com/en/core/Cardputer-Adv , https://www.cnx-software.com/2025/10/23/m5stack-cardputer-adv-esp32-s3-computer-gains-improved-antenna-larger-1750-mah-battery-es8311-audio-codec/
- Mic example (mic and speaker cannot run at once in M5Unified): https://docs.m5stack.com/en/arduino/m5cardputer/mic
- EXT header and LoRa/GNSS Cap pinout: https://docs.m5stack.com/en/core/Cardputer_Mesh_Kit
- Shot timer behaviour (sensitivity, echo delay): https://www.manualslib.com/manual/1984803/Amg-Commander.html?page=5 , https://kestrelballistics.com/support/shot-timer/
- Reference open-source timer: https://learn.adafruit.com/clue-shot-timer
- Drills: https://www.trex-arms.com/bill-drill , https://www.shootingillustrated.com/content/skills-check-el-presidente-drill
- Ballistics references: https://docs.rs/crate/ballistics-engine/0.32.0/source/data/README.md (G1/G7 tables), https://pypi.org/project/pyBallistics/ (GNU Ballistics port), Applied Ballistics glossary (Leica)
- No open chronograph BLE: https://forums.garmin.com/developer/connect-iq/f/discussion/387576/garmin-xero-c1-pro-ble-interface
