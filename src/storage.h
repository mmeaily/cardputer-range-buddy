// microSD logging: shot strings and DOPE card exports (CSV under /rangebuddy).
#pragma once
#include <stddef.h>
#include <stdint.h>

#include "rb_ballistics.h"
#include "rb_presets.h"
#include "rb_timer.h"

namespace storage {

bool begin();
// ISO-8601 local time ("2026-12-04T10:15:00"), or "" when the clock was never set.
void timestamp(char* out, size_t n);
// Load a 16-bit PCM WAV (mono, or the left channel of stereo), at most `maxSec` seconds.
// Returns a malloc'd buffer (caller frees, or hands it to audio::playClip) or nullptr.
int16_t* loadWav(const char* path, uint32_t& n, uint32_t& rate, float maxSec = 4.0f);
// Load /rangebuddy/bullets.csv. Returns the number of valid rows (at most `max`).
size_t loadBullets(rb::CustomBullet* out, size_t max);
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
