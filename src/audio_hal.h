// Audio layer on a dedicated core-0 task. Two engines:
//  - Duplex (default): drives the ES8311 directly (I2C) with one full-duplex I2S stream on
//    I2S_NUM_1. Beeps are mixed into TX while RX keeps listening, and beep and shot times
//    come from the SAME sample clock, so time zero is exact and par beeps don't blind the mic.
//  - Compat: M5Unified Speaker/Mic (they share the port, so the mic is off during beeps).
// Duplex falls back to Compat automatically if the driver fails or the mic reads silence.
#pragma once
#include <stdint.h>

#include "rb_shot_detector.h"

namespace audio {

// The internal I2C bus (keyboard TCA8418, ES8311, IMU) is shared by the audio task on core 0
// and the UI loop on core 1. M5's I2C class has no locking, so EVERY access must hold this
// (recursive) lock. A collision corrupts a keyboard read and leaves the keyboard dead.
void i2cLock();
void i2cUnlock();
struct I2CGuard {
    I2CGuard() { i2cLock(); }
    ~I2CGuard() { i2cUnlock(); }
    I2CGuard(const I2CGuard&) = delete;
    I2CGuard& operator=(const I2CGuard&) = delete;
};

constexpr uint32_t kSampleRate = 24000;
constexpr uint32_t kBlock = 240;          // 10 ms blocks

enum class Engine : uint8_t { Duplex = 0, Compat = 1 };
enum class EventType : uint8_t { Shot, BeepStarted, BeepDone, ClipDone };
struct Event {
    EventType type;
    int64_t us;      // esp_timer time base
    float level;     // Shot: peak level (0..1 full scale) around the onset
};

void begin(Engine preferred);
Engine engine();             // engine actually running
bool fellBack();             // duplex was requested but compat is running

void configureDetector(const rb::DetectorConfig& cfg);
void setLatencyUs(int32_t us);   // compat engine only
void setVolume(uint8_t v);

void startListening();
void stopListening();
bool listening();

// Asynchronous beep. `report` posts BeepStarted with the exact start time.
// `duck`: keep detecting during the beep, with the threshold raised above the beep's own level
// (par beeps). Without it the detector is blanked for the beep (start beep).
void beep(uint16_t hz, uint16_t ms, bool report, bool duck = false);

// Play a 16-bit mono PCM clip (e.g. a voice command). The audio task takes ownership of the
// malloc'd buffer and frees it after playback; posts ClipDone. Queued in order with beeps.
void playClip(int16_t* samples, uint32_t n, uint32_t rate);

bool popEvent(Event& e);
rb::DetectorLevels levels();

// WAV capture of the mic stream to SD (duplex and compat). Returns false if no SD.
bool startRecording(const char* path);
void stopRecording();
bool recording();

}  // namespace audio
