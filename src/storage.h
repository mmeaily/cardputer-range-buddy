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
// Write /rangebuddy/dope.csv (overwrites).
bool saveDope(const rb::TrajectoryPoint* pts, size_t n, bool imperial, bool moa);

}  // namespace storage
