// Field calculators built on the solver: mil-relation ranging, moving-target lead, cant error,
// zeroing clicks, turret revolutions, MPBR, twist recommendation. Pure C++, host-tested.
#pragma once
#include <stdint.h>

#include "rb_ballistics.h"

namespace rb {

// Mil-relation ranging: target size (m) and its angular size (mil) -> range (m).
float milRange(float targetSizeM, float sizeMil);
// Same with MOA reading.
float moaRange(float targetSizeM, float sizeMoa);

// Lead for a target moving across the line of fire at `speedMps`: angle (rad) to hold ahead,
// using the time of flight at that range.
float leadAngleRad(float speedMps, float timeOfFlightS, float rangeM);

// Cant: induced errors (rad) for a dialed elevation `elevRad` and a cant angle `cantRad`.
// windErr: the shot goes this far toward the low side; elevErr: lost elevation (positive = low).
void cantError(float elevRad, float cantRad, float& windErrRad, float& elevErrRad);

// Zeroing assistant: group offset at range (m, + = high / right) -> correction angle (rad,
// + = dial up / right). Clicks = round(angle / clickRad).
float zeroCorrectionRad(float offsetM, float rangeM);
int32_t clicksFor(float angleRad, float clickRad);

// Turret display: split `clicks` into whole revolutions + remainder clicks.
void turretTurns(int32_t clicks, int32_t clicksPerRev, int32_t& revs, int32_t& rem);

// Max point-blank range for a vital zone of diameter `vitalM`: finds the zero range that
// maximises the range over which the bullet stays within +/- vitalM/2 of the line of sight,
// for the given rifle/load in atmosphere `a`. Returns MPBR (m); also the optimal zero and
// the range of max ordinate. Returns 0 on failure.
float maxPointBlankRange(const Rifle& rifle, const Load& load, const Atmosphere& a, float vitalM,
                         float& bestZeroM, float& maxOrdRangeM);

// Twist (m per turn) needed for a target Miller stability `sgTarget` at `mvMps`, in `a`.
float twistForStability(const Load& load, float mvMps, const Atmosphere& a, float sgTarget);

}  // namespace rb
