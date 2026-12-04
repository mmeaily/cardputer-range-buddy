#include "drill_store.h"

#include <Preferences.h>
#include <string.h>

namespace drills {

namespace {
const char* kNs = "rbdrills";
constexpr uint32_t kMagic = 0x44524C31;  // "DRL1"

struct CustomBlob {
    uint32_t magic = kMagic;
    uint32_t n = 0;
    rb::DrillDef d[kMaxCustom];
};
struct HistBlob {
    uint32_t magic = kMagic;
    uint32_t head = 0;   // next write slot
    uint32_t used = 0;
    uint16_t seq = 0;
    HistoryEntry e[kHistory];
};

CustomBlob s_custom;
HistBlob s_hist;
bool s_loaded = false;

template <typename T>
void readBlob(Preferences& p, const char* key, T& out) {
    T tmp;
    if (p.getBytesLength(key) == sizeof(T) && p.getBytes(key, &tmp, sizeof(T)) == sizeof(T) && tmp.magic == kMagic)
        out = tmp;
}
}  // namespace

void load() {
    if (s_loaded) return;
    s_loaded = true;
    Preferences p;
    if (!p.begin(kNs, true)) return;
    readBlob(p, "custom", s_custom);
    readBlob(p, "hist", s_hist);
    p.end();
    if (s_custom.n > kMaxCustom) s_custom.n = 0;
}

size_t count() { return rb::builtinDrillCount() + s_custom.n; }
bool isCustom(size_t i) { return i >= rb::builtinDrillCount(); }
size_t customCount() { return s_custom.n; }
rb::DrillDef& custom(size_t ci) { return s_custom.d[ci < kMaxCustom ? ci : 0]; }

const rb::DrillDef& get(size_t i) {
    const size_t b = rb::builtinDrillCount();
    if (i < b) return rb::builtinDrill(i);
    return s_custom.d[(i - b) < s_custom.n ? i - b : 0];
}

void saveCustom() {
    Preferences p;
    if (!p.begin(kNs, false)) return;
    p.putBytes("custom", &s_custom, sizeof(s_custom));
    p.end();
}

int addCustom(const rb::DrillDef& d) {
    if (s_custom.n >= kMaxCustom) return -1;
    s_custom.d[s_custom.n++] = d;
    saveCustom();
    return (int)(rb::builtinDrillCount() + s_custom.n - 1);
}

void removeCustom(size_t ci) {
    if (ci >= s_custom.n) return;
    for (size_t j = ci + 1; j < s_custom.n; ++j) s_custom.d[j - 1] = s_custom.d[j];
    --s_custom.n;
    saveCustom();
}

void addHistory(const char* name, const rb::DrillScore& s, rb::Scoring sc) {
    HistoryEntry& e = s_hist.e[s_hist.head];
    memset(&e, 0, sizeof(e));
    strncpy(e.name, name, sizeof(e.name) - 1);
    e.primary = s.primary;
    e.higherIsBetter = s.higherIsBetter;
    e.scoring = (uint8_t)sc;
    e.seq = ++s_hist.seq;
    s_hist.head = (s_hist.head + 1) % kHistory;
    if (s_hist.used < kHistory) ++s_hist.used;
    Preferences p;
    if (!p.begin(kNs, false)) return;
    p.putBytes("hist", &s_hist, sizeof(s_hist));
    p.end();
}

size_t historyFor(const char* name, HistoryEntry* out, size_t max) {
    size_t n = 0;
    for (size_t k = 0; k < s_hist.used && n < max; ++k) {
        const size_t idx = (s_hist.head + kHistory - 1 - k) % kHistory;
        if (strcmp(s_hist.e[idx].name, name) == 0) out[n++] = s_hist.e[idx];
    }
    return n;
}

}  // namespace drills
