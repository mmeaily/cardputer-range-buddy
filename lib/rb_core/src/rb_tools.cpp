#include "rb_tools.h"

#include <math.h>

#include "rb_units.h"

namespace rb {

float milRange(float sizeM, float mil) { return mil > 0 ? sizeM * 1000.0f / mil : 0.0f; }

float moaRange(float sizeM, float moa) { return moa > 0 ? sizeM / tanf(moaToRad(moa)) : 0.0f; }

float leadAngleRad(float speedMps, float tof, float rangeM) {
    return rangeM > 0 ? atanf(speedMps * tof / rangeM) : 0.0f;
}

void cantError(float elevRad, float cantRad, float& windErr, float& elevErr) {
    windErr = elevRad * sinf(cantRad);
    elevErr = elevRad * (1.0f - cosf(cantRad));
}

float zeroCorrectionRad(float offsetM, float rangeM) { return rangeM > 0 ? -atanf(offsetM / rangeM) : 0.0f; }

int32_t clicksFor(float angleRad, float clickRad) {
    return clickRad > 0 ? (int32_t)lroundf(angleRad / clickRad) : 0;
}

void turretTurns(int32_t clicks, int32_t perRev, int32_t& revs, int32_t& rem) {
    if (perRev <= 0) {
        revs = 0;
        rem = clicks;
        return;
    }
    const int32_t a = clicks < 0 ? -clicks : clicks;
    revs = a / perRev;
    rem = a % perRev;
    if (clicks < 0) {
        revs = -revs;
        rem = -rem;
    }
}

float maxPointBlankRange(const Rifle& rifle, const Load& load, const Atmosphere& a, float vitalM,
                         float& bestZeroM, float& maxOrdRangeM) {
    const float half = vitalM * 0.5f;
    constexpr int kN = 120;
    float ranges[kN];
    for (int i = 0; i < kN; ++i) ranges[i] = 5.0f + i * 5.0f;   // 5 .. 600 m
    TrajectoryPoint pts[kN];
    ShotConditions c;
    c.atmo = a;
    c.useSpinDrift = false;
    c.useAeroJump = false;

    // For a given zero, the point-blank range ends where the path first leaves the zone,
    // and the path must also not rise above +half. Search zero range for max PBR.
    auto evaluate = [&](float zero, float& pbr, float& ordR) {
        Rifle r = rifle;
        r.zeroRangeM = zero;
        Solver s(r, load, a);
        const size_t n = s.solve(c, ranges, kN, pts);
        pbr = 0;
        ordR = 0;
        float maxY = -1e9f;
        bool tooHigh = false;
        for (size_t i = 0; i < n; ++i) {
            if (pts[i].dropM > maxY) {
                maxY = pts[i].dropM;
                ordR = pts[i].rangeM;
            }
            if (pts[i].dropM > half) tooHigh = true;
            if (pts[i].dropM < -half) break;
            pbr = pts[i].rangeM;
        }
        return !tooHigh;
    };

    float best = 0, bestZ = 0, bestOrd = 0;
    for (float z = 25.0f; z <= 400.0f; z += 5.0f) {
        float pbr, ordR;
        if (evaluate(z, pbr, ordR) && pbr > best) {
            best = pbr;
            bestZ = z;
            bestOrd = ordR;
        }
    }
    // refine around the best zero in 1 m steps
    for (float z = bestZ - 5.0f; z <= bestZ + 5.0f && bestZ > 0; z += 1.0f) {
        float pbr, ordR;
        if (z > 10.0f && evaluate(z, pbr, ordR) && pbr > best) {
            best = pbr;
            bestZ = z;
            bestOrd = ordR;
        }
    }
    bestZeroM = bestZ;
    maxOrdRangeM = bestOrd;
    return best;
}

float twistForStability(const Load& load, float mvMps, const Atmosphere& a, float sgTarget) {
    if (load.diameterM <= 0 || load.lengthM <= 0 || sgTarget <= 0) return 0;
    const float grains = load.massKg / kKgPerGrain;
    const float dIn = load.diameterM / kMetersPerInch;
    const float lCal = (load.lengthM / kMetersPerInch) / dIn;
    const float vFps = mvMps / kMetersPerFoot;
    const float tF = kToF(a.temperatureK);
    const float pInHg = a.pressurePa / kPaPerInHg;
    const float corr = cbrtf(vFps / 2800.0f) * ((tF + 460.0f) / 519.0f) * (29.92f / pInHg);
    // Sg = 30 m / (t^2 d^3 l (1 + l^2)) * corr  ->  t (calibers)
    const float t2 = 30.0f * grains * corr / (sgTarget * dIn * dIn * dIn * lCal * (1.0f + lCal * lCal));
    if (t2 <= 0) return 0;
    return sqrtf(t2) * dIn * kMetersPerInch;
}

}  // namespace rb
