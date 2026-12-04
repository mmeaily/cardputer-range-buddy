// Host unit tests for lib/rb_core (ballistics, shot detector, timer engine).
// Run with `pio test -e native` (needs host gcc) or tools/host_test.cmd (MSVC + Unity shim).
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unity.h>

#include <vector>

#include "rb_ballistics.h"
#include "rb_drills.h"
#include "rb_presets.h"
#include "rb_shot_detector.h"
#include "rb_timer.h"
#include "rb_tools.h"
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

// ------------------------------------------------------------------ advanced drag / truing / tools

void test_banded_bc_single_band_equals_plain() {
    Load a = load308();
    a.model = DragModel::G1;
    a.bc = 0.505f;
    Load b = a;
    b.bcN = 1;
    b.bcVel[0] = 0;
    b.bcVal[0] = 0.505f;
    Solver sa(rifle308(), a, Atmosphere()), sb(rifle308(), b, Atmosphere());
    ShotConditions c;
    const float r = 800 * kMetersPerYard;
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, radToMil(sa.solveAt(c, r).elevRad), radToMil(sb.solveAt(c, r).elevRad));
    // a lower BC band at low speed adds drop
    b.bcN = 2;
    b.bcVel[0] = 600; b.bcVal[0] = 0.505f;
    b.bcVel[1] = 0;   b.bcVal[1] = 0.450f;
    Solver sc(rifle308(), b, Atmosphere());
    TEST_ASSERT_TRUE(sc.solveAt(c, r).elevRad > sa.solveAt(c, r).elevRad);
}

void test_dsf_only_affects_low_mach() {
    Load l = load308();
    l.dsfN = 1;
    l.dsfMach[0] = 1.0f;
    l.dsfFactor[0] = 1.10f;
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 1.0f, l.dsfAt(2.0f));     // supersonic untouched
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 1.10f, l.dsfAt(0.9f));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 1.05f, l.dsfAt(1.1f));    // ramp
    Solver s0(rifle308(), load308(), Atmosphere()), s1(rifle308(), l, Atmosphere());
    ShotConditions c;
    TEST_ASSERT_FLOAT_WITHIN(0.01f, radToMil(s0.solveAt(c, 500 * kMetersPerYard).elevRad),
                             radToMil(s1.solveAt(c, 500 * kMetersPerYard).elevRad));
    TEST_ASSERT_TRUE(s1.solveAt(c, 1200 * kMetersPerYard).elevRad > s0.solveAt(c, 1200 * kMetersPerYard).elevRad);
}

void test_dsf_truing_recovers_factor() {
    Rifle r = rifle308();
    Load truth = load308();
    truth.dsfN = 1;
    truth.dsfMach[0] = 0.95f;
    truth.dsfFactor[0] = 1.08f;
    ShotConditions c;
    c.useSpinDrift = false;
    const float range = 1150 * kMetersPerYard;
    Solver st(r, truth, Atmosphere());
    const float obs = st.solveAt(c, range).elevRad;
    Load out;
    float mach = 0, f = 0;
    TEST_ASSERT_TRUE(trueDsf(r, load308(), Atmosphere(), c, range, obs, out, mach, f));
    Solver sv(r, out, Atmosphere());
    TEST_ASSERT_FLOAT_WITHIN(0.01f, radToMil(obs), radToMil(sv.solveAt(c, range).elevRad));
    TEST_ASSERT_TRUE(f > 1.0f);
}

void test_mv_temperature_table() {
    Load l = load308();
    l.mvTabN = 3;
    l.mvTabK[0] = cToK(0);  l.mvTabMps[0] = 780;
    l.mvTabK[1] = cToK(20); l.mvTabMps[1] = 790;
    l.mvTabK[2] = cToK(40); l.mvTabMps[2] = 810;
    Solver s(rifle308(), l, Atmosphere());
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 785.0f, s.muzzleVelocity(cToK(10)));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 800.0f, s.muzzleVelocity(cToK(30)));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 775.0f, s.muzzleVelocity(cToK(-10)));   // extrapolates
}

void test_custom_drag_model_matches_g7_equivalent() {
    // A CDM equal to the G7 curve scaled by the form factor must reproduce the G7 solution.
    static float mach[84], cd[84];
    Load g = load308();
    const float sdLb = (g.massKg / kKgPerGrain / 7000.0f) / ((g.diameterM / kMetersPerInch) * (g.diameterM / kMetersPerInch));
    const float formFactor = sdLb / g.bc;
    int n = 0;
    for (float m = 0.0f; m <= 4.0f + 1e-4f; m += 0.05f, ++n) {
        mach[n] = m;
        cd[n] = standardCd(DragModel::G7, m) * formFactor;
    }
    Load cdm = g;
    cdm.cdmMach = mach;
    cdm.cdmCd = cd;
    cdm.cdmN = (uint16_t)n;
    Solver a(rifle308(), g, Atmosphere()), b(rifle308(), cdm, Atmosphere());
    ShotConditions c;
    const float r = 1000 * kMetersPerYard;
    TEST_ASSERT_FLOAT_WITHIN(0.05f, radToMil(a.solveAt(c, r).elevRad), radToMil(b.solveAt(c, r).elevRad));
}

void test_tools_ranging_lead_cant_clicks() {
    // 18" (0.4572 m) target at 2 mil -> 228.6 m
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 228.6f, milRange(0.4572f, 2.0f));
    TEST_ASSERT_FLOAT_WITHIN(0.5f, 100 * kMetersPerYard, moaRange(1.047f * kMetersPerInch, 1.0f));
    // 1.5 m/s walker, 0.5 s TOF at 400 m -> 0.75 m lead -> ~1.875 mil
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 1.875f, radToMil(leadAngleRad(1.5f, 0.5f, 400.0f)));
    float w, e;
    cantError(milToRad(10.0f), degToRad(5.0f), w, e);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.872f, radToMil(w));
    TEST_ASSERT_TRUE(e > 0 && radToMil(e) < 0.05f);
    // group 2" low at 100 yd -> dial up 0.556 mil -> 6 clicks of 0.1
    const float corr = zeroCorrectionRad(-2.0f * kMetersPerInch, 100 * kMetersPerYard);
    TEST_ASSERT_EQUAL(6, clicksFor(corr, milToRad(0.1f)));
    int32_t rv, rm;
    turretTurns(123, 100, rv, rm);
    TEST_ASSERT_EQUAL(1, rv);
    TEST_ASSERT_EQUAL(23, rm);
    turretTurns(-45, 100, rv, rm);
    TEST_ASSERT_EQUAL(0, rv);
    TEST_ASSERT_EQUAL(-45, rm);
}

void test_mpbr_and_twist() {
    float zero = 0, ord = 0;
    const float mpbr = maxPointBlankRange(rifle308(), load308(), Atmosphere(), 8 * kMetersPerInch, zero, ord);
    printf("MPBR 8in: %.0f m, zero %.0f m, max ord at %.0f m\n", mpbr, zero, ord);
    TEST_ASSERT_TRUE(mpbr > 230 && mpbr < 320);       // .308 class: ~270 m
    TEST_ASSERT_TRUE(zero > 180 && zero < 270);
    TEST_ASSERT_TRUE(ord > 80 && ord < zero);
    const float tw = twistForStability(load308(), load308().mvMps, Atmosphere(), 1.5f);
    printf("Twist for Sg 1.5: 1:%.1f in\n", tw / kMetersPerInch);
    TEST_ASSERT_TRUE(tw / kMetersPerInch > 11.0f && tw / kMetersPerInch < 14.5f);
    // Round trip: that twist gives Sg ~1.5
    Rifle r = rifle308();
    r.twistM = tw;
    Solver s(r, load308(), Atmosphere());
    TEST_ASSERT_FLOAT_WITHIN(0.02f, 1.5f, s.stabilityFactor(Atmosphere()));
}

void test_two_zone_wind() {
    Solver s(rifle308(), load308(), Atmosphere());
    ShotConditions one;
    one.useSpinDrift = false;
    one.useAeroJump = false;
    one.windSpeedMps = 4.4704f;
    one.windClock = 3;
    const float r = 600 * kMetersPerYard;
    const float w1 = s.solveAt(one, r).windRad;
    // Zone 2 identical to zone 1 -> same answer
    ShotConditions same = one;
    same.windSplitM = 300;
    same.wind2SpeedMps = one.windSpeedMps;
    same.wind2Clock = 3;
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, w1, s.solveAt(same, r).windRad);
    // Calm far zone -> less drift than full-range wind, but still some
    ShotConditions nearOnly = same;
    nearOnly.wind2SpeedMps = 0;
    const float wn = s.solveAt(nearOnly, r).windRad;
    TEST_ASSERT_TRUE(fabsf(wn) < fabsf(w1) && fabsf(wn) > 0.2f * fabsf(w1));
    // Drift from the two zones adds up (approximately) to the full-range drift
    ShotConditions farOnly = same;
    farOnly.windSpeedMps = 0;
    TEST_ASSERT_TRUE(fabsf(wn) > 0.0f && fabsf(s.solveAt(farOnly, r).windRad) > 0.0f);
    TEST_ASSERT_FLOAT_WITHIN(0.02f * fabsf(w1), w1, wn + s.solveAt(farOnly, r).windRad);
}

void test_bullet_csv_parse() {
    CustomBullet b;
    TEST_ASSERT_TRUE(parseBulletCsv("6.5 Creedmoor, Hornady 140gr ELD-M ,G7,0.326,140,0.264,1.37,2710\r\n", b));
    TEST_ASSERT_TRUE(strcmp(b.caliber, "6.5 Creedmoor") == 0);
    TEST_ASSERT_TRUE(strcmp(b.name, "Hornady 140gr ELD-M") == 0);
    TEST_ASSERT_TRUE(b.model == DragModel::G7);
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.326f, b.bc);
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 2710.0f, b.mvFps);
    const Load l = loadFromPreset(b.view());
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 140 * kKgPerGrain, l.massKg);
    TEST_ASSERT_TRUE(!parseBulletCsv("caliber,name,model,bc,grains,diameter_in,length_in,mv_fps", b));
    TEST_ASSERT_TRUE(!parseBulletCsv("# comment", b));
    TEST_ASSERT_TRUE(!parseBulletCsv("", b));
    TEST_ASSERT_TRUE(!parseBulletCsv(".308,X,G2,0.3,168,0.308,1.2,2650", b));     // bad model
    TEST_ASSERT_TRUE(!parseBulletCsv(".308,X,G1,abc,168,0.308,1.2,2650", b));     // bad number
    TEST_ASSERT_TRUE(!parseBulletCsv(".308,X,G1,0.45,168,0.308,1.2", b));         // too few fields
    TEST_ASSERT_TRUE(!parseBulletCsv(".308,X,G1,0.45,168,0.308,1.2,99999", b));   // out of range
}

// Hornady 308 Win 168 gr ELD Match (item 80966), G1 .523 @ 2700 fps, standard atmosphere.
// Published velocities: 2530 / 2367 / 2210 / 2058 / 1913 fps at 100..500 yd (G1 reference).
void test_hornady_308_168_g1_reference() {
    Load l;
    l.model = DragModel::G1;
    l.bc = 0.523f;
    l.massKg = 168 * kKgPerGrain;
    l.diameterM = 0.308f * kMetersPerInch;
    l.lengthM = 1.215f * kMetersPerInch;
    l.mvMps = 2700 * kMetersPerFoot;
    Rifle r;
    r.zeroRangeM = 200 * kMetersPerYard;
    r.sightHeightM = 1.5f * kMetersPerInch;
    Solver s(r, l, Atmosphere());
    ShotConditions c;
    c.useSpinDrift = false;
    c.useAeroJump = false;
    const float ref[5] = {2530, 2367, 2210, 2058, 1913};
    for (int i = 0; i < 5; ++i) {
        const TrajectoryPoint tp = s.solveAt(c, (i + 1) * 100 * kMetersPerYard);
        const float fps = tp.velocityMps / kMetersPerFoot;
        printf("308 168 ELD-M G1 @%d yd: %.0f fps (Hornady %.0f)\n", (i + 1) * 100, fps, ref[i]);
        TEST_ASSERT_FLOAT_WITHIN(ref[i] * 0.01f, ref[i], fps);
    }
    // Published drop with a 200 yd zero: -8.2 in @300, -23.5 @400, -47.0 @500 (within ~5 %)
    const float drop[3] = {-8.2f, -23.5f, -47.0f};
    for (int i = 0; i < 3; ++i) {
        const float d = s.solveAt(c, (i + 3) * 100 * kMetersPerYard).dropM / kMetersPerInch;
        TEST_ASSERT_FLOAT_WITHIN(fabsf(drop[i]) * 0.05f + 0.3f, drop[i], d);
    }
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

// ------------------------------------------------------------------ drills / scoring

static const DrillDef* drillNamed(const char* n) {
    for (size_t i = 0; i < builtinDrillCount(); ++i)
        if (strcmp(builtinDrill(i).name, n) == 0) return &builtinDrill(i);
    return nullptr;
}

void test_comstock_hit_factor() {
    DrillDef d = *drillNamed("El Presidente");
    StringResult r;
    r.timeUs = 8000000;   // 8.00 s
    r.shots = 12;
    r.hits.a = 10; r.hits.c = 2;           // minor: 50 + 6 = 56
    DrillScore s = scoreDrill(d, &r, 1);
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 56.0f, s.points);
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 7.0f, s.hitFactor);
    d.major = 1;                            // major: 50 + 8 = 58
    s = scoreDrill(d, &r, 1);
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 58.0f, s.points);
    r.hits.a = 9; r.hits.miss = 1;          // minor miss: 45 + 6 - 10 = 41
    d.major = 0;
    s = scoreDrill(d, &r, 1);
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 41.0f, s.points);
    TEST_ASSERT_TRUE(s.higherIsBetter);
    // points never go negative
    StringResult bad;
    bad.timeUs = 1000000;
    bad.hits.miss = 5;
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.0f, scoreDrill(d, &bad, 1).points);
}

void test_virginia_extra_shots() {
    DrillDef d = *drillNamed("Virginia 2/tgt");
    StringResult r;
    r.timeUs = 4000000;
    r.shots = 7;           // one extra shot
    r.hits.a = 6;          // 30 points
    DrillScore s = scoreDrill(d, &r, 1);
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 20.0f, s.points);
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 5.0f, s.hitFactor);
}

void test_time_plus_and_idpa() {
    DrillDef fast = *drillNamed("FAST");
    StringResult r;
    r.timeUs = 6500000;
    r.hits.miss = 1;       // +2 s
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 8.5f, scoreDrill(fast, &r, 1).finalTimeS);
    DrillDef idpa = *drillNamed("IDPA 3-target");
    StringResult q;
    q.timeUs = 5000000;
    q.hits.pd0 = 3; q.hits.pd1 = 2; q.hits.pd3 = 1;   // +2 +3
    q.hits.proc = 1;                                   // +3
    q.hits.noShoot = 1;                                // HNT +5
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 18.0f, scoreDrill(idpa, &q, 1).finalTimeS);
}

void test_steel_challenge_drop_worst_and_cap() {
    DrillDef d = *drillNamed("SC Smoke&Hope");
    StringResult r[5];
    const float t[5] = {3.0f, 2.5f, 4.0f, 2.8f, 2.6f};
    for (int i = 0; i < 5; ++i) r[i].timeUs = (uint32_t)(t[i] * 1e6f);
    r[1].hits.miss = 1;    // 2.5 + 3 = 5.5 -> becomes worst, dropped
    DrillScore s = scoreDrill(d, r, 5);
    TEST_ASSERT_EQUAL(1, s.droppedString);
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 3.0f + 4.0f + 2.8f + 2.6f, s.finalTimeS);
    r[2].timeUs = 45000000;   // capped at 30 s, and now the worst
    s = scoreDrill(d, r, 5);
    TEST_ASSERT_EQUAL(2, s.droppedString);
}

void test_fixed_time_points_only() {
    DrillDef d = *drillNamed("Fixed Time 5s");
    StringResult r;
    r.timeUs = 9999999;
    r.hits.a = 4; r.hits.d = 1;   // 20 + 1
    DrillScore s = scoreDrill(d, &r, 1);
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 21.0f, s.primary);
}

void test_builtin_drills_valid() {
    TEST_ASSERT_TRUE(builtinDrillCount() >= 20);
    for (size_t i = 0; i < builtinDrillCount(); ++i) {
        const DrillDef& d = builtinDrill(i);
        TEST_ASSERT_TRUE(strlen(d.name) > 0);
        TEST_ASSERT_TRUE(d.strings >= 1 && d.strings <= kMaxDrillStrings);
        TEST_ASSERT_TRUE(d.startMode <= 3);
        for (size_t j = 0; j < i; ++j) TEST_ASSERT_TRUE(strcmp(builtinDrill(j).name, d.name) != 0);
    }
}

void test_split_classification() {
    TEST_ASSERT_TRUE(classifySplit(0, 900000, 450000, 1100000) == SplitKind::First);
    TEST_ASSERT_TRUE(classifySplit(1, 200000, 450000, 1100000) == SplitKind::Split);
    TEST_ASSERT_TRUE(classifySplit(2, 500000, 450000, 1100000) == SplitKind::Transition);
    TEST_ASSERT_TRUE(classifySplit(3, 1500000, 450000, 1100000) == SplitKind::Reload);
}

void test_string_edit_and_stats() {
    ShotString s;
    s.add(1000000); s.add(1200000); s.add(1250000); s.add(1450000);
    TEST_ASSERT_TRUE(s.remove(2));            // echo at 1.25 s
    TEST_ASSERT_EQUAL(3, (int)s.count());
    TEST_ASSERT_EQUAL(250000, (int)s.split(2));
    TEST_ASSERT_TRUE(s.insert(1100000));      // missed shot
    TEST_ASSERT_EQUAL(1100000, (int)s.at(1));
    TEST_ASSERT_EQUAL(4, (int)s.count());
    ShotString e;
    e.add(1000000); e.add(1200000); e.add(1400000); e.add(1600000);
    TEST_ASSERT_EQUAL(0, (int)e.stddevSplit());
    e.add(2000000);   // splits 0.2,0.2,0.2,0.4 -> mean 0.25, sd ~0.0866
    TEST_ASSERT_TRUE(e.stddevSplit() > 80000 && e.stddevSplit() < 92000);
}

void test_detector_ducking_and_peaks() {
    DetectorConfig cfg;
    cfg.sensitivity = 8;   // low threshold
    ShotDetector d(cfg);
    auto v = noise(24000, 100, 5);
    addShot(v, 4800, 0.25f, 11);      // "par beep"-level transient, inside duck window
    addShot(v, 14400, 0.95f, 12);     // real shot, also inside the window: loud enough
    d.duckUntil(20000, 0.5f);
    std::vector<uint64_t> on;
    std::vector<float> pk;
    uint64_t o[8];
    float p[8];
    for (size_t i = 0; i < v.size(); i += 240) {
        const size_t k = d.process(&v[i], 240, i, o, 8, p);
        for (size_t j = 0; j < k; ++j) { on.push_back(o[j]); pk.push_back(p[j]); }
    }
    TEST_ASSERT_EQUAL(1, (int)on.size());
    TEST_ASSERT_TRUE(on[0] >= 14400 && on[0] <= 14424);
    TEST_ASSERT_TRUE(pk[0] > 0.6f);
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
    RUN_TEST(test_banded_bc_single_band_equals_plain);
    RUN_TEST(test_dsf_only_affects_low_mach);
    RUN_TEST(test_dsf_truing_recovers_factor);
    RUN_TEST(test_mv_temperature_table);
    RUN_TEST(test_custom_drag_model_matches_g7_equivalent);
    RUN_TEST(test_tools_ranging_lead_cant_clicks);
    RUN_TEST(test_mpbr_and_twist);
    RUN_TEST(test_two_zone_wind);
    RUN_TEST(test_hornady_308_168_g1_reference);
    RUN_TEST(test_bullet_csv_parse);
    RUN_TEST(test_presets_sane_and_solvable);
    RUN_TEST(test_presets_grouped_by_caliber);
    RUN_TEST(test_detector_finds_shots_with_correct_onsets);
    RUN_TEST(test_detector_echo_lockout);
    RUN_TEST(test_detector_ignores_quiet_and_noise);
    RUN_TEST(test_detector_blanking);
    RUN_TEST(test_sensitivity_mapping);
    RUN_TEST(test_comstock_hit_factor);
    RUN_TEST(test_virginia_extra_shots);
    RUN_TEST(test_time_plus_and_idpa);
    RUN_TEST(test_steel_challenge_drop_worst_and_cap);
    RUN_TEST(test_fixed_time_points_only);
    RUN_TEST(test_builtin_drills_valid);
    RUN_TEST(test_split_classification);
    RUN_TEST(test_string_edit_and_stats);
    RUN_TEST(test_detector_ducking_and_peaks);
    RUN_TEST(test_timer_random_delay_and_shots);
    RUN_TEST(test_timer_par_beeps);
    RUN_TEST(test_timer_spy_mode);
    RUN_TEST(test_timer_cancel_before_beep);
    return UNITY_END();
}
