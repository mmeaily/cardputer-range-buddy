# CLAUDE.md

Range Buddy: shot timer + ballistic calculator firmware for the M5Stack **Cardputer-ADV** (ESP32-S3FN8, no PSRAM,
ES8311 codec, BMI270 IMU, 240×135 ST7789, TCA8418 keyboard, microSD). PlatformIO + Arduino + M5Cardputer/M5Unified.
Roadmap and research: `docs/PLAN.md`. User-facing keys/limits: `README.md`.

## Commands
- Build: `python -m platformio run -e cardputer` (there is no `pio` on PATH; always use `python -m platformio`)
- Flash: `python -m platformio run -e cardputer -t upload`
- Core tests: `cmd /c tools\host_test.cmd` (run from PowerShell). Builds `test/test_core` with MSVC (VS 2019 Build
  Tools via vswhere) and `tools/unity_shim/unity.h`. No host gcc is installed, so `pio test -e native` does not work here.

## Layout
- `lib/rb_core/src/` — **pure C++, no Arduino includes** (must stay host-compilable):
  - `rb_ballistics.*` 3-DOF point-mass RK4 solver, G1/G7 tables, atmosphere, spin drift/aero jump (Litz), Coriolis, MV truing
  - `rb_shot_detector.*` HPF → peak envelope vs noise floor → rise-ratio test → echo lockout; `blankUntil()` for beep/pop
  - `rb_timer.*` `TimerEngine` state machine (clock injected in µs) + `ShotString` stats
  - `rb_units.h` conversions. **Everything in rb_core is SI**; unit conversion happens only in the UI (`ui.cpp` `toDisplay`/`fromDisplay`).
- `src/` — device code: `main.cpp`, `audio_hal.*` (core-0 audio task), `settings.*` (NVS blob), `storage.*` (SD CSV),
  `ui.*` (keys, screen stack, `FormView`), `screen_*.cpp`.

## Conventions / gotchas
- Speaker and mic share I2S_NUM_1 in M5Unified: a beep stops the mic. Only `audio_hal.cpp` touches `M5.Mic`/`M5.Speaker`;
  screens talk to it via `audio::beep()/startListening()/popEvent()`. Shot times = mic sample index anchored to
  `esp_timer` at mic start + `latencyUs`. Don't use `millis()` for shot timing.
- `audio_hal` uses 3 rotating buffers: after `record(buf[k])` returns, `buf[(k+1)%3]` is complete (FIFO by seq).
- `Settings` is stored as a raw struct blob with `magic`/`version`. **Bump `Settings::version` whenever any of the
  persisted structs (`Settings`, `Profile`, `Environment`, `TimerSettings`) change layout**, or old blobs load as garbage.
  Prefer appending new fields at the END of `Settings` and adding a migration branch in `settingsLoad()` (see v2→v3).
- Units are per kind: `unitImperial(FK)` = `Settings::unitPref[kind]` else global `imperial`. Always convert through
  `toDisplay/fromDisplay/unitLabel`; never read `g_settings.imperial` directly for a measurement.
- Zero: `Solver` absorbs spin drift at the zero range (`zeroSpinRad_`); `test_zero_range_needs_no_adjustment` enforces 0 at zero.
- Form fields hold raw pointers into `g_settings`; forms are built lazily after `settingsLoad()`. Editable ints/enums
  are `int32_t` so `Field::integer/choice` can point at them.
- Keyboard: `;` `.` `,` `/` ALWAYS set up/down/left/right in `Key` (fn optional). Bare ones also keep `ch` and set
  `bareArrow`, so `FormView` can treat `.` as a decimal point while editing. Forms: Enter = edit current value,
  typing a digit/`-` = new value. `` ` `` is Esc. Don't add single-key hotkeys on `;` `.` `,` `/`.
- Presets: `lib/rb_core/src/rb_presets.cpp`. Names must be unique (the profile stores `loadName`) and calibers
  contiguous; `test_presets_*` enforce both. Only add data from the manufacturer's published figures.
- Screens are static singletons; `app::push` does not call `onExit` on the covered screen, `app::pop` calls `onEnter` on
  the revealed one (screens re-apply settings there).
- Display rotation: M5GFX ≥0.3 already applies the ADV panel's rotation offset, so do NOT call `setRotation(1)` like
  the official M5Cardputer examples. `main.cpp` flips rotation only if width < height.
- Home is a 3×2 tile grid with vector icons drawn from primitives (`drawIcon` in `screen_misc.cpp`); no bitmaps.
- Draw only into the full-screen `M5Canvas` passed to `draw()`; `app::loop` pushes it at ≤30 fps.
- Keep hot loops in `float` (S3 FPU is single-precision).
- IMU axis signs in `imuAngles()` are unverified on hardware.

## Testing expectations
- Any change in `lib/rb_core` needs a passing `tools\host_test.cmd`; add tests in `test/test_core/test_main.cpp`
  using only the Unity subset the shim provides (`TEST_ASSERT_TRUE/EQUAL/FLOAT_WITHIN`, `RUN_TEST`).
- Solver reference: Hornady 6.5 CM 140 ELD-M (G7 .326 @ 2710): 2051 fps @500 yd, 1497 fps @1000 yd. Wind is checked
  against the Didion lag-time rule. Don't loosen these to make a change pass.
- Firmware changes: at least a clean `python -m platformio run -e cardputer`. Hardware behaviour (audio timing,
  keyboard, display) can't be verified from here; say so rather than claiming it works.
