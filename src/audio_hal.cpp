#include "audio_hal.h"

#include <M5Cardputer.h>
#include <esp_timer.h>

#include <atomic>

namespace audio {

namespace {

struct BeepReq {
    uint16_t hz;
    uint16_t ms;
    bool report;
};

QueueHandle_t s_events = nullptr;
QueueHandle_t s_beeps = nullptr;
portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;

std::atomic<bool> s_wantListen{false};
std::atomic<bool> s_micOn{false};
std::atomic<int32_t> s_latencyUs{0};
std::atomic<uint8_t> s_volume{255};

rb::DetectorConfig s_pendingCfg;
bool s_cfgDirty = false;
rb::DetectorLevels s_levels;

rb::ShotDetector s_det;
int16_t s_buf[3][kBlock];

void post(EventType t, int64_t us) {
    Event e{t, us};
    xQueueSend(s_events, &e, 0);
}

void audioTask(void*) {
    uint64_t bufFirst[3] = {0, 0, 0};
    uint64_t queued = 0;
    int64_t anchorUs = 0;
    int k = 0;
    bool micOn = false;
    uint64_t onsets[4];

    for (;;) {
        BeepReq req;
        if (xQueueReceive(s_beeps, &req, 0) == pdTRUE) {
            if (micOn) {
                M5.Mic.end();
                micOn = false;
                s_micOn = false;
            }
            M5.Speaker.begin();
            M5.Speaker.setVolume(s_volume.load());
            const int64_t t = esp_timer_get_time();
            M5.Speaker.tone(req.hz, req.ms);
            if (req.report) post(EventType::BeepStarted, t);
            while (M5.Speaker.isPlaying()) vTaskDelay(1);
            M5.Speaker.end();
            post(EventType::BeepDone, esp_timer_get_time());
            continue;  // the mic is restarted below if still wanted
        }

        const bool want = s_wantListen.load();
        if (want && !micOn) {
            M5.Mic.begin();
            anchorUs = esp_timer_get_time();
            queued = 0;
            s_det.reset();
            // Ignore the first 30 ms: codec start-up pop.
            s_det.blankUntil(kSampleRate * 30 / 1000);
            for (int i = 0; i < 2; ++i) {
                bufFirst[i] = queued;
                M5.Mic.record(s_buf[i], kBlock, kSampleRate);
                queued += kBlock;
            }
            k = 2;
            micOn = true;
            s_micOn = true;
        } else if (!want && micOn) {
            M5.Mic.end();
            micOn = false;
            s_micOn = false;
        }
        if (!micOn) {
            vTaskDelay(pdMS_TO_TICKS(5));
            continue;
        }

        portENTER_CRITICAL(&s_mux);
        const bool dirty = s_cfgDirty;
        const rb::DetectorConfig cfg = s_pendingCfg;
        s_cfgDirty = false;
        portEXIT_CRITICAL(&s_mux);
        if (dirty) s_det.configure(cfg);

        // Queue the next block; returns once the oldest queued block is complete.
        bufFirst[k] = queued;
        M5.Mic.record(s_buf[k], kBlock, kSampleRate);
        queued += kBlock;
        const int done = (k + 1) % 3;

        const size_t n = s_det.process(s_buf[done], kBlock, bufFirst[done], onsets, 4);
        const int64_t lat = s_latencyUs.load();
        for (size_t i = 0; i < n; ++i) {
            const int64_t us = anchorUs + lat + (int64_t)(onsets[i] * 1000000ULL / kSampleRate);
            post(EventType::Shot, us);
        }
        portENTER_CRITICAL(&s_mux);
        s_levels = s_det.levels();
        portEXIT_CRITICAL(&s_mux);
        k = (k + 1) % 3;
    }
}

}  // namespace

void begin() {
    s_events = xQueueCreate(32, sizeof(Event));
    s_beeps = xQueueCreate(4, sizeof(BeepReq));
    M5.Speaker.end();
    M5.Mic.end();
    xTaskCreatePinnedToCore(audioTask, "audio", 6144, nullptr, configMAX_PRIORITIES - 2, nullptr, 0);
}

void configureDetector(const rb::DetectorConfig& cfg) {
    portENTER_CRITICAL(&s_mux);
    s_pendingCfg = cfg;
    s_cfgDirty = true;
    portEXIT_CRITICAL(&s_mux);
}

void setLatencyUs(int32_t us) { s_latencyUs = us; }
void setVolume(uint8_t v) { s_volume = v; }

void startListening() { s_wantListen = true; }
void stopListening() { s_wantListen = false; }
bool listening() { return s_micOn.load(); }

void beep(uint16_t hz, uint16_t ms, bool report) {
    BeepReq r{hz, ms, report};
    xQueueSend(s_beeps, &r, 0);
}

bool popEvent(Event& e) { return xQueueReceive(s_events, &e, 0) == pdTRUE; }

rb::DetectorLevels levels() {
    portENTER_CRITICAL(&s_mux);
    const rb::DetectorLevels l = s_levels;
    portEXIT_CRITICAL(&s_mux);
    return l;
}

}  // namespace audio
