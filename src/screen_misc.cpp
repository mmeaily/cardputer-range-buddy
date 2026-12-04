// Home menu, level/inclinometer, global settings.
#include <math.h>

#include "rb_units.h"
#include <Preferences.h>

#include "audio_hal.h"
#include "backup.h"
#include "ballistics_common.h"
#include "screens.h"
#include "settings.h"
#include "storage.h"

void imuAngles(float& pitchDeg, float& rollDeg) {
    float ax = 0, ay = 0, az = 0;
    {
        audio::I2CGuard bus;
        M5.Imu.update();
        M5.Imu.getAccel(&ax, &ay, &az);
    }
    // Pitch along the device's long (X) edge, roll about it. Verify signs on hardware;
    // offsets come from the Level screen's zero function.
    pitchDeg = rb::radToDeg(atan2f(ax, sqrtf(ay * ay + az * az))) - g_settings.imuPitchOffsetDeg;
    rollDeg = rb::radToDeg(atan2f(ay, az)) - g_settings.imuRollOffsetDeg;
}

namespace {

// ---------------------------------------------------------------- level

class LevelScreen : public Screen {
public:
    bool live() const override { return true; }
    void onKey(const Key& k) override {
        if (k.esc) { app::pop(); return; }
        if (k.ch == 'z') {
            float p, r;
            imuAngles(p, r);
            g_settings.imuPitchOffsetDeg += p;
            g_settings.imuRollOffsetDeg += r;
            settingsSave();
            toast("Zeroed");
        }
        if (k.ch == 'c') {
            g_settings.imuPitchOffsetDeg = 0;
            g_settings.imuRollOffsetDeg = 0;
            settingsSave();
            toast("Offsets cleared");
        }
    }
    void update() override {
        float p, r;
        imuAngles(p, r);
        // light smoothing
        pitch_ += (p - pitch_) * 0.2f;
        roll_ += (r - roll_) * 0.2f;
    }
    void draw(M5Canvas& c) override {
        char buf[32];
        drawHeader(c, "LEVEL / ANGLE");
        c.setFont(&fonts::Font2);
        c.setTextColor(theme::dim);
        c.drawString("SHOT ANGLE", 4, 20);
        c.drawString("CANT", 140, 20);
        c.setFont(&fonts::Font4);
        c.setTextColor(theme::accent);
        snprintf(buf, sizeof(buf), "%+.1f", pitch_);
        c.drawString(buf, 4, 38);
        const bool level = fabsf(roll_) < 0.5f;
        c.setTextColor(level ? theme::good : theme::bad);
        snprintf(buf, sizeof(buf), "%+.1f", roll_);
        c.drawString(buf, 140, 38);
        c.setFont(&fonts::Font2);
        c.setTextColor(theme::dim);
        snprintf(buf, sizeof(buf), "cos %.3f", cosf(rb::degToRad(pitch_)));
        c.drawString(buf, 4, 66);

        // bubble
        const int cx = 120, cy = 100, w = 200;
        c.drawRect(cx - w / 2, cy - 6, w, 12, theme::dim);
        c.drawFastVLine(cx - 8, cy - 6, 12, theme::dim);
        c.drawFastVLine(cx + 8, cy - 6, 12, theme::dim);
        float off = roll_ * 10.0f;
        if (off > w / 2 - 6) off = w / 2 - 6;
        if (off < -w / 2 + 6) off = -w / 2 + 6;
        c.fillCircle(cx + (int)off, cy, 5, level ? theme::good : theme::accent);
        drawFooter(c, "z: zero on flat surface  c: clear  `:back");
    }
private:
    float pitch_ = 0, roll_ = 0;
};

LevelScreen s_level;

// ---------------------------------------------------------------- settings

const char* const kUnits[] = {"Metric", "Imperial"};
const char* const kThemes[] = {"Day", "Night (red)"};
const char* const kOffOnM[] = {"Off", "On"};

void applyDisplay() {
    M5Cardputer.Display.setBrightness((uint8_t)g_settings.brightness);
    theme::apply(g_settings.theme);
}

FormScreen s_displayForm("DISPLAY", applyDisplay);
FormScreen s_unitsForm("UNITS");
FormScreen s_ballOptForm("BALLISTICS OPTIONS");

Screen* displayForm() {
    if (s_displayForm.form.fields.empty()) {
        auto& f = s_displayForm.form.fields;
        f.push_back(Field::choice("Theme", &g_settings.theme, kThemes, 2));
        f.push_back(Field::integer("Brightness", &g_settings.brightness, 10, 255));
        f.push_back(Field::integer("Auto-dim s", &g_settings.autoDimSec, 0, 3600));
    }
    return &s_displayForm;
}

void resetUnitPrefs() {
    for (auto& u : g_settings.unitPref) u = 0;
    settingsSave();
    toast("Per-field units cleared");
}

Screen* unitsForm() {
    if (s_unitsForm.form.fields.empty()) {
        s_unitsForm.form.fields.push_back(Field::choice("Units", &g_settings.imperial, kUnits, 2));
    }
    return &s_unitsForm;
}

Screen* ballOptForm() {
    if (s_ballOptForm.form.fields.empty()) {
        auto& f = s_ballOptForm.form.fields;
        f.push_back(Field::choice("Aero jump", &g_settings.aeroJump, kOffOnM, 2));
        f.push_back(Field::choice("Cant correction", &g_settings.cantCorrection, kOffOnM, 2));
        f.push_back(Field::integer("Clicks / rev", &g_settings.clicksPerRev, 0, 400));
    }
    return &s_ballOptForm;
}

void doFactoryReset() {
    Preferences p;
    if (p.begin("rangebuddy", false)) { p.clear(); p.end(); }
    if (p.begin("rbdrills", false)) { p.clear(); p.end(); }
    if (p.begin("rbprof", false)) { p.clear(); p.end(); }
    ESP.restart();
}
void doBackup() { toast(backup::saveToSd() ? "Saved backup.json" : "No SD card"); }
void doRestore() {
    if (backup::loadFromSd()) {
        theme::apply(g_settings.theme);
        toast("Restored - restarting");
        delay(800);
        ESP.restart();
    } else {
        toast("No backup.json / bad file");
    }
}
void askRestore() { confirm("Replace everything with backup.json?", doRestore); }
void askFactoryReset() { confirm("Erase all settings, profiles, drills?", doFactoryReset); }

Screen* infoScreen();
const MenuItem kSettingsItems[] = {
    {"Display", displayForm},
    {"Units", unitsForm},
    {"Reset per-field units", nullptr, resetUnitPrefs},
    {"Timer & audio", timerSettingsScreen},
    {"Ballistics options", ballOptForm},
    {"IMU level / zero", levelScreen},
    {"Wi-Fi companion", companionScreen},
    {"Backup to SD", nullptr, doBackup},
    {"Restore from SD", nullptr, askRestore},
    {"Factory reset", nullptr, askFactoryReset},
    {"About", infoScreen},
};
MenuScreen s_settings("SETTINGS", kSettingsItems, sizeof(kSettingsItems) / sizeof(kSettingsItems[0]));

// ---------------------------------------------------------------- info

class InfoScreen : public Screen {
public:
    bool live() const override { return true; }
    void onKey(const Key& k) override {
        if (k.esc || k.enter) app::pop();
    }
    void draw(M5Canvas& c) override {
        char buf[48];
        drawHeader(c, "INFO");
        c.setFont(&fonts::Font2);
        int y = 22;
        auto line = [&](const char* label, const char* value, uint16_t col) {
            c.setTextColor(theme::dim);
            c.drawString(label, 6, y);
            c.setTextColor(col);
            c.drawString(value, 110, y);
            y += 18;
        };
        line("Firmware", "Range Buddy " RB_VERSION, theme::fg);
        line("Audio", audio::engine() == audio::Engine::Duplex ? "full duplex"
                      : (audio::fellBack() ? "compat (fallback)" : "compat"), theme::fg);
        snprintf(buf, sizeof(buf), "%d%%  %.2f V", (int)M5.Power.getBatteryLevel(),
                 M5.Power.getBatteryVoltage() / 1000.0f);
        line("Battery", buf, theme::fg);
        line("SD card", storage::available() ? "ready" : "not found",
             storage::available() ? theme::good : theme::bad);
        snprintf(buf, sizeof(buf), "%u KB free", (unsigned)(ESP.getFreeHeap() / 1024));
        line("Memory", buf, theme::fg);
        line("Units", g_settings.imperial ? "Imperial" : "Metric", theme::fg);
        drawFooter(c, "`: back");
    }
};

InfoScreen s_info;
Screen* infoScreen() { return &s_info; }

// ---------------------------------------------------------------- icons

enum class Icon : uint8_t { Timer, Reticle, Level, Sliders, Gear, Info, Target };

// Vector icons drawn with primitives, centred on (cx, cy), about 32 px across.
void drawIcon(M5Canvas& c, Icon icon, int cx, int cy, uint16_t col, uint16_t bg) {
    switch (icon) {
        case Icon::Timer: {   // stopwatch
            c.fillCircle(cx, cy + 2, 14, col);
            c.fillCircle(cx, cy + 2, 11, bg);
            c.fillRect(cx - 3, cy - 17, 7, 4, col);           // crown
            c.fillRect(cx - 1, cy - 14, 3, 3, col);
            c.drawWideLine(cx + 10, cy - 10, cx + 13, cy - 13, 2.5f, col);  // side button
            c.drawWideLine(cx, cy + 2, cx, cy - 6, 2.0f, col);   // hands
            c.drawWideLine(cx, cy + 2, cx + 6, cy + 5, 2.0f, col);
            c.fillCircle(cx, cy + 2, 2, col);
            break;
        }
        case Icon::Reticle: {  // scope crosshair with mil dots
            c.drawCircle(cx, cy, 15, col);
            c.drawCircle(cx, cy, 14, col);
            c.drawFastHLine(cx - 15, cy, 11, col);
            c.drawFastHLine(cx + 5, cy, 11, col);
            c.drawFastVLine(cx, cy - 15, 11, col);
            c.drawFastVLine(cx, cy + 5, 11, col);
            c.fillRect(cx - 15, cy - 1, 7, 3, col);   // thick posts
            c.fillRect(cx + 9, cy - 1, 7, 3, col);
            c.fillRect(cx - 1, cy + 9, 3, 7, col);
            c.fillCircle(cx, cy, 1, col);
            for (int i = 1; i <= 2; ++i) {             // hash marks below centre
                c.drawFastHLine(cx - 2, cy + i * 3 + 1, 5, col);
            }
            break;
        }
        case Icon::Level: {    // bubble level
            c.drawRoundRect(cx - 16, cy - 7, 33, 14, 7, col);
            c.drawRoundRect(cx - 15, cy - 6, 31, 12, 6, col);
            c.drawFastVLine(cx - 6, cy - 6, 12, col);
            c.drawFastVLine(cx + 6, cy - 6, 12, col);
            c.fillCircle(cx, cy, 4, col);
            c.drawWideLine(cx - 14, cy + 13, cx + 14, cy + 10, 2.0f, col);  // angle hint
            break;
        }
        case Icon::Sliders: {  // three mixer sliders
            for (int i = 0; i < 3; ++i) {
                const int y = cy - 10 + i * 10;
                c.drawWideLine(cx - 15, y, cx + 15, y, 2.0f, col);
                const int kx = cx + (i == 0 ? -7 : (i == 1 ? 8 : -1));
                c.fillCircle(kx, y, 4, col);
                c.fillCircle(kx, y, 2, bg);
            }
            break;
        }
        case Icon::Gear: {
            for (int i = 0; i < 8; ++i) {
                const float a = i * 3.14159265f / 4.0f;
                const float ca = cosf(a), sa = sinf(a);
                c.drawWideLine(cx + (int)(ca * 9), cy + (int)(sa * 9), cx + (int)(ca * 15), cy + (int)(sa * 15),
                               5.0f, col);
            }
            c.fillCircle(cx, cy, 11, col);
            c.fillCircle(cx, cy, 5, bg);
            break;
        }
        case Icon::Target: {   // steel plate on a stand + hit marks
            c.drawCircle(cx, cy - 2, 13, col);
            c.drawCircle(cx, cy - 2, 12, col);
            c.drawCircle(cx, cy - 2, 7, col);
            c.fillCircle(cx, cy - 2, 3, col);
            c.drawWideLine(cx, cy + 11, cx, cy + 16, 2.0f, col);
            c.drawWideLine(cx - 8, cy + 16, cx + 8, cy + 16, 2.0f, col);
            break;
        }
        case Icon::Info: {
            c.fillCircle(cx, cy, 15, col);
            c.fillCircle(cx, cy - 7, 2, bg);
            c.fillRoundRect(cx - 2, cy - 2, 5, 12, 1, bg);
            break;
        }
    }
}

// ---------------------------------------------------------------- home (tiles)

struct Tile {
    const char* label;
    Icon icon;
    Screen* (*target)();
};

const Tile kTiles[] = {
    {"Timer", Icon::Timer, timerScreen},
    {"Drills", Icon::Target, drillsScreen},
    {"Dry fire", Icon::Timer, dryFireScreen},
    {"Solver", Icon::Reticle, ballisticsScreen},
    {"Tools", Icon::Sliders, bal::toolsMenu},
    {"Level", Icon::Level, levelScreen},
    {"Settings", Icon::Gear, settingsScreen},
    {"Info", Icon::Info, infoScreen},
};
constexpr int kTileN = sizeof(kTiles) / sizeof(kTiles[0]);
constexpr int kCols = 4;
constexpr int kRows = (kTileN + kCols - 1) / kCols;

class HomeScreen : public Screen {
public:
    void onKey(const Key& k) override {
        // No text entry here, so bare ; . , / work as arrows too.
        const bool up = k.up || k.ch == ';', down = k.down || k.ch == '.';
        const bool left = k.left || k.ch == ',', right = k.right || k.ch == '/' || k.tab;
        int col = sel_ % kCols, row = sel_ / kCols;
        if (left) col = (col + kCols - 1) % kCols;
        if (right) col = (col + 1) % kCols;
        if (up) row = (row + kRows - 1) % kRows;
        if (down) row = (row + 1) % kRows;
        int n = row * kCols + col;
        if (n >= kTileN) n = kTileN - 1;
        sel_ = n;
        if (k.ch >= '1' && k.ch < '1' + kTileN) {
            sel_ = k.ch - '1';
            app::push(kTiles[sel_].target());
            return;
        }
        if (k.enter || k.space) app::push(kTiles[sel_].target());
    }

    const char* help() const override {
        return "Arrows or 1-8 pick a tile, ENTER opens.\n"
               "` (top-left key) goes back everywhere.\n"
               "? or fn+h shows help on any screen.\n"
               "Arrows: ; up . down , left / right\n"
               "(fn + key also works)\n"
               "Timer/Drills/Dry fire: shot timer modes\n"
               "Solver/Tools: ballistic calculator";
    }
    void draw(M5Canvas& c) override {
        drawHeader(c, "RANGE BUDDY", storage::available() ? "SD" : nullptr);
        constexpr int gap = 4, top = 19, bottom = 125;
        constexpr int tw = (240 - gap * (kCols + 1)) / kCols;            // 55
        constexpr int th = (bottom - top - gap * (kRows - 1)) / kRows;   // 51
        c.setFont(&fonts::Font0);
        c.setTextDatum(bottom_center);
        for (int i = 0; i < kTileN; ++i) {
            const int x = gap + (i % kCols) * (tw + gap);
            const int y = top + (i / kCols) * (th + gap);
            const bool s = i == sel_;
            const uint16_t tileBg = s ? theme::accent : theme::sel;
            const uint16_t fgc = s ? TFT_BLACK : theme::fg;
            c.fillRoundRect(x, y, tw, th, 6, tileBg);
            drawIcon(c, kTiles[i].icon, x + tw / 2, y + 20, fgc, tileBg);
            c.setTextColor(fgc);
            c.drawString(kTiles[i].label, x + tw / 2, y + th - 3);
            // shortcut number
            char num[2] = {(char)('1' + i), 0};
            c.setTextDatum(top_left);
            c.setTextColor(s ? TFT_BLACK : theme::dim);
            c.drawString(num, x + 4, y + 3);
            c.setTextDatum(bottom_center);
        }
        c.setTextDatum(top_left);
        drawFooter(c, "arrows/1-8 select  ENTER open  ? help");
    }

private:
    int sel_ = 0;
};

HomeScreen s_home;

}  // namespace

Screen* homeScreen() { return &s_home; }
Screen* levelScreen() { return &s_level; }

Screen* settingsScreen() { return &s_settings; }
