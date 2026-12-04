// Shot-timer state machine and shot-string statistics. Clock is injected (microseconds),
// so the engine is deterministic and host-testable.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace rb {

enum class StartMode : uint8_t { Instant = 0, Fixed = 1, Random = 2, Spy = 3 };
const char* startModeName(StartMode m);

constexpr size_t kMaxShots = 99;
constexpr size_t kMaxPars = 4;

struct TimerConfig {
    StartMode mode       = StartMode::Random;
    uint32_t fixedDelayMs = 3000;
    uint32_t randMinMs   = 2000;
    uint32_t randMaxMs   = 4000;
    uint8_t  parCount    = 0;                 // 0 = no par
    uint32_t parMs[kMaxPars] = {0, 0, 0, 0};  // cumulative from the start beep
    uint32_t instantDelayMs = 300;            // small pause so the key click isn't timed
};

class ShotString {
public:
    void clear() { count_ = 0; }
    bool add(uint32_t us);
    size_t count() const { return count_; }
    uint32_t at(size_t i) const { return i < count_ ? t_[i] : 0; }   // time from start
    uint32_t split(size_t i) const;                                  // i=0 -> first shot
    uint32_t first() const { return count_ ? t_[0] : 0; }
    uint32_t total() const { return count_ ? t_[count_ - 1] : 0; }
    uint32_t bestSplit() const;    // excludes the first shot; 0 if < 2 shots
    uint32_t avgSplit() const;     // excludes the first shot; 0 if < 2 shots
    uint32_t stddevSplit() const;  // population std-dev of splits (excl. first); 0 if < 3 shots
    // Remove shot i (false trigger / echo). Later shots keep their absolute times.
    bool remove(size_t i);
    // Insert a shot at an absolute time (keeps order). False if full.
    bool insert(uint32_t us);
private:
    uint32_t t_[kMaxShots];
    size_t count_ = 0;
};

enum class TimerState : uint8_t { Idle, Waiting, Listening, Done };
enum class TimerAction : uint8_t { None, StartBeep, ParBeep };

class TimerEngine {
public:
    void configure(const TimerConfig& c) { cfg_ = c; }
    const TimerConfig& config() const { return cfg_; }

    // Start a string. `rnd` is any random 32-bit value (for the random delay).
    void arm(int64_t nowUs, uint32_t rnd);
    // Advance time. Returns an action the audio layer must perform.
    TimerAction tick(int64_t nowUs);
    // The audio layer reports the exact moment the start beep began.
    void beepStarted(int64_t us);
    // A shot was detected at absolute time `us`.
    void onShot(int64_t us);
    void stop();
    void reset();

    TimerState state() const { return state_; }
    const ShotString& shots() const { return shots_; }
    ShotString& editableShots() { return shots_; }   // review edits after the string
    int64_t startUs() const { return t0_; }
    int64_t beepDueUs() const { return beepDue_; }
    uint8_t nextPar() const { return nextPar_; }
    // Elapsed since start beep (0 if not started).
    uint32_t elapsedUs(int64_t nowUs) const;

private:
    TimerConfig cfg_;
    TimerState state_ = TimerState::Idle;
    ShotString shots_;
    int64_t beepDue_ = 0;
    int64_t t0_ = 0;
    bool beepRequested_ = false;
    bool spyStarted_ = false;
    uint8_t nextPar_ = 0;
};

}  // namespace rb
