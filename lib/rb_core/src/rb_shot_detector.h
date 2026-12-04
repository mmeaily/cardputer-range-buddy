// Acoustic shot onset detector. Feed 16-bit mono PCM blocks; get onset sample indices.
// Classic DSP: high-pass -> fast peak envelope vs. slow noise floor -> steep-rise test
// -> echo (dead-time) lockout. Platform independent, host-testable.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace rb {

struct DetectorConfig {
    uint32_t sampleRate   = 24000;
    uint8_t  sensitivity  = 5;      // 1 (loud guns only) .. 10 (very sensitive)
    uint16_t echoMs       = 110;    // dead time after a detection
    float    highPassHz   = 1000.0f;
};

struct DetectorLevels {
    float peak = 0;        // last block peak after HPF (0..1 full scale)
    float floor = 0;       // tracked noise floor (0..1)
    float threshold = 0;   // current absolute trigger threshold (0..1)
};

class ShotDetector {
public:
    explicit ShotDetector(const DetectorConfig& cfg = DetectorConfig());
    void configure(const DetectorConfig& cfg);
    void reset();

    // Process `n` samples whose first sample has absolute index `firstIndex`.
    // Detected onset indices are written to `onsets` (up to maxOnsets). Returns count.
    // Each onset is reported once its 3 ms peak window has been seen (possibly in the next
    // block); `peaks` (optional) receives the peak level 0..1 in that window.
    size_t process(const int16_t* samples, size_t n, uint64_t firstIndex,
                   uint64_t* onsets, size_t maxOnsets, float* peaks = nullptr);

    // Ignore any trigger before this absolute sample index (e.g. own beep).
    void blankUntil(uint64_t index) { blankUntil_ = index; }
    // Until `index`, require at least `minThreshold` (e.g. above the device's own par beep).
    void duckUntil(uint64_t index, float minThreshold) { duckUntil_ = index; duckMin_ = minThreshold; }
    // Largest level seen while blanked (used to learn how loud our own beep is at the mic).
    float blankedPeak() const { return blankedPeak_; }
    void resetBlankedPeak() { blankedPeak_ = 0; }

    const DetectorLevels& levels() const { return levels_; }
    const DetectorConfig& config() const { return cfg_; }

    // Threshold (fraction of full scale) for a sensitivity level.
    static float thresholdFor(uint8_t sensitivity);

private:
    DetectorConfig cfg_;
    // biquad HPF state / coeffs
    float b0_, b1_, b2_, a1_, a2_;
    float x1_ = 0, x2_ = 0, y1_ = 0, y2_ = 0;
    float env_ = 0;          // fast peak envelope
    float floor_ = 0.001f;   // slow noise floor
    float fastDecay_ = 0, floorAttack_ = 0, floorRelease_ = 0;
    float riseRatio_ = 8.0f;
    uint64_t lockUntil_ = 0;
    uint64_t blankUntil_ = 0;
    uint64_t duckUntil_ = 0;
    float duckMin_ = 0;
    float blankedPeak_ = 0;
    bool pending_ = false;      // onset waiting for its peak window
    uint64_t pendingIdx_ = 0;
    float pendingPeak_ = 0;
    DetectorLevels levels_;
};

}  // namespace rb
