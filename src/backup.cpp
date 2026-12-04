#include "backup.h"

#include <ArduinoJson.h>
#include <SD.h>
#include <stddef.h>

#include "drill_store.h"
#include "profile_store.h"
#include "settings.h"
#include "storage.h"

namespace backup {

namespace {

enum class T : uint8_t { I32, F32, Str, U8, U32, F32Arr, I32Arr, I8Arr };
struct JF {
    const char* key;
    T type;
    size_t off;
    uint16_t n;   // array length or string capacity
};

#define F_I(S, m) {#m, T::I32, offsetof(S, m), 1}
#define F_F(S, m) {#m, T::F32, offsetof(S, m), 1}
#define F_S(S, m) {#m, T::Str, offsetof(S, m), sizeof(((S*)0)->m)}
#define F_U8(S, m) {#m, T::U8, offsetof(S, m), 1}
#define F_U32(S, m) {#m, T::U32, offsetof(S, m), 1}
#define F_FA(S, m) {#m, T::F32Arr, offsetof(S, m), sizeof(((S*)0)->m) / sizeof(float)}
#define F_IA(S, m) {#m, T::I32Arr, offsetof(S, m), sizeof(((S*)0)->m) / sizeof(int32_t)}
#define F_I8A(S, m) {#m, T::I8Arr, offsetof(S, m), sizeof(((S*)0)->m)}

const JF kProfile[] = {
    F_S(Profile, loadName), F_I(Profile, dragModel), F_F(Profile, bc), F_F(Profile, massKg),
    F_F(Profile, diameterM), F_F(Profile, lengthM), F_F(Profile, mvMps), F_F(Profile, mvTempK),
    F_F(Profile, mvTempSens), F_F(Profile, sightHeightM), F_F(Profile, zeroRangeM), F_F(Profile, twistM),
    F_I(Profile, twistRight), F_I(Profile, clickUnit), F_F(Profile, clickValue), F_F(Profile, zeroTempK),
    F_F(Profile, zeroPressPa), F_F(Profile, zeroHumidity),
};
const JF kExt[] = {
    F_I(ProfileExt, bcN), F_FA(ProfileExt, bcVel), F_FA(ProfileExt, bcVal),
    F_I(ProfileExt, dsfN), F_FA(ProfileExt, dsfMach), F_FA(ProfileExt, dsfFactor),
    F_I(ProfileExt, mvTabN), F_FA(ProfileExt, mvTabK), F_FA(ProfileExt, mvTabMps),
};
const JF kEnv[] = {
    F_F(Environment, tempK), F_F(Environment, pressPa), F_I(Environment, pressIsBaro), F_F(Environment, altitudeM),
    F_F(Environment, humidity), F_F(Environment, windMps), F_F(Environment, windClock), F_F(Environment, lookDeg),
    F_F(Environment, latDeg), F_F(Environment, azDeg), F_I(Environment, coriolis), F_I(Environment, spinDrift),
    F_F(Environment, rangeM), F_F(Environment, dopeStartM), F_F(Environment, dopeStepM), F_I(Environment, dopeRows),
};
const JF kTimer[] = {
    F_I(TimerSettings, mode), F_I(TimerSettings, fixedDelayMs), F_I(TimerSettings, randMinMs),
    F_I(TimerSettings, randMaxMs), F_I(TimerSettings, parCount), F_IA(TimerSettings, parMs),
    F_I(TimerSettings, sensitivity), F_I(TimerSettings, echoMs), F_I(TimerSettings, beepHz),
    F_I(TimerSettings, beepMs), F_I(TimerSettings, parBeepHz), F_I(TimerSettings, volume),
    F_I(TimerSettings, latencyUs),
};
const JF kTarget[] = {F_S(Target, name), F_F(Target, rangeM), F_F(Target, lookDeg), F_F(Target, sizeM)};
const JF kSettings[] = {
    F_I(Settings, imperial), F_I(Settings, brightness), F_F(Settings, imuPitchOffsetDeg),
    F_F(Settings, imuRollOffsetDeg), F_I(Settings, zeroAtmoCurrent), F_I8A(Settings, unitPref),
    F_I(Settings, aeroJump), F_I(Settings, audioEngine), F_I(Settings, flashOnBeep), F_I(Settings, autoStopShots),
    F_I(Settings, autoStopSilenceMs), F_I(Settings, reloadMs), F_I(Settings, transitionMs), F_I(Settings, theme),
    F_I(Settings, autoDimSec), F_I(Settings, clicksPerRev), F_I(Settings, recordWav), F_I(Settings, cantCorrection),
    F_I(Settings, powerFactor), F_I(Settings, activeProfile), F_S(Settings, profileName), F_I(Settings, windZones),
    F_F(Settings, windSplitM), F_F(Settings, wind2Mps), F_F(Settings, wind2Clock), F_F(Settings, gustMps),
    F_I(Settings, reticle), F_I(Settings, sfp), F_F(Settings, sfpTrueMag), F_F(Settings, currentMag),
    F_F(Settings, minEnergyJ), F_F(Settings, minVelMps), F_F(Settings, vitalM), F_I(Settings, voiceCmds),
    F_F(Settings, maxElev), F_S(Settings, customRanges), F_I(Settings, dopeWindCols),
};
const JF kDrill[] = {
    F_S(rb::DrillDef, name), F_U8(rb::DrillDef, strings), F_U8(rb::DrillDef, shots), F_U32(rb::DrillDef, parMs),
    F_U8(rb::DrillDef, startMode), F_U8(rb::DrillDef, scoring), F_F(rb::DrillDef, penaltySec),
    F_U8(rb::DrillDef, major), F_U8(rb::DrillDef, requiredHits),
};
#define TABLE(t) t, sizeof(t) / sizeof(t[0])

void put(JsonObject o, const void* base, const JF* t, size_t n) {
    const uint8_t* b = (const uint8_t*)base;
    for (size_t i = 0; i < n; ++i) {
        const JF& f = t[i];
        const uint8_t* p = b + f.off;
        switch (f.type) {
            case T::I32: o[f.key] = *(const int32_t*)p; break;
            case T::F32: o[f.key] = *(const float*)p; break;
            case T::U8: o[f.key] = *p; break;
            case T::U32: o[f.key] = *(const uint32_t*)p; break;
            case T::Str: o[f.key] = (const char*)p; break;
            case T::F32Arr: {
                JsonArray a = o[f.key].to<JsonArray>();
                for (uint16_t k = 0; k < f.n; ++k) a.add(((const float*)p)[k]);
                break;
            }
            case T::I32Arr: {
                JsonArray a = o[f.key].to<JsonArray>();
                for (uint16_t k = 0; k < f.n; ++k) a.add(((const int32_t*)p)[k]);
                break;
            }
            case T::I8Arr: {
                JsonArray a = o[f.key].to<JsonArray>();
                for (uint16_t k = 0; k < f.n; ++k) a.add(((const int8_t*)p)[k]);
                break;
            }
        }
    }
}

void get(JsonObjectConst o, void* base, const JF* t, size_t n) {
    uint8_t* b = (uint8_t*)base;
    for (size_t i = 0; i < n; ++i) {
        const JF& f = t[i];
        JsonVariantConst v = o[f.key];
        if (v.isNull()) continue;
        uint8_t* p = b + f.off;
        switch (f.type) {
            case T::I32: *(int32_t*)p = v.as<int32_t>(); break;
            case T::F32: *(float*)p = v.as<float>(); break;
            case T::U8: *p = v.as<uint8_t>(); break;
            case T::U32: *(uint32_t*)p = v.as<uint32_t>(); break;
            case T::Str: {
                const char* s = v.as<const char*>();
                if (s) {
                    strncpy((char*)p, s, f.n - 1);
                    ((char*)p)[f.n - 1] = 0;
                }
                break;
            }
            case T::F32Arr:
            case T::I32Arr:
            case T::I8Arr: {
                JsonArrayConst a = v.as<JsonArrayConst>();
                uint16_t k = 0;
                for (JsonVariantConst e : a) {
                    if (k >= f.n) break;
                    if (f.type == T::F32Arr) ((float*)p)[k] = e.as<float>();
                    else if (f.type == T::I32Arr) ((int32_t*)p)[k] = e.as<int32_t>();
                    else ((int8_t*)p)[k] = e.as<int8_t>();
                    ++k;
                }
                break;
            }
        }
    }
}

}  // namespace

void toJson(String& out) {
    JsonDocument doc;
    doc["app"] = "rangebuddy";
    doc["format"] = 1;
    JsonObject s = doc["settings"].to<JsonObject>();
    put(s, &g_settings, TABLE(kSettings));
    put(s["profile"].to<JsonObject>(), &g_settings.profile, TABLE(kProfile));
    put(s["profileExt"].to<JsonObject>(), &g_settings.profileExt, TABLE(kExt));
    put(s["env"].to<JsonObject>(), &g_settings.env, TABLE(kEnv));
    put(s["timer"].to<JsonObject>(), &g_settings.timer, TABLE(kTimer));
    JsonArray tg = s["targets"].to<JsonArray>();
    for (int i = 0; i < g_settings.targetCount && i < kMaxTargets; ++i)
        put(tg.add<JsonObject>(), &g_settings.targets[i], TABLE(kTarget));

    JsonArray pr = doc["profiles"].to<JsonArray>();
    for (int i = 0; i < profiles::kSlots; ++i) {
        profiles::Slot sl;
        if (!profiles::read(i, sl)) continue;
        JsonObject o = pr.add<JsonObject>();
        o["slot"] = i;
        o["name"] = sl.name;
        o["zeroAtmoCurrent"] = sl.zeroAtmoCurrent;
        put(o["profile"].to<JsonObject>(), &sl.profile, TABLE(kProfile));
        put(o["ext"].to<JsonObject>(), &sl.ext, TABLE(kExt));
    }
    drills::load();
    JsonArray dr = doc["drills"].to<JsonArray>();
    for (size_t i = 0; i < drills::customCount(); ++i) put(dr.add<JsonObject>(), &drills::custom(i), TABLE(kDrill));
    out = "";
    serializeJsonPretty(doc, out);
}

bool fromJson(const char* json, size_t len, String* err) {
    JsonDocument doc;
    const DeserializationError e = deserializeJson(doc, json, len);
    if (e) {
        if (err) *err = e.c_str();
        return false;
    }
    if (doc["app"] != "rangebuddy") {
        if (err) *err = "not a Range Buddy backup";
        return false;
    }
    JsonObjectConst s = doc["settings"];
    if (!s.isNull()) {
        get(s, &g_settings, TABLE(kSettings));
        get(s["profile"], &g_settings.profile, TABLE(kProfile));
        get(s["profileExt"], &g_settings.profileExt, TABLE(kExt));
        get(s["env"], &g_settings.env, TABLE(kEnv));
        get(s["timer"], &g_settings.timer, TABLE(kTimer));
        JsonArrayConst tg = s["targets"];
        if (!tg.isNull()) {
            g_settings.targetCount = 0;
            for (JsonObjectConst t : tg) {
                if (g_settings.targetCount >= kMaxTargets) break;
                Target& d = g_settings.targets[g_settings.targetCount++];
                d = Target();
                get(t, &d, TABLE(kTarget));
            }
        }
        settingsSave();
    }
    JsonArrayConst pr = doc["profiles"];
    if (!pr.isNull()) {
        for (int i = 0; i < profiles::kSlots; ++i) profiles::remove(i);
        for (JsonObjectConst o : pr) {
            const int slot = o["slot"] | -1;
            if (slot < 0 || slot >= profiles::kSlots) continue;
            profiles::Slot sl;
            memset(&sl, 0, sizeof(sl));
            sl.profile = Profile();
            sl.ext = ProfileExt();
            strncpy(sl.name, o["name"] | "Profile", sizeof(sl.name) - 1);
            sl.zeroAtmoCurrent = o["zeroAtmoCurrent"] | 1;
            get(o["profile"], &sl.profile, TABLE(kProfile));
            get(o["ext"], &sl.ext, TABLE(kExt));
            profiles::write(slot, sl);
        }
    }
    JsonArrayConst dr = doc["drills"];
    if (!dr.isNull()) {
        drills::load();
        while (drills::customCount()) drills::removeCustom(0);
        for (JsonObjectConst o : dr) {
            rb::DrillDef d;
            get(o, &d, TABLE(kDrill));
            if (d.strings < 1) d.strings = 1;
            if (d.strings > rb::kMaxDrillStrings) d.strings = rb::kMaxDrillStrings;
            if ((int)d.scoring >= rb::kScoringCount) d.scoring = rb::Scoring::TimeOnly;
            drills::addCustom(d);
        }
    }
    return true;
}

bool saveToSd(const char* path) {
    if (!storage::available()) return false;
    String s;
    toJson(s);
    File f = SD.open(path, FILE_WRITE);
    if (!f) return false;
    const size_t w = f.print(s);
    f.close();
    return w == s.length();
}

bool loadFromSd(const char* path) {
    if (!storage::available() || !SD.exists(path)) return false;
    File f = SD.open(path, FILE_READ);
    if (!f) return false;
    String s = f.readString();
    f.close();
    return fromJson(s.c_str(), s.length());
}

}  // namespace backup
