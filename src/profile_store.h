// Rifle/load profile slots in NVS. The working profile is g_settings.profile (+ profileExt);
// slots are snapshots that can be loaded into it, and the active slot is written back on edit.
#pragma once
#include <stddef.h>
#include <stdint.h>

#include "settings.h"

namespace profiles {

constexpr int kSlots = 8;

struct Slot {
    uint32_t magic;
    char name[20];
    Profile profile;
    ProfileExt ext;
    int32_t zeroAtmoCurrent;
};

bool used(int i);
const char* name(int i);           // "" if unused
// Save the working profile into slot i under `name`, and make it active.
bool saveTo(int i, const char* name);
// Load slot i into the working profile and make it active.
bool load(int i);
void remove(int i);
// If a slot is active, write the working profile back to it.
void syncActive();
int firstFree();
// Raw access for backup/restore.
bool read(int i, Slot& out);
bool write(int i, const Slot& s);

}  // namespace profiles
