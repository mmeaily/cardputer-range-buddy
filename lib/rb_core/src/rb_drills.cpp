#include "rb_drills.h"

#include <string.h>

namespace rb {

const char* scoringName(Scoring s) {
    switch (s) {
        case Scoring::TimeOnly: return "Time";
        case Scoring::TimePlus: return "Time+Pen";
        case Scoring::Comstock: return "Comstock";
        case Scoring::Virginia: return "Virginia";
        case Scoring::FixedTime: return "Fixed Time";
        case Scoring::Idpa: return "IDPA";
        case Scoring::SteelChallenge: return "Steel Chal";
    }
    return "?";
}

bool scoringNeedsHits(Scoring s) { return s != Scoring::TimeOnly; }

namespace {

float uspsaPoints(const Hits& h, bool major) {
    const float p = 5.0f * h.a + (major ? 4.0f : 3.0f) * h.c + (major ? 2.0f : 1.0f) * h.d + 5.0f * h.steel -
                    10.0f * (h.miss + h.noShoot + h.proc);
    return p;
}

DrillDef make(const char* name, uint8_t strings, uint8_t shots, uint32_t parMs, uint8_t start, Scoring sc,
              float pen = 0) {
    DrillDef d;
    strncpy(d.name, name, sizeof(d.name) - 1);
    d.name[sizeof(d.name) - 1] = 0;
    d.strings = strings;
    d.shots = shots;
    d.parMs = parMs;
    d.startMode = start;
    d.scoring = sc;
    d.penaltySec = pen;
    return d;
}

constexpr uint8_t R = 2;  // random start
constexpr uint8_t I = 0;  // instant start

const DrillDef kDrills[] = {
    make("Bill Drill", 1, 6, 2000, R, Scoring::Comstock),
    make("El Presidente", 1, 12, 10000, R, Scoring::Comstock),
    make("FAST", 1, 6, 10000, R, Scoring::TimePlus, 2.0f),
    make("Mozambique", 1, 3, 3000, R, Scoring::TimePlus, 1.0f),
    make("5x5", 1, 5, 5000, R, Scoring::TimePlus, 5.0f),
    make("Blake Drill", 1, 6, 3000, R, Scoring::TimePlus, 1.0f),
    make("Doubles", 1, 2, 1500, R, Scoring::TimeOnly),
    make("Draw 1st Shot", 1, 1, 1500, R, Scoring::TimeOnly),
    make("1-Reload-1", 1, 2, 3000, R, Scoring::TimeOnly),
    make("Accuracy 10", 1, 10, 0, R, Scoring::Comstock),
    make("Virginia 2/tgt", 1, 6, 0, R, Scoring::Virginia),
    make("Fixed Time 5s", 1, 0, 5000, R, Scoring::FixedTime),
    make("IDPA 3-target", 1, 6, 0, R, Scoring::Idpa),
    make("SC Smoke&Hope", 5, 0, 0, R, Scoring::SteelChallenge, 3.0f),
    make("SC Outer Limits", 5, 0, 0, R, Scoring::SteelChallenge, 3.0f),
    make("SC Accelerator", 5, 0, 0, R, Scoring::SteelChallenge, 3.0f),
    make("SC Pendulum", 5, 0, 0, R, Scoring::SteelChallenge, 3.0f),
    make("SC Speed Option", 5, 0, 0, R, Scoring::SteelChallenge, 3.0f),
    make("SC Roundabout", 5, 0, 0, R, Scoring::SteelChallenge, 3.0f),
    make("SC Five to Go", 5, 0, 0, R, Scoring::SteelChallenge, 3.0f),
    make("SC Showdown", 5, 0, 0, R, Scoring::SteelChallenge, 3.0f),
    make("Par Splits x10", 1, 10, 0, I, Scoring::TimeOnly),
};
constexpr size_t kDrillN = sizeof(kDrills) / sizeof(kDrills[0]);

}  // namespace

size_t builtinDrillCount() { return kDrillN; }
const DrillDef& builtinDrill(size_t i) { return kDrills[i < kDrillN ? i : 0]; }

DrillScore scoreDrill(const DrillDef& d, const StringResult* r, size_t n) {
    DrillScore s;
    if (n == 0) return s;
    float raw = 0, pen = 0, pts = 0;
    switch (d.scoring) {
        case Scoring::TimeOnly:
            for (size_t i = 0; i < n; ++i) raw += r[i].timeUs / 1e6f;
            s.finalTimeS = raw;
            break;
        case Scoring::TimePlus:
            for (size_t i = 0; i < n; ++i) {
                raw += r[i].timeUs / 1e6f;
                pen += d.penaltySec * (r[i].hits.miss + r[i].hits.noShoot + r[i].hits.proc);
            }
            s.finalTimeS = raw + pen;
            break;
        case Scoring::Comstock:
        case Scoring::Virginia: {
            for (size_t i = 0; i < n; ++i) {
                raw += r[i].timeUs / 1e6f;
                pts += uspsaPoints(r[i].hits, d.major != 0);
                if (d.scoring == Scoring::Virginia) {
                    const uint8_t req = d.requiredHits ? d.requiredHits : d.shots;
                    if (req && r[i].shots > req) pts -= 10.0f * (r[i].shots - req);
                }
            }
            if (pts < 0) pts = 0;
            s.points = pts;
            s.hitFactor = raw > 0 ? pts / raw : 0;
            s.finalTimeS = raw;
            s.higherIsBetter = true;
            break;
        }
        case Scoring::FixedTime:
            for (size_t i = 0; i < n; ++i) pts += uspsaPoints(r[i].hits, d.major != 0);
            if (pts < 0) pts = 0;
            s.points = pts;
            s.higherIsBetter = true;
            break;
        case Scoring::Idpa:
            for (size_t i = 0; i < n; ++i) {
                const Hits& h = r[i].hits;
                raw += r[i].timeUs / 1e6f;
                // points down: -1 zone 1 s, -3 zone 3 s, miss = 5 points down; PE 3 s; HNT 5 s
                pen += 1.0f * h.pd1 + 3.0f * h.pd3 + 5.0f * h.miss + 3.0f * h.proc + 5.0f * h.noShoot;
            }
            s.finalTimeS = raw + pen;
            break;
        case Scoring::SteelChallenge: {
            float times[kMaxDrillStrings];
            const size_t m = n < kMaxDrillStrings ? n : kMaxDrillStrings;
            for (size_t i = 0; i < m; ++i) {
                float t = r[i].timeUs / 1e6f + d.penaltySec * r[i].hits.miss;
                if (t > 30.0f) t = 30.0f;   // SCSA string maximum
                times[i] = t;
            }
            int worst = -1;
            if (m == 5) {
                worst = 0;
                for (size_t i = 1; i < m; ++i)
                    if (times[i] > times[worst]) worst = (int)i;
            }
            for (size_t i = 0; i < m; ++i)
                if ((int)i != worst) raw += times[i];
            s.droppedString = worst;
            s.finalTimeS = raw;
            break;
        }
    }
    s.rawTimeS = raw;
    if (d.scoring == Scoring::Comstock || d.scoring == Scoring::Virginia) s.primary = s.hitFactor;
    else if (d.scoring == Scoring::FixedTime) s.primary = s.points;
    else s.primary = s.finalTimeS;
    return s;
}

SplitKind classifySplit(size_t index, uint32_t splitUs, uint32_t transitionUs, uint32_t reloadUs) {
    if (index == 0) return SplitKind::First;
    if (reloadUs && splitUs >= reloadUs) return SplitKind::Reload;
    if (transitionUs && splitUs >= transitionUs) return SplitKind::Transition;
    return SplitKind::Split;
}

}  // namespace rb
