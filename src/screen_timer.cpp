// Shot timer screen + string review.
#include <esp_random.h>
#include <esp_timer.h>
#include <math.h>

#include "audio_hal.h"
#include "rb_timer.h"
#include "screens.h"
#include "settings.h"
#include "storage.h"

namespace {

uint32_t s_session = 0;
uint32_t s_stringNo = 0;

class ReviewScreen : public Screen {
public:
    const rb::ShotString* str = nullptr;
    int scroll = 0;
    void onEnter() override { scroll = 0; }
    void onKey(const Key& k) override {
        const int n = str ? (int)str->count() : 0;
        if (k.esc || k.enter || k.ch == 'r') { app::pop(); return; }
        if ((k.down || k.ch == '.') && scroll < n - 1) ++scroll;
        if ((k.up || k.ch == ';') && scroll > 0) --scroll;
    }
    void draw(M5Canvas& c) override {
        char buf[48];
        snprintf(buf, sizeof(buf), "REVIEW  %u shots", str ? (unsigned)str->count() : 0u);
        int y = drawHeader(c, buf);
        if (!str || str->count() == 0) {
            c.setFont(&fonts::Font2);
            c.setTextColor(theme::dim);
            c.drawString("No shots recorded.", 8, 50);
            return;
        }
        c.setFont(&fonts::Font2);
        c.setTextColor(theme::dim);
        c.drawString("#", 6, y);
        c.drawString("TIME", 50, y);
        c.drawString("SPLIT", 140, y);
        y += 16;
        const int rows = 5;
        for (int r = 0; r < rows && scroll + r < (int)str->count(); ++r) {
            const int i = scroll + r;
            const bool best = i > 0 && str->split(i) == str->bestSplit();
            c.setTextColor(theme::fg);
            snprintf(buf, sizeof(buf), "%d", i + 1);
            c.drawString(buf, 6, y);
            snprintf(buf, sizeof(buf), "%.2f", str->at(i) / 1e6f);
            c.drawString(buf, 50, y);
            c.setTextColor(best ? theme::good : theme::fg);
            snprintf(buf, sizeof(buf), "%.2f", str->split(i) / 1e6f);
            c.drawString(buf, 140, y);
            y += 16;
        }
        snprintf(buf, sizeof(buf), "1st %.2f  best %.2f  avg %.2f", str->first() / 1e6f, str->bestSplit() / 1e6f,
                 str->avgSplit() / 1e6f);
        drawFooter(c, buf);
    }
};

ReviewScreen s_review;

class TimerScreen : public Screen {
public:
    void onEnter() override {
        if (s_session == 0) s_session = nextSessionNumber();
        applySettings();
    }

    void onExit() override {
        if (eng_.state() == rb::TimerState::Waiting || eng_.state() == rb::TimerState::Listening) finish();
        audio::stopListening();
    }

    bool live() const override {
        return eng_.state() == rb::TimerState::Waiting || eng_.state() == rb::TimerState::Listening;
    }

    void onKey(const Key& k) override {
        const rb::TimerState st = eng_.state();
        const bool running = st == rb::TimerState::Waiting || st == rb::TimerState::Listening;
        if (k.enter || k.space) {
            if (running) finish();
            else start();
            return;
        }
        if (k.esc) {
            if (running) finish();
            else app::pop();
            return;
        }
        if (running) return;
        switch (k.ch) {
            case 'm':
                g_settings.timer.mode = (g_settings.timer.mode + 1) % 4;
                settingsSave();
                applySettings();
                break;
            case 'r':
                s_review.str = &eng_.shots();
                app::push(&s_review);
                break;
            case 'p':
            case 's':
                app::push(timerSettingsScreen());
                break;
            case '=':
            case '+':
            case '-': {
                int s = g_settings.timer.sensitivity + (k.ch == '-' ? -1 : 1);
                g_settings.timer.sensitivity = s < 1 ? 1 : (s > 10 ? 10 : s);
                settingsSave();
                applySettings();
                char b[24];
                snprintf(b, sizeof(b), "Sensitivity %ld", (long)g_settings.timer.sensitivity);
                toast(b);
                break;
            }
            case 'l':
                // Listen-only: watch the level meter without running a string.
                if (audio::listening()) audio::stopListening();
                else audio::startListening();
                break;
        }
    }

    void update() override {
        audio::Event e;
        while (audio::popEvent(e)) {
            if (e.type == audio::EventType::BeepStarted) eng_.beepStarted(e.us);
            else if (e.type == audio::EventType::Shot) eng_.onShot(e.us);
        }
        const rb::TimerAction a = eng_.tick(esp_timer_get_time());
        const auto& t = g_settings.timer;
        if (a == rb::TimerAction::StartBeep) audio::beep((uint16_t)t.beepHz, (uint16_t)t.beepMs, true);
        else if (a == rb::TimerAction::ParBeep) audio::beep((uint16_t)t.parBeepHz, (uint16_t)t.beepMs, false, true);
    }

    void draw(M5Canvas& c) override {
        const auto& t = g_settings.timer;
        const rb::TimerState st = eng_.state();
        const rb::ShotString& s = eng_.shots();
        char buf[48];

        const char* mode = rb::startModeName((rb::StartMode)t.mode);
        if (t.mode == (int)rb::StartMode::Random)
            snprintf(buf, sizeof(buf), "%s %.1f-%.1fs", mode, t.randMinMs / 1000.0f, t.randMaxMs / 1000.0f);
        else if (t.mode == (int)rb::StartMode::Fixed)
            snprintf(buf, sizeof(buf), "%s %.1fs", mode, t.fixedDelayMs / 1000.0f);
        else
            snprintf(buf, sizeof(buf), "%s", mode);
        drawHeader(c, buf, nullptr);

        // Status line
        c.setFont(&fonts::Font2);
        c.setTextDatum(top_left);
        const char* status = "ENTER = start";
        uint16_t col = theme::dim;
        if (st == rb::TimerState::Waiting) { status = "STANDBY"; col = theme::bad; }
        else if (st == rb::TimerState::Listening) { status = "SHOOT"; col = theme::good; }
        else if (st == rb::TimerState::Done) { status = "DONE  ENT=again"; col = theme::accent; }
        c.setTextColor(col);
        c.drawString(status, 4, 18);
        if (t.parCount > 0) {
            snprintf(buf, sizeof(buf), "PAR %.2f%s", t.parMs[0] / 1000.0f, t.parCount > 1 ? "+" : "");
            c.setTextColor(theme::accent);
            c.setTextDatum(top_right);
            c.drawString(buf, 236, 18);
            c.setTextDatum(top_left);
        }

        // Big time: last shot (or running clock before the first shot)
        uint32_t shownUs = s.total();
        uint16_t bigCol = theme::fg;
        if (st == rb::TimerState::Listening && s.count() == 0) {
            shownUs = eng_.elapsedUs(esp_timer_get_time());
            bigCol = theme::dim;
        }
        c.setFont(&fonts::Font7);
        c.setTextColor(bigCol);
        snprintf(buf, sizeof(buf), "%.2f", shownUs / 1e6f);
        c.setTextDatum(top_left);
        c.drawString(buf, 4, 38);

        // Shot count
        c.setFont(&fonts::Font4);
        c.setTextColor(theme::accent);
        c.setTextDatum(top_right);
        snprintf(buf, sizeof(buf), "#%u", (unsigned)s.count());
        c.drawString(buf, 236, 40);
        c.setFont(&fonts::Font2);
        c.setTextColor(theme::dim);
        snprintf(buf, sizeof(buf), "S%ld", (long)t.sensitivity);
        c.drawString(buf, 236, 68);
        c.setTextDatum(top_left);

        // Stats line
        c.setFont(&fonts::Font2);
        c.setTextColor(theme::fg);
        const uint32_t lastSplit = s.count() ? s.split(s.count() - 1) : 0;
        snprintf(buf, sizeof(buf), "1st %.2f  spl %.2f  best %.2f", s.first() / 1e6f, lastSplit / 1e6f,
                 s.bestSplit() / 1e6f);
        c.drawString(buf, 4, 92);

        drawFooter(c, "ENT go/stop m:mode p:par r:review +/-:sens");

        // Level meter (log scale), threshold mark
        const rb::DetectorLevels lv = audio::levels();
        auto px = [](float v) {
            if (v < 1e-4f) v = 1e-4f;
            const float db = 20.0f * log10f(v);   // -80..0
            int x = (int)((db + 80.0f) / 80.0f * 236.0f);
            return x < 0 ? 0 : (x > 236 ? 236 : x);
        };
        if (audio::listening()) {
            c.fillRect(2, 112, px(lv.peak), 4, lv.peak > lv.threshold ? theme::bad : theme::good);
            c.fillRect(2 + px(lv.floor), 111, 1, 6, theme::dim);
            c.fillRect(2 + px(lv.threshold), 110, 2, 8, theme::accent);
        }
    }

private:
    void applySettings() {
        const auto& t = g_settings.timer;
        eng_.configure(buildTimerConfig(t));
        audio::configureDetector(buildDetectorConfig(t, audio::kSampleRate));
        audio::setVolume((uint8_t)t.volume);
        audio::setLatencyUs(t.latencyUs);
    }

    void start() {
        audio::Event e;
        while (audio::popEvent(e)) {}
        eng_.arm(esp_timer_get_time(), esp_random());
        audio::startListening();
    }

    void finish() {
        eng_.stop();
        audio::stopListening();
        if (eng_.shots().count() > 0) {
            ++s_stringNo;
            storage::logString(s_session, s_stringNo, rb::startModeName((rb::StartMode)g_settings.timer.mode),
                               eng_.shots());
        }
    }

    rb::TimerEngine eng_;
};

TimerScreen s_timer;

// ---------------------------------------------------------------- timer settings form

const char* const kModes[] = {"Instant", "Fixed", "Random", "Spy"};
FormScreen s_timerForm("TIMER SETTINGS");

}  // namespace

Screen* timerScreen() { return &s_timer; }

Screen* timerSettingsScreen() {
    if (s_timerForm.form.fields.empty()) {
        auto& t = g_settings.timer;
        auto& f = s_timerForm.form.fields;
        f.push_back(Field::choice("Start mode", &t.mode, kModes, 4));
        f.push_back(Field::integer("Fixed delay", &t.fixedDelayMs, 0, 60, FK::MsAsSec));
        f.push_back(Field::integer("Random min", &t.randMinMs, 0, 60, FK::MsAsSec));
        f.push_back(Field::integer("Random max", &t.randMaxMs, 0, 60, FK::MsAsSec));
        f.push_back(Field::integer("Par count", &t.parCount, 0, rb::kMaxPars));
        f.push_back(Field::integer("Par 1", &t.parMs[0], 0, 600, FK::MsAsSec));
        f.push_back(Field::integer("Par 2", &t.parMs[1], 0, 600, FK::MsAsSec));
        f.push_back(Field::integer("Par 3", &t.parMs[2], 0, 600, FK::MsAsSec));
        f.push_back(Field::integer("Par 4", &t.parMs[3], 0, 600, FK::MsAsSec));
        f.push_back(Field::integer("Sensitivity", &t.sensitivity, 1, 10));
        f.push_back(Field::integer("Echo delay ms", &t.echoMs, 20, 500));
        f.push_back(Field::integer("Beep Hz", &t.beepHz, 300, 6000));
        f.push_back(Field::integer("Par beep Hz", &t.parBeepHz, 300, 6000));
        f.push_back(Field::integer("Beep ms", &t.beepMs, 50, 1500));
        f.push_back(Field::integer("Volume", &t.volume, 0, 255));
        f.push_back(Field::integer("Latency comp us", &t.latencyUs, -100000, 100000));
    }
    return &s_timerForm;
}
