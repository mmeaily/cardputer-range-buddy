#include "rb_timer.h"

#include <math.h>

namespace rb {

const char* startModeName(StartMode m) {
    switch (m) {
        case StartMode::Instant: return "INSTANT";
        case StartMode::Fixed:   return "FIXED";
        case StartMode::Random:  return "RANDOM";
        case StartMode::Spy:     return "SPY";
    }
    return "?";
}

// ---------------------------------------------------------------- ShotString

bool ShotString::add(uint32_t us) {
    if (count_ >= kMaxShots) return false;
    t_[count_++] = us;
    return true;
}

uint32_t ShotString::split(size_t i) const {
    if (i >= count_) return 0;
    return i == 0 ? t_[0] : t_[i] - t_[i - 1];
}

uint32_t ShotString::bestSplit() const {
    if (count_ < 2) return 0;
    uint32_t best = split(1);
    for (size_t i = 2; i < count_; ++i) {
        const uint32_t s = split(i);
        if (s < best) best = s;
    }
    return best;
}

uint32_t ShotString::stddevSplit() const {
    if (count_ < 3) return 0;
    const double mean = avgSplit();
    double acc = 0;
    for (size_t i = 1; i < count_; ++i) {
        const double d = (double)split(i) - mean;
        acc += d * d;
    }
    return (uint32_t)sqrt(acc / (double)(count_ - 1));
}

bool ShotString::remove(size_t i) {
    if (i >= count_) return false;
    for (size_t j = i + 1; j < count_; ++j) t_[j - 1] = t_[j];
    --count_;
    return true;
}

bool ShotString::insert(uint32_t us) {
    if (count_ >= kMaxShots) return false;
    size_t pos = count_;
    while (pos > 0 && t_[pos - 1] > us) {
        t_[pos] = t_[pos - 1];
        --pos;
    }
    t_[pos] = us;
    ++count_;
    return true;
}

uint32_t ShotString::avgSplit() const {
    if (count_ < 2) return 0;
    return (t_[count_ - 1] - t_[0]) / (uint32_t)(count_ - 1);
}

// ---------------------------------------------------------------- TimerEngine

void TimerEngine::reset() {
    state_ = TimerState::Idle;
    shots_.clear();
    beepRequested_ = false;
    spyStarted_ = false;
    nextPar_ = 0;
    t0_ = 0;
}

void TimerEngine::arm(int64_t nowUs, uint32_t rnd) {
    reset();
    if (cfg_.mode == StartMode::Spy) {
        state_ = TimerState::Listening;   // no beep, the first shot starts the clock
        return;
    }
    uint32_t delayMs = cfg_.instantDelayMs;
    if (cfg_.mode == StartMode::Fixed) {
        delayMs = cfg_.fixedDelayMs;
    } else if (cfg_.mode == StartMode::Random) {
        const uint32_t lo = cfg_.randMinMs;
        const uint32_t hi = cfg_.randMaxMs > lo ? cfg_.randMaxMs : lo;
        delayMs = lo + (hi > lo ? rnd % (hi - lo + 1) : 0);
    }
    beepDue_ = nowUs + (int64_t)delayMs * 1000;
    state_ = TimerState::Waiting;
}

TimerAction TimerEngine::tick(int64_t nowUs) {
    if (state_ == TimerState::Waiting && !beepRequested_ && nowUs >= beepDue_) {
        beepRequested_ = true;
        return TimerAction::StartBeep;
    }
    if (state_ == TimerState::Listening && cfg_.mode != StartMode::Spy && nextPar_ < cfg_.parCount &&
        nextPar_ < kMaxPars && nowUs >= t0_ + (int64_t)cfg_.parMs[nextPar_] * 1000) {
        ++nextPar_;
        return TimerAction::ParBeep;
    }
    return TimerAction::None;
}

void TimerEngine::beepStarted(int64_t us) {
    if (state_ != TimerState::Waiting) return;
    t0_ = us;
    nextPar_ = 0;
    state_ = TimerState::Listening;
}

void TimerEngine::onShot(int64_t us) {
    if (state_ != TimerState::Listening) return;
    if (cfg_.mode == StartMode::Spy && !spyStarted_) {
        spyStarted_ = true;
        t0_ = us;
        shots_.add(0);
        return;
    }
    if (us < t0_) return;  // detected before the beep (e.g. the beep itself)
    shots_.add((uint32_t)(us - t0_));
}

void TimerEngine::stop() {
    if (state_ == TimerState::Waiting) {
        state_ = TimerState::Idle;   // cancelled before the beep
        return;
    }
    if (state_ == TimerState::Listening) state_ = TimerState::Done;
}

uint32_t TimerEngine::elapsedUs(int64_t nowUs) const {
    if (state_ != TimerState::Listening) return shots_.total();
    if (cfg_.mode == StartMode::Spy && !spyStarted_) return 0;
    return nowUs > t0_ ? (uint32_t)(nowUs - t0_) : 0;
}

}  // namespace rb
