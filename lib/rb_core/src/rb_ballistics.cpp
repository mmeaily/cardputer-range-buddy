#include "rb_ballistics.h"

#include <math.h>

#include "rb_units.h"

namespace rb {

namespace {

struct CdPoint { float mach, cd; };

// Standard drag tables (Cd vs Mach), as published from the BRL / JBM data sets.
const CdPoint kG1[] = {
    {0.00f,0.2629f},{0.05f,0.2558f},{0.10f,0.2487f},{0.15f,0.2413f},{0.20f,0.2344f},
    {0.25f,0.2278f},{0.30f,0.2214f},{0.35f,0.2155f},{0.40f,0.2104f},{0.45f,0.2061f},
    {0.50f,0.2032f},{0.55f,0.2020f},{0.60f,0.2034f},{0.70f,0.2165f},{0.725f,0.2230f},
    {0.75f,0.2313f},{0.775f,0.2417f},{0.80f,0.2546f},{0.825f,0.2706f},{0.85f,0.2901f},
    {0.875f,0.3136f},{0.90f,0.3415f},{0.925f,0.3734f},{0.95f,0.4084f},{0.975f,0.4448f},
    {1.00f,0.4805f},{1.025f,0.5136f},{1.05f,0.5427f},{1.075f,0.5677f},{1.10f,0.5883f},
    {1.125f,0.6053f},{1.15f,0.6191f},{1.20f,0.6393f},{1.25f,0.6518f},{1.30f,0.6589f},
    {1.35f,0.6621f},{1.40f,0.6625f},{1.45f,0.6607f},{1.50f,0.6573f},{1.55f,0.6528f},
    {1.60f,0.6474f},{1.65f,0.6413f},{1.70f,0.6347f},{1.75f,0.6280f},{1.80f,0.6210f},
    {1.85f,0.6141f},{1.90f,0.6072f},{1.95f,0.6003f},{2.00f,0.5934f},{2.05f,0.5867f},
    {2.10f,0.5804f},{2.15f,0.5743f},{2.20f,0.5685f},{2.25f,0.5630f},{2.30f,0.5577f},
    {2.35f,0.5527f},{2.40f,0.5481f},{2.45f,0.5438f},{2.50f,0.5397f},{2.60f,0.5325f},
    {2.70f,0.5264f},{2.80f,0.5211f},{2.90f,0.5168f},{3.00f,0.5133f},{3.10f,0.5105f},
    {3.20f,0.5084f},{3.30f,0.5067f},{3.40f,0.5054f},{3.50f,0.5040f},{3.60f,0.5030f},
    {3.70f,0.5022f},{3.80f,0.5016f},{3.90f,0.5010f},{4.00f,0.5006f},{4.20f,0.4998f},
    {4.40f,0.4995f},{4.60f,0.4992f},{4.80f,0.4990f},{5.00f,0.4988f},
};

const CdPoint kG7[] = {
    {0.00f,0.1198f},{0.05f,0.1197f},{0.10f,0.1196f},{0.15f,0.1194f},{0.20f,0.1193f},
    {0.25f,0.1194f},{0.30f,0.1194f},{0.35f,0.1194f},{0.40f,0.1193f},{0.45f,0.1193f},
    {0.50f,0.1194f},{0.55f,0.1193f},{0.60f,0.1194f},{0.65f,0.1197f},{0.70f,0.1202f},
    {0.725f,0.1207f},{0.75f,0.1215f},{0.775f,0.1226f},{0.80f,0.1242f},{0.825f,0.1266f},
    {0.85f,0.1306f},{0.875f,0.1368f},{0.90f,0.1464f},{0.925f,0.1660f},{0.95f,0.2054f},
    {0.975f,0.2993f},{1.00f,0.3803f},{1.025f,0.4015f},{1.05f,0.4043f},{1.075f,0.4034f},
    {1.10f,0.4014f},{1.125f,0.3987f},{1.15f,0.3955f},{1.20f,0.3884f},{1.25f,0.3810f},
    {1.30f,0.3732f},{1.35f,0.3657f},{1.40f,0.3580f},{1.50f,0.3440f},{1.55f,0.3376f},
    {1.60f,0.3315f},{1.65f,0.3260f},{1.70f,0.3209f},{1.75f,0.3160f},{1.80f,0.3117f},
    {1.85f,0.3078f},{1.90f,0.3042f},{1.95f,0.3010f},{2.00f,0.2980f},{2.05f,0.2951f},
    {2.10f,0.2922f},{2.15f,0.2892f},{2.20f,0.2864f},{2.25f,0.2835f},{2.30f,0.2807f},
    {2.35f,0.2779f},{2.40f,0.2752f},{2.45f,0.2725f},{2.50f,0.2697f},{2.55f,0.2670f},
    {2.60f,0.2643f},{2.65f,0.2615f},{2.70f,0.2588f},{2.75f,0.2561f},{2.80f,0.2533f},
    {2.85f,0.2506f},{2.90f,0.2479f},{2.95f,0.2451f},{3.00f,0.2424f},{3.10f,0.2368f},
    {3.20f,0.2313f},{3.30f,0.2258f},{3.40f,0.2205f},{3.50f,0.2154f},{3.60f,0.2106f},
    {3.70f,0.2060f},{3.80f,0.2017f},{3.90f,0.1975f},{4.00f,0.1935f},{4.20f,0.1861f},
    {4.40f,0.1793f},{4.60f,0.1730f},{4.80f,0.1672f},{5.00f,0.1618f},
};

template <size_t N>
float interp(const CdPoint (&t)[N], float m) {
    if (m <= t[0].mach) return t[0].cd;
    if (m >= t[N - 1].mach) return t[N - 1].cd;
    // binary search for the bracketing interval
    size_t lo = 0, hi = N - 1;
    while (hi - lo > 1) {
        size_t mid = (lo + hi) / 2;
        if (t[mid].mach <= m) lo = mid; else hi = mid;
    }
    const float f = (m - t[lo].mach) / (t[hi].mach - t[lo].mach);
    return t[lo].cd + f * (t[hi].cd - t[lo].cd);
}

constexpr float kG = 9.80665f;
constexpr float kOmegaEarth = 7.292115e-5f;
constexpr float kBcToKgM2 = 703.0696f;   // 1 lb/in^2 in kg/m^2

struct Vec3 { float x, y, z; };
inline Vec3 operator+(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline Vec3 operator*(Vec3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
inline float norm(Vec3 a) { return sqrtf(a.x * a.x + a.y * a.y + a.z * a.z); }
inline Vec3 cross(Vec3 a, Vec3 b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

float cdmCd(const Load& l, float m) {
    if (m <= l.cdmMach[0]) return l.cdmCd[0];
    const int n = l.cdmN;
    if (m >= l.cdmMach[n - 1]) return l.cdmCd[n - 1];
    int lo = 0, hi = n - 1;
    while (hi - lo > 1) {
        const int mid = (lo + hi) / 2;
        if (l.cdmMach[mid] <= m) lo = mid; else hi = mid;
    }
    const float f = (m - l.cdmMach[lo]) / (l.cdmMach[hi] - l.cdmMach[lo]);
    return l.cdmCd[lo] + f * (l.cdmCd[hi] - l.cdmCd[lo]);
}

}  // namespace

float standardCd(DragModel model, float mach) {
    return model == DragModel::G1 ? interp(kG1, mach) : interp(kG7, mach);
}

// ---------------------------------------------------------------- Atmosphere

float Atmosphere::density() const {
    const float tc = temperatureK - 273.15f;
    // Arden Buck saturation vapour pressure (hPa)
    const float esHpa = 6.1121f * expf((18.678f - tc / 234.5f) * (tc / (257.14f + tc)));
    float pv = humidity * esHpa * 100.0f;
    if (pv < 0) pv = 0;
    const float pd = pressurePa - pv;
    return pd / (287.058f * temperatureK) + pv / (461.495f * temperatureK);
}

float Atmosphere::speedOfSound() const { return 20.0468f * sqrtf(temperatureK); }

float Atmosphere::densityAltitudeM() const {
    const float ratio = density() / 1.225f;
    return (288.15f / 0.0065f) * (1.0f - powf(ratio, 1.0f / 4.25588f));
}

float Atmosphere::stationFromBaro(float baroPa, float altitudeM) {
    return baroPa * powf(1.0f - 2.25577e-5f * altitudeM, 5.25588f);
}

// ---------------------------------------------------------------- Solver

Solver::Solver(const Rifle& rifle, const Load& load, const Atmosphere& zeroAtmo,
               const SolverOptions& opt)
    : rifle_(rifle), load_(load), zeroAtmo_(zeroAtmo), opt_(opt) {}

float Load::dsfAt(float mach) const {
    if (dsfN == 0) return 1.0f;
    // points sorted ascending by Mach (callers keep them sorted)
    const float topM = dsfMach[dsfN - 1];
    if (mach >= topM + 0.2f) return 1.0f;
    if (mach >= topM) {   // ramp back to 1.0 above the highest point
        const float f = (mach - topM) / 0.2f;
        return dsfFactor[dsfN - 1] + f * (1.0f - dsfFactor[dsfN - 1]);
    }
    if (mach <= dsfMach[0]) return dsfFactor[0];
    for (int i = 1; i < dsfN; ++i) {
        if (mach <= dsfMach[i]) {
            const float f = (mach - dsfMach[i - 1]) / (dsfMach[i] - dsfMach[i - 1]);
            return dsfFactor[i - 1] + f * (dsfFactor[i] - dsfFactor[i - 1]);
        }
    }
    return dsfFactor[dsfN - 1];
}

float Load::bcAt(float speed) const {
    if (bcN == 0) return bc;
    for (int i = 0; i < bcN; ++i)
        if (speed >= bcVel[i]) return bcVal[i];
    return bcVal[bcN - 1];
}

float Solver::muzzleVelocity(float tempK) const {
    if (load_.mvTabN >= 2) {
        const int n = load_.mvTabN;
        if (tempK <= load_.mvTabK[0]) {
            const float s = (load_.mvTabMps[1] - load_.mvTabMps[0]) / (load_.mvTabK[1] - load_.mvTabK[0]);
            return load_.mvTabMps[0] + s * (tempK - load_.mvTabK[0]);
        }
        for (int i = 1; i < n; ++i) {
            if (tempK <= load_.mvTabK[i] || i == n - 1) {
                const float s = (load_.mvTabMps[i] - load_.mvTabMps[i - 1]) / (load_.mvTabK[i] - load_.mvTabK[i - 1]);
                return load_.mvTabMps[i - 1] + s * (tempK - load_.mvTabK[i - 1]);
            }
        }
    }
    return load_.mvMps + load_.mvTempSens * (tempK - load_.mvTempK);
}

float Solver::stabilityFactor(const Atmosphere& a) const {
    if (rifle_.twistM <= 0 || load_.diameterM <= 0 || load_.lengthM <= 0) return 0;
    const float grains = load_.massKg / kKgPerGrain;
    const float dIn = load_.diameterM / kMetersPerInch;
    const float tCal = (rifle_.twistM / kMetersPerInch) / dIn;
    const float lCal = (load_.lengthM / kMetersPerInch) / dIn;
    float sg = 30.0f * grains / (tCal * tCal * dIn * dIn * dIn * lCal * (1.0f + lCal * lCal));
    const float vFps = muzzleVelocity(a.temperatureK) / kMetersPerFoot;
    sg *= cbrtf(vFps / 2800.0f);
    const float tF = kToF(a.temperatureK);
    const float pInHg = a.pressurePa / kPaPerInHg;
    sg *= ((tF + 460.0f) / (59.0f + 460.0f)) * (29.92f / pInHg);
    return sg;
}

size_t Solver::integrate(float boreAngle, const ShotConditions& c, const float* rangesM, size_t n,
                         TrajectoryPoint* out, bool zeroing) {
    const float rho = c.atmo.density();
    const float sos = c.atmo.speedOfSound();
    // Drag constant: G-model uses 1/(BC); a custom drag model uses the bullet's own d^2/m.
    const bool cdm = load_.cdmN >= 2 && load_.cdmMach && load_.cdmCd;
    const float kRho = rho * (kPi / 8.0f);
    const float kCdm = cdm ? kRho * load_.diameterM * load_.diameterM / load_.massKg : 0.0f;
    const bool banded = load_.bcN > 0;
    const float kBase = kRho / (load_.bc * kBcToKgM2);
    const float v0 = muzzleVelocity(c.atmo.temperatureK);

    // Frame: x along line of sight, y perpendicular up, z right.
    const Vec3 grav = {-kG * sinf(c.lookAngleRad), -kG * cosf(c.lookAngleRad), 0.0f};
    Vec3 wind = {0, 0, 0}, wind1 = {0, 0, 0}, wind2 = {0, 0, 0};
    const bool twoZones = !zeroing && c.windSplitM > 0.0f;
    if (!zeroing) {
        const float phi = degToRad(c.windClock * 30.0f);
        wind1 = {-c.windSpeedMps * cosf(phi), 0.0f, -c.windSpeedMps * sinf(phi)};
        const float phi2 = degToRad(c.wind2Clock * 30.0f);
        wind2 = {-c.wind2SpeedMps * cosf(phi2), 0.0f, -c.wind2SpeedMps * sinf(phi2)};
        wind = wind1;
    }
    Vec3 omega = {0, 0, 0};
    if (!zeroing && c.useCoriolis) {
        const float cl = cosf(c.latitudeRad), sl = sinf(c.latitudeRad);
        omega = {kOmegaEarth * cl * cosf(c.azimuthRad), kOmegaEarth * sl,
                 -kOmegaEarth * cl * sinf(c.azimuthRad)};
    }
    const DragModel model = load_.model;
    auto accel = [&](const Vec3& v) -> Vec3 {
        const Vec3 va = {v.x - wind.x, v.y - wind.y, v.z - wind.z};
        const float speed = norm(va);
        const float mach = speed / sos;
        float k;
        if (cdm) {
            k = kCdm * cdmCd(load_, mach) * speed;
        } else {
            const float kb = banded ? kRho / (load_.bcAt(speed) * kBcToKgM2) : kBase;
            k = kb * standardCd(model, mach) * speed;
        }
        if (load_.dsfN) k *= load_.dsfAt(mach);
        Vec3 a = va * (-k) + grav;
        if (omega.x != 0 || omega.y != 0 || omega.z != 0) a = a + cross(omega, v) * -2.0f;
        return a;
    };

    Vec3 p = {0.0f, -rifle_.sightHeightM, 0.0f};
    Vec3 v = {v0 * cosf(boreAngle), v0 * sinf(boreAngle), 0.0f};
    float t = 0.0f;
    const float dt = opt_.dtS;
    size_t idx = 0;

    // Rangeless points (range 0) get the muzzle state.
    while (idx < n && rangesM[idx] <= 0.0f) {
        TrajectoryPoint& o = out[idx++];
        o = TrajectoryPoint();
        o.dropM = p.y;
        o.velocityMps = v0;
        o.mach = v0 / sos;
        o.energyJ = 0.5f * load_.massKg * v0 * v0;
    }

    while (idx < n && t < opt_.maxTimeS) {
        // RK4 step on (p, v)
        if (twoZones) wind = p.x >= c.windSplitM ? wind2 : wind1;
        const Vec3 k1v = accel(v);
        const Vec3 k1p = v;
        const Vec3 v2 = v + k1v * (dt * 0.5f);
        const Vec3 k2v = accel(v2);
        const Vec3 k2p = v2;
        const Vec3 v3 = v + k2v * (dt * 0.5f);
        const Vec3 k3v = accel(v3);
        const Vec3 k3p = v3;
        const Vec3 v4 = v + k3v * dt;
        const Vec3 k4v = accel(v4);
        const Vec3 k4p = v4;
        const Vec3 pn = p + (k1p + k2p * 2.0f + k3p * 2.0f + k4p) * (dt / 6.0f);
        const Vec3 vn = v + (k1v + k2v * 2.0f + k3v * 2.0f + k4v) * (dt / 6.0f);
        const float tn = t + dt;

        while (idx < n && pn.x >= rangesM[idx]) {
            const float f = (rangesM[idx] - p.x) / (pn.x - p.x);
            TrajectoryPoint& o = out[idx++];
            o.rangeM = rangesM[idx - 1];
            o.dropM = p.y + f * (pn.y - p.y);
            o.windageM = p.z + f * (pn.z - p.z);
            o.timeS = t + f * dt;
            const Vec3 vi = v + (vn + v * -1.0f) * f;
            o.velocityMps = norm(vi);
            o.mach = o.velocityMps / sos;
            o.energyJ = 0.5f * load_.massKg * o.velocityMps * o.velocityMps;
        }
        p = pn;
        v = vn;
        t = tn;
        if (norm(v) < opt_.minVelocityMps) break;
    }

    if (!zeroing) {
        // Post-hoc corrections: spin drift (Litz) and aerodynamic jump (Litz).
        const float sg = stabilityFactor(c.atmo);
        const float dirSign = rifle_.twistRight ? 1.0f : -1.0f;
        const float phi = degToRad(c.windClock * 30.0f);
        const float crossFromRightMph = c.windSpeedMps * sinf(phi) / kMpsPerMph;
        float ajRad = 0;
        if (c.useAeroJump && sg > 0 && load_.diameterM > 0) {
            const float lCal = load_.lengthM / load_.diameterM;
            const float ajMoaPerMph = 0.01f * sg - 0.0024f * lCal + 0.032f;
            // RH twist: wind from the right pushes the impact DOWN.
            ajRad = moaToRad(-ajMoaPerMph * crossFromRightMph * dirSign);
        }
        for (size_t i = 0; i < idx; ++i) {
            TrajectoryPoint& o = out[i];
            if (c.useSpinDrift && sg > 0 && o.timeS > 0) {
                const float sdIn = 1.25f * (sg + 1.2f) * powf(o.timeS, 1.83f);
                o.windageM += dirSign * sdIn * kMetersPerInch - zeroSpinRad_ * o.rangeM;
            }
            o.dropM += ajRad * o.rangeM;
            if (o.rangeM > 0) {
                o.elevRad = -atan2f(o.dropM, o.rangeM) - rifle_.zeroOffsetElevRad;
                o.windRad = -atan2f(o.windageM, o.rangeM);
            }
        }
    }
    return idx;
}

float Solver::zeroAngle() {
    if (zeroValid_) return zeroAngle_;
    ShotConditions zc;
    zc.atmo = zeroAtmo_;
    const float r = rifle_.zeroRangeM;
    auto dropAt = [&](float a) {
        TrajectoryPoint tp;
        if (integrate(a, zc, &r, 1, &tp, true) != 1) return -1e3f;
        return tp.dropM;
    };
    float a0 = 0.0f, a1 = 0.004f;
    float y0 = dropAt(a0), y1 = dropAt(a1);
    for (int i = 0; i < 25 && fabsf(y1) > 1e-5f; ++i) {
        if (y1 == y0) break;
        const float a2 = a1 - y1 * (a1 - a0) / (y1 - y0);
        a0 = a1; y0 = y1;
        a1 = a2; y1 = dropAt(a1);
    }
    zeroAngle_ = a1;
    zeroValid_ = true;

    // Zeroing the rifle also zeroes windage at the zero range, which absorbs the spin drift
    // there. Remember that drift as an angle so corrections read exactly 0 at the zero range.
    zeroSpinRad_ = 0.0f;
    TrajectoryPoint tp;
    if (integrate(zeroAngle_, zc, &r, 1, &tp, true) == 1 && r > 0) {
        const float sg = stabilityFactor(zeroAtmo_);
        if (sg > 0 && tp.timeS > 0) {
            const float sdIn = 1.25f * (sg + 1.2f) * powf(tp.timeS, 1.83f);
            zeroSpinRad_ = (rifle_.twistRight ? 1.0f : -1.0f) * sdIn * kMetersPerInch / r;
        }
    }
    return zeroAngle_;
}

size_t Solver::solve(const ShotConditions& c, const float* rangesM, size_t n, TrajectoryPoint* out) {
    return integrate(zeroAngle(), c, rangesM, n, out, false);
}

TrajectoryPoint Solver::solveAt(const ShotConditions& c, float rangeM) {
    TrajectoryPoint tp;
    solve(c, &rangeM, 1, &tp);
    return tp;
}

bool trueDsf(const Rifle& rifle, const Load& load, const Atmosphere& zeroAtmo, const ShotConditions& c,
             float rangeM, float observedElevRad, Load& out, float& machOut, float& factorOut) {
    // Mach of the bullet at that range with the current table.
    Solver s0(rifle, load, zeroAtmo);
    const TrajectoryPoint tp0 = s0.solveAt(c, rangeM);
    if (tp0.rangeM <= 0) return false;
    const float mach = tp0.mach;
    auto withFactor = [&](float f) {
        Load l = load;
        int idx = -1;
        for (int i = 0; i < l.dsfN; ++i)
            if (fabsf(l.dsfMach[i] - mach) < 0.02f) idx = i;
        if (idx < 0) {
            if (l.dsfN >= Load::kMaxDsf) return l;   // full: caller must clear points
            // insert sorted
            int pos = l.dsfN;
            while (pos > 0 && l.dsfMach[pos - 1] > mach) {
                l.dsfMach[pos] = l.dsfMach[pos - 1];
                l.dsfFactor[pos] = l.dsfFactor[pos - 1];
                --pos;
            }
            l.dsfMach[pos] = mach;
            l.dsfFactor[pos] = f;
            ++l.dsfN;
        } else {
            l.dsfFactor[idx] = f;
        }
        return l;
    };
    auto err = [&](float f) {
        Load l = withFactor(f);
        Solver s(rifle, l, zeroAtmo);
        const TrajectoryPoint tp = s.solveAt(c, rangeM);
        if (tp.rangeM <= 0) return 1.0f;
        return tp.elevRad - observedElevRad;
    };
    float f0 = 0.9f, f1 = 1.1f;
    float e0 = err(f0), e1 = err(f1);
    for (int i = 0; i < 30 && fabsf(e1) > 2e-6f; ++i) {
        if (e1 == e0) return false;
        float f2 = f1 - e1 * (f1 - f0) / (e1 - e0);
        if (f2 < 0.3f) f2 = 0.3f;
        if (f2 > 3.0f) f2 = 3.0f;
        f0 = f1; e0 = e1;
        f1 = f2; e1 = err(f1);
    }
    if (fabsf(e1) > 1e-4f) return false;
    out = withFactor(f1);
    machOut = mach;
    factorOut = f1;
    return true;
}

float trueMuzzleVelocity(const Rifle& rifle, const Load& load, const Atmosphere& zeroAtmo,
                         const ShotConditions& c, float rangeM, float observedElevRad) {
    auto err = [&](float mv) {
        Load l = load;
        l.mvMps = mv;
        // Keep the temperature model: the trued MV is referenced to load.mvTempK.
        Solver s(rifle, l, zeroAtmo);
        TrajectoryPoint tp = s.solveAt(c, rangeM);
        if (tp.rangeM <= 0) return 1.0f;  // not reached: needs more velocity
        return tp.elevRad - observedElevRad;
    };
    float m0 = load.mvMps * 0.97f, m1 = load.mvMps * 1.03f;
    float e0 = err(m0), e1 = err(m1);
    for (int i = 0; i < 30 && fabsf(e1) > 2e-6f; ++i) {
        if (e1 == e0) return -1.0f;
        float m2 = m1 - e1 * (m1 - m0) / (e1 - e0);
        if (m2 < 50.0f) m2 = 50.0f;
        if (m2 > 2000.0f) m2 = 2000.0f;
        m0 = m1; e0 = e1;
        m1 = m2; e1 = err(m1);
    }
    return fabsf(e1) <= 1e-4f ? m1 : -1.0f;
}

}  // namespace rb
