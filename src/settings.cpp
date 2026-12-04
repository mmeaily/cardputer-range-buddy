#include "settings.h"

#include <Preferences.h>
#include <stddef.h>

#include "rb_units.h"

Settings g_settings;

namespace {
const char* kNs = "rangebuddy";
}

void settingsLoad() {
    Preferences prefs;
    if (!prefs.begin(kNs, true)) return;
    Settings tmp;   // defaults fill anything an older blob does not contain
    const size_t len = prefs.getBytesLength("cfg");
    const size_t n = len <= sizeof(tmp) ? prefs.getBytes("cfg", &tmp, len) : 0;
    prefs.end();
    if (tmp.magic != Settings().magic || n != len) return;
    if (tmp.version == Settings().version && n == sizeof(Settings)) {
        g_settings = tmp;
    } else if ((tmp.version == 2 && n == offsetof(Settings, zeroAtmoCurrent)) ||
               (tmp.version == 3 && n == offsetof(Settings, aeroJump)) ||
               (tmp.version == 4 && n == offsetof(Settings, audioEngine))) {
        // Older blob: newer fields were appended, so they keep their defaults.
        // The pre-v4 default wind (10 mph @ 3) was a demo value; clear it if untouched.
        if (tmp.env.windMps == 4.4704f) tmp.env.windMps = 0.0f;
        tmp.version = Settings().version;
        g_settings = tmp;
        settingsSave();
    }
}

void settingsSave() {
    Preferences prefs;
    if (!prefs.begin(kNs, false)) return;
    prefs.putBytes("cfg", &g_settings, sizeof(g_settings));
    prefs.end();
}

uint32_t nextSessionNumber() {
    Preferences prefs;
    if (!prefs.begin(kNs, false)) return 0;
    const uint32_t s = prefs.getUInt("session", 0) + 1;
    prefs.putUInt("session", s);
    prefs.end();
    return s;
}

rb::Rifle buildRifle(const Profile& p) {
    rb::Rifle r;
    r.sightHeightM = p.sightHeightM;
    r.zeroRangeM = p.zeroRangeM;
    r.twistM = p.twistM;
    r.twistRight = p.twistRight != 0;
    return r;
}

rb::Load buildLoad(const Profile& p) {
    rb::Load l;
    l.model = p.dragModel == 0 ? rb::DragModel::G1 : rb::DragModel::G7;
    l.bc = p.bc;
    l.massKg = p.massKg;
    l.diameterM = p.diameterM;
    l.lengthM = p.lengthM;
    l.mvMps = p.mvMps;
    l.mvTempK = p.mvTempK;
    l.mvTempSens = p.mvTempSens;
    return l;
}

rb::Atmosphere buildZeroAtmo(const Profile& p) {
    rb::Atmosphere a;
    a.temperatureK = p.zeroTempK;
    a.pressurePa = p.zeroPressPa;
    a.humidity = p.zeroHumidity;
    return a;
}

rb::Atmosphere buildAtmo(const Environment& e) {
    rb::Atmosphere a;
    a.temperatureK = e.tempK;
    a.altitudeM = e.altitudeM;
    a.humidity = e.humidity;
    a.pressurePa = e.pressIsBaro ? rb::Atmosphere::stationFromBaro(e.pressPa, e.altitudeM) : e.pressPa;
    return a;
}

rb::ShotConditions buildConditions(const Environment& e) {
    rb::ShotConditions c;
    c.atmo = buildAtmo(e);
    c.windSpeedMps = e.windMps;
    c.windClock = e.windClock;
    c.lookAngleRad = rb::degToRad(e.lookDeg);
    c.latitudeRad = rb::degToRad(e.latDeg);
    c.azimuthRad = rb::degToRad(e.azDeg);
    c.useCoriolis = e.coriolis != 0;
    c.useSpinDrift = e.spinDrift != 0;
    c.useAeroJump = g_settings.aeroJump != 0;
    return c;
}

rb::TimerConfig buildTimerConfig(const TimerSettings& t) {
    rb::TimerConfig c;
    c.mode = (rb::StartMode)(t.mode & 3);
    c.fixedDelayMs = (uint32_t)t.fixedDelayMs;
    c.randMinMs = (uint32_t)t.randMinMs;
    c.randMaxMs = (uint32_t)t.randMaxMs;
    c.parCount = (uint8_t)(t.parCount < 0 ? 0 : (t.parCount > (int)rb::kMaxPars ? rb::kMaxPars : t.parCount));
    for (size_t i = 0; i < rb::kMaxPars; ++i) c.parMs[i] = (uint32_t)t.parMs[i];
    return c;
}

rb::DetectorConfig buildDetectorConfig(const TimerSettings& t, uint32_t sampleRate) {
    rb::DetectorConfig d;
    d.sampleRate = sampleRate;
    d.sensitivity = (uint8_t)(t.sensitivity < 1 ? 1 : (t.sensitivity > 10 ? 10 : t.sensitivity));
    d.echoMs = (uint16_t)(t.echoMs < 20 ? 20 : t.echoMs);
    return d;
}
