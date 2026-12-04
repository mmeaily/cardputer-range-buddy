// Audio layer: owns the ES8311 mic/speaker via M5Unified on a dedicated core-0 task.
// On the Cardputer the speaker and mic share one I2S port, so a beep briefly stops the
// mic (phase-0 fallback design). Shot timestamps come from the mic sample counter,
// anchored to esp_timer at mic start, plus a calibration offset.
#pragma once
#include <stdint.h>

#include "rb_shot_detector.h"

namespace audio {

constexpr uint32_t kSampleRate = 24000;
constexpr uint32_t kBlock = 240;          // 10 ms blocks

enum class EventType : uint8_t { Shot, BeepStarted, BeepDone };
struct Event {
    EventType type;
    int64_t us;   // esp_timer time base
};

void begin();
void configureDetector(const rb::DetectorConfig& cfg);
void setLatencyUs(int32_t us);
void setVolume(uint8_t v);

void startListening();
void stopListening();
bool listening();

// Asynchronous beep. `report` makes the task post BeepStarted with the exact start time.
void beep(uint16_t hz, uint16_t ms, bool report);

bool popEvent(Event& e);
rb::DetectorLevels levels();

}  // namespace audio
