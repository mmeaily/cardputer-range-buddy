// Point-mass (3-DOF) exterior ballistics solver with G1/G7 standard drag.
// Pure C++, no Arduino dependencies, so it can be unit-tested on a host.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace rb {

enum class DragModel : uint8_t { G1 = 0, G7 = 1 };

// Drag coefficient of the standard projectile at a Mach number (linear interpolation).
float standardCd(DragModel model, float mach);

struct Atmosphere {
    float temperatureK   = 288.15f;     // air temperature
    float pressurePa     = 101325.0f;   // *station* (absolute) pressure
    float humidity       = 0.0f;        // relative humidity 0..1
    float altitudeM      = 0.0f;        // informational (used for baro->station conversion)

    float density() const;              // kg/m^3 (humid air)
    float speedOfSound() const;         // m/s
    float densityAltitudeM() const;     // ICAO density altitude

    static Atmosphere standard() { return Atmosphere(); }
    // Station pressure from a sea-level-corrected (altimeter/baro) reading.
    static float stationFromBaro(float baroPa, float altitudeM);
};

struct Load {
    DragModel model   = DragModel::G7;
    float bc          = 0.243f;      // lb/in^2 (as published)
    float massKg      = 0.01134f;    // 175 gr
    float diameterM   = 0.00782f;    // .308"
    float lengthM     = 0.0315f;     // 1.240" (used for spin drift stability)
    float mvMps       = 792.5f;      // muzzle velocity at mvTempK
    float mvTempK     = 288.15f;     // temperature MV was measured at
    float mvTempSens  = 0.0f;        // m/s per K (powder temperature sensitivity)

    // Velocity-banded BC (Sierra style): bcVal[i] applies at speeds >= bcVel[i] (m/s).
    // Sorted by descending velocity; the last band applies below. bcN = 0 -> use `bc`.
    static constexpr int kMaxBands = 5;
    uint8_t bcN = 0;
    float bcVel[kMaxBands] = {0};
    float bcVal[kMaxBands] = {0};

    // Drag scale factors vs Mach (Kestrel-style DSF, for transonic/subsonic truing).
    // Interpolated; 1.0 above (highest Mach + 0.2) so supersonic flight is untouched.
    static constexpr int kMaxDsf = 6;
    uint8_t dsfN = 0;
    float dsfMach[kMaxDsf] = {0};
    float dsfFactor[kMaxDsf] = {0};

    // Muzzle velocity vs powder temperature table (overrides mvTempSens when mvTabN >= 2).
    static constexpr int kMaxMvTab = 5;
    uint8_t mvTabN = 0;
    float mvTabK[kMaxMvTab] = {0};
    float mvTabMps[kMaxMvTab] = {0};

    // Custom drag model: the bullet's own Cd vs Mach (ascending Mach). When set, `bc` and the
    // G-model are ignored and drag uses mass and diameter directly. Storage is owned by caller.
    const float* cdmMach = nullptr;
    const float* cdmCd = nullptr;
    uint16_t cdmN = 0;

    // Drag scale factor at a Mach number (1.0 when no DSF table).
    float dsfAt(float mach) const;
    // Effective G-model BC at a speed (banded or single).
    float bcAt(float speedMps) const;
};

struct Rifle {
    float sightHeightM = 0.0381f;    // 1.5"
    float zeroRangeM   = 91.44f;     // 100 yd
    float twistM       = 0.254f;     // 1:10" (0 = unknown, disables spin drift)
    bool  twistRight   = true;
    float zeroOffsetElevRad = 0.0f;  // POI shift at zero (rarely used)
};

struct ShotConditions {
    Atmosphere atmo;
    float windSpeedMps   = 0.0f;
    float windClock      = 3.0f;     // direction the wind comes FROM, 12 = head wind, 3 = from the right
    float lookAngleRad   = 0.0f;     // uphill positive
    float latitudeRad    = 0.0f;
    float azimuthRad     = 0.0f;     // direction of fire, 0 = north
    bool  useCoriolis    = false;
    bool  useSpinDrift   = true;
    bool  useAeroJump    = true;     // vertical deflection from crosswind (Litz)
    // Optional second wind zone: beyond `windSplitM` (along the line of sight) the wind is
    // wind2SpeedMps from wind2Clock. windSplitM = 0 -> single zone. Aero jump uses zone 1.
    float windSplitM     = 0.0f;
    float wind2SpeedMps  = 0.0f;
    float wind2Clock     = 3.0f;
};

struct TrajectoryPoint {
    float rangeM     = 0;  // along line of sight
    float dropM      = 0;  // vertical offset from LOS (negative = below)
    float windageM   = 0;  // lateral offset (positive = right)
    float velocityMps= 0;
    float mach       = 0;
    float energyJ    = 0;
    float timeS      = 0;
    // Corrections to dial (positive elev = dial UP, positive wind = dial RIGHT)
    float elevRad    = 0;
    float windRad    = 0;
};

struct SolverOptions {
    float dtS        = 0.0005f;   // integration step
    float maxTimeS   = 6.0f;
    float minVelocityMps = 100.0f;
};

class Solver {
public:
    Solver(const Rifle& rifle, const Load& load, const Atmosphere& zeroAtmo,
           const SolverOptions& opt = SolverOptions());

    // Bore elevation (rad, relative to LOS) that zeroes at rifle.zeroRangeM. Computed lazily.
    float zeroAngle();

    // Fill `out` with points at the requested ranges (must be ascending). Returns points written.
    size_t solve(const ShotConditions& c, const float* rangesM, size_t n, TrajectoryPoint* out);

    // Convenience single-range solution.
    TrajectoryPoint solveAt(const ShotConditions& c, float rangeM);

    // Effective muzzle velocity after powder temperature correction.
    float muzzleVelocity(float tempK) const;

    // Miller stability factor (0 if not computable).
    float stabilityFactor(const Atmosphere& a) const;

private:
    size_t integrate(float boreAngle, const ShotConditions& c, const float* rangesM, size_t n,
                     TrajectoryPoint* out, bool correctionsOnly);

    Rifle rifle_;
    Load load_;
    Atmosphere zeroAtmo_;
    SolverOptions opt_;
    float zeroAngle_ = 0.0f;
    float zeroSpinRad_ = 0.0f;   // spin drift at the zero range, absorbed by the windage zero
    bool zeroValid_ = false;
};

// DSF truing: find the drag scale factor at the bullet's Mach at `rangeM` that makes the
// solver predict `observedElevRad`. Adds/updates that point in the returned load.
// Returns false on failure.
bool trueDsf(const Rifle& rifle, const Load& load, const Atmosphere& zeroAtmo, const ShotConditions& c,
             float rangeM, float observedElevRad, Load& out, float& machOut, float& factorOut);

// Muzzle-velocity truing: find the MV that makes the solver predict `observedElevRad`
// of dial at `rangeM` under conditions `c`. Returns the trued MV (m/s) or <0 on failure.
float trueMuzzleVelocity(const Rifle& rifle, const Load& load, const Atmosphere& zeroAtmo,
                         const ShotConditions& c, float rangeM, float observedElevRad);

}  // namespace rb
