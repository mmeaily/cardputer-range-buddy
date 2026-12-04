// Drill definitions, built-in drill library and scoring engines (time, time-plus, USPSA
// Comstock / Virginia Count / Fixed Time, IDPA, Steel Challenge). Pure C++, host-tested.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace rb {

enum class Scoring : uint8_t {
    TimeOnly = 0,       // total time
    TimePlus = 1,       // time + penaltySec per miss / no-shoot / procedural
    Comstock = 2,       // USPSA hit factor, unlimited rounds
    Virginia = 3,       // hit factor, fixed rounds: extra shots -10 each
    FixedTime = 4,      // points only (time is fixed)
    Idpa = 5,           // time + points down (1 s each) + PE 3 s + HNT 5 s
    SteelChallenge = 6, // strings capped at 30 s, +penaltySec per miss, drop worst of 5
};
constexpr int kScoringCount = 7;
const char* scoringName(Scoring s);
bool scoringNeedsHits(Scoring s);

constexpr size_t kMaxDrillStrings = 10;

struct DrillDef {
    char name[24];
    uint8_t strings = 1;
    uint8_t shots = 0;          // shots per string (0 = any; also used for auto-stop)
    uint32_t parMs = 0;         // par / goal time per string (0 = none)
    uint8_t startMode = 2;      // rb::StartMode
    Scoring scoring = Scoring::TimeOnly;
    float penaltySec = 0;       // TimePlus / SteelChallenge
    uint8_t major = 0;          // USPSA power factor: 1 = major
    uint8_t requiredHits = 0;   // Virginia: required hits per string (default = shots)
};

struct Hits {
    // USPSA
    uint8_t a = 0, c = 0, d = 0, steel = 0;
    // shared penalties
    uint8_t miss = 0, noShoot = 0, proc = 0;
    // IDPA points down zones (-0 / -1 / -3)
    uint8_t pd0 = 0, pd1 = 0, pd3 = 0;
};

struct StringResult {
    uint32_t timeUs = 0;
    uint8_t shots = 0;
    Hits hits;
};

struct DrillScore {
    float rawTimeS = 0;     // sum of counted strings
    float finalTimeS = 0;   // with penalties (time-based scorings)
    float points = 0;       // hit-factor / fixed-time scorings
    float hitFactor = 0;
    int droppedString = -1; // Steel Challenge
    bool higherIsBetter = false;   // HF / points vs time
    float primary = 0;      // the number to rank by (HF, points or final time)
};

DrillScore scoreDrill(const DrillDef& d, const StringResult* r, size_t n);

size_t builtinDrillCount();
const DrillDef& builtinDrill(size_t i);

// Split classification for analysis.
enum class SplitKind : uint8_t { First, Split, Transition, Reload };
SplitKind classifySplit(size_t index, uint32_t splitUs, uint32_t transitionUs, uint32_t reloadUs);

}  // namespace rb
