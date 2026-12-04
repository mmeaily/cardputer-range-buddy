// microSD logging: shot strings and DOPE card exports (CSV under /rangebuddy).
#pragma once
#include <stddef.h>
#include <stdint.h>

#include "rb_ballistics.h"
#include "rb_timer.h"

namespace storage {

bool begin();
bool available();
// Append one string to /rangebuddy/strings.csv. Returns false if no card.
bool logString(uint32_t session, uint32_t stringNo, const char* mode, const rb::ShotString& s);
// Fill `out` with /rangebuddy/wav/sSSS_NNN.wav (creates the folder). False if no card.
bool wavPath(char* out, size_t n, uint32_t session, uint32_t stringNo);
// Append a drill result to /rangebuddy/drills.csv.
bool logDrill(const char* name, const char* scoring, float rawTimeS, float finalTimeS, float points, float hf);
// Write /rangebuddy/dope.csv (overwrites).
bool saveDope(const rb::TrajectoryPoint* pts, size_t n, bool imperial, bool moa);

}  // namespace storage
