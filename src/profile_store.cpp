#include "profile_store.h"

#include <Preferences.h>
#include <string.h>

namespace profiles {

namespace {
const char* kNs = "rbprof";
constexpr uint32_t kMagic = 0x50524F31;  // "PRO1"
// Cached names so list screens don't hit NVS every frame.
char s_names[kSlots][20];
bool s_used[kSlots];
bool s_cached = false;

void key(int i, char* k) { snprintf(k, 4, "p%d", i); }

void cache() {
    if (s_cached) return;
    s_cached = true;
    for (int i = 0; i < kSlots; ++i) {
        Slot s;
        s_used[i] = read(i, s);
        strncpy(s_names[i], s_used[i] ? s.name : "", sizeof(s_names[i]));
        s_names[i][sizeof(s_names[i]) - 1] = 0;
    }
}
}  // namespace

bool read(int i, Slot& out) {
    if (i < 0 || i >= kSlots) return false;
    Preferences p;
    if (!p.begin(kNs, true)) return false;
    char k[4];
    key(i, k);
    const bool ok = p.getBytesLength(k) == sizeof(Slot) && p.getBytes(k, &out, sizeof(Slot)) == sizeof(Slot) &&
                    out.magic == kMagic;
    p.end();
    return ok;
}

bool write(int i, const Slot& s) {
    if (i < 0 || i >= kSlots) return false;
    Preferences p;
    if (!p.begin(kNs, false)) return false;
    char k[4];
    key(i, k);
    Slot c = s;
    c.magic = kMagic;
    const bool ok = p.putBytes(k, &c, sizeof(Slot)) == sizeof(Slot);
    p.end();
    s_cached = false;
    return ok;
}

bool used(int i) {
    cache();
    return i >= 0 && i < kSlots && s_used[i];
}

const char* name(int i) {
    cache();
    return (i >= 0 && i < kSlots) ? s_names[i] : "";
}

bool saveTo(int i, const char* nm) {
    Slot s;
    memset(&s, 0, sizeof(s));
    strncpy(s.name, nm, sizeof(s.name) - 1);
    s.profile = g_settings.profile;
    s.ext = g_settings.profileExt;
    s.zeroAtmoCurrent = g_settings.zeroAtmoCurrent;
    if (!write(i, s)) return false;
    g_settings.activeProfile = i;
    strncpy(g_settings.profileName, s.name, sizeof(g_settings.profileName) - 1);
    g_settings.profileName[sizeof(g_settings.profileName) - 1] = 0;
    settingsSave();
    return true;
}

bool load(int i) {
    Slot s;
    if (!read(i, s)) return false;
    g_settings.profile = s.profile;
    g_settings.profileExt = s.ext;
    g_settings.zeroAtmoCurrent = s.zeroAtmoCurrent;
    g_settings.activeProfile = i;
    strncpy(g_settings.profileName, s.name, sizeof(g_settings.profileName) - 1);
    g_settings.profileName[sizeof(g_settings.profileName) - 1] = 0;
    settingsSave();
    return true;
}

void remove(int i) {
    if (i < 0 || i >= kSlots) return;
    Preferences p;
    if (!p.begin(kNs, false)) return;
    char k[4];
    key(i, k);
    p.remove(k);
    p.end();
    s_cached = false;
    if (g_settings.activeProfile == i) {
        g_settings.activeProfile = -1;
        settingsSave();
    }
}

void syncActive() {
    const int i = g_settings.activeProfile;
    if (i < 0 || !used(i)) return;
    saveTo(i, g_settings.profileName);
}

int firstFree() {
    for (int i = 0; i < kSlots; ++i)
        if (!used(i)) return i;
    return -1;
}

}  // namespace profiles
