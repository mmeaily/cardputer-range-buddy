#include "rb_presets.h"

#include <stdlib.h>
#include <string.h>

#include "rb_units.h"

namespace rb {

namespace {

constexpr DragModel G1 = DragModel::G1;
constexpr DragModel G7 = DragModel::G7;

// G7 is used where the maker publishes it (or for well-established Litz-measured values);
// otherwise G1. Keep entries of one caliber together: the picker groups by table order.
// Names must be unique (the profile stores the name); tests enforce this.
const BulletPreset kPresets[] = {
    // caliber          name                           model  bc     gr     dia    len    mv
    {".22 LR",          "Generic 40gr LRN std vel",    G1, 0.125f,  40, 0.223f, 0.45f, 1070},

    {".223 Rem/5.56",   "Hornady 55gr V-MAX",          G1, 0.255f,  55, 0.224f, 0.74f, 3240},
    {".223 Rem/5.56",   "Hornady 73gr ELD-M",          G7, 0.200f,  73, 0.224f, 1.00f, 2790},
    {".223 Rem/5.56",   "Hornady 75gr BTHP Match",     G1, 0.395f,  75, 0.224f, 0.99f, 2790},
    {".223 Rem/5.56",   "Federal 69gr SMK (GM)",       G1, 0.301f,  69, 0.224f, 0.90f, 2950},
    {".223 Rem/5.56",   "Federal 77gr SMK (GM)",       G1, 0.372f,  77, 0.224f, 0.99f, 2720},

    {"6mm Creedmoor",   "Hornady 108gr ELD-M",         G7, 0.270f, 108, 0.243f, 1.25f, 2960},
    {"6mm Creedmoor",   "Hornady 103gr ELD-X",         G7, 0.258f, 103, 0.243f, 1.20f, 3050},

    {"6.5 Creedmoor",   "Hornady 140gr ELD-M",         G7, 0.326f, 140, 0.264f, 1.39f, 2710},
    {"6.5 Creedmoor",   "Hornady 147gr ELD-M",         G7, 0.351f, 147, 0.264f, 1.47f, 2695},
    {"6.5 Creedmoor",   "Hornady 143gr ELD-X",         G7, 0.315f, 143, 0.264f, 1.39f, 2700},
    {"6.5 Creedmoor",   "Berger 140gr Hybrid Target",  G7, 0.311f, 140, 0.264f, 1.43f, 2700},

    {"6.5 PRC",         "Hornady 147gr ELD-M PRC",     G7, 0.351f, 147, 0.264f, 1.47f, 2910},
    {"6.5 PRC",         "Hornady 143gr ELD-X PRC",     G7, 0.315f, 143, 0.264f, 1.39f, 2960},

    {".270 Win",        "Hornady 145gr ELD-X",         G7, 0.270f, 145, 0.277f, 1.33f, 2970},

    {"7mm Rem Mag",     "Hornady 162gr ELD-X",         G7, 0.318f, 162, 0.284f, 1.40f, 2940},

    {"7mm PRC",         "Hornady 175gr ELD-X",         G7, 0.347f, 175, 0.284f, 1.50f, 3000},
    {"7mm PRC",         "Hornady 180gr ELD-M",         G7, 0.401f, 180, 0.284f, 1.58f, 2975},

    {".308 Win",        "Federal 168gr SMK (GM)",      G1, 0.462f, 168, 0.308f, 1.22f, 2650},
    {".308 Win",        "Federal 175gr SMK (GM)",      G7, 0.243f, 175, 0.308f, 1.24f, 2600},
    {".308 Win",        "Hornady 168gr ELD-M",         G7, 0.263f, 168, 0.308f, 1.26f, 2700},
    {".308 Win",        "Hornady 178gr ELD-X",         G7, 0.278f, 178, 0.308f, 1.40f, 2600},
    {".308 Win",        "Hornady 150gr SST",           G1, 0.415f, 150, 0.308f, 1.10f, 2820},

    {".300 Win Mag",    "Hornady 200gr ELD-X",         G7, 0.301f, 200, 0.308f, 1.55f, 2850},
    {".300 Win Mag",    "Federal 190gr SMK (GM)",      G1, 0.533f, 190, 0.308f, 1.36f, 2900},

    {".300 PRC",        "Hornady 225gr ELD-M",         G7, 0.391f, 225, 0.308f, 1.68f, 2810},

    {".338 Lapua",      "Hornady 285gr ELD-M",         G7, 0.397f, 285, 0.338f, 1.75f, 2745},
    {".338 Lapua",      "Federal 300gr SMK (GM)",      G1, 0.768f, 300, 0.338f, 1.70f, 2660},
};

constexpr size_t kN = sizeof(kPresets) / sizeof(kPresets[0]);

}  // namespace

size_t presetCount() { return kN; }
const BulletPreset& preset(size_t i) { return kPresets[i < kN ? i : 0]; }

int findPreset(const char* name) {
    if (!name) return -1;
    for (size_t i = 0; i < kN; ++i)
        if (strcmp(kPresets[i].name, name) == 0) return (int)i;
    return -1;
}

size_t caliberCount() {
    size_t n = 0;
    for (size_t i = 0; i < kN; ++i)
        if (i == 0 || strcmp(kPresets[i].caliber, kPresets[i - 1].caliber) != 0) ++n;
    return n;
}

const char* caliberName(size_t idx) {
    size_t n = 0;
    for (size_t i = 0; i < kN; ++i) {
        if (i == 0 || strcmp(kPresets[i].caliber, kPresets[i - 1].caliber) != 0) {
            if (n == idx) return kPresets[i].caliber;
            ++n;
        }
    }
    return "";
}

size_t presetsForCaliber(const char* caliber, size_t* out, size_t maxOut) {
    size_t n = 0;
    for (size_t i = 0; i < kN && n < maxOut; ++i)
        if (strcmp(kPresets[i].caliber, caliber) == 0) out[n++] = i;
    return n;
}

Load loadFromPreset(const BulletPreset& p) {
    Load l;
    l.model = p.model;
    l.bc = p.bc;
    l.massKg = p.grains * kKgPerGrain;
    l.diameterM = p.diameterIn * kMetersPerInch;
    l.lengthM = p.lengthIn * kMetersPerInch;
    l.mvMps = p.mvFps * kMetersPerFoot;
    l.mvTempK = 288.15f;
    l.mvTempSens = 0.0f;
    return l;
}

bool parseBulletCsv(const char* line, CustomBullet& out) {
    if (!line) return false;
    while (*line == ' ' || *line == '\t') ++line;
    if (!*line || *line == '#' || *line == '\r' || *line == '\n') return false;
    // split into at most 8 fields
    char buf[160];
    strncpy(buf, line, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = 0;
    char* f[8];
    int n = 0;
    char* p = buf;
    while (n < 8) {
        f[n++] = p;
        char* c = strchr(p, ',');
        if (!c) break;
        *c = 0;
        p = c + 1;
    }
    if (n != 8) return false;
    for (int i = 0; i < 8; ++i) {   // trim
        while (*f[i] == ' ' || *f[i] == '"') ++f[i];
        char* e = f[i] + strlen(f[i]);
        while (e > f[i] && (e[-1] == ' ' || e[-1] == '\r' || e[-1] == '\n' || e[-1] == '"')) *--e = 0;
    }
    const char* m = f[2];
    if ((m[0] == 'G' || m[0] == 'g') && (m[1] == '1' || m[1] == '7') && m[2] == 0)
        out.model = m[1] == '1' ? DragModel::G1 : DragModel::G7;
    else
        return false;   // also rejects the header row
    auto num = [](const char* s, float& v) {
        char* end = nullptr;
        v = strtof(s, &end);
        return end && end != s && *end == 0;
    };
    if (!num(f[3], out.bc) || !num(f[4], out.grains) || !num(f[5], out.diameterIn) || !num(f[6], out.lengthIn) ||
        !num(f[7], out.mvFps))
        return false;
    if (out.bc <= 0 || out.bc > 2 || out.grains <= 0 || out.diameterIn <= 0 || out.mvFps < 300 || out.mvFps > 5000 ||
        out.lengthIn < 0 || !f[0][0] || !f[1][0])
        return false;
    strncpy(out.caliber, f[0], sizeof(out.caliber) - 1);
    out.caliber[sizeof(out.caliber) - 1] = 0;
    strncpy(out.name, f[1], sizeof(out.name) - 1);
    out.name[sizeof(out.name) - 1] = 0;
    return true;
}

}  // namespace rb
