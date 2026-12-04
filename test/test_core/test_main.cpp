// Host unit tests for lib/rb_core (ballistics, shot detector, timer engine).
// Run with `pio test -e native` (needs host gcc) or tools/host_test.cmd (MSVC + Unity shim).
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <unity.h>

#include <vector>

#include "rb_ballistics.h"
#include "rb_presets.h"
#include "rb_shot_detector.h"
#include "rb_timer.h"
#include "rb_units.h"

using namespace rb;

void setUp() {}
void tearDown() {}

// ------------------------------------------------------------------ ballistics

static Load load308() {
    Load l;  // 175 gr SMK, G7 0.243 @ 2600 fps
    l.model = DragModel::G7;
    l.bc = 0.243f;
    l.massKg = 175 * kKgPerGrain;
    l.diameterM = 0.308f * kMetersPerInch;
    l.lengthM = 1.24f * kMetersPerInch;
    l.mvMps = 2600 * kMetersPerFoot;
    return l;
}

static Rifle rifle308() {
    Rifle r;
    r.sightHeightM = 1.5f * kMetersPerInch;
    r.zeroRangeM = 100 * kMetersPerYard;
    r.twistM = 10 * kMetersPerInch;
    return r;
}

void test_drag_tables() {
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.2629f, standardCd(DragModel::G1, 0.0f));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.4805f, standardCd(DragModel::G1, 1.0f));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.3803f, standardCd(DragModel::G7, 1.0f));
    // interpolation midpoint 1.0..1.025 on G7
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, (0.3803f + 0.4015f) / 2, standardCd(DragModel::G7, 1.0125f));
    // clamps
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.1618f, standardCd(DragModel::G7, 9.0f));
}

void test_atmosphere_standard() {
    Atmosphere a;  // ICAO 15C, 1013.25 hPa, dry
    TEST_ASSERT_FLOAT_WITHIN(0.002f, 1.225f, a.density());
    TEST_ASSERT_FLOAT_WITHIN(0.5f, 340.3f, a.speedOfSound());
    TEST_ASSERT_FLOAT_WITHIN(10.0f, 0.0f, a.densityAltitudeM());
    // ICAO at 1500 m: 5.25 C, 845.6 hPa -> DA ~1500 m
    Atmosphere b;
    b.temperatureK = cToK(5.25f);
    b.pressurePa = 84556.0f;
    TEST_ASSERT_FLOAT_WITHIN(25.0f, 1500.0f, b.densityAltitudeM());
    // Baro -> station at 1500 m
    TEST_ASSERT_FLOAT_WITHIN(150.0f, 84556.0f, Atmosphere::stationFromBaro(101325.0f, 1500.0f));
    // Humid air is lighter
    Atmosphere h;
    h.humidity = 1.0f;
    TEST_ASSERT_TRUE(h.density() < a.density());
}

void test_zero_is_zero() {
    Solver s(rifle308(), load308(), Atmosphere());
    ShotConditions c;
    c.useSpinDrift = false;
    TrajectoryPoint p = s.solveAt(c, 100 * kMetersPerYard);
    TEST_ASSERT_FLOAT_WITHIN(0.0005f, 0.0f, p.dropM);
    // muzzle starts one sight height below the line of sight
    TrajectoryPoint m = s.solveAt(c, 0.0f);
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, -1.5f * kMetersPerInch, m.dropM);
}

// Reference: Hornady factory ballistics for 6.5 Creedmoor 140 gr ELD Match, G7 0.326 @ 2710 fps,
// 100 yd zero, 1.5" sight height, standard atmosphere: 500 yd 2051 fps, 1000 yd 1497 fps.
// At the zero range (no wind, level, zero conditions = shot conditions) the dial correction is
// exactly zero in both axes, including spin drift, which the windage zero absorbs.
void test_zero_range_needs_no_adjustment() {
    const float zeros[] = {50 * kMetersPerYard, 100 * kMetersPerYard, 200.0f, 300 * kMetersPerYard};
    Atmosphere hot;
    hot.temperatureK = cToK(35);
    hot.pressurePa = 85000;
    hot.humidity = 0.6f;
    for (float z : zeros) {
        Rifle r = rifle308();
        r.zeroRangeM = z;
        Solver s(r, load308(), hot);
        ShotConditions c;
        c.atmo = hot;
        c.useSpinDrift = true;
        TrajectoryPoint p = s.solveAt(c, z);
        TEST_ASSERT_FLOAT_WITHIN(0.005f, 0.0f, radToMil(p.elevRad));
        TEST_ASSERT_FLOAT_WITHIN(0.005f, 0.0f, radToMil(p.windRad));
    }
    // Left twist too
    Rifle r = rifle308();
    r.twistRight = false;
    Solver s(r, load308(), Atmosphere());
    ShotConditions c;
    TrajectoryPoint p = s.solveAt(c, r.zeroRangeM);
    TEST_ASSERT_FLOAT_WITHIN(0.005f, 0.0f, radToMil(p.windRad));
    // ...and spin drift still grows beyond the zero (left twist drifts left)
    TrajectoryPoint far = s.solveAt(c, 1000 * kMetersPerYard);
    TEST_ASSERT_TRUE(far.windageM < 0);
}

void test_aero_jump_toggle() {
    Solver s(rifle308(), load308(), Atmosphere());
    ShotConditions c;
    c.windSpeedMps = 10 * kMpsPerMph;
    c.windClock = 3;
    const float z = rifle308().zeroRangeM;
    TrajectoryPoint on = s.solveAt(c, z);
    TEST_ASSERT_TRUE(radToMil(on.elevRad) > 0.1f);      // RH twist, wind from right -> impact low -> dial up
    c.useAeroJump = false;
    TrajectoryPoint off = s.solveAt(c, z);
    TEST_ASSERT_FLOAT_WITHIN(0.005f, 0.0f, radToMil(off.elevRad));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, radToMil(on.windRad), radToMil(off.windRad));  // windage unaffected
}

void test_65cm_hornady_reference() {
    Load l;
    l.model = DragModel::G7;
    l.bc = 0.326f;
    l.massKg = 140 * kKgPerGrain;
    l.diameterM = 0.264f * kMetersPerInch;
    l.lengthM = 1.39f * kMetersPerInch;
    l.mvMps = 2710 * kMetersPerFoot;
    Rifle r = rifle308();
    r.twistM = 8 * kMetersPerInch;
    Solver s(r, l, Atmosphere());
    ShotConditions c;
    c.useSpinDrift = false;
    const float rng[2] = {500 * kMetersPerYard, 1000 * kMetersPerYard};
    TrajectoryPoint p[2];
    TEST_ASSERT_EQUAL(2, (int)s.solve(c, rng, 2, p));
    const float v500 = p[0].velocityMps / kMetersPerFoot, v1000 = p[1].velocityMps / kMetersPerFoot;
    const float drop1000 = p[1].dropM / kMetersPerInch;
    printf("6.5CM 140 ELD-M: v500 %.0f fps, v1000 %.0f fps, drop1000 %.1f in (%.2f mil)\n", v500, v1000, drop1000,
           radToMil(p[1].elevRad));
    TEST_ASSERT_FLOAT_WITHIN(20.0f, 2051.0f, v500);    // ~1%
    TEST_ASSERT_FLOAT_WITHIN(25.0f, 1497.0f, v1000);   // ~1.7%
    TEST_ASSERT_TRUE(drop1000 < -300.0f && drop1000 > -345.0f);
}

void test_308_sanity() {
    Solver s(rifle308(), load308(), Atmosphere());
    ShotConditions c;
    c.useSpinDrift = false;
    TrajectoryPoint p = s.solveAt(c, 1000 * kMetersPerYard);
    const float e = radToMil(p.elevRad);
    printf("308 175gr 1000yd: %.2f mil, %.0f fps, tof %.3f s\n", e, p.velocityMps / kMetersPerFoot, p.timeS);
    TEST_ASSERT_TRUE(e > 11.0f && e < 13.0f);
    TEST_ASSERT_TRUE(p.velocityMps / kMetersPerFoot > 1030 && p.velocityMps / kMetersPerFoot < 1150);
}

void test_wind_direction_and_size() {
    Solver s(rifle308(), load308(), Atmosphere());
    ShotConditions c;
    c.useSpinDrift = false;
    c.windSpeedMps = 10 * kMpsPerMph;
    c.windClock = 3;  // from the right: bullet drifts left, correction is to the right
    TrajectoryPoint p = s.solveAt(c, 1000 * kMetersPerYard);
    TEST_ASSERT_TRUE(p.windageM < 0);    // drifted left
    TEST_ASSERT_TRUE(p.windRad > 0);     // correction to the right
    const float w = radToMil(p.windRad);
    // Didion lag-time rule: drift = crosswind * (TOF - range / MV)
    const float range = 1000 * kMetersPerYard;
    const float lag = p.timeS - range / load308().mvMps;
    const float expected = 10 * kMpsPerMph * lag;
    printf("308 10mph@3 1000yd wind %.2f mil, drift %.2f m vs lag-time %.2f m\n", w, -p.windageM, expected);
    TEST_ASSERT_FLOAT_WITHIN(0.03f * expected, expected, -p.windageM);
    // Wind from 9 is the mirror image
    c.windClock = 9;
    TrajectoryPoint q = s.solveAt(c, 1000 * kMetersPerYard);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, -w, radToMil(q.windRad));
    // Head wind (12) changes elevation, not windage
    c.windClock = 12;
    TrajectoryPoint h = s.solveAt(c, 1000 * kMetersPerYard);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, radToMil(h.windRad));
}

void test_spin_drift_right() {
    Solver s(rifle308(), load308(), Atmosphere());
    ShotConditions c;
    c.useSpinDrift = true;
    TrajectoryPoint p = s.solveAt(c, 1000 * kMetersPerYard);
    TEST_ASSERT_TRUE(p.windageM > 0);    // RH twist drifts right
    const float sg = s.stabilityFactor(Atmosphere());
    printf("Sg %.2f, spin drift @1000yd %.1f in\n", sg, p.windageM / kMetersPerInch);
    TEST_ASSERT_TRUE(sg > 1.4f && sg < 2.6f);
    TEST_ASSERT_TRUE(p.windageM / kMetersPerInch > 6 && p.windageM / kMetersPerInch < 20);
}

void test_uphill_needs_less_elevation() {
    Solver s(rifle308(), load308(), Atmosphere());
    ShotConditions c;
    c.useSpinDrift = false;
    TrajectoryPoint flat = s.solveAt(c, 600 * kMetersPerYard);
    c.lookAngleRad = degToRad(30);
    TrajectoryPoint up = s.solveAt(c, 600 * kMetersPerYard);
    TEST_ASSERT_TRUE(up.elevRad < flat.elevRad);
    TEST_ASSERT_TRUE(up.elevRad > 0.7f * flat.elevRad);
}

void test_thin_air_needs_less_elevation() {
    Solver s(rifle308(), load308(), Atmosphere());
    ShotConditions c;
    c.useSpinDrift = false;
    TrajectoryPoint sea = s.solveAt(c, 800 * kMetersPerYard);
    c.atmo.pressurePa = 80000;
    TrajectoryPoint high = s.solveAt(c, 800 * kMetersPerYard);
    TEST_ASSERT_TRUE(high.elevRad < sea.elevRad);
}

void test_truing_recovers_mv() {
    Rifle r = rifle308();
    Load l = load308();
    ShotConditions c;
    c.useSpinDrift = false;
    // "Observed" dope generated with a true MV of 2650 fps
    Load truth = l;
    truth.mvMps = 2650 * kMetersPerFoot;
    Solver st(r, truth, Atmosphere());
    const float range = 800 * kMetersPerYard;
    const float obs = st.solveAt(c, range).elevRad;
    const float mv = trueMuzzleVelocity(r, l, Atmosphere(), c, range, obs);
    TEST_ASSERT_FLOAT_WITHIN(1.0f, 2650.0f, mv / kMetersPerFoot);
}

void test_unreachable_range() {
    Load l = load308();
    l.mvMps = 300;  // subsonic, low BC
    Solver s(rifle308(), l, Atmosphere());
    ShotConditions c;
    TrajectoryPoint p = s.solveAt(c, 3000.0f);
    TEST_ASSERT_TRUE(p.rangeM == 0.0f);   // not reached -> flagged by rangeM 0
}

// ------------------------------------------------------------------ presets

void test_presets_sane_and_solvable() {
    TEST_ASSERT_TRUE(presetCount() > 20);
    for (size_t i = 0; i < presetCount(); ++i) {
        const BulletPreset& p = preset(i);
        // names unique and findable
        TEST_ASSERT_EQUAL((int)i, findPreset(p.name));
        TEST_ASSERT_TRUE(p.bc > 0.05f && p.bc < 1.0f);
        if (p.model == DragModel::G7) TEST_ASSERT_TRUE(p.bc < 0.45f);   // G7 BCs are roughly half of G1
        TEST_ASSERT_TRUE(p.grains >= 30 && p.grains <= 350);
        TEST_ASSERT_TRUE(p.diameterIn > 0.2f && p.diameterIn < 0.35f);
        TEST_ASSERT_TRUE(p.lengthIn > 2.0f * p.diameterIn && p.lengthIn < 7.0f * p.diameterIn);
        TEST_ASSERT_TRUE(p.mvFps > 900 && p.mvFps < 3500);
        // every load solves past its zero at a sensible range
        Solver s(rifle308(), loadFromPreset(p), Atmosphere());
        ShotConditions c;
        const float r = p.mvFps < 1500 ? 100 * kMetersPerYard : 300 * kMetersPerYard;
        TrajectoryPoint tp = s.solveAt(c, r);
        TEST_ASSERT_TRUE(tp.rangeM > 0);
        TEST_ASSERT_TRUE(tp.elevRad > 0);
    }
}

void test_presets_grouped_by_caliber() {
    size_t total = 0;
    size_t idx[32];
    for (size_t i = 0; i < caliberCount(); ++i) {
        const size_t n = presetsForCaliber(caliberName(i), idx, 32);
        TEST_ASSERT_TRUE(n > 0);
        total += n;
    }
    // every preset belongs to exactly one listed caliber (table must keep calibers contiguous)
    TEST_ASSERT_EQUAL((int)presetCount(), (int)total);
    TEST_ASSERT_EQUAL(-1, findPreset("Custom load"));
}

// ------------------------------------------------------------------ detector

static std::vector<int16_t> noise(size_t n, int amp, uint32_t seed) {
    std::vector<int16_t> v(n);
    for (size_t i = 0; i < n; ++i) {
        seed = seed * 1664525u + 1013904223u;
        v[i] = (int16_t)((int)((seed >> 16) % (2 * amp + 1)) - amp);
    }
    return v;
}

// Gunshot-like impulse: instant attack, exponentially decaying broadband burst.
static void addShot(std::vector<int16_t>& v, size_t at, float amp, uint32_t seed) {
    for (size_t i = 0; i < 2400 && at + i < v.size(); ++i) {
        seed = seed * 1664525u + 1013904223u;
        const float r = ((int)((seed >> 16) & 0xFFFF) - 32768) / 32768.0f;
        float s = v[at + i] + amp * 32767.0f * r * expf(-(float)i / 240.0f);
        if (s > 32767) s = 32767;
        if (s < -32768) s = -32768;
        v[at + i] = (int16_t)s;
    }
}

static std::vector<uint64_t> runDetector(ShotDetector& d, const std::vector<int16_t>& v) {
    std::vector<uint64_t> out;
    uint64_t on[8];
    for (size_t i = 0; i < v.size(); i += 240) {
        const size_t n = (v.size() - i) < 240 ? v.size() - i : 240;
        const size_t k = d.process(&v[i], n, i, on, 8);
        for (size_t j = 0; j < k; ++j) out.push_back(on[j]);
    }
    return out;
}

void test_detector_finds_shots_with_correct_onsets() {
    DetectorConfig cfg;  // 24 kHz, sens 5, echo 110 ms
    ShotDetector d(cfg);
    auto v = noise(24000 * 3, 200, 1);
    const size_t at[] = {12000, 12000 + 4800, 12000 + 9600, 48000};  // 0.5 s, +0.2 s splits
    for (size_t i = 0; i < 4; ++i) addShot(v, at[i], 0.9f, (uint32_t)(100 + i));
    auto on = runDetector(d, v);
    TEST_ASSERT_EQUAL(4, (int)on.size());
    for (size_t i = 0; i < 4; ++i) {
        const long err = (long)on[i] - (long)at[i];
        TEST_ASSERT_TRUE(err >= 0 && err <= 24);   // within 1 ms
    }
}

void test_detector_echo_lockout() {
    DetectorConfig cfg;
    cfg.echoMs = 110;
    ShotDetector d(cfg);
    auto v = noise(24000, 100, 2);
    addShot(v, 6000, 0.9f, 7);
    addShot(v, 6000 + 1200, 0.5f, 8);  // echo 50 ms later -> must be ignored
    auto on = runDetector(d, v);
    TEST_ASSERT_EQUAL(1, (int)on.size());
}

void test_detector_ignores_quiet_and_noise() {
    DetectorConfig cfg;
    cfg.sensitivity = 5;
    ShotDetector d(cfg);
    auto v = noise(24000 * 2, 1500, 3);   // steady loud-ish noise (~-27 dBFS)
    addShot(v, 20000, 0.02f, 9);          // faint pop, below threshold
    auto on = runDetector(d, v);
    TEST_ASSERT_EQUAL(0, (int)on.size());
}

void test_detector_blanking() {
    ShotDetector d{DetectorConfig()};
    auto v = noise(24000, 100, 4);
    addShot(v, 500, 0.9f, 10);
    d.blankUntil(720);
    auto on = runDetector(d, v);
    TEST_ASSERT_EQUAL(0, (int)on.size());
}

void test_sensitivity_mapping() {
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.60f, ShotDetector::thresholdFor(1));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.03f, ShotDetector::thresholdFor(10));
    TEST_ASSERT_TRUE(ShotDetector::thresholdFor(5) < ShotDetector::thresholdFor(4));
}

// ------------------------------------------------------------------ timer

void test_timer_random_delay_and_shots() {
    TimerEngine e;
    TimerConfig c;
    c.mode = StartMode::Random;
    c.randMinMs = 2000;
    c.randMaxMs = 4000;
    e.configure(c);
    e.arm(0, 12345);
    TEST_ASSERT_TRUE(e.state() == TimerState::Waiting);
    TEST_ASSERT_TRUE(e.beepDueUs() >= 2000000 && e.beepDueUs() <= 4000000);
    TEST_ASSERT_TRUE(e.tick(e.beepDueUs() - 1) == TimerAction::None);
    TEST_ASSERT_TRUE(e.tick(e.beepDueUs()) == TimerAction::StartBeep);
    TEST_ASSERT_TRUE(e.tick(e.beepDueUs() + 10) == TimerAction::None);  // only once
    const int64_t t0 = e.beepDueUs() + 5000;
    e.onShot(t0 - 100);  // before the beep -> ignored
    e.beepStarted(t0);
    e.onShot(t0 - 100);  // still before t0 -> ignored
    e.onShot(t0 + 1500000);
    e.onShot(t0 + 1750000);
    e.onShot(t0 + 1950000);
    e.stop();
    const ShotString& s = e.shots();
    TEST_ASSERT_EQUAL(3, (int)s.count());
    TEST_ASSERT_EQUAL(1500000, (int)s.first());
    TEST_ASSERT_EQUAL(1950000, (int)s.total());
    TEST_ASSERT_EQUAL(200000, (int)s.bestSplit());
    TEST_ASSERT_EQUAL(225000, (int)s.avgSplit());
    TEST_ASSERT_TRUE(e.state() == TimerState::Done);
}

void test_timer_par_beeps() {
    TimerEngine e;
    TimerConfig c;
    c.mode = StartMode::Instant;
    c.parCount = 2;
    c.parMs[0] = 1000;
    c.parMs[1] = 2500;
    e.configure(c);
    e.arm(0, 0);
    TEST_ASSERT_TRUE(e.tick(c.instantDelayMs * 1000) == TimerAction::StartBeep);
    e.beepStarted(1000000);
    TEST_ASSERT_TRUE(e.tick(1999999) == TimerAction::None);
    TEST_ASSERT_TRUE(e.tick(2000000) == TimerAction::ParBeep);
    TEST_ASSERT_TRUE(e.tick(2000001) == TimerAction::None);
    TEST_ASSERT_TRUE(e.tick(3500000) == TimerAction::ParBeep);
    TEST_ASSERT_TRUE(e.tick(9000000) == TimerAction::None);
}

void test_timer_spy_mode() {
    TimerEngine e;
    TimerConfig c;
    c.mode = StartMode::Spy;
    e.configure(c);
    e.arm(0, 0);
    TEST_ASSERT_TRUE(e.state() == TimerState::Listening);
    e.onShot(5000000);
    e.onShot(5300000);
    TEST_ASSERT_EQUAL(2, (int)e.shots().count());
    TEST_ASSERT_EQUAL(300000, (int)e.shots().total());
}

void test_timer_cancel_before_beep() {
    TimerEngine e;
    e.configure(TimerConfig());
    e.arm(0, 0);
    e.stop();
    TEST_ASSERT_TRUE(e.state() == TimerState::Idle);
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_drag_tables);
    RUN_TEST(test_atmosphere_standard);
    RUN_TEST(test_zero_is_zero);
    RUN_TEST(test_zero_range_needs_no_adjustment);
    RUN_TEST(test_aero_jump_toggle);
    RUN_TEST(test_65cm_hornady_reference);
    RUN_TEST(test_308_sanity);
    RUN_TEST(test_wind_direction_and_size);
    RUN_TEST(test_spin_drift_right);
    RUN_TEST(test_uphill_needs_less_elevation);
    RUN_TEST(test_thin_air_needs_less_elevation);
    RUN_TEST(test_truing_recovers_mv);
    RUN_TEST(test_unreachable_range);
    RUN_TEST(test_presets_sane_and_solvable);
    RUN_TEST(test_presets_grouped_by_caliber);
    RUN_TEST(test_detector_finds_shots_with_correct_onsets);
    RUN_TEST(test_detector_echo_lockout);
    RUN_TEST(test_detector_ignores_quiet_and_noise);
    RUN_TEST(test_detector_blanking);
    RUN_TEST(test_sensitivity_mapping);
    RUN_TEST(test_timer_random_delay_and_shots);
    RUN_TEST(test_timer_par_beeps);
    RUN_TEST(test_timer_spy_mode);
    RUN_TEST(test_timer_cancel_before_beep);
    return UNITY_END();
}
