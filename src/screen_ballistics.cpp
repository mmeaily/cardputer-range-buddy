// Ballistic calculator: quick solve screen, DOPE card, profile + environment forms.
#include <math.h>

#include <stdlib.h>
#include <string.h>

#include "ballistics_common.h"
#include "profile_store.h"
#include "rb_ballistics.h"
#include "rb_tools.h"
#include "rb_presets.h"
#include "rb_units.h"
#include "screens.h"
#include "settings.h"
#include "storage.h"

namespace {
bool s_dirty = true;
}  // namespace

namespace bal {
void markDirty() { s_dirty = true; }
bool useMoa() { return g_settings.profile.clickUnit == 1; }
float angleOut(float rad) { return useMoa() ? rb::radToMoa(rad) : rb::radToMil(rad); }
float angleIn(float v) { return useMoa() ? rb::moaToRad(v) : rb::milToRad(v); }
const char* angleUnit() { return useMoa() ? "MOA" : "MIL"; }
float clickRad() {
    const float c = g_settings.profile.clickValue > 0 ? g_settings.profile.clickValue : 0.1f;
    return angleIn(c);
}
void clicksText(long clicks, char* out, size_t n) {
    const long a = clicks < 0 ? -clicks : clicks;
    const long per = g_settings.clicksPerRev;
    if (per > 0 && a >= per) snprintf(out, n, "%ldr+%ld", a / per, a % per);
    else snprintf(out, n, "%ld", a);
}

rb::Solver makeSolver() {
    const Profile& p = g_settings.profile;
    // "Zero air = Current": the zero is solved in today's conditions, so the zero range always
    // needs exactly 0 adjustment. "Custom": the conditions the rifle was actually zeroed in.
    const rb::Atmosphere zeroAtmo = g_settings.zeroAtmoCurrent ? buildAtmo(g_settings.env) : buildZeroAtmo(p);
    return rb::Solver(buildRifle(p), buildLoad(p), zeroAtmo);
}
}  // namespace bal

namespace {
using bal::angleOut;
using bal::angleUnit;
using bal::makeSolver;
using bal::markDirty;
using bal::useMoa;

// ---------------------------------------------------------------- forms

const char* const kDrag[] = {"G1", "G7"};
const char* const kTwistDir[] = {"Left", "Right"};
const char* const kClick[] = {"MIL", "MOA"};
const char* const kPressType[] = {"Station", "Baro"};
const char* const kOnOff[] = {"Off", "On"};
const char* const kZeroAtmo[] = {"Custom", "Current"};

bool near(float a, float b) { return fabsf(a - b) <= 1e-3f * fabsf(b) + 1e-9f; }

// After a profile edit: if the load no longer matches its preset, call it a custom load.
void onProfileChange() {
    s_dirty = true;
    Profile& p = g_settings.profile;
    const int i = rb::findPreset(p.loadName);
    if (i < 0) return;
    const rb::Load l = rb::loadFromPreset(rb::preset((size_t)i));
    const bool same = (p.dragModel == (l.model == rb::DragModel::G1 ? 0 : 1)) && near(p.bc, l.bc) &&
                      near(p.massKg, l.massKg) && near(p.diameterM, l.diameterM) && near(p.lengthM, l.lengthM) &&
                      near(p.mvMps, l.mvMps);
    if (!same) strncpy(p.loadName, "Custom load", sizeof(p.loadName));
}

class ProfileFormScreen : public FormScreen {
public:
    using FormScreen::FormScreen;
    void onExit() override {
        FormScreen::onExit();
        profiles::syncActive();   // keep the active slot in step with edits
    }
};
ProfileFormScreen s_profileForm(g_settings.profile.loadName, onProfileChange);
FormScreen s_envForm("ENVIRONMENT", markDirty);

Screen* profileForm() {
    if (s_profileForm.form.fields.empty()) {
        Profile& p = g_settings.profile;
        auto& f = s_profileForm.form.fields;
        f.push_back(Field::num("Zero range", FK::RangeLen, &p.zeroRangeM, 0, 5, 2000));
        f.push_back(Field::choice("Zero air", &g_settings.zeroAtmoCurrent, kZeroAtmo, 2));
        f.push_back(Field::num("Sight height", FK::SmallLen, &p.sightHeightM, 2, 0, 30));
        f.push_back(Field::choice("Turret unit", &p.clickUnit, kClick, 2));
        f.push_back(Field::num("Click value", FK::Plain, &p.clickValue, 3, 0.01f, 5));
        f.push_back(Field::num("Twist", FK::Twist, &p.twistM, 1, 0, 1000));
        f.push_back(Field::choice("Twist dir", &p.twistRight, kTwistDir, 2));
        f.push_back(Field::choice("Drag model", &p.dragModel, kDrag, 2));
        f.push_back(Field::num("BC", FK::Plain, &p.bc, 3, 0.01f, 2.0f));
        f.push_back(Field::num("Muzzle vel", FK::Velocity, &p.mvMps, 0, 50, 5000));
        f.push_back(Field::num("Bullet weight", FK::Mass, &p.massKg, 1, 0.1f, 2000));
        f.push_back(Field::num("Diameter", FK::Diam, &p.diameterM, 3, 0.1f, 30));
        f.push_back(Field::num("Length", FK::Diam, &p.lengthM, 3, 0.1f, 100));
        f.push_back(Field::num("MV temp", FK::Temp, &p.mvTempK, 0, -60, 160));
        f.push_back(Field::num("MV temp sens", FK::TempSens, &p.mvTempSens, 2, -20, 20));
        // Only used when "Zero air" is Custom:
        f.push_back(Field::num("Zero temp", FK::Temp, &p.zeroTempK, 0, -60, 160));
        f.push_back(Field::num("Zero press(stn)", FK::Pressure, &p.zeroPressPa, 2, 1, 2000));
        f.push_back(Field::num("Zero humidity", FK::Percent, &p.zeroHumidity, 0, 0, 100));
    }
    return &s_profileForm;
}

Screen* envForm() {
    if (s_envForm.form.fields.empty()) {
        Environment& e = g_settings.env;
        auto& f = s_envForm.form.fields;
        f.push_back(Field::num("Temperature", FK::Temp, &e.tempK, 0, -60, 160));
        f.push_back(Field::num("Pressure", FK::Pressure, &e.pressPa, 2, 1, 2000));
        f.push_back(Field::choice("Pressure type", &e.pressIsBaro, kPressType, 2));
        f.push_back(Field::num("Altitude", FK::Altitude, &e.altitudeM, 0, -1500, 30000));
        f.push_back(Field::num("Humidity", FK::Percent, &e.humidity, 0, 0, 100));
        f.push_back(Field::choice("Spin drift", &e.spinDrift, kOnOff, 2));
        f.push_back(Field::choice("Aero jump", &g_settings.aeroJump, kOnOff, 2));
        f.push_back(Field::choice("Coriolis", &e.coriolis, kOnOff, 2));
        f.push_back(Field::num("Latitude", FK::Plain, &e.latDeg, 1, -90, 90));
        f.push_back(Field::num("Azimuth (deg)", FK::Plain, &e.azDeg, 0, 0, 360));
        f.push_back(Field::num("DOPE start", FK::RangeLen, &e.dopeStartM, 0, 0, 3000));
        f.push_back(Field::num("DOPE step", FK::RangeLen, &e.dopeStepM, 0, 5, 1000));
        f.push_back(Field::integer("DOPE rows", &e.dopeRows, 1, 40));
    }
    return &s_envForm;
}

// ---------------------------------------------------------------- bullet library

class LibraryScreen : public Screen {
public:
    void onEnter() override {
        if (stage_ == 0) {
            nSd_ = storage::loadBullets(sd_, kMaxSd);
            // Open on the caliber of the current load, if it is a preset.
            const int cur = rb::findPreset(g_settings.profile.loadName);
            if (cur >= 0) {
                for (size_t i = 0; i < rb::caliberCount(); ++i)
                    if (strcmp(rb::caliberName(i), rb::preset((size_t)cur).caliber) == 0) sel_ = (int)i;
            }
        }
    }
    void onKey(const Key& k) override {
        const int n = count();
        if (k.up) sel_ = (sel_ + n - 1) % n;
        if (k.down || k.tab) sel_ = (sel_ + 1) % n;
        if (k.esc || k.left) {
            if (stage_ == 1) {
                stage_ = 0;
                sel_ = calSel_;
            } else {
                app::pop();
            }
            return;
        }
        if (k.enter || k.space || k.right) {
            if (stage_ == 0) {
                calSel_ = sel_;
                if (isSd(sel_)) nLoads_ = nSd_ < kMaxLoads ? nSd_ : kMaxLoads;
                else nLoads_ = rb::presetsForCaliber(rb::caliberName((size_t)sel_), loads_, kMaxLoads);
                stage_ = 1;
                sel_ = 0;
            } else if (isSd(calSel_)) {
                applyPreset(sd_[sel_].view());
                stage_ = 0;
                sel_ = calSel_;
                app::pop();
            } else {
                apply(loads_[sel_]);
                stage_ = 0;
                sel_ = calSel_;
                app::pop();
            }
        }
    }
    void draw(M5Canvas& c) override {
        char buf[48];
        if (stage_ == 0) drawHeader(c, "BULLET LIBRARY");
        else drawHeader(c, isSd(calSel_) ? "SD: bullets.csv" : rb::caliberName((size_t)calSel_));
        const int n = count();
        constexpr int rows = 5, rowH = 17, top = 19;
        if (sel_ < scroll_) scroll_ = sel_;
        if (sel_ >= scroll_ + rows) scroll_ = sel_ - rows + 1;
        c.setFont(&fonts::Font2);
        for (int r = 0; r < rows && scroll_ + r < n; ++r) {
            const int i = scroll_ + r;
            const int y = top + r * rowH;
            const bool s = i == sel_;
            if (s) c.fillRoundRect(2, y, 236, rowH - 1, 3, theme::sel);
            c.setTextColor(s ? theme::accent : theme::fg);
            c.setTextDatum(top_left);
            if (stage_ == 0 && isSd(i)) {
                c.setTextColor(s ? theme::accent : theme::good);
                c.drawString("SD card: bullets.csv", 8, y);
                snprintf(buf, sizeof(buf), "%u loads", (unsigned)nSd_);
                c.setTextColor(theme::dim);
                c.setTextDatum(top_right);
                c.drawString(buf, 232, y);
            } else if (stage_ == 0) {
                c.drawString(rb::caliberName((size_t)i), 8, y);
                size_t tmp[kMaxLoads];
                snprintf(buf, sizeof(buf), "%u loads", (unsigned)rb::presetsForCaliber(rb::caliberName((size_t)i), tmp, kMaxLoads));
                c.setTextColor(theme::dim);
                c.setTextDatum(top_right);
                c.drawString(buf, 232, y);
            } else if (isSd(calSel_)) {
                snprintf(buf, sizeof(buf), "%s %s", sd_[i].caliber, sd_[i].name);
                c.drawString(buf, 8, y);
            } else {
                c.drawString(rb::preset(loads_[i]).name, 8, y);
            }
        }
        c.setTextDatum(top_left);
        if (stage_ == 1 && n > 0) {
            const rb::BulletPreset p = isSd(calSel_) ? sd_[sel_].view() : rb::preset(loads_[sel_]);
            snprintf(buf, sizeof(buf), "%s %.3f  %.0fgr  %.0f%s", p.model == rb::DragModel::G7 ? "G7" : "G1", p.bc,
                     p.grains, toDisplay(FK::Velocity, p.mvFps * rb::kMetersPerFoot), unitLabel(FK::Velocity));
            c.setFont(&fonts::Font2);
            c.setTextColor(theme::good);
            c.drawString(buf, 4, 106);
            drawFooter(c, "ENT load  `:back  factory data: verify + chrono");
        } else {
            drawFooter(c, ";/. move  ENT open  `:back");
        }
    }

private:
    static constexpr size_t kMaxLoads = 32;
    static constexpr size_t kMaxSd = 32;
    bool isSd(int i) const { return nSd_ > 0 && i == (int)rb::caliberCount(); }
    int count() const { return stage_ == 0 ? (int)rb::caliberCount() + (nSd_ ? 1 : 0) : (int)nLoads_; }
    void apply(size_t idx) { applyPreset(rb::preset(idx)); }
    void applyPreset(const rb::BulletPreset& bp) {
        const rb::Load l = rb::loadFromPreset(bp);
        Profile& p = g_settings.profile;
        strncpy(p.loadName, bp.name, sizeof(p.loadName) - 1);
        p.loadName[sizeof(p.loadName) - 1] = 0;
        p.dragModel = l.model == rb::DragModel::G1 ? 0 : 1;
        p.bc = l.bc;
        p.massKg = l.massKg;
        p.diameterM = l.diameterM;
        p.lengthM = l.lengthM;
        p.mvMps = l.mvMps;
        p.mvTempK = l.mvTempK;
        p.mvTempSens = l.mvTempSens;
        g_settings.profileExt = ProfileExt();   // advanced data belonged to the old load
        settingsSave();
        profiles::syncActive();
        s_dirty = true;
        toast("Load selected");
    }
    int stage_ = 0, sel_ = 0, calSel_ = 0, scroll_ = 0;
    size_t loads_[kMaxLoads];
    size_t nLoads_ = 0;
    rb::CustomBullet sd_[kMaxSd];
    size_t nSd_ = 0;
};

LibraryScreen s_library;

// ---------------------------------------------------------------- DOPE card

constexpr int kMaxDope = 40;

void onRangesEntered(const char* txt);

class DopeScreen : public Screen {
public:
    void onEnter() override { compute(); }
    void onKey(const Key& k) override {
        if (k.esc) { app::pop(); return; }
        if (k.down && scroll_ < n_ - 1) ++scroll_;
        if (k.up && scroll_ > 0) --scroll_;
        if (k.ch == 's') {
            toast(storage::saveDope(pts_, n_, g_settings.imperial != 0, useMoa()) ? "Saved dope.csv"
                                                                                   : "No SD card");
        }
        if (k.ch == 'w') {
            g_settings.dopeWindCols ^= 1;
            settingsSave();
            compute();
        }
        if (k.ch == 'c') {
            textInput().open("RANGES (comma list, empty=step)", g_settings.customRanges,
                             sizeof(g_settings.customRanges) - 1, onRangesEntered);
            app::push(&textInput());
        }
        app::invalidate();
    }
    void draw(M5Canvas& c) override {
        char buf[40];
        const bool windCols = g_settings.dopeWindCols != 0;
        if (windCols) snprintf(buf, sizeof(buf), "DOPE  wind holds, full value");
        else snprintf(buf, sizeof(buf), "DOPE  wind %.0f%s@%.0f", toDisplay(FK::Wind, g_settings.env.windMps),
                      unitLabel(FK::Wind), g_settings.env.windClock);
        int y = drawHeader(c, buf);
        c.setFont(&fonts::Font2);
        c.setTextColor(theme::dim);
        const int cx[] = {4, 52, 104, 160, 204};
        c.drawString(unitLabel(FK::RangeLen), cx[0], y);
        c.drawString(angleUnit(), cx[1], y);
        if (windCols) {
            for (int w = 0; w < 3; ++w) {
                snprintf(buf, sizeof(buf), "%.0f%s", windSpeedDisp(w), w == 0 ? unitLabel(FK::Wind) : "");
                c.drawString(buf, cx[2 + w] - (w == 0 ? 0 : 4), y);
            }
        } else {
            c.drawString("WIND", cx[2], y);
            c.drawString(unitLabel(FK::Velocity), cx[3], y);
            c.drawString("TOF", cx[4], y);
        }
        y += 16;
        for (int r = 0; r < 6 && scroll_ + r < n_; ++r) {
            const int i = scroll_ + r;
            const rb::TrajectoryPoint& p = pts_[i];
            const bool weak = (g_settings.minVelMps > 0 && p.velocityMps < g_settings.minVelMps) ||
                              (g_settings.minEnergyJ > 0 && p.energyJ < g_settings.minEnergyJ);
            const bool sub = p.mach < 1.2f;   // nearing transonic
            const bool overTurret = g_settings.maxElev > 0 && angleOut(p.elevRad) > g_settings.maxElev;
            c.setTextColor(weak ? theme::bad : (sub || overTurret ? theme::accent : theme::fg));
            snprintf(buf, sizeof(buf), "%.0f", toDisplay(FK::RangeLen, p.rangeM));
            c.drawString(buf, cx[0], y);
            snprintf(buf, sizeof(buf), overTurret ? "%.1f!" : "%.1f", angleOut(p.elevRad));
            c.drawString(buf, cx[1], y);
            if (windCols) {
                for (int w = 0; w < 3; ++w) {
                    snprintf(buf, sizeof(buf), "%.1f", fabsf(angleOut(windPts_[w][i].windRad)));
                    c.drawString(buf, cx[2 + w] - (w == 0 ? 0 : 4), y);
                }
            } else {
                const float w = angleOut(p.windRad);
                snprintf(buf, sizeof(buf), "%c%.1f", w >= 0 ? 'R' : 'L', fabsf(w));
                c.drawString(buf, cx[2], y);
                snprintf(buf, sizeof(buf), "%.0f", toDisplay(FK::Velocity, p.velocityMps));
                c.drawString(buf, cx[3], y);
                snprintf(buf, sizeof(buf), "%.2f", p.timeS);
                c.drawString(buf, cx[4], y);
            }
            y += 16;
        }
        drawFooter(c, "s:save w:wind cols c:ranges ?:help");
    }
    const char* help() const override {
        return "Scroll with ; and .\n"
               "w toggles wind columns: holds for 3 full-\n"
               "  value speeds (5/10/15 mph or 2/4/6 m/s)\n"
               "c custom range list, e.g. 100,250,400\n"
               "  (empty = start/step/rows from Environment)\n"
               "Amber: near transonic or over turret (!)\n"
               "Red: below hunting energy/velocity limit";
    }
    void compute() {
        const Environment& e = g_settings.env;
        float ranges[kMaxDope];
        int rows = 0;
        // custom list in display units
        const char* p = g_settings.customRanges;
        while (*p && rows < kMaxDope) {
            char* end = nullptr;
            const float v = strtof(p, &end);
            if (end == p) { ++p; continue; }
            if (v > 0) ranges[rows++] = fromDisplay(FK::RangeLen, v);
            p = end;
        }
        if (rows == 0) {
            rows = e.dopeRows < 1 ? 1 : (e.dopeRows > kMaxDope ? kMaxDope : e.dopeRows);
            for (int i = 0; i < rows; ++i) ranges[i] = e.dopeStartM + i * e.dopeStepM;
        }
        rb::Solver s = makeSolver();
        const rb::ShotConditions cond = buildConditions(e);
        n_ = (int)s.solve(cond, ranges, rows, pts_);
        if (g_settings.dopeWindCols) {
            for (int w = 0; w < 3; ++w) {
                rb::ShotConditions cw = cond;
                cw.windSplitM = 0;
                cw.windClock = 3;
                cw.windSpeedMps = fromDisplay(FK::Wind, windSpeedDisp(w));
                s.solve(cw, ranges, rows, windPts_[w]);
            }
        }
        if (scroll_ >= n_) scroll_ = 0;
    }

private:
    static float windSpeedDisp(int w) { return unitImperial(FK::Wind) ? 5.0f * (w + 1) : 2.0f * (w + 1); }
    rb::TrajectoryPoint pts_[kMaxDope];
    rb::TrajectoryPoint windPts_[3][kMaxDope];
    int n_ = 0;
    int scroll_ = 0;
};

DopeScreen s_dope;

void onRangesEntered(const char* txt) {
    strncpy(g_settings.customRanges, txt, sizeof(g_settings.customRanges) - 1);
    g_settings.customRanges[sizeof(g_settings.customRanges) - 1] = 0;
    settingsSave();
    s_dope.compute();
}

// ---------------------------------------------------------------- quick solve

class BallisticsScreen : public Screen {
public:
    BallisticsScreen() {
        Environment& e = g_settings.env;
        form_.fields.push_back(Field::num("Rng", FK::RangeLen, &e.rangeM, 0, 1, 3000));
        form_.fields.push_back(Field::num("Wnd", FK::Wind, &e.windMps, 1, 0, 100));
        form_.fields.push_back(Field::num("Dir", FK::Plain, &e.windClock, 1, 0, 12));
        form_.fields.push_back(Field::num("Ang", FK::Plain, &e.lookDeg, 1, -60, 60));
    }

    void onEnter() override { s_dirty = true; }
    bool live() const override { return g_settings.cantCorrection != 0; }

    void onKey(const Key& k) override {
        bool changed = false;
        if (form_.handleKey(k, changed)) {
            if (changed) { s_dirty = true; settingsSave(); }
            return;
        }
        switch (k.ch) {
            case 'd': app::push(&s_dope); return;
            case 'e': app::push(envForm()); return;
            case 'p': app::push(profileForm()); return;
            case 'l': app::push(&s_library); return;
            case 't': app::push(bal::toolsMenu()); return;
            case 'r': app::push(bal::reticleScreen()); return;
            case 'g': app::push(bal::targetsScreen()); return;
            case 'w': app::push(bal::windScreen()); return;
            case 'f': app::push(bal::profilesScreen()); return;
            case 'z': {   // jump straight to the zero range
                Screen* f = profileForm();
                s_profileForm.form.selected = 0;
                app::push(f);
                return;
            }
            case 'i': {
                float pitch, roll;
                imuAngles(pitch, roll);
                g_settings.env.lookDeg = roundf(pitch * 10.0f) / 10.0f;
                s_dirty = true;
                settingsSave();
                toast("Angle from IMU");
                return;
            }
        }
        if (k.esc) app::pop();
    }

    const char* help() const override {
        return "Rng/Wnd/Dir/Ang: ENTER or type to edit\n"
               "Dir = wind clock (3 = from the right)\n"
               "t tools menu   f profiles   l bullet lib\n"
               "p rifle/load   z zero range   e environment\n"
               "d DOPE card    r reticle hold   g targets\n"
               "w wind zones/gusts   i angle from IMU\n"
               "UP/R = dial direction, clicks below";
    }
    void update() override {
        if (g_settings.cantCorrection && millis() - lastImu_ > 200) {
            lastImu_ = millis();
            float pitch, roll;
            imuAngles(pitch, roll);
            cantDeg_ = roll;
            app::invalidate();
        }
        if (!s_dirty) return;
        s_dirty = false;
        const Environment& e = g_settings.env;
        rb::Solver s = makeSolver();
        const rb::ShotConditions cond = buildConditions(e);
        tp_ = s.solveAt(cond, e.rangeM);
        da_ = cond.atmo.densityAltitudeM();
        sg_ = s.stabilityFactor(cond.atmo);
        app::invalidate();
    }

    void draw(M5Canvas& c) override {
        char buf[48];
        drawHeader(c, g_settings.activeProfile >= 0 ? g_settings.profileName : g_settings.profile.loadName,
                   angleUnit());
        form_.draw(c, 0, 18, 122, 64);

        const Profile& p = g_settings.profile;
        const float elev = angleOut(tp_.elevRad);
        const float wind = angleOut(tp_.windRad);
        const float click = p.clickValue > 0 ? p.clickValue : 0.1f;
        const bool reached = tp_.rangeM > 0;

        c.setTextDatum(top_left);
        c.setFont(&fonts::Font2);
        c.setTextColor(theme::dim);
        c.drawString(elev >= 0 ? "UP" : "DN", 128, 20);
        c.drawString(wind >= 0 ? "R" : "L", 128, 50);
        c.setFont(&fonts::Font4);
        const bool overTurret = reached && g_settings.maxElev > 0 && elev > g_settings.maxElev;
        c.setTextColor(reached && !overTurret ? theme::accent : theme::bad);
        snprintf(buf, sizeof(buf), reached ? "%.1f" : "--", fabsf(elev));
        c.drawString(buf, 150, 16);
        c.setTextColor(reached ? theme::fg : theme::bad);
        snprintf(buf, sizeof(buf), reached ? "%.1f" : "--", fabsf(wind));
        c.drawString(buf, 150, 46);
        c.setFont(&fonts::Font2);
        c.setTextColor(theme::dim);
        if (reached) {
            char ce[16], cw[16];
            bal::clicksText(lroundf(fabsf(elev) / click), ce, sizeof(ce));
            bal::clicksText(lroundf(fabsf(wind) / click), cw, sizeof(cw));
            if (overTurret) snprintf(buf, sizeof(buf), "> turret! hold %.1f", elev - g_settings.maxElev);
            else snprintf(buf, sizeof(buf), "%s / %s clk", ce, cw);
            c.drawString(buf, 128, 72);
            // Gust bracket on the wind value
            if (g_settings.gustMps > 0 && g_settings.env.windMps > 0) {
                const float f = g_settings.gustMps / g_settings.env.windMps;
                snprintf(buf, sizeof(buf), "+/-%.1f", fabsf(wind) * f);
                c.setTextColor(theme::accent);
                c.drawString(buf, 200, 50);
                c.setTextColor(theme::dim);
            }
        }

        // Hunting thresholds: velocity / energy below the minimum turns the line red.
        const bool weak = reached && ((g_settings.minVelMps > 0 && tp_.velocityMps < g_settings.minVelMps) ||
                                      (g_settings.minEnergyJ > 0 && tp_.energyJ < g_settings.minEnergyJ));
        c.setTextColor(weak ? theme::bad : theme::fg);
        if (reached && g_settings.cantCorrection && fabsf(cantDeg_) >= 0.5f) {
            float wErr, eErr;
            rb::cantError(tp_.elevRad, rb::degToRad(cantDeg_), wErr, eErr);
            // Rolled right (positive) -> the shot goes right and low: hold left / up.
            const float hold = angleOut(wErr);
            snprintf(buf, sizeof(buf), "CANT %+.1f deg  hold %c%.2f", cantDeg_, cantDeg_ > 0 ? 'L' : 'R', fabsf(hold));
            c.setTextColor(fabsf(cantDeg_) > 2.0f ? theme::bad : theme::accent);
        } else if (reached) {
            snprintf(buf, sizeof(buf), "TOF %.2fs  %.0f%s  M%.2f", tp_.timeS, toDisplay(FK::Velocity, tp_.velocityMps),
                     unitLabel(FK::Velocity), tp_.mach);
        } else {
            snprintf(buf, sizeof(buf), "Range not reached (too slow)");
        }
        c.drawString(buf, 4, 90);
        c.setTextColor(theme::dim);
        snprintf(buf, sizeof(buf), "Zero %.0f%s%s  DA %.0f%s  Sg %.1f",
                 toDisplay(FK::RangeLen, g_settings.profile.zeroRangeM), unitLabel(FK::RangeLen),
                 g_settings.zeroAtmoCurrent ? "" : "*", toDisplay(FK::Altitude, da_), unitLabel(FK::Altitude), sg_);
        c.drawString(buf, 4, 106);
        if (const char* hint = form_.editHint()) drawHint(c, hint);
        else drawFooter(c, "t:tools l:lib p:rifle e:env d:dope r:ret");
    }

private:
    FormView form_;
    rb::TrajectoryPoint tp_;
    float da_ = 0, sg_ = 0;
    float cantDeg_ = 0;
    uint32_t lastImu_ = 0;
};

BallisticsScreen* s_ball = nullptr;

}  // namespace

Screen* ballisticsScreen() {
    if (!s_ball) s_ball = new BallisticsScreen();
    return s_ball;
}
