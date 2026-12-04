// Helpers shared by the ballistics screens.
#pragma once
#include "rb_ballistics.h"
#include "ui.h"

namespace bal {
rb::Solver makeSolver();              // working profile, zero air per settings
bool useMoa();                        // turret unit is MOA
float angleOut(float rad);            // rad -> MIL or MOA
float angleIn(float v);               // MIL or MOA -> rad
const char* angleUnit();
float clickRad();                     // one turret click in rad
void markDirty();                     // re-solve the main screen
// "3r 12" style turret text for `clicks` (revolutions only when clicksPerRev > 0).
void clicksText(long clicks, char* out, size_t n);
Screen* toolsMenu();
Screen* profilesScreen();
Screen* reticleScreen();
Screen* targetsScreen();
Screen* windScreen();
}  // namespace bal
