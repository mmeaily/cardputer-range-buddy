// Unit conversions. Everything inside rb_core is SI (m, m/s, kg, K, Pa).
#pragma once

namespace rb {

constexpr float kPi = 3.14159265358979f;

constexpr float kMetersPerYard  = 0.9144f;
constexpr float kMetersPerFoot  = 0.3048f;
constexpr float kMetersPerInch  = 0.0254f;
constexpr float kKgPerGrain     = 6.479891e-5f;
constexpr float kPaPerInHg      = 3386.389f;
constexpr float kPaPerHpa       = 100.0f;
constexpr float kMpsPerMph      = 0.44704f;
constexpr float kJoulePerFtLbf  = 1.3558179f;

inline float fToK(float f) { return (f - 32.0f) * 5.0f / 9.0f + 273.15f; }
inline float kToF(float k) { return (k - 273.15f) * 9.0f / 5.0f + 32.0f; }
inline float cToK(float c) { return c + 273.15f; }
inline float kToC(float k) { return k - 273.15f; }

// Angular units. "mil" here is the milliradian (MRAD) used on MIL scopes.
inline float radToMil(float r) { return r * 1000.0f; }
inline float radToMoa(float r) { return r * (180.0f / kPi) * 60.0f; }
inline float milToRad(float m) { return m / 1000.0f; }
inline float moaToRad(float m) { return m / 60.0f * (kPi / 180.0f); }
inline float degToRad(float d) { return d * (kPi / 180.0f); }
inline float radToDeg(float r) { return r * (180.0f / kPi); }

}  // namespace rb
