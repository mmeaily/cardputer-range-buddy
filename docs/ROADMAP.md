# Range Buddy: from MVP to a full app (gap analysis and roadmap)

Researched December 2026 against the feature sets of commercial shot timers (Competition Electronics Pocket Pro II
/ CED7000, AMG Lab Commander, Shooters Global SG Timer 2, Special Pie), shot-timer and dry-fire apps (Dry Fire Timer,
IPSC Shot Timer, ITP, Shot Session), and ballistic solvers (Kestrel 5700/5700X Elite with Applied Ballistics,
Strelok Pro, Hornady 4DOF, Sierra Infinity). Each item is marked:

- **Tier**: P0 = needed to feel like a complete product, P1 = strong differentiator, P2 = nice to have / add-on
- **Size**: S (< 1 day), M (1–3 days), L (a week or more)
- **HW**: what it needs beyond the stock Cardputer-ADV

## Implementation status (v0.5.0)
Everything that needs no extra hardware is implemented. Hardware behaviour is still unverified for:
- full-duplex audio and timing
- voice clips
- OTA
- the companion page on a phone

| Status | Items |
|---|---|
| Done | A1–A12, B1–B19, C1–C10 |
| Partly done | A7: no split histogram. B13: custom drag models exist in `rb_core` but there is no CSV import UI yet. B14: the library is browsed, not searched by typing. C5: no light sleep between strings. |
| Not started (needs hardware or field data) | A13 TinyML (needs recorded range clips from A12), A14 ESP-NOW, section D add-ons |

## What existed at the MVP
Shot timer (instant/fixed/random/spy, up to 4 pars, splits, review, sensitivity, echo lockout, level meter, CSV
log). Ballistics (3-DOF RK4, G1/G7, atmosphere, wind, angle from IMU, spin drift, aero jump, Coriolis, MV temperature
sensitivity, zero in current or custom air, DOPE card + CSV, 28 factory presets). Level screen. Units per measurement.
Tile home screen. MV truing exists in `rb_core` but **has no UI yet**.

---

## A. Shot timer

| # | Feature | Why / what commercial timers do | Tier | Size | HW |
|---|---|---|---|---|---|
| A1 | **Full-duplex audio (raw ES8311 + I2S driver)** | Today the mic is off during every beep (about 350 ms at the start and during par beeps), so shots under a par beep are lost. Dedicated timers listen continuously. Using one sample clock for beep and mic also gives exact time zero with no latency calibration. Foundation for A2, A3, A9. | P0 | L | — |
| A2 | **Drill library + custom drill builder** | Drill libraries are the main selling point of apps (one has 23 built-ins, including all 8 Steel Challenge stages). Model: name, strings, rounds per string, start mode, par per string, scoring type, notes. Built-ins: Bill Drill, El Presidente, FAST, Mozambique/Failure, 5×5, Doubles, 1-Reload-1, Blake, Draw test, Reload test, Steel Challenge 8 stages (5 strings, drop the worst). | P0 | M | — |
| A3 | **Scoring engines** | Time + penalties; USPSA **Comstock** (points ÷ time, unlimited rounds), **Virginia Count** (fixed rounds, extra-shot penalty), **Fixed Time** (points only); Major/Minor zone values (A5, C4/3, D2/1); Miss/NS/Procedural −10; steel; IDPA points-down to time. Hit entry by keyboard after each string. | P0 | M | — |
| A4 | **Edit the string** | Delete a false trigger, echo or neighbour's shot, insert a missed shot, mark a string invalid. Every pro timer lets you fix a string before saving it. | P0 | S | — |
| A5 | **Auto-stop** | Stop after N shots (from the drill) or after X seconds of silence. Hands-free strings. | P0 | S | — |
| A6 | **Detection profiles + auto-calibration** | Presets (rimfire / pistol / rifle / suppressed × indoor / outdoor) set sensitivity and echo. "Fire 3 calibration shots" measures the peaks and sets the threshold, the way Special Pie advertises "smart caliber detection". | P0 | M | — |
| A7 | **Session history and statistics** | Per drill: personal best, average, standard deviation, trend over the last N sessions, a split histogram, draw (first-shot) statistics. Apps advertise progress charts and session history. | P1 | M | — |
| A8 | **Split classification** | Label each interval as split, transition or reload (by threshold or the drill layout), and report the average reload or transition time. Researched apps practise these but don't measure them, so this is a gap in the market. | P1 | M | — |
| A9 | **Dry-fire suite** | Repeating par loop (beep → par → standby → repeat N reps), **par shift** (tighten all pars by X% after each clean set), random par, cadence/metronome trainer, reaction trainer. The mic stays off, saving battery. | P1 | M | — |
| A10 | **Visual start signal** | Full-screen flash on the beep, for loud indoor ranges, hearing protection, and the hearing-impaired. Beep through the 3.5 mm jack to in-ear protection. | P1 | S | — |
| A11 | **Voice range commands** | "Make ready… are you ready… standby" as WAV clips from SD before the random delay, RO style. | P2 | S | — |
| A12 | **WAV capture + replay** | Record strings to SD and replay them through the detector on the device or the host. This is how detection gets tuned (already in PLAN.md). | P1 | M | — |
| A13 | **TinyML shot classifier** | Rejects claps, steel ring and neighbours' shots; trained on A12 data (ESP32-S3 can run small CNNs). | P2 | L | — |
| A14 | **Multi-device (ESP-NOW)** | Remote start button, an RO display mirrored on a second Cardputer, and **wireless steel hit sensors** (ESP32 + piezo/accelerometer) for hit/miss and shot-to-hit time. No commercial timer at this price does this. | P2 | L | extra ESP32s |

## B. Ballistic calculator

| # | Feature | Why / reference | Tier | Size | HW |
|---|---|---|---|---|---|
| B1 | **Multiple rifle and load profiles** | Kestrel 5700X stores 30 gun profiles and Elite 16. Save, select, rename, duplicate, delete. Needs a text-input widget (C3). | P0 | M | — |
| B2 | **Truing UI (MV)** | Enter the observed dope at a long range and the solver computes the trued MV ("CAL MV" on Kestrel). The core function already exists. | P0 | S | — |
| B3 | **Zeroing assistant** | Shoot a group, enter the offset (inches/cm or MIL/MOA) and the device gives clicks up/down/left/right. Also zero conversion (e.g. 25 m → 100 m) and "where do I hit at X when zeroed at Y". | P0 | S | — |
| B4 | **Saved targets / target card** | Kestrel Elite keeps 10 targets (range, direction, angle, wind). A PRS stage view shows several targets with dope side by side and steps through them. | P0 | M | — |
| B5 | **Rangefinding (mil-relation)** | Range = target size × 1000 / mils (with yd/in and MOA variants), with size presets (IPSC 18×30", 12" plate, deer chest). | P0 | S | — |
| B6 | **Moving-target lead** | Lead = target speed × TOF, as an angle at that range. Walk/jog/run presets, left/right. | P1 | S | — |
| B7 | **Reticle holdover view** | Draw a MIL grid / Christmas-tree / MOA hash reticle with the hold dot for elevation and wind (Strelok's signature feature). SFP magnification correction. | P1 | M | — |
| B8 | **Wind tools** | Two wind zones (near/far), a gust bracket (min/max), wind-per-mph constants, value table (full / ¾ / ½). | P1 | M | — |
| B9 | **Turret helpers** | Show dial as turns + remainder (e.g. "1 rev + 3.2"), clicks per revolution, max elevation warning, zero-stop. | P1 | S | — |
| B10 | **Cant correction** | Use the IMU cant to show the induced windage and elevation error on the solve screen, with a live cant bubble. | P1 | S | — |
| B11 | **MV-temperature table** | Several (temperature, MV) points interpolated, instead of one linear sensitivity. | P1 | S | — |
| B12 | **DSF / BC truing at transonic ranges** | Kestrel allows up to 6 DSF points to calibrate drop beyond the supersonic range. Mach-indexed scale factors on the drag. | P1 | M | — |
| B13 | **Velocity-banded BCs (Sierra) + custom drag models** | Sierra publishes multiple G1 BCs by velocity band. Custom drag models (Cd-vs-Mach CSV) are an Elite-only feature on Kestrel. | P1 | M | — |
| B14 | **Bullet library on SD** | Kestrel's AB library has 500+ bullets. Keep the built-in set, and add a user-updatable `bullets.csv` on SD (Berger, Sierra, Nosler, Lapua, Barnes, Federal, Hornady), searchable by typing. | P1 | M | — |
| B15 | **MPBR / max ordinate / optimal zero** | Maximum point-blank range for a vital-zone size and the zero that maximises it (as in Sierra Infinity), plus max ordinate. Hunting staple. | P1 | S | — |
| B16 | **Hunting thresholds** | Minimum energy and velocity for expansion: flag the "ethical max range" in the DOPE card and on the solve screen. | P2 | S | — |
| B17 | **Stability / twist calculator** | Miller Sg with the twist needed for Sg 1.5 (already computed internally). | P2 | S | — |
| B18 | **Range card customisation** | Custom range list, wind columns for 5/10/15, columns chosen by the user. | P1 | S | — |
| B19 | **Reference validation** | Add JBM-checked trajectories for several G1 and G7 loads to the tests. | P0 | S | — |

## C. Platform, data and UX

| # | Feature | Notes | Tier | Size |
|---|---|---|---|---|
| C1 | **Profiles, drills and targets as JSON on SD** | Import/export, backup and restore settings; NVS keeps only the active state. | P0 | M |
| C2 | **Wi-Fi companion (AP mode)** | Phone browser page: edit rifles, loads, drills and targets, download logs, charts of drill history, **OTA updates**. Planned as phase 4. | P0 | L |
| C3 | **Text input widget** | Profile, drill and target names; search in lists. | P0 | S |
| C4 | **Real timestamps** | No RTC: set the clock from the phone in the companion page (or NTP) and store dates in logs. | P1 | S |
| C5 | **Power management** | Auto-dim, sleep between strings, battery-saver mode, low-battery warning. | P0 | S |
| C6 | **Night / red theme** | Preserves night vision for hunting and night shoots. | P1 | S |
| C7 | **Help overlay** | `?` on any screen shows its keys (the 240×135 footer is too small for everything). | P1 | S |
| C8 | **Settings structure** | Group settings (Display, Sound, Units, Timer, Ballistics), factory reset, about/version. | P0 | S |
| C9 | **Distribution** | Release `.bin` builds for M5Burner and M5Launcher/Bruce launchers, and a GitHub release pipeline. | P1 | S |
| C10 | **Serial CLI** | Dump logs and profiles over USB without SD (handy for debugging). | P2 | S |

## D. Integrations (researched feasibility)

| Integration | Feasibility | Notes |
|---|---|---|
| Kestrel LiNK, Garmin Xero, LabRadar, Sig BDX rangefinders | ✗ Not practical | Proprietary or licensed BLE protocols with no public specs (Garmin documents BLE only to approved partners). |
| WeatherFlow WEATHERmeter (BLE) | ~ Reverse-engineering only | Works with Shooter, BallisticsARC, Strelok and 4DOF, but no public GATT spec; WeatherFlow dropped promised API docs. |
| M5 ENV IV unit (Grove) | ✓ Easy (P1) | Live temperature, humidity and pressure, so the atmosphere is never stale. |
| M5 LoRa/GNSS Cap | ✓ Easy (P2) | Latitude for Coriolis, altitude, and time (fixes C4). |
| ESP-NOW peripherals | ✓ Own design (P2) | Remote start, steel hit sensors, second display (A14). |
| Rail-mounted IMU (Grove cable) | ~ Ambitious (P2) | Dry-fire trigger-break detection and muzzle movement trace (MantisX-style). |
| Phone app over BLE | ✓ Possible | A custom BLE service could replace or augment the Wi-Fi companion. |

---

## Proposed release plan

| Release | Theme | Contents |
|---|---|---|
| **v0.2 "Competition timer"** | Make the timer match pro timers | A1 full duplex, A4 edit string, A5 auto-stop, A6 profiles + calibration, A2 drills, A3 scoring, C3 text input, C8 settings structure |
| **v0.3 "Field solver"** | Make the solver field-ready | B1 profiles, B2 truing UI, B3 zeroing assistant, B4 targets, B5 rangefinding, B19 validation, B9 turret turns, B10 cant, C1 JSON on SD |
| **v0.4 "Train & track"** | Training value | A7 statistics, A8 split classification, A9 dry-fire suite, A10 visual start, A12 WAV capture, C5 power, C6 night theme, C7 help |
| **v0.5 "Companion"** | Data off the device | C2 Wi-Fi companion + OTA, C4 timestamps, B14 SD bullet library, C9 distribution |
| **v0.6 "Long range"** | Expert ballistics | B6 lead, B7 reticle view, B8 wind tools, B11–B13 advanced drag/truing, B15 MPBR, B18 range card |
| **v1.0+ "Ecosystem"** | Add-ons | ENV IV, GNSS cap, ESP-NOW hit sensors / remote start, A13 TinyML, A11 voice commands |

### Risks to watch
- **A1 (full duplex)** means bypassing M5Unified's audio and driving ES8311 over I2C plus I2S_NUM_1 directly. It is the riskiest item, so spike it first.
- **Flash and RAM**: no PSRAM (about 320 KB RAM), so large libraries and drill data belong on SD and should be streamed, not loaded whole.
- **Accuracy claims**: every new solver feature needs a reference test (B19) before it ships.

## Sources
- Kestrel 5700/5700X Elite with AB: https://kestrelmeters.com/products/kestrel-elite-weather-meter-with-applied-ballistics ,
  https://kestrelballistics.com/kestrel-5700x-elite-weather-meter-with-applied-ballistics ,
  manual: https://kestrelinstruments.com/mwdownloads/download/link/id/17
- Strelok Pro features: https://strelok.pages.dev/app/
- Shot timer comparisons: https://unclezo.com/2025/05/09/which-shot-timer-should-you-buy/ ,
  https://www.gundealalerts.com/blog/best-shot-timers , https://actiongunner.com/best-shot-timers-for-competitive-shooting-a-no-bs-buyers-guide/
- Timer apps: https://apps.apple.com/app/id640341932 (Dry Fire Timer), https://apps.apple.com/mt/app/ipsc-shot-timer/id6766259993 ,
  https://apps.apple.com/app/id6743187745 (ITP), https://apps.apple.com/us/app/shot-session/id6758970771
- USPSA scoring: https://rules.uspsa.org/uspsa/section/9.2 ,
  https://www.ssusa.org/articles/2019/10/23/understanding-uspsa-comstock-and-virginia-count
- MPBR: https://www.sierrabullets.com/?p=17320 ; Applied Ballistics glossary:
  https://www8.garmin.com/manuals/webhelp/GUID-85E8D94D-E009-4EDD-A980-C9EE59C1F323/EN-US/GUID-608987B9-469A-4F9A-A5E0-AE5C1D5DC612.html
- WeatherFlow BLE status: https://community.tempest.earth/t/using-ble-for-local-readings/6702?page=2 ,
  https://tempest.earth/weather-meter-for-shooting/
- Garmin BLE docs policy: https://forums.garmin.com/developer/connect-iq/f/discussion/431074/garmin-varia-rearvue-820-radar-development/2014389
