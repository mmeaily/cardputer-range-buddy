#include "rb_shot_detector.h"

#include <math.h>

namespace rb {

ShotDetector::ShotDetector(const DetectorConfig& cfg) { configure(cfg); }

float ShotDetector::thresholdFor(uint8_t s) {
    if (s < 1) s = 1;
    if (s > 10) s = 10;
    // Level 1 = 60% of full scale, level 10 = 3% (geometric steps).
    return 0.60f * powf(0.05f, (s - 1) / 9.0f);
}

void ShotDetector::configure(const DetectorConfig& cfg) {
    cfg_ = cfg;
    const float fs = (float)cfg_.sampleRate;
    // RBJ biquad high-pass, Q = 1/sqrt(2)
    const float w0 = 2.0f * 3.14159265f * cfg_.highPassHz / fs;
    const float cw = cosf(w0), sw = sinf(w0);
    const float alpha = sw / (2.0f * 0.70710678f);
    const float a0 = 1.0f + alpha;
    b0_ = ((1.0f + cw) / 2.0f) / a0;
    b1_ = (-(1.0f + cw)) / a0;
    b2_ = ((1.0f + cw) / 2.0f) / a0;
    a1_ = (-2.0f * cw) / a0;
    a2_ = (1.0f - alpha) / a0;

    auto coef = [fs](float tauS) { return 1.0f - expf(-1.0f / (tauS * fs)); };
    fastDecay_ = expf(-1.0f / (0.002f * fs));  // 2 ms peak decay
    floorAttack_ = coef(0.300f);              // floor rises slowly
    floorRelease_ = coef(0.050f);             // and falls faster
    // More sensitive levels also accept a slightly gentler rise.
    riseRatio_ = 10.0f - 0.5f * (float)(cfg_.sensitivity > 10 ? 10 : cfg_.sensitivity);
    levels_.threshold = thresholdFor(cfg_.sensitivity);
}

void ShotDetector::reset() {
    x1_ = x2_ = y1_ = y2_ = 0;
    env_ = 0;
    floor_ = 0.001f;
    lockUntil_ = 0;
    blankUntil_ = 0;
    duckUntil_ = 0;
    blankedPeak_ = 0;
    pending_ = false;
    levels_.peak = 0;
    levels_.floor = floor_;
}

size_t ShotDetector::process(const int16_t* s, size_t n, uint64_t firstIndex,
                             uint64_t* onsets, size_t maxOnsets, float* peaks) {
    const float baseThresh = levels_.threshold;
    const uint64_t echoSamples = (uint64_t)cfg_.echoMs * cfg_.sampleRate / 1000u;
    const uint64_t peakWin = cfg_.sampleRate * 3u / 1000u;
    size_t found = 0;
    float blockPeak = 0;

    for (size_t i = 0; i < n; ++i) {
        const float x = s[i] * (1.0f / 32768.0f);
        const float y = b0_ * x + b1_ * x1_ + b2_ * x2_ - a1_ * y1_ - a2_ * y2_;
        x2_ = x1_; x1_ = x;
        y2_ = y1_; y1_ = y;
        const float a = fabsf(y);
        if (a > blockPeak) blockPeak = a;

        env_ = a > env_ ? a : env_ * fastDecay_;
        const uint64_t idx = firstIndex + i;
        const bool locked = idx < lockUntil_ || idx < blankUntil_;
        if (idx < blankUntil_ && a > blankedPeak_) blankedPeak_ = a;
        const float thresh = (idx < duckUntil_ && duckMin_ > baseThresh) ? duckMin_ : baseThresh;

        if (pending_) {
            if (a > pendingPeak_) pendingPeak_ = a;
            if (idx >= pendingIdx_ + peakWin) {
                if (found < maxOnsets) {
                    onsets[found] = pendingIdx_;
                    if (peaks) peaks[found] = pendingPeak_ > 1.0f ? 1.0f : pendingPeak_;
                    ++found;
                }
                pending_ = false;
            }
        }
        if (!locked && a > thresh && a > riseRatio_ * floor_) {
            pending_ = true;
            pendingIdx_ = idx;
            pendingPeak_ = a;
            lockUntil_ = idx + echoSamples;
        }
        // While blanked (own beep, codec pop) let the floor follow the signal so a sound
        // that is still ringing when blanking ends is not mistaken for a new onset.
        if (idx < blankUntil_) {
            if (env_ > floor_) floor_ = env_;
        } else if (idx >= lockUntil_) {
            // Track the noise floor, but not while echoes of a shot are ringing.
            floor_ += (a - floor_) * (a > floor_ ? floorAttack_ : floorRelease_);
            if (floor_ < 1e-5f) floor_ = 1e-5f;
        }
    }
    levels_.peak = blockPeak;
    levels_.floor = floor_;
    return found;
}

}  // namespace rb
