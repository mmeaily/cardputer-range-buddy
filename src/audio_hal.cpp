#include "audio_hal.h"

#include <M5Cardputer.h>
#include <SD.h>
#include <driver/i2s.h>
#include <esp_timer.h>
#include <freertos/stream_buffer.h>
#include <math.h>

#include <atomic>

namespace audio {

static SemaphoreHandle_t i2cMutex() {
    static SemaphoreHandle_t m = xSemaphoreCreateRecursiveMutex();
    return m;
}
void i2cLock() { xSemaphoreTakeRecursive(i2cMutex(), portMAX_DELAY); }
void i2cUnlock() { xSemaphoreGiveRecursive(i2cMutex()); }

namespace {

// ---------------------------------------------------------------- shared state

struct BeepReq {
    uint16_t hz;
    uint16_t ms;
    bool report;
    bool duck;
    int16_t* clip;      // non-null: play this PCM clip instead of a tone (freed after)
    uint32_t clipN;
    uint32_t clipRate;
};

QueueHandle_t s_events = nullptr;
QueueHandle_t s_beeps = nullptr;
portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;

std::atomic<bool> s_wantListen{false};
std::atomic<bool> s_micOn{false};
std::atomic<int32_t> s_latencyUs{0};
std::atomic<uint8_t> s_volume{255};
std::atomic<uint8_t> s_engine{(uint8_t)Engine::Duplex};
std::atomic<bool> s_fellBack{false};

rb::DetectorConfig s_pendingCfg;
bool s_cfgDirty = false;
rb::DetectorLevels s_levels;
rb::ShotDetector s_det;

void post(EventType t, int64_t us, float level = 0) {
    Event e{t, us, level};
    xQueueSend(s_events, &e, 0);
}

void applyPendingConfig() {
    portENTER_CRITICAL(&s_mux);
    const bool dirty = s_cfgDirty;
    const rb::DetectorConfig cfg = s_pendingCfg;
    s_cfgDirty = false;
    portEXIT_CRITICAL(&s_mux);
    if (dirty) s_det.configure(cfg);
}

void publishLevels() {
    portENTER_CRITICAL(&s_mux);
    s_levels = s_det.levels();
    portEXIT_CRITICAL(&s_mux);
}

// ---------------------------------------------------------------- WAV recorder

StreamBufferHandle_t s_recBuf = nullptr;
std::atomic<bool> s_recOn{false};
std::atomic<bool> s_recStop{false};
File s_recFile;
uint32_t s_recBytes = 0;

void writeWavHeader(File& f, uint32_t dataBytes) {
    uint8_t h[44];
    auto u32 = [&](int o, uint32_t v) { h[o] = v; h[o + 1] = v >> 8; h[o + 2] = v >> 16; h[o + 3] = v >> 24; };
    auto u16 = [&](int o, uint16_t v) { h[o] = v; h[o + 1] = v >> 8; };
    memcpy(h, "RIFF", 4); u32(4, 36 + dataBytes); memcpy(h + 8, "WAVEfmt ", 8);
    u32(16, 16); u16(20, 1); u16(22, 1); u32(24, kSampleRate); u32(28, kSampleRate * 2); u16(32, 2); u16(34, 16);
    memcpy(h + 36, "data", 4); u32(40, dataBytes);
    f.seek(0);
    f.write(h, 44);
}

void recorderTask(void*) {
    static uint8_t chunk[2048];
    for (;;) {
        const size_t n = xStreamBufferReceive(s_recBuf, chunk, sizeof(chunk), pdMS_TO_TICKS(50));
        if (n && s_recFile) {
            s_recFile.write(chunk, n);
            s_recBytes += n;
        }
        if (s_recStop.load() && xStreamBufferIsEmpty(s_recBuf)) {
            if (s_recFile) {
                writeWavHeader(s_recFile, s_recBytes);
                s_recFile.close();
            }
            s_recStop = false;
            s_recOn = false;
        }
    }
}

inline void recordBlock(const int16_t* mono, size_t n) {
    if (s_recOn.load() && !s_recStop.load()) xStreamBufferSend(s_recBuf, mono, n * 2, 0);
}

// ---------------------------------------------------------------- detection helper

// Runs the detector on one mono block and posts shots. `toUs` maps a sample index to esp_timer us.
template <typename F>
void detectBlock(const int16_t* mono, uint64_t firstIdx, F toUs) {
    uint64_t onsets[4];
    float peaks[4];
    const size_t n = s_det.process(mono, kBlock, firstIdx, onsets, 4, peaks);
    for (size_t i = 0; i < n; ++i) post(EventType::Shot, toUs(onsets[i]), peaks[i]);
    publishLevels();
    recordBlock(mono, kBlock);
}

// ---------------------------------------------------------------- duplex engine

constexpr i2s_port_t kPort = I2S_NUM_1;
constexpr uint8_t kEs8311 = 0x18;

bool es8311Write(uint8_t reg, uint8_t val) { return M5.In_I2C.writeRegister8(kEs8311, reg, val, 400000); }

bool es8311InitDuplex() {
    // Union of M5Unified's ADV speaker and mic sequences, with both ADC and DAC clocks on.
    static const uint8_t seq[][2] = {
        {0x00, 0x80},  // reset / CSM power on
        {0x01, 0xBF},  // clock manager: MCLK from BCLK, all clocks on (DAC + ADC)
        {0x02, 0x18},  // MULT_PRE = 3 (MCLK = 8 x BCLK = 256 fs)
        {0x0D, 0x01},  // power up analog
        {0x0E, 0x02},  // enable PGA + ADC modulator
        {0x12, 0x00},  // power up DAC
        {0x13, 0x10},  // enable HP drive output
        {0x14, 0x10},  // mic1 in, PGA min gain
        {0x17, 0xBF},  // ADC volume 0 dB
        {0x1C, 0x6A},  // ADC EQ bypass, DC offset cancel
        {0x32, 0xBF},  // DAC volume 0 dB
        {0x37, 0x08},  // DAC EQ bypass
    };
    for (auto& r : seq)
        if (!es8311Write(r[0], r[1])) return false;
    return true;
}

// Full standby: mute and power down the DAC and its output driver as well as the analog
// section. M5Unified's ADV "speaker off" writes nothing, and the codec is NOT reset with the
// ESP32, so without this a DAC left on (e.g. across a reset) hums through the amplifier.
// Only touches registers that both M5Unified's enable sequences and es8311InitDuplex rewrite.
void es8311PowerDown() {
    I2CGuard bus;
    es8311Write(0x32, 0x00);   // DAC volume: mute
    es8311Write(0x17, 0x00);   // ADC volume: mute
    es8311Write(0x13, 0x00);   // HP drive output off
    es8311Write(0x12, 0x02);   // DAC power down
    es8311Write(0x0D, 0xFC);   // analog power down
    es8311Write(0x0E, 0x6A);   // PGA / ADC modulator off
    es8311Write(0x00, 0x00);   // CSM power down
}

bool duplexStart() {
    I2CGuard bus;
    M5.Speaker.end();
    M5.Mic.end();
    i2s_config_t cfg = {};
    cfg.mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_TX | I2S_MODE_RX);
    cfg.sample_rate = kSampleRate;
    cfg.bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT;
    cfg.channel_format = I2S_CHANNEL_FMT_RIGHT_LEFT;
    cfg.communication_format = I2S_COMM_FORMAT_STAND_I2S;
    cfg.intr_alloc_flags = 0;
    cfg.dma_buf_count = 4;
    cfg.dma_buf_len = kBlock;
    cfg.use_apll = false;
    cfg.tx_desc_auto_clear = true;
    if (i2s_driver_install(kPort, &cfg, 0, nullptr) != ESP_OK) return false;
    i2s_pin_config_t pins = {};
    pins.mck_io_num = I2S_PIN_NO_CHANGE;
    pins.bck_io_num = 41;
    pins.ws_io_num = 43;
    pins.data_out_num = 42;
    pins.data_in_num = 46;
    if (i2s_set_pin(kPort, &pins) != ESP_OK || !es8311InitDuplex()) {
        i2s_driver_uninstall(kPort);
        return false;
    }
    i2s_zero_dma_buffer(kPort);
    return true;
}

void duplexStop() {
    I2CGuard bus;
    es8311PowerDown();
    i2s_driver_uninstall(kPort);
}

// Returns false if the engine should fall back to compat.
bool duplexLoop() {
    static int16_t rx[kBlock * 2], tx[kBlock * 2], mono[kBlock];
    bool running = false;
    uint64_t idx = 0;        // frames since stream start (rx and tx share this clock)
    int64_t anchorUs = 0;
    // beep state
    uint32_t beepLeft = 0, beepLen = 0, beepPos = 0;
    int16_t* clip = nullptr;   // active clip (duplex output resamples it to kSampleRate)
    uint32_t clipN = 0;
    float clipStep = 1.0f;
    float phase = 0, dphase = 0, amp = 0;
    float ownBeepPeak = 0.3f;     // learned from start beeps
    bool learnPending = false;
    uint64_t silentFrames = 0;
    bool heardSomething = false;
    // Start-beep onset search: time zero is where our own beep first appears in the RX
    // stream, which calibrates DMA, codec and acoustic delays on every string.
    bool findOnset = false;
    uint64_t searchFrom = 0, searchUntil = 0;
    int32_t onsetThresh = 1000;
    int32_t prevAbsMax = 0;

    for (;;) {
        const bool want = s_wantListen.load();
        const bool beepWaiting = uxQueueMessagesWaiting(s_beeps) > 0;
        if (!running && (want || beepWaiting)) {
            if (!duplexStart()) return false;
            running = true;
            s_micOn = true;
            idx = 0;
            anchorUs = esp_timer_get_time();
            s_det.reset();
            s_det.blankUntil(kSampleRate * 40 / 1000);   // codec start-up
            silentFrames = 0;
        } else if (running && !want && !beepWaiting && beepLeft == 0) {
            duplexStop();
            running = false;
            s_micOn = false;
        }
        if (!running) {
            vTaskDelay(pdMS_TO_TICKS(5));
            continue;
        }
        applyPendingConfig();

        // New beep request: it starts at the first frame of the block written next.
        BeepReq req;
        if (beepLeft == 0 && xQueuePeek(s_beeps, &req, 0) == pdTRUE && req.clip) {
            xQueueReceive(s_beeps, &req, 0);
            clip = req.clip;
            clipN = req.clipN;
            clipStep = (float)req.clipRate / kSampleRate;
            beepLen = beepLeft = (uint32_t)((float)clipN / clipStep);
            beepPos = 0;
            amp = s_volume.load() / 255.0f;
            s_det.blankUntil(idx + 4 * kBlock + beepLen + kSampleRate * 30 / 1000);
        } else if (beepLeft == 0 && xQueueReceive(s_beeps, &req, 0) == pdTRUE) {
            beepLen = beepLeft = (uint32_t)req.ms * kSampleRate / 1000u;
            beepPos = 0;
            phase = 0;
            dphase = 2.0f * 3.14159265f * req.hz / kSampleRate;
            amp = 0.85f * 32767.0f * s_volume.load() / 255.0f;
            // The block written now is heard after the TX queue drains (1..4 blocks). Detector
            // windows are set generously from `idx`; the exact start is found acoustically.
            const uint64_t beepIdx = idx;
            const uint64_t endIdx = beepIdx + 4 * kBlock + beepLen + kSampleRate * 30 / 1000;
            if (req.duck) {
                s_det.duckUntil(endIdx, ownBeepPeak * 2.5f > 0.95f ? 0.95f : ownBeepPeak * 2.5f);
            } else {
                s_det.resetBlankedPeak();
                s_det.blankUntil(endIdx);
                learnPending = true;
            }
            if (req.report) {
                if (s_volume.load() > 0) {
                    findOnset = true;
                    searchFrom = beepIdx;
                    searchUntil = beepIdx + 8 * kBlock;
                    int32_t t = prevAbsMax * 6;
                    onsetThresh = t < 1000 ? 1000 : (t > 20000 ? 20000 : t);
                } else {   // silent beep: estimate from the TX queue depth
                    post(EventType::BeepStarted, anchorUs + (int64_t)((beepIdx + 2 * kBlock) * 1000000ULL / kSampleRate));
                }
            }
        }

        // Fill TX: sine with 5 ms fade in/out.
        const uint32_t fade = kSampleRate * 5 / 1000;
        for (uint32_t i = 0; i < kBlock; ++i) {
            int16_t v = 0;
            if (clip && beepLeft > 0) {
                uint32_t si = (uint32_t)(beepPos * clipStep);
                if (si >= clipN) si = clipN - 1;
                v = (int16_t)(clip[si] * amp);
                ++beepPos;
                if (--beepLeft == 0) {
                    free(clip);
                    clip = nullptr;
                    post(EventType::ClipDone, esp_timer_get_time());
                }
            } else if (beepLeft > 0) {
                float env = 1.0f;
                if (beepPos < fade) env = (float)beepPos / fade;
                else if (beepLeft < fade) env = (float)beepLeft / fade;
                v = (int16_t)(amp * env * sinf(phase));
                phase += dphase;
                if (phase > 6.2831853f) phase -= 6.2831853f;
                ++beepPos;
                if (--beepLeft == 0) post(EventType::BeepDone, esp_timer_get_time());
            }
            tx[2 * i] = v;
            tx[2 * i + 1] = v;
        }
        size_t bw = 0, br = 0;
        i2s_write(kPort, tx, sizeof(tx), &bw, portMAX_DELAY);
        if (i2s_read(kPort, rx, sizeof(rx), &br, pdMS_TO_TICKS(100)) != ESP_OK || br != sizeof(rx)) continue;

        // Mono: average of both slots (the ES8311 ADC drives the frame; the unused slot is ~0).
        int32_t absMax = 0;
        for (uint32_t i = 0; i < kBlock; ++i) {
            const int32_t m = ((int32_t)rx[2 * i] + rx[2 * i + 1]) / 2;
            mono[i] = (int16_t)m;
            const int32_t a = m < 0 ? -m : m;
            if (a > absMax) absMax = a;
        }
        if (absMax > 2) heardSomething = true;
        if (findOnset) {
            for (uint32_t i = 0; i < kBlock && findOnset; ++i) {
                const uint64_t si = idx + i;
                if (si < searchFrom) continue;
                const int32_t a = mono[i] < 0 ? -(int32_t)mono[i] : mono[i];
                if (a > onsetThresh) {
                    post(EventType::BeepStarted, anchorUs + (int64_t)(si * 1000000ULL / kSampleRate));
                    findOnset = false;
                }
            }
            if (findOnset && idx + kBlock >= searchUntil) {   // not heard: fall back to estimate
                post(EventType::BeepStarted, anchorUs + (int64_t)((searchFrom + 2 * kBlock) * 1000000ULL / kSampleRate));
                findOnset = false;
            }
        }
        if (!findOnset && beepLeft == 0) prevAbsMax = absMax;
        if (!heardSomething) {
            silentFrames += kBlock;
            if (silentFrames > kSampleRate) {   // 1 s of digital silence: mic path not working
                duplexStop();
                s_micOn = false;
                return false;
            }
        }

        detectBlock(mono, idx, [&](uint64_t i) { return anchorUs + (int64_t)(i * 1000000ULL / kSampleRate); });
        if (learnPending && beepLeft == 0 && s_det.blankedPeak() > 0.01f) {
            ownBeepPeak = s_det.blankedPeak();
            learnPending = false;
        }
        idx += kBlock;
    }
}

// ---------------------------------------------------------------- compat engine (M5Unified)

void compatLoop() {
    static int16_t buf[3][kBlock];
    uint64_t bufFirst[3] = {0, 0, 0};
    uint64_t queued = 0;
    int64_t anchorUs = 0;
    int k = 0;
    bool micOn = false;

    for (;;) {
        BeepReq req;
        if (xQueueReceive(s_beeps, &req, 0) == pdTRUE) {
            if (micOn) {
                I2CGuard bus;
                M5.Mic.end();
                micOn = false;
                s_micOn = false;
            }
            {
                I2CGuard bus;
                M5.Speaker.begin();
                M5.Speaker.setVolume(s_volume.load());
            }
            if (req.clip) {
                M5.Speaker.playRaw(req.clip, req.clipN, req.clipRate, false, 1, 0);
                while (M5.Speaker.isPlaying()) vTaskDelay(1);
                {
                    I2CGuard bus;
                    M5.Speaker.end();
                    es8311PowerDown();
                }
                free(req.clip);
                post(EventType::ClipDone, esp_timer_get_time());
                continue;
            }
            const int64_t t = esp_timer_get_time();
            M5.Speaker.tone(req.hz, req.ms);
            if (req.report) post(EventType::BeepStarted, t);
            while (M5.Speaker.isPlaying()) vTaskDelay(1);
            {
                I2CGuard bus;
                M5.Speaker.end();
                es8311PowerDown();
            }
            post(EventType::BeepDone, esp_timer_get_time());
            continue;
        }
        const bool want = s_wantListen.load();
        if (want && !micOn) {
            {
                I2CGuard bus;
                M5.Mic.begin();
            }
            anchorUs = esp_timer_get_time();
            queued = 0;
            s_det.reset();
            s_det.blankUntil(kSampleRate * 30 / 1000);
            for (int i = 0; i < 2; ++i) {
                bufFirst[i] = queued;
                M5.Mic.record(buf[i], kBlock, kSampleRate);
                queued += kBlock;
            }
            k = 2;
            micOn = true;
            s_micOn = true;
        } else if (!want && micOn) {
            I2CGuard bus;
            M5.Mic.end();
            micOn = false;
            s_micOn = false;
        }
        if (!micOn) {
            vTaskDelay(pdMS_TO_TICKS(5));
            continue;
        }
        applyPendingConfig();
        bufFirst[k] = queued;
        M5.Mic.record(buf[k], kBlock, kSampleRate);
        queued += kBlock;
        const int done = (k + 1) % 3;
        const int64_t lat = s_latencyUs.load();
        detectBlock(buf[done], bufFirst[done],
                    [&](uint64_t i) { return anchorUs + lat + (int64_t)(i * 1000000ULL / kSampleRate); });
        k = (k + 1) % 3;
    }
}

void audioTask(void*) {
    if (s_engine.load() == (uint8_t)Engine::Duplex) {
        if (!duplexLoop()) {
            s_fellBack = true;
            s_engine = (uint8_t)Engine::Compat;
        }
    }
    compatLoop();
}

}  // namespace

void begin(Engine preferred) {
    s_events = xQueueCreate(32, sizeof(Event));
    s_beeps = xQueueCreate(4, sizeof(BeepReq));
    s_recBuf = xStreamBufferCreate(32 * 1024, 1);
    s_engine = (uint8_t)preferred;
    {
        I2CGuard bus;
        M5.Speaker.end();
        M5.Mic.end();
        es8311PowerDown();   // the codec keeps its state across ESP32 resets
    }
    xTaskCreatePinnedToCore(audioTask, "audio", 6144, nullptr, configMAX_PRIORITIES - 2, nullptr, 0);
    xTaskCreatePinnedToCore(recorderTask, "wavrec", 4096, nullptr, 1, nullptr, 1);
}

Engine engine() { return (Engine)s_engine.load(); }
bool fellBack() { return s_fellBack.load(); }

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

void beep(uint16_t hz, uint16_t ms, bool report, bool duck) {
    BeepReq r{hz, ms, report, duck, nullptr, 0, 0};
    xQueueSend(s_beeps, &r, 0);
}

void playClip(int16_t* samples, uint32_t n, uint32_t rate) {
    if (!samples || !n || !rate) {
        free(samples);
        return;
    }
    BeepReq r{0, 0, false, false, samples, n, rate};
    if (xQueueSend(s_beeps, &r, 0) != pdTRUE) free(samples);
}

bool popEvent(Event& e) { return xQueueReceive(s_events, &e, 0) == pdTRUE; }

rb::DetectorLevels levels() {
    portENTER_CRITICAL(&s_mux);
    const rb::DetectorLevels l = s_levels;
    portEXIT_CRITICAL(&s_mux);
    return l;
}

bool startRecording(const char* path) {
    if (s_recOn.load()) return true;
    s_recFile = SD.open(path, FILE_WRITE);
    if (!s_recFile) return false;
    s_recBytes = 0;
    writeWavHeader(s_recFile, 0);
    xStreamBufferReset(s_recBuf);
    s_recStop = false;
    s_recOn = true;
    return true;
}

void stopRecording() {
    if (s_recOn.load()) s_recStop = true;
}

bool recording() { return s_recOn.load(); }

}  // namespace audio
