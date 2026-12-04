// Persistent settings + the active rifle/load profile and shooting environment.
// Stored as a versioned blob in NVS (Preferences). All physical values are SI.
#pragma once
#include <stdint.h>

#include "rb_ballistics.h"
#include "rb_shot_detector.h"
#include "rb_timer.h"

struct Profile {
    char loadName[32] = "Federal 175gr SMK (GM)";  // preset name, or "Custom load"
    int32_t dragModel = 1;        // 0 = G1, 1 = G7
    float bc = 0.243f;
    float massKg = 0.01134f;      // 175 gr
    float diameterM = 0.00782f;   // .308
    float lengthM = 0.0315f;      // 1.240"
    float mvMps = 792.5f;         // 2600 fps
    float mvTempK = 288.15f;
    float mvTempSens = 0.0f;      // m/s per K
    float sightHeightM = 0.0381f; // 1.5"
    float zeroRangeM = 91.44f;    // 100 yd
    float twistM = 0.254f;        // 1:10"
    int32_t twistRight = 1;
    int32_t clickUnit = 0;        // 0 = MIL, 1 = MOA
    float clickValue = 0.1f;      // in clickUnit
    float zeroTempK = 288.15f;
    float zeroPressPa = 101325.0f;  // station
    float zeroHumidity = 0.0f;
};

// Advanced load data (velocity-banded BC, drag scale factors, MV-temperature table).
struct ProfileExt {
    int32_t bcN = 0;
    float bcVel[5] = {0};      // m/s, descending
    float bcVal[5] = {0};
    int32_t dsfN = 0;
    float dsfMach[6] = {0};    // ascending
    float dsfFactor[6] = {0};
    int32_t mvTabN = 0;
    float mvTabK[5] = {0};     // ascending
    float mvTabMps[5] = {0};
};

// Saved target (stage card entry).
struct Target {
    char name[12] = "";
    float rangeM = 0;
    float lookDeg = 0;
    float sizeM = 0;           // for reference / ranging
};
constexpr int kMaxTargets = 10;

struct Environment {
    float tempK = 288.15f;
    float pressPa = 101325.0f;
    int32_t pressIsBaro = 0;      // 0 = station pressure, 1 = baro (sea-level corrected)
    float altitudeM = 0.0f;
    float humidity = 0.5f;
    float windMps = 0.0f;
    float windClock = 3.0f;
    float lookDeg = 0.0f;
    float latDeg = 0.0f;
    float azDeg = 0.0f;
    int32_t coriolis = 0;
    int32_t spinDrift = 1;
    float rangeM = 457.2f;        // 500 yd
    float dopeStartM = 91.44f;
    float dopeStepM = 45.72f;
    int32_t dopeRows = 20;
};

struct TimerSettings {
    int32_t mode = 2;             // rb::StartMode
    int32_t fixedDelayMs = 3000;
    int32_t randMinMs = 2000;
    int32_t randMaxMs = 4000;
    int32_t parCount = 0;
    int32_t parMs[rb::kMaxPars] = {2000, 4000, 6000, 8000};
    int32_t sensitivity = 5;
    int32_t echoMs = 110;
    int32_t beepHz = 2400;
    int32_t beepMs = 350;
    int32_t parBeepHz = 1800;
    int32_t volume = 255;
    int32_t latencyUs = 0;        // added to mic timestamps (calibration)
};

struct Settings {
    uint32_t magic = 0x52424459;  // "RBDY"
    uint16_t version = 7;   // bump on any layout change of the persisted structs
    int32_t imperial = 1;
    int32_t brightness = 180;
    float imuPitchOffsetDeg = 0.0f;
    float imuRollOffsetDeg = 0.0f;
    Profile profile;
    Environment env;
    TimerSettings timer;
    // ---- v3 additions: keep new fields at the END so older blobs can be migrated ----
    int32_t zeroAtmoCurrent = 1;      // 1 = zero computed in the current environment, 0 = Profile zero* fields
    int8_t unitPref[16] = {0};        // per FK: 0 = follow `imperial`, 1 = imperial, 2 = metric
    // ---- v4 additions ----
    int32_t aeroJump = 1;
    // ---- v5 additions ----
    int32_t audioEngine = 0;          // 0 = full duplex (falls back automatically), 1 = compat
    int32_t flashOnBeep = 1;          // white screen flash on the start beep
    int32_t autoStopShots = 0;        // stop after N shots (0 = off)
    int32_t autoStopSilenceMs = 0;    // stop after this much silence after the last shot (0 = off)
    int32_t reloadMs = 1200;          // split >= this is classed as a reload
    int32_t transitionMs = 450;       // split >= this is classed as a transition
    int32_t theme = 0;                // 0 = day, 1 = night (red)
    int32_t autoDimSec = 60;          // dim backlight after N s idle (0 = never)
    int32_t clicksPerRev = 100;       // elevation turret clicks per revolution
    int32_t recordWav = 0;            // record each string to SD as WAV
    int32_t cantCorrection = 0;       // show IMU cant correction on the solution screen
    int32_t powerFactor = 0;          // USPSA: 0 = minor, 1 = major
    int32_t lastDrill = 0;
    // ---- v6 additions ----
    ProfileExt profileExt;
    int32_t activeProfile = -1;       // profile slot the working profile came from (-1 = none)
    char profileName[20] = "My rifle";
    Target targets[kMaxTargets];
    int32_t targetCount = 0;
    int32_t windZones = 0;            // 0 = one wind, 1 = two zones
    float windSplitM = 274.32f;       // 300 yd
    float wind2Mps = 0.0f;
    float wind2Clock = 3.0f;
    float gustMps = 0.0f;             // gust bracket (+/-)
    int32_t reticle = 0;              // 0 = mil grid, 1 = MOA grid
    int32_t sfp = 0;                  // second focal plane scope
    float sfpTrueMag = 10.0f;         // magnification where the reticle is true
    float currentMag = 10.0f;
    float minEnergyJ = 0.0f;          // hunting thresholds (0 = off)
    float minVelMps = 0.0f;
    float vitalM = 0.2032f;           // MPBR vital zone, 8"
    // ---- v7 additions ----
    int32_t voiceCmds = 0;            // play /rangebuddy/voice/ready.wav + standby.wav before the delay
    float maxElev = 0.0f;             // turret elevation travel in the turret unit (0 = no warning)
    char customRanges[64] = "";       // DOPE card range list in display units, e.g. "100,200,350,600"
    int32_t dopeWindCols = 0;         // DOPE: 0 = velocity/TOF columns, 1 = wind holds for 3 speeds
};

extern Settings g_settings;

void settingsLoad();
void settingsSave();
uint32_t nextSessionNumber();

// Builders from settings to the pure-core structs.
rb::Rifle buildRifle(const Profile& p);
rb::Load buildLoad(const Profile& p);
rb::Atmosphere buildZeroAtmo(const Profile& p);
rb::Atmosphere buildAtmo(const Environment& e);
rb::ShotConditions buildConditions(const Environment& e);
rb::TimerConfig buildTimerConfig(const TimerSettings& t);
rb::DetectorConfig buildDetectorConfig(const TimerSettings& t, uint32_t sampleRate);
