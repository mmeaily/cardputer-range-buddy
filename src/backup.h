// JSON backup/restore of settings, profile slots and custom drills (SD card, and the web
// companion). Field tables map struct members to JSON keys, so the file is human-editable and
// survives firmware layout changes (unknown keys are ignored, missing keys keep defaults).
#pragma once
#include <Arduino.h>

namespace backup {

// Serialise everything into `out`.
void toJson(String& out);
// Apply a JSON document. Returns false on parse error. Saves settings, slots and drills.
bool fromJson(const char* json, size_t len, String* err = nullptr);

bool saveToSd(const char* path = "/rangebuddy/backup.json");
bool loadFromSd(const char* path = "/rangebuddy/backup.json");

}  // namespace backup
