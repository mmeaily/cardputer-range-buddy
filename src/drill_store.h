// Custom drills and drill history, persisted in NVS (separate keys from Settings).
#pragma once
#include <stddef.h>
#include <stdint.h>

#include "rb_drills.h"

namespace drills {

constexpr size_t kMaxCustom = 8;
constexpr size_t kHistory = 40;

struct HistoryEntry {
    char name[24];
    float primary;          // HF / points / final time
    uint8_t higherIsBetter;
    uint8_t scoring;
    uint16_t seq;           // increasing attempt counter
};

void load();
// Built-ins followed by custom drills.
size_t count();
const rb::DrillDef& get(size_t i);
bool isCustom(size_t i);
size_t customCount();
rb::DrillDef& custom(size_t ci);
// Adds a custom drill (copy of `d`), returns its index in the combined list or -1 if full.
int addCustom(const rb::DrillDef& d);
void removeCustom(size_t ci);
void saveCustom();

void addHistory(const char* name, const rb::DrillScore& s, rb::Scoring sc);
// Entries for one drill, newest first. Returns number written.
size_t historyFor(const char* name, HistoryEntry* out, size_t max);

}  // namespace drills
