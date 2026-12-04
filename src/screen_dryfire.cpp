// Dry-fire suite (mic off, beeps only): par loop, par shift (progressive), cadence metronome,
// and a reaction-time trainer (beep -> press SPACE).
#include <esp_random.h>
#include <esp_timer.h>
#include <math.h>

#include "audio_hal.h"
#include "screens.h"
#include "settings.h"

namespace {

enum Mode : int32_t { ParLoop = 0, ParShift = 1, Cadence = 2, Reaction = 3 };
const char* const kModeNames[] = {"Par loop", "Par shift", "Cadence", "Reaction"};

struct DryCfg {
    int32_t mode = ParLoop;
    int32_t parMs = 1500;
    int32_t restMs = 3000;      // pause between reps
    int32_t randMinMs = 1500;   // random start delay
    int32_t randMaxMs = 3000;
    int32_t stepMs = 100;       // par shift: par reduction...
    int32_t stepEvery = 5;      // ...every N reps
    int32_t minParMs = 700;
    int32_t bpm = 60;           // cadence
} s_cfg;

FormScreen s_dryForm("DRY FIRE SETUP");

class DryFireScreen : public Screen {
public:
    void onEnter() override { stop(); }
    void onExit() override { stop(); }
    bool live() const override { return st_ != Idle; }

    void onKey(const Key& k) override {
        if (st_ == WaitKey && (k.space || k.enter)) {   // reaction: measure
            const uint32_t ms = (uint32_t)((esp_timer_get_time() - beepUs_) / 1000);
            if (nReact_ < kMaxReact) react_[nReact_++] = ms;
            last_ = ms;
            scheduleStart();
            return;
        }
        if (st_ == Delay && s_cfg.mode == Reaction && (k.space || k.enter)) {   // jumped the beep
            toast("Too early!");
            scheduleStart();
            return;
        }
        if (k.enter || k.space) {
            if (st_ == Idle) start();
            else stop();
            return;
        }
        if (k.esc) {
            if (st_ != Idle) stop();
            else app::pop();
            return;
        }
        if (st_ != Idle) return;
        if (k.ch == 'm') s_cfg.mode = (s_cfg.mode + 1) % 4;
        if (k.ch == 's' || k.ch == 'p') app::push(setupForm());
        if (k.ch == 'x') nReact_ = 0;
    }

    void update() override {
        if (st_ == Idle) return;
        const int64_t now = esp_timer_get_time();
        if (now < dueUs_) return;
        const auto& t = g_settings.timer;
        switch (st_) {
            case Delay:   // start beep
                audio::beep((uint16_t)t.beepHz, (uint16_t)t.beepMs, false);
                beepUs_ = now;
                if (s_cfg.mode == Reaction) {
                    st_ = WaitKey;
                    dueUs_ = now + 5000000;   // give up after 5 s
                } else if (s_cfg.mode == Cadence) {
                    ++reps_;
                    dueUs_ = now + 60000000LL / (s_cfg.bpm > 0 ? s_cfg.bpm : 60);
                } else {
                    st_ = Par;
                    dueUs_ = now + (int64_t)curPar_ * 1000;
                }
                break;
            case Par:     // par beep, then rest
                audio::beep((uint16_t)t.parBeepHz, (uint16_t)t.beepMs, false);
                ++reps_;
                if (s_cfg.mode == ParShift && s_cfg.stepEvery > 0 && reps_ % s_cfg.stepEvery == 0) {
                    curPar_ -= s_cfg.stepMs;
                    if (curPar_ < s_cfg.minParMs) curPar_ = s_cfg.minParMs;
                }
                st_ = Rest;
                dueUs_ = now + (int64_t)s_cfg.restMs * 1000;
                break;
            case Rest:
                scheduleStart();
                break;
            case WaitKey:  // no response
                toast("Missed");
                scheduleStart();
                break;
            default:
                break;
        }
    }

    void draw(M5Canvas& c) override {
        char b[48];
        drawHeader(c, kModeNames[s_cfg.mode & 3]);
        c.setFont(&fonts::Font2);
        c.setTextDatum(top_left);
        const char* status = "ENTER = start";
        uint16_t col = theme::dim;
        if (st_ == Delay) { status = s_cfg.mode == Cadence ? "CADENCE" : "STANDBY"; col = theme::bad; }
        else if (st_ == Par || st_ == WaitKey) { status = "GO"; col = theme::good; }
        else if (st_ == Rest) { status = "REST / RESET"; col = theme::accent; }
        c.setTextColor(col);
        c.drawString(status, 4, 18);

        c.setFont(&fonts::Font7);
        c.setTextColor(theme::fg);
        if (s_cfg.mode == Reaction) snprintf(b, sizeof(b), "%.3f", last_ / 1000.0f);
        else if (s_cfg.mode == Cadence) snprintf(b, sizeof(b), "%ld", (long)s_cfg.bpm);
        else snprintf(b, sizeof(b), "%.2f", curPar_ / 1000.0f);
        c.drawString(b, 4, 38);

        c.setFont(&fonts::Font2);
        c.setTextColor(theme::dim);
        if (s_cfg.mode == Reaction) {
            uint32_t best = 0, sum = 0;
            for (int i = 0; i < nReact_; ++i) {
                sum += react_[i];
                if (!best || react_[i] < best) best = react_[i];
            }
            snprintf(b, sizeof(b), "n %d  best %.3f  avg %.3f", nReact_, best / 1000.0f,
                     nReact_ ? sum / 1000.0f / nReact_ : 0.0f);
        } else if (s_cfg.mode == Cadence) {
            snprintf(b, sizeof(b), "beats %d   %.2f s apart", reps_, 60.0f / (s_cfg.bpm > 0 ? s_cfg.bpm : 60));
        } else {
            snprintf(b, sizeof(b), "rep %d   par %.2f   rest %.1f", reps_, curPar_ / 1000.0f, s_cfg.restMs / 1000.0f);
        }
        c.drawString(b, 4, 96);
        drawFooter(c, st_ == WaitKey ? "SPACE now!" : "ENT start/stop  m:mode  s:setup  ?:help");
    }

    const char* help() const override {
        return "Dry fire: mic off, beeps only.\n"
               "Par loop: start beep, par beep, rest, repeat\n"
               "Par shift: par drops by step every N reps\n"
               "Cadence: steady beeps at the set BPM\n"
               "Reaction: random delay, beep, press SPACE\n"
               "  x clears reaction stats\n"
               "m mode  s setup  ENT start/stop";
    }

    static Screen* setupForm() {
        auto& f = s_dryForm.form.fields;
        if (f.empty()) {
            f.push_back(Field::choice("Mode", &s_cfg.mode, kModeNames, 4));
            f.push_back(Field::integer("Par", &s_cfg.parMs, 0, 60, FK::MsAsSec, 2));
            f.push_back(Field::integer("Rest", &s_cfg.restMs, 0, 60, FK::MsAsSec));
            f.push_back(Field::integer("Random min", &s_cfg.randMinMs, 0, 30, FK::MsAsSec));
            f.push_back(Field::integer("Random max", &s_cfg.randMaxMs, 0, 30, FK::MsAsSec));
            f.push_back(Field::integer("Shift step", &s_cfg.stepMs, 0, 5, FK::MsAsSec, 2));
            f.push_back(Field::integer("Shift every N", &s_cfg.stepEvery, 1, 50));
            f.push_back(Field::integer("Min par", &s_cfg.minParMs, 0, 60, FK::MsAsSec, 2));
            f.push_back(Field::integer("Cadence BPM", &s_cfg.bpm, 10, 400));
        }
        return &s_dryForm;
    }

private:
    enum State { Idle, Delay, Par, Rest, WaitKey };

    void start() {
        reps_ = 0;
        curPar_ = s_cfg.parMs;
        audio::stopListening();
        scheduleStart();
    }
    void stop() { st_ = Idle; }
    void scheduleStart() {
        st_ = Delay;
        uint32_t lo = (uint32_t)s_cfg.randMinMs, hi = (uint32_t)s_cfg.randMaxMs;
        if (hi < lo) hi = lo;
        uint32_t d = lo + (hi > lo ? esp_random() % (hi - lo + 1) : 0);
        if (s_cfg.mode == Cadence) d = 500;
        dueUs_ = esp_timer_get_time() + (int64_t)d * 1000;
    }

    static constexpr int kMaxReact = 50;
    State st_ = Idle;
    int64_t dueUs_ = 0, beepUs_ = 0;
    int reps_ = 0;
    int32_t curPar_ = 1500;
    uint32_t react_[kMaxReact];
    int nReact_ = 0;
    uint32_t last_ = 0;
};
DryFireScreen s_dry;

}  // namespace

Screen* dryFireScreen() { return &s_dry; }
