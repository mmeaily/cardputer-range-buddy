// Factory bullet/load presets by caliber. Data is from manufacturers' published BCs and
// factory muzzle velocities (24"-ish test barrels); lengths are approximate (used only for
// spin-drift/stability). Always verify against the box / maker's site and chronograph your rifle.
#pragma once
#include <stddef.h>

#include "rb_ballistics.h"

namespace rb {

struct BulletPreset {
    const char* caliber;   // grouping key, e.g. "6.5 Creedmoor"
    const char* name;      // e.g. "Hornady 140gr ELD-M"
    DragModel model;
    float bc;              // lb/in^2 for `model`
    float grains;
    float diameterIn;
    float lengthIn;        // approximate
    float mvFps;           // typical factory muzzle velocity
};

size_t presetCount();
const BulletPreset& preset(size_t i);
// Index of the preset whose name matches exactly, or -1.
int findPreset(const char* name);

// Distinct calibers in table order.
size_t caliberCount();
const char* caliberName(size_t i);
// Presets belonging to a caliber: fills `out` with preset indices, returns count.
size_t presetsForCaliber(const char* caliber, size_t* out, size_t maxOut);

// Apply a preset to a Load (SI). MV is referenced to 15 C (59 F) with no temperature sensitivity.
Load loadFromPreset(const BulletPreset& p);

// User bullet from the SD card CSV (owns its strings).
struct CustomBullet {
    char caliber[24];
    char name[32];
    DragModel model;
    float bc, grains, diameterIn, lengthIn, mvFps;
    BulletPreset view() const { return {caliber, name, model, bc, grains, diameterIn, lengthIn, mvFps}; }
};
// Parse one CSV line: caliber,name,G1|G7,bc,grains,diameter_in,length_in,mv_fps
// Returns false for blank lines, comments (#), the header and invalid rows.
bool parseBulletCsv(const char* line, CustomBullet& out);

}  // namespace rb
