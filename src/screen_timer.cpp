// Shot timer, string review/editing, detector calibration, drills (library, builder, hit entry,
// scoring, history).
#include <esp_random.h>
#include <esp_timer.h>
#include <math.h>
#include <string.h>

#include <algorithm>

#include "audio_hal.h"
#include "drill_store.h"
#include "rb_drills.h"
#include "rb_timer.h"
#include "screens.h"
#include "settings.h"
#include "storage.h"

namespace {

uint32_t s_session = 0;
uint32_t s_stringNo = 0;

const char* const kOffOn[] = {"Off", "On"};

// ---------------------------------------------------------------- session stats

struct StringSummary {
    uint32_t total, first, best, avg;
    uint8_t shots;
};
constexpr int kMaxSummaries = 60;
StringSummary s_sum[kMaxSummaries];
int s_nSum = 0;

void addSummary(const rb::ShotString& s) {
    if (s.count() == 0) return;
    if (s_nSum == kMaxSummaries) {   // keep the most recent
        for (int i = 1; i < kMaxSummaries; ++i) s_sum[i - 1] = s_sum[i];
        --s_nSum;
    }
    s_sum[s_nSum++] = {s.total(), s.first(), s.bestSplit(), s.avgSplit(), (uint8_t)s.count()};
}

class StatsScreen : public Screen {
public:
    void onKey(const Key& k) override {
        if (k.esc || k.enter) app::pop();
        if (k.ch == 'f') { showFirst_ = !showFirst_; app::invalidate(); }
        if (k.ch == 'x') { s_nSum = 0; app::invalidate(); }
    }
    void draw(M5Canvas& c) override {
        char b[56];
        snprintf(b, sizeof(b), "SESSION  %d strings", s_nSum);
        int y = drawHeader(c, b);
        c.setFont(&fonts::Font2);
        if (s_nSum == 0) {
            c.setTextColor(theme::dim);
            c.drawString("No strings yet this session.", 4, y + 4);
            drawFooter(c, "` back");
            return;
        }
        double sf = 0, sf2 = 0, ss = 0;
        uint32_t bestFirst = s_sum[0].first, bestSplit = 0, bestTotal = s_sum[0].total;
        int nSplit = 0;
        for (int i = 0; i < s_nSum; ++i) {
            const StringSummary& s = s_sum[i];
            sf += s.first;
            sf2 += (double)s.first * s.first;
            if (s.first < bestFirst) bestFirst = s.first;
            if (s.total < bestTotal) bestTotal = s.total;
            if (s.shots > 1) {
                ss += s.avg;
                ++nSplit;
                if (!bestSplit || s.best < bestSplit) bestSplit = s.best;
            }
        }
        const double mf = sf / s_nSum;
        const double sdf = sqrt(fmax(0.0, sf2 / s_nSum - mf * mf));
        c.setTextColor(theme::fg);
        snprintf(b, sizeof(b), "1st avg %.2f sd %.2f best %.2f", mf / 1e6, sdf / 1e6, bestFirst / 1e6f);
        c.drawString(b, 4, y);
        snprintf(b, sizeof(b), "split avg %.2f best %.2f", nSplit ? ss / nSplit / 1e6 : 0.0, bestSplit / 1e6f);
        c.drawString(b, 4, y + 16);
        // trend chart of the last strings (first shot or total)
        const int x0 = 4, y0 = 122, h = 50, w = 232;
        const int n = s_nSum < 40 ? s_nSum : 40;
        const int start = s_nSum - n;
        uint32_t mx = 1;
        for (int i = start; i < s_nSum; ++i) mx = std::max(mx, showFirst_ ? s_sum[i].first : s_sum[i].total);
        const int bw = w / n;
        for (int i = 0; i < n; ++i) {
            const uint32_t v = showFirst_ ? s_sum[start + i].first : s_sum[start + i].total;
            const int bh = (int)((uint64_t)v * h / mx);
            const bool best = v == (showFirst_ ? bestFirst : bestTotal);
            c.fillRect(x0 + i * bw, y0 - bh, bw > 2 ? bw - 1 : bw, bh, best ? theme::good : theme::accent);
        }
        c.setTextColor(theme::dim);
        snprintf(b, sizeof(b), "%s (max %.2f)  f:toggle x:clear", showFirst_ ? "first shot" : "total", mx / 1e6f);
        c.drawString(b, 4, y + 34);
    }

private:
    bool showFirst_ = true;
};
StatsScreen s_stats;

void drawSplitStats(M5Canvas& c, const rb::ShotString& s) {
    char buf[64];
    snprintf(buf, sizeof(buf), "1st %.2f best %.2f avg %.2f sd %.2f", s.first() / 1e6f, s.bestSplit() / 1e6f,
             s.avgSplit() / 1e6f, s.stddevSplit() / 1e6f);
    drawFooter(c, buf);
}

// ---------------------------------------------------------------- review (with editing)

class ReviewScreen : public Screen {
public:
    rb::ShotString* str = nullptr;
    bool editable = true;
    bool edited = false;
    int sel = 0;
    void onEnter() override {
        sel = 0;
        edited = false;
    }
    void onKey(const Key& k) override {
        const int n = str ? (int)str->count() : 0;
        if (k.esc || k.enter || k.ch == 'r') { app::pop(); return; }
        if (k.down && sel < n - 1) ++sel;
        if (k.up && sel > 0) --sel;
        if (editable && str && (k.del || k.ch == 'd') && n > 0) {
            str->remove(sel);
            edited = true;
            if (sel >= (int)str->count() && sel > 0) --sel;
            toast("Shot deleted");
        }
        app::invalidate();
    }
    void draw(M5Canvas& c) override {
        char buf[48];
        snprintf(buf, sizeof(buf), "REVIEW  %u shots", str ? (unsigned)str->count() : 0u);
        int y = drawHeader(c, buf);
        if (!str || str->count() == 0) {
            c.setFont(&fonts::Font2);
            c.setTextColor(theme::dim);
            c.drawString("No shots recorded.", 8, 50);
            drawFooter(c, "` back");
            return;
        }
        c.setFont(&fonts::Font2);
        c.setTextColor(theme::dim);
        c.drawString("#", 6, y);
        c.drawString("TIME", 40, y);
        c.drawString("SPLIT", 110, y);
        c.drawString(editable ? "DEL=remove" : "", 172, y);
        y += 16;
        const int rows = 5;
        int top = sel - rows + 1;
        if (top < 0) top = 0;
        const uint32_t trUs = (uint32_t)g_settings.transitionMs * 1000u;
        const uint32_t rlUs = (uint32_t)g_settings.reloadMs * 1000u;
        for (int r = 0; r < rows && top + r < (int)str->count(); ++r) {
            const int i = top + r;
            if (i == sel) c.fillRect(0, y - 1, 240, 16, theme::sel);
            const uint32_t sp = str->split(i);
            const bool best = i > 0 && sp == str->bestSplit();
            const rb::SplitKind kind = rb::classifySplit(i, sp, trUs, rlUs);
            c.setTextColor(theme::fg);
            snprintf(buf, sizeof(buf), "%d", i + 1);
            c.drawString(buf, 6, y);
            snprintf(buf, sizeof(buf), "%.2f", str->at(i) / 1e6f);
            c.drawString(buf, 40, y);
            c.setTextColor(best ? theme::good : (kind == rb::SplitKind::Split || kind == rb::SplitKind::First ? theme::fg : theme::accent));
            snprintf(buf, sizeof(buf), "%.2f", sp / 1e6f);
            c.drawString(buf, 110, y);
            const char* tag = kind == rb::SplitKind::First ? "draw" : kind == rb::SplitKind::Reload ? "reload"
                              : kind == rb::SplitKind::Transition ? "trans" : (best ? "best" : "");
            c.setTextColor(theme::dim);
            c.drawString(tag, 172, y);
            y += 16;
        }
        drawSplitStats(c, *str);
    }
};
ReviewScreen s_review;

// ---------------------------------------------------------------- calibration

struct DetPreset {
    const char* name;   // toast text
    int sens;
    int echo;
};
const DetPreset kDetPresets[] = {
    {"Outdoor pistol", 5, 110}, {"Indoor range", 3, 200}, {"Rifle", 4, 150},
    {"Rimfire / .22", 7, 80},   {"Dry fire click", 9, 60},
};
constexpr int kDetPresetN = sizeof(kDetPresets) / sizeof(kDetPresets[0]);

class CalibrateScreen : public Screen {
public:
    void onEnter() override {
        n_ = 0;
        rb::DetectorConfig cfg = buildDetectorConfig(g_settings.timer, audio::kSampleRate);
        cfg.sensitivity = 10;   // catch everything, measure levels
        audio::configureDetector(cfg);
        audio::Event e;
        while (audio::popEvent(e)) {}
        audio::startListening();
    }
    void onExit() override { audio::stopListening(); }
    bool live() const override { return true; }
    void onKey(const Key& k) override {
        if (k.esc) {
            audio::stopListening();
            app::pop();
            return;
        }
        if (k.ch >= '1' && k.ch < '1' + kDetPresetN) {
            const DetPreset& p = kDetPresets[k.ch - '1'];
            g_settings.timer.sensitivity = p.sens;
            g_settings.timer.echoMs = p.echo;
            settingsSave();
            toast(p.name);
            return;
        }
        if (k.ch == 'x' || k.del) n_ = 0;
        if (k.enter && n_ >= 1) {
            g_settings.timer.sensitivity = recommended();
            settingsSave();
            char b[32];
            snprintf(b, sizeof(b), "Sensitivity set to %d", recommended());
            toast(b);
            audio::stopListening();
            app::pop();
        }
    }
    void update() override {
        audio::Event e;
        while (audio::popEvent(e))
            if (e.type == audio::EventType::Shot && n_ < 3) lv_[n_++] = e.level;
    }
    void draw(M5Canvas& c) override {
        int y = drawHeader(c, "CALIBRATE");
        c.setFont(&fonts::Font2);
        c.setTextColor(theme::fg);
        char b[48];
        if (n_ < 3) snprintf(b, sizeof(b), "Fire 3 shots (%d/3)...", n_);
        else snprintf(b, sizeof(b), "Done. Recommended S%d", recommended());
        c.drawString(b, 4, y);
        y += 18;
        for (int i = 0; i < n_; ++i) {
            snprintf(b, sizeof(b), "Shot %d  %.0f dBFS", i + 1, 20.0f * log10f(lv_[i] > 1e-5f ? lv_[i] : 1e-5f));
            c.setTextColor(theme::accent);
            c.drawString(b, 4, y);
            y += 16;
        }
        if (n_ > 0 && n_ < 3) {
            snprintf(b, sizeof(b), "So far: S%d", recommended());
            c.setTextColor(theme::dim);
            c.drawString(b, 140, y - 16);
        }
        c.setTextColor(theme::dim);
        c.drawString("1 Outdoor 2 Indoor 3 Rifle", 4, 92);
        c.drawString("4 Rimfire 5 Dry-fire", 4, 106);
        const rb::DetectorLevels lv = audio::levels();
        const int w = (int)((20.0f * log10f(lv.peak > 1e-4f ? lv.peak : 1e-4f) + 80.0f) / 80.0f * 236.0f);
        c.fillRect(2, 84, w < 0 ? 0 : w, 3, theme::good);
        drawFooter(c, n_ ? "ENT apply  x reset  1-5 preset" : "1-5 apply preset   ` back");
    }

private:
    int recommended() const {
        float mn = 1.0f;
        for (int i = 0; i < n_; ++i) mn = lv_[i] < mn ? lv_[i] : mn;
        const float target = mn * 0.4f;   // trigger at 40% of the quietest shot
        for (int s = 1; s <= 10; ++s)
            if (rb::ShotDetector::thresholdFor((uint8_t)s) <= target) return s;
        return 10;
    }
    float lv_[3] = {0, 0, 0};
    int n_ = 0;
};
CalibrateScreen s_calibrate;

// ---------------------------------------------------------------- timer

class TimerScreen;
void openStringDone();
void openDrillResult();

class TimerScreen : public Screen {
public:
    void setDrill(int idx) {
        flushLog();
        drill_ = idx;
        done_ = 0;
        eng_.reset();
    }
    int drill() const { return drill_; }
    const rb::DrillDef& drillDef() const { return drills::get((size_t)drill_); }
    int stringsDone() const { return done_; }
    rb::TimerEngine& engine() { return eng_; }
    const rb::StringResult* results() const { return results_; }

    void onEnter() override {
        if (s_session == 0) s_session = nextSessionNumber();
        applySettings();
    }

    void onExit() override {
        if (running()) finish(false);
        audio::stopListening();
        flushLog();
    }

    bool live() const override { return running() || millis() < flashUntil_; }

    void onKey(const Key& k) override {
        if (k.enter || k.space) {
            if (running()) finish(true);
            else start();
            return;
        }
        if (k.esc) {
            if (running()) finish(true);
            else app::pop();
            return;
        }
        if (running()) return;
        switch (k.ch) {
            case 'm':
                if (drill_ >= 0) break;
                g_settings.timer.mode = (g_settings.timer.mode + 1) % 4;
                settingsSave();
                applySettings();
                break;
            case 'r':
                s_review.str = &eng_.editableShots();
                s_review.editable = true;
                app::push(&s_review);
                break;
            case 'p':
            case 's':
                app::push(timerSettingsScreen());
                break;
            case 'c':
                app::push(&s_calibrate);
                break;
            case 'd':
                if (drill_ < 0) app::push(drillsScreen());
                break;
            case 'h':
                flushLog();
                app::push(&s_stats);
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
                if (audio::listening()) audio::stopListening();
                else audio::startListening();
                break;
        }
    }

    void update() override {
        audio::Event e;
        while (audio::popEvent(e)) {
            if (e.type == audio::EventType::ClipDone && voicePending_ > 0) {
                if (--voicePending_ == 0) arm();
                continue;
            }
            if (e.type == audio::EventType::BeepStarted) {
                const bool wasWaiting = eng_.state() == rb::TimerState::Waiting;
                eng_.beepStarted(e.us);
                if (wasWaiting && g_settings.flashOnBeep) flashUntil_ = millis() + 150;
            } else if (e.type == audio::EventType::Shot) {
                eng_.onShot(e.us);
            }
        }
        const int64_t now = esp_timer_get_time();
        const rb::TimerAction a = eng_.tick(now);
        const auto& t = g_settings.timer;
        if (a == rb::TimerAction::StartBeep) audio::beep((uint16_t)t.beepHz, (uint16_t)t.beepMs, true);
        else if (a == rb::TimerAction::ParBeep) audio::beep((uint16_t)t.parBeepHz, (uint16_t)t.beepMs, false, true);

        if (eng_.state() != rb::TimerState::Listening) return;
        const rb::ShotString& s = eng_.shots();
        // Auto-stop: shot count, silence after the last shot, fixed-time drills at par.
        int stopShots = g_settings.autoStopShots;
        if (drill_ >= 0) {
            const rb::DrillDef& d = drillDef();
            if (d.shots && d.scoring != rb::Scoring::Virginia) stopShots = d.shots;
            if (d.scoring == rb::Scoring::FixedTime && d.parMs &&
                eng_.elapsedUs(now) > d.parMs * 1000u + (uint32_t)t.beepMs * 1000u) {
                finish(true);
                return;
            }
        }
        if (stopShots > 0 && (int)s.count() >= stopShots) {
            finish(true);
            return;
        }
        if (g_settings.autoStopSilenceMs > 0 && s.count() > 0 &&
            now - (eng_.startUs() + (int64_t)s.total()) > (int64_t)g_settings.autoStopSilenceMs * 1000) {
            finish(true);
            return;
        }
    }

    void draw(M5Canvas& c) override {
        if (millis() < flashUntil_) {
            c.fillScreen(TFT_WHITE);
            c.setFont(&fonts::Font4);
            c.setTextColor(TFT_BLACK);
            c.setTextDatum(middle_center);
            c.drawString("GO", 120, 67);
            c.setTextDatum(top_left);
            return;
        }
        const auto& t = g_settings.timer;
        const rb::TimerState st = eng_.state();
        const rb::ShotString& s = eng_.shots();
        char buf[48];
        const rb::TimerConfig& cfg = eng_.config();

        if (drill_ >= 0) {
            const rb::DrillDef& d = drillDef();
            snprintf(buf, sizeof(buf), "%s %d/%d", d.name, done_ < (int)d.strings ? done_ + 1 : (int)d.strings,
                     (int)d.strings);
        } else {
            const char* mode = rb::startModeName(cfg.mode);
            if (cfg.mode == rb::StartMode::Random)
                snprintf(buf, sizeof(buf), "%s %.1f-%.1fs", mode, t.randMinMs / 1000.0f, t.randMaxMs / 1000.0f);
            else if (cfg.mode == rb::StartMode::Fixed)
                snprintf(buf, sizeof(buf), "%s %.1fs", mode, t.fixedDelayMs / 1000.0f);
            else
                snprintf(buf, sizeof(buf), "%s", mode);
        }
        drawHeader(c, buf, nullptr);

        c.setFont(&fonts::Font2);
        c.setTextDatum(top_left);
        const char* status = "ENTER = start";
        uint16_t col = theme::dim;
        if (voicePending_ > 0) { status = "MAKE READY"; col = theme::accent; }
        else if (st == rb::TimerState::Waiting) { status = "STANDBY"; col = theme::bad; }
        else if (st == rb::TimerState::Listening) { status = "SHOOT"; col = theme::good; }
        else if (st == rb::TimerState::Done) { status = "DONE  ENT=again"; col = theme::accent; }
        c.setTextColor(col);
        c.drawString(status, 4, 18);
        if (audio::recording()) {
            c.fillCircle(100, 25, 4, theme::bad);
        }
        if (cfg.parCount > 0) {
            snprintf(buf, sizeof(buf), "PAR %.2f%s", cfg.parMs[0] / 1000.0f, cfg.parCount > 1 ? "+" : "");
            c.setTextColor(theme::accent);
            c.setTextDatum(top_right);
            c.drawString(buf, 236, 18);
            c.setTextDatum(top_left);
        }

        uint32_t shownUs = s.total();
        uint16_t bigCol = theme::fg;
        if (st == rb::TimerState::Listening && s.count() == 0) {
            shownUs = eng_.elapsedUs(esp_timer_get_time());
            bigCol = theme::dim;
        }
        // Over par: show the time in red once the string is done.
        if (st == rb::TimerState::Done && cfg.parCount > 0 && s.total() > cfg.parMs[cfg.parCount - 1] * 1000u)
            bigCol = theme::bad;
        c.setFont(&fonts::Font7);
        c.setTextColor(bigCol);
        snprintf(buf, sizeof(buf), "%.2f", shownUs / 1e6f);
        c.drawString(buf, 4, 38);

        c.setFont(&fonts::Font4);
        c.setTextColor(theme::accent);
        c.setTextDatum(top_right);
        snprintf(buf, sizeof(buf), "#%u", (unsigned)s.count());
        c.drawString(buf, 236, 40);
        c.setFont(&fonts::Font2);
        c.setTextColor(theme::dim);
        snprintf(buf, sizeof(buf), "S%ld%s", (long)t.sensitivity, audio::engine() == audio::Engine::Duplex ? "" : " C");
        c.drawString(buf, 236, 68);
        c.setTextDatum(top_left);

        c.setFont(&fonts::Font2);
        c.setTextColor(theme::fg);
        const uint32_t lastSplit = s.count() ? s.split(s.count() - 1) : 0;
        snprintf(buf, sizeof(buf), "1st %.2f  spl %.2f  best %.2f", s.first() / 1e6f, lastSplit / 1e6f,
                 s.bestSplit() / 1e6f);
        c.drawString(buf, 4, 92);

        drawFooter(c, drill_ >= 0 ? "ENT go/stop r:review c:cal p:set" : "ENT go m:mode d:drill c:cal r:rev p:set");

        const rb::DetectorLevels lv = audio::levels();
        auto px = [](float v) {
            if (v < 1e-4f) v = 1e-4f;
            const float db = 20.0f * log10f(v);
            int x = (int)((db + 80.0f) / 80.0f * 236.0f);
            return x < 0 ? 0 : (x > 236 ? 236 : x);
        };
        if (audio::listening()) {
            c.fillRect(2, 112, px(lv.peak), 4, lv.peak > lv.threshold ? theme::bad : theme::good);
            c.fillRect(2 + px(lv.floor), 111, 1, 6, theme::dim);
            c.fillRect(2 + px(lv.threshold), 110, 2, 8, theme::accent);
        }
    }

    const char* help() const override {
        return "ENTER/SPACE start, again to stop\n"
               "m start mode (instant/fixed/random/spy)\n"
               "p timer settings: pars, auto-stop, beep\n"
               "+/- sensitivity   c calibrate (3 shots)\n"
               "r review: delete false shots with DEL\n"
               "h session stats & trend   d drills\n"
               "l listen only (level meter)\n"
               "Red number = over par. S# = sensitivity";
    }

    // Called by the string-done screen.
    void commitDrillString(const rb::Hits& h) {
        if (drill_ < 0 || done_ >= (int)rb::kMaxDrillStrings) return;
        rb::StringResult& r = results_[done_++];
        r.timeUs = eng_.shots().total();
        r.shots = (uint8_t)eng_.shots().count();
        r.hits = h;
        flushLog();
        eng_.reset();
    }
    void discardDrillString() {
        pendingLog_ = false;
        eng_.reset();
    }
    void restartDrill() {
        done_ = 0;
        eng_.reset();
    }

private:
    bool running() const {
        return voicePending_ > 0 || eng_.state() == rb::TimerState::Waiting ||
               eng_.state() == rb::TimerState::Listening;
    }

    void applySettings() {
        const auto& t = g_settings.timer;
        rb::TimerConfig cfg = buildTimerConfig(t);
        if (drill_ >= 0) {
            const rb::DrillDef& d = drillDef();
            cfg.mode = (rb::StartMode)(d.startMode & 3);
            cfg.parCount = d.parMs ? 1 : 0;
            cfg.parMs[0] = d.parMs;
        }
        eng_.configure(cfg);
        audio::configureDetector(buildDetectorConfig(t, audio::kSampleRate));
        audio::setVolume((uint8_t)t.volume);
        audio::setLatencyUs(t.latencyUs);
    }

    void flushLog() {
        if (!pendingLog_) return;
        pendingLog_ = false;
        if (eng_.shots().count() == 0) return;
        ++s_stringNo;
        addSummary(eng_.shots());
        const char* mode = drill_ >= 0 ? drillDef().name : rb::startModeName(eng_.config().mode);
        storage::logString(s_session, s_stringNo, mode, eng_.shots());
    }

    void start() {
        flushLog();
        if (drill_ >= 0 && done_ >= (int)drillDef().strings) done_ = 0;
        audio::Event e;
        while (audio::popEvent(e)) {}
        if (g_settings.recordWav) {
            char path[48];
            if (storage::wavPath(path, sizeof(path), s_session, s_stringNo + 1)) audio::startRecording(path);
        }
        // Range commands ("make ready", "standby") before the random delay, if the clips exist.
        voicePending_ = 0;
        if (g_settings.voiceCmds && eng_.config().mode != rb::StartMode::Spy) {
            const char* clips[] = {"/rangebuddy/voice/ready.wav", "/rangebuddy/voice/standby.wav"};
            for (const char* p : clips) {
                uint32_t n = 0, rate = 0;
                int16_t* pcm = storage::loadWav(p, n, rate);
                if (pcm) {
                    audio::playClip(pcm, n, rate);
                    ++voicePending_;
                }
            }
        }
        if (voicePending_ == 0) arm();
    }

    void arm() {
        eng_.arm(esp_timer_get_time(), esp_random());
        audio::startListening();
    }

    void finish(bool interactive) {
        if (voicePending_ > 0) {   // cancelled during the range commands
            voicePending_ = 0;
            audio::stopRecording();
            return;
        }
        const bool cancelled = eng_.state() == rb::TimerState::Waiting;
        eng_.stop();
        audio::stopListening();
        audio::stopRecording();
        if (cancelled) return;
        pendingLog_ = true;
        if (drill_ >= 0 && interactive) openStringDone();
    }

    rb::TimerEngine eng_;
    int drill_ = -1;
    int done_ = 0;
    rb::StringResult results_[rb::kMaxDrillStrings];
    bool pendingLog_ = false;
    uint32_t flashUntil_ = 0;
    int voicePending_ = 0;   // range-command clips still playing
};

TimerScreen s_timer;

// ---------------------------------------------------------------- string done / hit entry

class StringDoneScreen : public Screen {
public:
    void onEnter() override {
        // Re-entered from review: keep the counts.
    }
    void reset() {
        hits_ = rb::Hits();
        nUndo_ = 0;
    }
    void onKey(const Key& k) override {
        const rb::DrillDef& d = s_timer.drillDef();
        if (k.esc) {
            s_timer.discardDrillString();
            app::pop();
            toast("String discarded");
            return;
        }
        if (k.enter) {
            s_timer.commitDrillString(hits_);
            app::pop();
            if (s_timer.stringsDone() >= (int)d.strings) openDrillResult();
            return;
        }
        if (k.ch == 'r') {
            s_review.str = &s_timer.engine().editableShots();
            s_review.editable = true;
            app::push(&s_review);
            return;
        }
        if (k.del) {
            if (nUndo_) bump(undo_[--nUndo_], -1);
            app::invalidate();
            return;
        }
        if (k.ch == 'f' && isUspsa(d.scoring)) {   // fill: every shot an A
            hits_ = rb::Hits();
            hits_.a = (uint8_t)s_timer.engine().shots().count();
            nUndo_ = 0;
            app::invalidate();
            return;
        }
        if (k.ch && allowed(d.scoring, k.ch)) {
            bump(k.ch, +1);
            if (nUndo_ < sizeof(undo_)) undo_[nUndo_++] = k.ch;
            app::invalidate();
        }
    }
    const char* help() const override {
        return "Enter the hits for this string.\n"
               "USPSA: a c d  s=steel  m=miss\n"
               "  n=no-shoot  p=procedural  f=all A\n"
               "IDPA: 0 1 3 (points-down zone)\n"
               "  m=miss  p=PE  n=hit non-threat\n"
               "DEL undo last   r edit shots\n"
               "ENTER accept   ` discard and redo";
    }
    void draw(M5Canvas& c) override {
        const rb::DrillDef& d = s_timer.drillDef();
        const rb::ShotString& s = s_timer.engine().shots();
        char b[56];
        snprintf(b, sizeof(b), "%s  STR %d/%d", d.name, s_timer.stringsDone() + 1, (int)d.strings);
        int y = drawHeader(c, b);
        c.setFont(&fonts::Font4);
        c.setTextColor(theme::fg);
        snprintf(b, sizeof(b), "%.2f s", s.total() / 1e6f);
        c.drawString(b, 4, y);
        c.setFont(&fonts::Font2);
        c.setTextColor(theme::dim);
        snprintf(b, sizeof(b), "%u shots  %s", (unsigned)s.count(), rb::scoringName(d.scoring));
        c.drawString(b, 120, y + 6);
        y += 30;
        c.setTextColor(theme::accent);
        switch (d.scoring) {
            case rb::Scoring::TimeOnly:
                c.setTextColor(theme::dim);
                c.drawString("No hits to enter.", 4, y);
                break;
            case rb::Scoring::Comstock:
            case rb::Scoring::Virginia:
            case rb::Scoring::FixedTime:
                snprintf(b, sizeof(b), "A %u  C %u  D %u  Steel %u", hits_.a, hits_.c, hits_.d, hits_.steel);
                c.drawString(b, 4, y);
                snprintf(b, sizeof(b), "Miss %u  NoShoot %u  Proc %u", hits_.miss, hits_.noShoot, hits_.proc);
                c.drawString(b, 4, y + 18);
                c.setTextColor(theme::dim);
                c.drawString("a c d s m n p   f=all A", 4, y + 38);
                break;
            case rb::Scoring::TimePlus:
                snprintf(b, sizeof(b), "Miss %u  NoShoot %u  Proc %u", hits_.miss, hits_.noShoot, hits_.proc);
                c.drawString(b, 4, y);
                snprintf(b, sizeof(b), "+%.1f s each", d.penaltySec);
                c.setTextColor(theme::dim);
                c.drawString(b, 4, y + 18);
                c.drawString("m n p", 4, y + 38);
                break;
            case rb::Scoring::Idpa:
                snprintf(b, sizeof(b), "-0 %u  -1 %u  -3 %u  Miss %u", hits_.pd0, hits_.pd1, hits_.pd3, hits_.miss);
                c.drawString(b, 4, y);
                snprintf(b, sizeof(b), "PE %u  HNT %u", hits_.proc, hits_.noShoot);
                c.drawString(b, 4, y + 18);
                c.setTextColor(theme::dim);
                c.drawString("0 1 3 m  p=PE n=HNT", 4, y + 38);
                break;
            case rb::Scoring::SteelChallenge:
                snprintf(b, sizeof(b), "Misses %u  (+%.0f s each)", hits_.miss, d.penaltySec);
                c.drawString(b, 4, y);
                c.setTextColor(theme::dim);
                c.drawString("m = miss", 4, y + 38);
                break;
        }
        drawFooter(c, "ENT accept DEL undo r:edit ` redo");
    }

private:
    static bool isUspsa(rb::Scoring s) {
        return s == rb::Scoring::Comstock || s == rb::Scoring::Virginia || s == rb::Scoring::FixedTime;
    }
    static bool allowed(rb::Scoring s, char ch) {
        switch (s) {
            case rb::Scoring::TimeOnly: return false;
            case rb::Scoring::TimePlus: return ch == 'm' || ch == 'n' || ch == 'p';
            case rb::Scoring::Idpa: return strchr("013mnp", ch) != nullptr;
            case rb::Scoring::SteelChallenge: return ch == 'm';
            default: return strchr("acdsmnp", ch) != nullptr;
        }
    }
    void bump(char ch, int dlt) {
        auto inc = [&](uint8_t& v) {
            if (dlt > 0 && v < 255) ++v;
            else if (dlt < 0 && v > 0) --v;
        };
        switch (ch) {
            case 'a': inc(hits_.a); break;
            case 'c': inc(hits_.c); break;
            case 'd': inc(hits_.d); break;
            case 's': inc(hits_.steel); break;
            case 'm': inc(hits_.miss); break;
            case 'n': inc(hits_.noShoot); break;
            case 'p': inc(hits_.proc); break;
            case '0': inc(hits_.pd0); break;
            case '1': inc(hits_.pd1); break;
            case '3': inc(hits_.pd3); break;
        }
    }
    rb::Hits hits_;
    char undo_[64];
    size_t nUndo_ = 0;
};
StringDoneScreen s_stringDone;

void openStringDone() {
    s_stringDone.reset();
    app::push(&s_stringDone);
}

// ---------------------------------------------------------------- drill result

class DrillResultScreen : public Screen {
public:
    void compute() {
        const rb::DrillDef& d = s_timer.drillDef();
        rb::DrillDef dd = d;
        dd.major = (uint8_t)g_settings.powerFactor;
        n_ = s_timer.stringsDone();
        score_ = rb::scoreDrill(dd, s_timer.results(), (size_t)n_);
        nh_ = drills::historyFor(d.name, hist_, kH);   // before adding this one
        drills::addHistory(d.name, score_, d.scoring);
        storage::logDrill(d.name, rb::scoringName(d.scoring), score_.rawTimeS, score_.finalTimeS, score_.points,
                          score_.hitFactor);
    }
    void onKey(const Key& k) override {
        if (k.enter || k.space) {   // run again
            s_timer.restartDrill();
            app::pop();
            return;
        }
        if (k.esc) {
            s_timer.restartDrill();
            app::pop();   // to timer
            app::pop();   // to drill list
        }
    }
    void draw(M5Canvas& c) override {
        const rb::DrillDef& d = s_timer.drillDef();
        char b[56];
        int y = drawHeader(c, d.name);
        c.setFont(&fonts::Font4);
        c.setTextColor(theme::good);
        if (d.scoring == rb::Scoring::Comstock || d.scoring == rb::Scoring::Virginia)
            snprintf(b, sizeof(b), "HF %.4f", score_.hitFactor);
        else if (d.scoring == rb::Scoring::FixedTime)
            snprintf(b, sizeof(b), "%.0f pts", score_.points);
        else
            snprintf(b, sizeof(b), "%.2f s", score_.finalTimeS);
        c.drawString(b, 4, y);
        // pass / fail vs par (time-based)
        if (d.parMs && !score_.higherIsBetter) {
            const bool pass = score_.finalTimeS <= d.parMs / 1000.0f * n_;
            c.setTextColor(pass ? theme::good : theme::bad);
            c.setTextDatum(top_right);
            c.drawString(pass ? "PASS" : "FAIL", 236, y);
            c.setTextDatum(top_left);
        }
        y += 28;
        c.setFont(&fonts::Font2);
        c.setTextColor(theme::fg);
        if (score_.higherIsBetter && d.scoring != rb::Scoring::FixedTime)
            snprintf(b, sizeof(b), "%.0f pts in %.2f s (%s)", score_.points, score_.rawTimeS,
                     g_settings.powerFactor ? "major" : "minor");
        else if (score_.finalTimeS != score_.rawTimeS)
            snprintf(b, sizeof(b), "raw %.2f + pen %.2f", score_.rawTimeS, score_.finalTimeS - score_.rawTimeS);
        else
            snprintf(b, sizeof(b), "%d string%s", n_, n_ == 1 ? "" : "s");
        c.drawString(b, 4, y);
        y += 16;
        if (n_ > 1) {
            char line[64] = "";
            for (int i = 0; i < n_ && i < 5; ++i) {
                char t[12];
                snprintf(t, sizeof(t), i == score_.droppedString ? "(%.2f) " : "%.2f ",
                         s_timer.results()[i].timeUs / 1e6f);
                strncat(line, t, sizeof(line) - strlen(line) - 1);
            }
            c.setTextColor(theme::dim);
            c.drawString(line, 4, y);
            y += 16;
        }
        // history: best and recent trend
        if (nh_ > 0) {
            float best = hist_[0].primary;
            for (size_t i = 1; i < nh_; ++i)
                if (score_.higherIsBetter ? hist_[i].primary > best : hist_[i].primary < best) best = hist_[i].primary;
            const bool pb = score_.higherIsBetter ? score_.primary > best : score_.primary < best;
            float avg = 0;
            const size_t m = nh_ < 5 ? nh_ : 5;
            for (size_t i = 0; i < m; ++i) avg += hist_[i].primary;
            avg /= m;
            snprintf(b, sizeof(b), "%sbest %.2f  last%u avg %.2f", pb ? "NEW PB!  prev " : "", best, (unsigned)m, avg);
            c.setTextColor(pb ? theme::good : theme::dim);
            c.drawString(b, 4, y);
        } else {
            c.setTextColor(theme::dim);
            c.drawString("First attempt recorded.", 4, y);
        }
        drawFooter(c, "ENT again   ` drill list");
    }

private:
    static constexpr size_t kH = 20;
    rb::DrillScore score_;
    int n_ = 0;
    drills::HistoryEntry hist_[kH];
    size_t nh_ = 0;
};
DrillResultScreen s_drillResult;

void openDrillResult() {
    s_drillResult.compute();
    app::push(&s_drillResult);
}

// ---------------------------------------------------------------- drill builder

const char* const kStartModes[] = {"Instant", "Fixed", "Random", "Spy"};
const char* const kScorings[] = {"Time", "Time+Pen", "Comstock", "Virginia", "Fixed Time", "IDPA", "Steel Chal"};

struct DrillEdit {
    int ci = -1;   // custom index being edited
    int32_t strings, shots, parMs, start, scoring, required;
    float penalty;
} s_de;

void drillFormChanged();
FormScreen s_drillForm("EDIT DRILL", drillFormChanged);

void drillFormChanged() {
    if (s_de.ci < 0) return;
    rb::DrillDef& d = drills::custom((size_t)s_de.ci);
    auto clampi = [](int32_t v, int32_t lo, int32_t hi) { return v < lo ? lo : (v > hi ? hi : v); };
    d.strings = (uint8_t)clampi(s_de.strings, 1, rb::kMaxDrillStrings);
    d.shots = (uint8_t)clampi(s_de.shots, 0, 99);
    d.parMs = (uint32_t)clampi(s_de.parMs, 0, 600000);
    d.startMode = (uint8_t)clampi(s_de.start, 0, 3);
    d.scoring = (rb::Scoring)clampi(s_de.scoring, 0, rb::kScoringCount - 1);
    d.requiredHits = (uint8_t)clampi(s_de.required, 0, 99);
    d.penaltySec = s_de.penalty < 0 ? 0 : s_de.penalty;
    drills::saveCustom();
}

void openDrillEditor(int ci) {
    const rb::DrillDef& d = drills::custom((size_t)ci);
    s_de.ci = ci;
    s_de.strings = d.strings;
    s_de.shots = d.shots;
    s_de.parMs = (int32_t)d.parMs;
    s_de.start = d.startMode;
    s_de.scoring = (int32_t)d.scoring;
    s_de.required = d.requiredHits;
    s_de.penalty = d.penaltySec;
    auto& f = s_drillForm.form.fields;
    if (f.empty()) {
        f.push_back(Field::integer("Strings", &s_de.strings, 1, rb::kMaxDrillStrings));
        f.push_back(Field::integer("Shots/string", &s_de.shots, 0, 99));
        f.push_back(Field::integer("Par", &s_de.parMs, 0, 600, FK::MsAsSec));
        f.push_back(Field::choice("Start", &s_de.start, kStartModes, 4));
        f.push_back(Field::choice("Scoring", &s_de.scoring, kScorings, rb::kScoringCount));
        f.push_back(Field::num("Penalty s", FK::Plain, &s_de.penalty, 1, 0, 60));
        f.push_back(Field::integer("Req. hits (VC)", &s_de.required, 0, 99));
    }
    s_drillForm.form.selected = 0;
    s_drillForm.form.scroll = 0;
    app::push(&s_drillForm);
}

// ---------------------------------------------------------------- drill list

int s_renameCi = -1;
void onDrillNamed(const char* name) {
    if (s_renameCi < 0 || !name[0]) return;
    rb::DrillDef& d = drills::custom((size_t)s_renameCi);
    strncpy(d.name, name, sizeof(d.name) - 1);
    d.name[sizeof(d.name) - 1] = 0;
    drills::saveCustom();
}

class DrillsScreen : public Screen {
public:
    void onEnter() override {
        drills::load();
        const int n = (int)drills::count();
        if (sel_ >= n) sel_ = n - 1;
        if (sel_ < 0) sel_ = 0;
    }
    void onKey(const Key& k) override {
        const int n = (int)drills::count();
        if (k.esc) { app::pop(); return; }
        if (k.down) sel_ = (sel_ + 1) % n;
        if (k.up) sel_ = (sel_ + n - 1) % n;
        if (k.left) sel_ = sel_ >= 5 ? sel_ - 5 : 0;
        if (k.right) sel_ = sel_ + 5 < n ? sel_ + 5 : n - 1;
        if (k.enter || k.space) {
            g_settings.lastDrill = sel_;
            app::push(drillTimerScreen(sel_));
            return;
        }
        if (k.ch == 'n' || k.ch == 'c') {   // new (copy of the selected drill)
            rb::DrillDef d = drills::get((size_t)sel_);
            if (k.ch == 'n') {
                d = rb::DrillDef();
                strcpy(d.name, "My drill");
            } else {
                char nm[24];
                snprintf(nm, sizeof(nm), "%.19s copy", d.name);
                strcpy(d.name, nm);
            }
            const int idx = drills::addCustom(d);
            if (idx < 0) { toast("8 custom drills max"); return; }
            sel_ = idx;
            s_renameCi = idx - (int)rb::builtinDrillCount();
            textInput().open("DRILL NAME", d.name, 23, onDrillNamed);
            app::push(&textInput());
            return;
        }
        if (drills::isCustom((size_t)sel_)) {
            const int ci = sel_ - (int)rb::builtinDrillCount();
            if (k.ch == 'e') { openDrillEditor(ci); return; }
            if (k.ch == 't') {
                s_renameCi = ci;
                textInput().open("DRILL NAME", drills::custom((size_t)ci).name, 23, onDrillNamed);
                app::push(&textInput());
                return;
            }
            if (k.del) {
                drills::removeCustom((size_t)ci);
                if (sel_ >= (int)drills::count()) sel_ = (int)drills::count() - 1;
                toast("Drill deleted");
            }
        }
        app::invalidate();
    }
    const char* help() const override {
        return "Built-in drills are white, yours amber.\n"
               "ENTER run the drill (timer + scoring)\n"
               "n new drill   c copy selected to custom\n"
               "e edit (custom)   t rename   DEL delete\n"
               "left/right page   Power factor & beeps:\n"
               "  Timer settings (p on the timer)";
    }
    void draw(M5Canvas& c) override {
        const int n = (int)drills::count();
        char b[48];
        snprintf(b, sizeof(b), "DRILLS %d/%d", sel_ + 1, n);
        int y = drawHeader(c, b);
        const int rows = 5;
        int top = sel_ - 2;
        if (top > n - rows) top = n - rows;
        if (top < 0) top = 0;
        c.setFont(&fonts::Font2);
        for (int r = 0; r < rows && top + r < n; ++r) {
            const int i = top + r;
            const rb::DrillDef& d = drills::get((size_t)i);
            if (i == sel_) c.fillRect(0, y - 1, 240, 17, theme::sel);
            c.setTextColor(drills::isCustom((size_t)i) ? theme::accent : theme::fg);
            c.drawString(d.name, 4, y);
            c.setTextColor(theme::dim);
            c.setTextDatum(top_right);
            if (d.parMs) snprintf(b, sizeof(b), "%s %.1fs", rb::scoringName(d.scoring), d.parMs / 1000.0f);
            else snprintf(b, sizeof(b), "%s", rb::scoringName(d.scoring));
            c.drawString(b, 236, y);
            c.setTextDatum(top_left);
            y += 17;
        }
        // detail of the selected drill
        const rb::DrillDef& d = drills::get((size_t)sel_);
        drills::HistoryEntry h[1];
        const size_t nh = drills::historyFor(d.name, h, 1);
        if (d.shots) snprintf(b, sizeof(b), "%d str x %d shots", (int)d.strings, (int)d.shots);
        else snprintf(b, sizeof(b), "%d str", (int)d.strings);
        if (nh) snprintf(b + strlen(b), sizeof(b) - strlen(b), "  last %.2f", h[0].primary);
        c.setTextColor(theme::dim);
        c.drawString(b, 4, 102);
        drawFooter(c, drills::isCustom((size_t)sel_) ? "ENT run e:edit t:name DEL n:new c:copy"
                                                     : "ENT run  n:new  c:copy to custom");
    }

private:
    int sel_ = 0;
};
DrillsScreen s_drills;

// ---------------------------------------------------------------- timer settings form

const char* const kModes[] = {"Instant", "Fixed", "Random", "Spy"};
const char* const kEngines[] = {"Duplex", "Compat"};
const char* const kPF[] = {"Minor", "Major"};
FormScreen s_timerForm("TIMER SETTINGS");

}  // namespace

Screen* timerScreen() {
    s_timer.setDrill(-1);
    return &s_timer;
}

Screen* drillTimerScreen(int drillIndex) {
    s_timer.setDrill(drillIndex);
    return &s_timer;
}

Screen* drillsScreen() { return &s_drills; }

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
        f.push_back(Field::integer("Auto-stop shots", &g_settings.autoStopShots, 0, 99));
        f.push_back(Field::integer("Auto-stop quiet", &g_settings.autoStopSilenceMs, 0, 60, FK::MsAsSec));
        f.push_back(Field::choice("Flash on beep", &g_settings.flashOnBeep, kOffOn, 2));
        f.push_back(Field::choice("Voice commands", &g_settings.voiceCmds, kOffOn, 2));
        f.push_back(Field::integer("Sensitivity", &t.sensitivity, 1, 10));
        f.push_back(Field::integer("Echo delay ms", &t.echoMs, 20, 500));
        f.push_back(Field::integer("Beep Hz", &t.beepHz, 300, 6000));
        f.push_back(Field::integer("Par beep Hz", &t.parBeepHz, 300, 6000));
        f.push_back(Field::integer("Beep ms", &t.beepMs, 50, 1500));
        f.push_back(Field::integer("Volume", &t.volume, 0, 255));
        f.push_back(Field::integer("Transition ms", &g_settings.transitionMs, 100, 5000));
        f.push_back(Field::integer("Reload ms", &g_settings.reloadMs, 200, 10000));
        f.push_back(Field::choice("Power factor", &g_settings.powerFactor, kPF, 2));
        f.push_back(Field::choice("Record WAV", &g_settings.recordWav, kOffOn, 2));
        f.push_back(Field::choice("Audio engine*", &g_settings.audioEngine, kEngines, 2));
        f.push_back(Field::integer("Latency comp us", &t.latencyUs, -100000, 100000));
    }
    return &s_timerForm;
}
