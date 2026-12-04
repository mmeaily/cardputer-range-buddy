// Ballistic tools: profiles, truing, zeroing assistant, rangefinder, targets / stage card,
// wind tools, lead, reticle holdover, MPBR & hunting limits, stability, advanced load data.
#include <math.h>
#include <string.h>

#include "ballistics_common.h"
#include "profile_store.h"
#include "rb_tools.h"
#include "rb_units.h"
#include "screens.h"
#include "settings.h"

using namespace bal;

namespace {

const char* const kOffOnT[] = {"Off", "On"};

// A screen with a form on top and a live result area below it.
class ToolScreen : public Screen {
public:
    explicit ToolScreen(const char* title, int formRows = 3) : title_(title), rows_(formRows) {}
    void onEnter() override { recompute(); }
    void onKey(const Key& k) override {
        bool changed = false;
        if (form.handleKey(k, changed)) {
            if (changed) {
                settingsSave();
                markDirty();
                recompute();
            }
            return;
        }
        if (k.esc) {
            app::pop();
            return;
        }
        onToolKey(k);
    }
    void draw(M5Canvas& c) override {
        drawHeader(c, title_, angleUnit());
        form.draw(c, 0, 18, 240, rows_ * 16);
        c.setFont(&fonts::Font2);
        c.setTextDatum(top_left);
        drawResult(c, 18 + rows_ * 16 + 4);
        if (const char* h = form.editHint()) drawHint(c, h);
        else drawFooter(c, footer());
    }
    FormView form;

protected:
    virtual void recompute() {}
    virtual void drawResult(M5Canvas& c, int y) = 0;
    virtual void onToolKey(const Key&) {}
    virtual const char* footer() const { return "ENT edit  ` back"; }
    const char* title_;
    int rows_;
};

// ---------------------------------------------------------------- profiles

int s_profSlot = -1;
void onProfileNamed(const char* name) {
    if (s_profSlot < 0 || !name[0]) return;
    toast(profiles::saveTo(s_profSlot, name) ? "Profile saved" : "Save failed");
    markDirty();
}

class ProfilesScreen : public Screen {
public:
    void onKey(const Key& k) override {
        if (k.esc) { app::pop(); return; }
        if (k.down) sel_ = (sel_ + 1) % profiles::kSlots;
        if (k.up) sel_ = (sel_ + profiles::kSlots - 1) % profiles::kSlots;
        const bool used = profiles::used(sel_);
        if ((k.enter || k.space) && used) {
            profiles::syncActive();   // keep edits of the current one
            if (profiles::load(sel_)) {
                markDirty();
                toast("Profile loaded");
                app::pop();
            }
            return;
        }
        if (k.ch == 's' || ((k.enter || k.space) && !used)) {   // save working profile here
            s_profSlot = sel_;
            textInput().open("PROFILE NAME", used ? profiles::name(sel_) : g_settings.profileName, 19, onProfileNamed);
            app::push(&textInput());
            return;
        }
        if (k.del && used) {
            profiles::remove(sel_);
            toast("Profile deleted");
        }
        app::invalidate();
    }
    void draw(M5Canvas& c) override {
        int y = drawHeader(c, "PROFILES");
        c.setFont(&fonts::Font2);
        const int rows = 6;
        int top = sel_ - rows + 1;
        if (top < 0) top = 0;
        for (int r = 0; r < rows; ++r) {
            const int i = top + r;
            if (i >= profiles::kSlots) break;
            if (i == sel_) c.fillRect(0, y - 1, 240, 17, theme::sel);
            char b[40];
            const bool used = profiles::used(i);
            snprintf(b, sizeof(b), "%d %s", i + 1, used ? profiles::name(i) : "- empty -");
            c.setTextColor(used ? (i == g_settings.activeProfile ? theme::good : theme::fg) : theme::dim);
            c.drawString(b, 6, y);
            if (i == g_settings.activeProfile) {
                c.setTextDatum(top_right);
                c.drawString("active", 234, y);
                c.setTextDatum(top_left);
            }
            y += 17;
        }
        drawFooter(c, profiles::used(sel_) ? "ENT load s:save here DEL delete" : "ENT/s save current here");
    }

private:
    int sel_ = 0;
};
ProfilesScreen s_profiles;

// ---------------------------------------------------------------- truing

const char* const kTrueMode[] = {"Muzzle vel", "Drag (DSF)"};

class TruingScreen : public ToolScreen {
public:
    TruingScreen() : ToolScreen("TRUING", 3) {
        form.fields.push_back(Field::num("Range", FK::RangeLen, &rangeM_, 0, 50, 3000));
        form.fields.push_back(Field::num("Observed elev", FK::Plain, &obs_, 2, 0, 200));
        form.fields.push_back(Field::choice("Solve for", &mode_, kTrueMode, 2));
    }
    void onEnter() override {
        if (rangeM_ <= 0) rangeM_ = g_settings.env.rangeM;
        ToolScreen::onEnter();
    }

protected:
    void recompute() override {
        ok_ = false;
        rb::Solver s = makeSolver();
        const rb::ShotConditions cond = buildConditions(g_settings.env);
        pred_ = angleOut(s.solveAt(cond, rangeM_).elevRad);
        if (obs_ <= 0) return;
        const Profile& p = g_settings.profile;
        const rb::Atmosphere zeroAtmo = g_settings.zeroAtmoCurrent ? buildAtmo(g_settings.env) : buildZeroAtmo(p);
        if (mode_ == 0) {
            mv_ = rb::trueMuzzleVelocity(buildRifle(p), buildLoad(p), zeroAtmo, cond, rangeM_, angleIn(obs_));
            ok_ = mv_ > 0;
        } else {
            ok_ = rb::trueDsf(buildRifle(p), buildLoad(p), zeroAtmo, cond, rangeM_, angleIn(obs_), out_, mach_, f_);
        }
    }
    void drawResult(M5Canvas& c, int y) override {
        char b[48];
        c.setTextColor(theme::dim);
        snprintf(b, sizeof(b), "Predicted %.2f %s", pred_, angleUnit());
        c.drawString(b, 4, y);
        y += 16;
        if (obs_ <= 0) {
            c.drawString("Enter the elevation that hit.", 4, y);
            return;
        }
        if (!ok_) {
            c.setTextColor(theme::bad);
            c.drawString(mode_ == 1 && g_settings.profileExt.dsfN >= 6 ? "DSF table full" : "No solution", 4, y);
            return;
        }
        c.setTextColor(theme::good);
        if (mode_ == 0)
            snprintf(b, sizeof(b), "MV %.0f -> %.0f %s", toDisplay(FK::Velocity, g_settings.profile.mvMps),
                     toDisplay(FK::Velocity, mv_), unitLabel(FK::Velocity));
        else
            snprintf(b, sizeof(b), "DSF %.3f at M%.2f", f_, mach_);
        c.drawString(b, 4, y);
    }
    void onToolKey(const Key& k) override {
        if (k.ch != 'a' || !ok_) return;
        if (mode_ == 0) {
            g_settings.profile.mvMps = mv_;
        } else {
            ProfileExt& x = g_settings.profileExt;
            x.dsfN = out_.dsfN;
            for (int i = 0; i < out_.dsfN; ++i) {
                x.dsfMach[i] = out_.dsfMach[i];
                x.dsfFactor[i] = out_.dsfFactor[i];
            }
        }
        settingsSave();
        profiles::syncActive();
        markDirty();
        recompute();
        toast("Applied to profile");
    }
    const char* footer() const override { return ok_ ? "a: apply to profile   ` back" : "ENT edit  ` back"; }

private:
    float rangeM_ = 0, obs_ = 0;
    int32_t mode_ = 0;
    bool ok_ = false;
    float pred_ = 0, mv_ = 0, mach_ = 0, f_ = 0;
    rb::Load out_;
};
TruingScreen s_truing;

// ---------------------------------------------------------------- zeroing assistant

class ZeroAssistScreen : public ToolScreen {
public:
    ZeroAssistScreen() : ToolScreen("ZERO ASSISTANT", 3) {
        form.fields.push_back(Field::num("Distance", FK::RangeLen, &rangeM_, 0, 5, 2000));
        form.fields.push_back(Field::num("Group high(+)", FK::SmallLen, &upM_, 2, -500, 500));
        form.fields.push_back(Field::num("Group right(+)", FK::SmallLen, &rightM_, 2, -500, 500));
    }
    void onEnter() override {
        if (rangeM_ <= 0) rangeM_ = g_settings.profile.zeroRangeM;
        ToolScreen::onEnter();
    }

protected:
    void drawResult(M5Canvas& c, int y) override {
        const float e = rb::zeroCorrectionRad(upM_, rangeM_);
        const float w = rb::zeroCorrectionRad(rightM_, rangeM_);
        char b[48], cl[16];
        c.setFont(&fonts::Font4);
        c.setTextColor(theme::accent);
        clicksText(rb::clicksFor(fabsf(e), clickRad()), cl, sizeof(cl));
        snprintf(b, sizeof(b), "%s %s", e >= 0 ? "UP" : "DN", cl);
        c.drawString(b, 4, y);
        clicksText(rb::clicksFor(fabsf(w), clickRad()), cl, sizeof(cl));
        snprintf(b, sizeof(b), "%s %s", w >= 0 ? "R" : "L", cl);
        c.drawString(b, 124, y);
        c.setFont(&fonts::Font2);
        c.setTextColor(theme::dim);
        snprintf(b, sizeof(b), "clicks  (%.2f / %.2f %s)", fabsf(angleOut(e)), fabsf(angleOut(w)), angleUnit());
        c.drawString(b, 4, y + 26);
    }
    const char* footer() const override { return "group below/left = negative"; }

private:
    float rangeM_ = 0, upM_ = 0, rightM_ = 0;
};
ZeroAssistScreen s_zeroAssist;

// ---------------------------------------------------------------- zero conversion

// "Zeroed at Y, where do I hit at X?" and the dial to re-zero at X (e.g. 25 m -> 100 m).
class ZeroConvertScreen : public ToolScreen {
public:
    ZeroConvertScreen() : ToolScreen("ZERO CONVERSION", 1) {
        form.fields.push_back(Field::num("New zero range", FK::RangeLen, &newM_, 0, 5, 2000));
    }
    void onEnter() override {
        if (newM_ <= 0) newM_ = g_settings.profile.zeroRangeM;
        ToolScreen::onEnter();
    }

protected:
    void recompute() override {
        rb::Solver s = makeSolver();
        rb::ShotConditions c = buildConditions(g_settings.env);
        c.windSpeedMps = 0;
        c.windSplitM = 0;
        c.lookAngleRad = 0;
        tp_ = s.solveAt(c, newM_);
    }
    void drawResult(M5Canvas& c, int y) override {
        char b[56], cl[16];
        if (tp_.rangeM <= 0) {
            c.setTextColor(theme::bad);
            c.drawString("Range not reached", 4, y);
            return;
        }
        c.setTextColor(theme::fg);
        snprintf(b, sizeof(b), "Zeroed at %.0f%s, at %.0f%s you hit", toDisplay(FK::RangeLen, g_settings.profile.zeroRangeM),
                 unitLabel(FK::RangeLen), toDisplay(FK::RangeLen, newM_), unitLabel(FK::RangeLen));
        c.drawString(b, 4, y);
        c.setTextColor(theme::accent);
        snprintf(b, sizeof(b), "%.2f %s %s", fabsf(toDisplay(FK::SmallLen, tp_.dropM)), unitLabel(FK::SmallLen),
                 tp_.dropM >= 0 ? "HIGH" : "LOW");
        c.drawString(b, 4, y + 16);
        clicksText(rb::clicksFor(fabsf(tp_.elevRad), clickRad()), cl, sizeof(cl));
        snprintf(b, sizeof(b), "Re-zero: dial %s %s clicks (%.2f %s)", tp_.elevRad >= 0 ? "UP" : "DN", cl,
                 fabsf(angleOut(tp_.elevRad)), angleUnit());
        c.setTextColor(theme::fg);
        c.drawString(b, 4, y + 32);
    }
    const char* footer() const override { return "no wind, flat; current air  ` back"; }

private:
    float newM_ = 0;
    rb::TrajectoryPoint tp_;
};
ZeroConvertScreen s_zeroConvert;

// ---------------------------------------------------------------- rangefinder

struct SizePreset {
    const char* name;
    float m;
};
const SizePreset kSizes[] = {
    {"IPSC width 18in", 0.4572f}, {"IPSC height 30in", 0.762f}, {"Head 9in", 0.2286f},
    {"Torso 20in", 0.508f},       {"Deer chest 18in", 0.4572f}, {"Elk chest 24in", 0.6096f},
    {"Car height 1.5m", 1.5f},    {"Man height 1.8m", 1.8f},     {"Custom", 0.0f},
};
constexpr int kSizeN = sizeof(kSizes) / sizeof(kSizes[0]);
const char* s_sizeNames[kSizeN];
const char* const kReadUnit[] = {"MIL", "MOA"};

class RangefinderScreen : public ToolScreen {
public:
    RangefinderScreen() : ToolScreen("RANGEFINDER", 4) {
        for (int i = 0; i < kSizeN; ++i) s_sizeNames[i] = kSizes[i].name;
        form.fields.push_back(Field::choice("Target", &preset_, s_sizeNames, kSizeN));
        form.fields.push_back(Field::num("Custom size", FK::SmallLen, &customM_, 1, 0.1f, 2000));
        form.fields.push_back(Field::num("Reading", FK::Plain, &reading_, 2, 0, 200));
        form.fields.push_back(Field::choice("Read in", &unit_, kReadUnit, 2));
    }

protected:
    void recompute() override {
        const float size = kSizes[preset_].m > 0 ? kSizes[preset_].m : customM_;
        // SFP scopes: the reading is only true at sfpTrueMag.
        float r = reading_;
        if (g_settings.sfp && g_settings.currentMag > 0) r = reading_ * g_settings.sfpTrueMag / g_settings.currentMag;
        range_ = unit_ == 0 ? rb::milRange(size, r) : rb::moaRange(size, r);
    }
    void drawResult(M5Canvas& c, int y) override {
        char b[40];
        c.setFont(&fonts::Font4);
        c.setTextColor(range_ > 0 ? theme::accent : theme::dim);
        snprintf(b, sizeof(b), range_ > 0 ? "%.0f %s" : "-- %s", toDisplay(FK::RangeLen, range_), unitLabel(FK::RangeLen));
        if (range_ <= 0) snprintf(b, sizeof(b), "-- %s", unitLabel(FK::RangeLen));
        c.drawString(b, 4, y);
        c.setFont(&fonts::Font2);
        if (g_settings.sfp) {
            c.setTextColor(theme::dim);
            snprintf(b, sizeof(b), "SFP @%.0fx", g_settings.currentMag);
            c.drawString(b, 150, y + 6);
        }
    }
    void onToolKey(const Key& k) override {
        if (k.ch == 'u' && range_ > 0) {
            g_settings.env.rangeM = range_;
            settingsSave();
            markDirty();
            toast("Range set");
        }
    }
    const char* footer() const override { return "u: use this range   ` back"; }

private:
    int32_t preset_ = 0, unit_ = 0;
    float customM_ = 0.5f, reading_ = 0, range_ = 0;
};
RangefinderScreen s_rangefinder;

// ---------------------------------------------------------------- targets / stage card

void onTargetNamed(const char* name) {
    if (g_settings.targetCount >= kMaxTargets) return;
    Target& t = g_settings.targets[g_settings.targetCount++];
    strncpy(t.name, name[0] ? name : "T", sizeof(t.name) - 1);
    t.name[sizeof(t.name) - 1] = 0;
    t.rangeM = g_settings.env.rangeM;
    t.lookDeg = g_settings.env.lookDeg;
    settingsSave();
}

class TargetsScreen : public Screen {
public:
    void onEnter() override { solve(); }
    void onKey(const Key& k) override {
        const int n = g_settings.targetCount;
        if (k.esc) { app::pop(); return; }
        if (n > 0 && k.down) sel_ = (sel_ + 1) % n;
        if (n > 0 && k.up) sel_ = (sel_ + n - 1) % n;
        if (k.ch == 'a') {
            if (n >= kMaxTargets) { toast("10 targets max"); return; }
            char def[12];
            snprintf(def, sizeof(def), "T%d", n + 1);
            textInput().open("TARGET NAME (adds current range)", def, 11, onTargetNamed);
            app::push(&textInput());
            return;
        }
        if (n > 0 && (k.enter || k.space)) {
            g_settings.env.rangeM = g_settings.targets[sel_].rangeM;
            g_settings.env.lookDeg = g_settings.targets[sel_].lookDeg;
            settingsSave();
            markDirty();
            app::pop();
            return;
        }
        if (n > 0 && k.del) {
            for (int j = sel_ + 1; j < n; ++j) g_settings.targets[j - 1] = g_settings.targets[j];
            --g_settings.targetCount;
            if (sel_ >= g_settings.targetCount && sel_ > 0) --sel_;
            settingsSave();
            solve();
        }
        if (n > 1 && k.ch == 'o') {   // sort by range
            for (int i = 1; i < n; ++i)
                for (int j = i; j > 0 && g_settings.targets[j].rangeM < g_settings.targets[j - 1].rangeM; --j) {
                    Target t = g_settings.targets[j];
                    g_settings.targets[j] = g_settings.targets[j - 1];
                    g_settings.targets[j - 1] = t;
                }
            settingsSave();
            solve();
        }
        app::invalidate();
    }
    void draw(M5Canvas& c) override {
        char b[48];
        snprintf(b, sizeof(b), "STAGE CARD  wind %.0f%s@%.0f", toDisplay(FK::Wind, g_settings.env.windMps),
                 unitLabel(FK::Wind), g_settings.env.windClock);
        int y = drawHeader(c, b, angleUnit());
        c.setFont(&fonts::Font2);
        const int n = g_settings.targetCount;
        if (n == 0) {
            c.setTextColor(theme::dim);
            c.drawString("No targets. Set range/angle on", 4, y + 4);
            c.drawString("the solver, then press a here.", 4, y + 20);
            drawFooter(c, "a: add current range   ` back");
            return;
        }
        const int cx[] = {4, 70, 120, 168, 206};
        c.setTextColor(theme::dim);
        c.drawString("TGT", cx[0], y);
        c.drawString(unitLabel(FK::RangeLen), cx[1], y);
        c.drawString("ELEV", cx[2], y);
        c.drawString("WIND", cx[3], y);
        c.drawString("CLK", cx[4], y);
        y += 16;
        const int rows = 5;
        int top = sel_ - rows + 1;
        if (top < 0) top = 0;
        for (int r = 0; r < rows && top + r < n; ++r) {
            const int i = top + r;
            if (i == sel_) c.fillRect(0, y - 1, 240, 16, theme::sel);
            const Target& t = g_settings.targets[i];
            const rb::TrajectoryPoint& p = pts_[i];
            c.setTextColor(p.rangeM > 0 ? theme::fg : theme::bad);
            c.drawString(t.name, cx[0], y);
            snprintf(b, sizeof(b), "%.0f", toDisplay(FK::RangeLen, t.rangeM));
            c.drawString(b, cx[1], y);
            snprintf(b, sizeof(b), "%.1f", angleOut(p.elevRad));
            c.drawString(b, cx[2], y);
            const float w = angleOut(p.windRad);
            snprintf(b, sizeof(b), "%c%.1f", w >= 0 ? 'R' : 'L', fabsf(w));
            c.drawString(b, cx[3], y);
            snprintf(b, sizeof(b), "%ld", lroundf(p.elevRad / clickRad()));
            c.drawString(b, cx[4], y);
            y += 16;
        }
        drawFooter(c, "ENT select a:add o:sort DEL remove");
    }

private:
    void solve() {
        rb::Solver s = makeSolver();
        for (int i = 0; i < g_settings.targetCount; ++i) {
            rb::ShotConditions cond = buildConditions(g_settings.env);
            cond.lookAngleRad = rb::degToRad(g_settings.targets[i].lookDeg);
            pts_[i] = s.solveAt(cond, g_settings.targets[i].rangeM);
        }
    }
    int sel_ = 0;
    rb::TrajectoryPoint pts_[kMaxTargets];
};
TargetsScreen s_targets;

// ---------------------------------------------------------------- wind tools

class WindScreen : public ToolScreen {
public:
    WindScreen() : ToolScreen("WIND", 4) {
        Environment& e = g_settings.env;
        form.fields.push_back(Field::num("Near wind", FK::Wind, &e.windMps, 1, 0, 100));
        form.fields.push_back(Field::num("Near dir (clock)", FK::Plain, &e.windClock, 1, 0, 12));
        form.fields.push_back(Field::num("Gust +/-", FK::Wind, &g_settings.gustMps, 1, 0, 100));
        form.fields.push_back(Field::choice("Two zones", &g_settings.windZones, kOffOnT, 2));
        form.fields.push_back(Field::num("Zone split", FK::RangeLen, &g_settings.windSplitM, 0, 10, 3000));
        form.fields.push_back(Field::num("Far wind", FK::Wind, &g_settings.wind2Mps, 1, 0, 100));
        form.fields.push_back(Field::num("Far dir (clock)", FK::Plain, &g_settings.wind2Clock, 1, 0, 12));
    }

protected:
    void recompute() override {
        rb::Solver s = makeSolver();
        rb::ShotConditions c = buildConditions(g_settings.env);
        const float r = g_settings.env.rangeM;
        hold_ = s.solveAt(c, r).windRad;
        const float base = g_settings.env.windMps;
        rb::ShotConditions lo = c, hi = c;
        lo.windSpeedMps = base > g_settings.gustMps ? base - g_settings.gustMps : 0;
        hi.windSpeedMps = base + g_settings.gustMps;
        if (g_settings.windZones) {
            const float f2 = g_settings.wind2Mps;
            lo.wind2SpeedMps = f2 > g_settings.gustMps ? f2 - g_settings.gustMps : 0;
            hi.wind2SpeedMps = f2 + g_settings.gustMps;
        }
        lo_ = s.solveAt(lo, r).windRad;
        hi_ = s.solveAt(hi, r).windRad;
        // 1 mph (or 1 m/s) full-value crosswind = the "wind number" used for quick holds
        rb::ShotConditions one = c;
        one.windSplitM = 0;
        one.windClock = 3;
        one.windSpeedMps = unitImperial(FK::Wind) ? rb::kMpsPerMph : 1.0f;
        perUnit_ = s.solveAt(one, r).windRad;
    }
    void drawResult(M5Canvas& c, int y) override {
        char b[48];
        c.setTextColor(theme::accent);
        snprintf(b, sizeof(b), "Hold %c%.2f  (%.2f..%.2f)", hold_ >= 0 ? 'R' : 'L', fabsf(angleOut(hold_)),
                 fabsf(angleOut(lo_)), fabsf(angleOut(hi_)));
        c.drawString(b, 4, y);
        c.setTextColor(theme::dim);
        snprintf(b, sizeof(b), "@%.0f%s: %.2f %s per %s", toDisplay(FK::RangeLen, g_settings.env.rangeM),
                 unitLabel(FK::RangeLen), fabsf(angleOut(perUnit_)), angleUnit(), unitLabel(FK::Wind));
        c.drawString(b, 4, y + 16);
    }

private:
    float hold_ = 0, lo_ = 0, hi_ = 0, perUnit_ = 0;
};
WindScreen s_wind;

// ---------------------------------------------------------------- lead

class LeadScreen : public ToolScreen {
public:
    LeadScreen() : ToolScreen("MOVING TARGET", 2) {
        form.fields.push_back(Field::num("Target speed", FK::Wind, &speed_, 1, 0, 100));
        form.fields.push_back(Field::num("Angle (deg)", FK::Plain, &angleDeg_, 0, 0, 90));
    }

protected:
    void recompute() override {
        rb::Solver s = makeSolver();
        tp_ = s.solveAt(buildConditions(g_settings.env), g_settings.env.rangeM);
        // Only the crossing component counts: 90 deg = full value.
        const float v = speed_ * sinf(rb::degToRad(angleDeg_));
        lead_ = tp_.rangeM > 0 ? rb::leadAngleRad(v, tp_.timeS, tp_.rangeM) : 0;
    }
    void drawResult(M5Canvas& c, int y) override {
        char b[48];
        c.setFont(&fonts::Font4);
        c.setTextColor(theme::accent);
        snprintf(b, sizeof(b), "Lead %.2f %s", angleOut(lead_), angleUnit());
        c.drawString(b, 4, y);
        c.setFont(&fonts::Font2);
        c.setTextColor(theme::dim);
        snprintf(b, sizeof(b), "@%.0f%s  TOF %.2fs  = %.1f %s", toDisplay(FK::RangeLen, g_settings.env.rangeM),
                 unitLabel(FK::RangeLen), tp_.timeS, toDisplay(FK::SmallLen, tanf(lead_) * tp_.rangeM),
                 unitLabel(FK::SmallLen));
        c.drawString(b, 4, y + 28);
    }
    void onToolKey(const Key& k) override {
        // quick speeds: walk, jog, run (approx. 1.3 / 2.7 / 4.5 m/s)
        const char* keys = "wjn";
        const float q[] = {1.34f, 2.68f, 4.47f};
        const char* hit = k.ch ? strchr(keys, k.ch) : nullptr;
        if (hit) {
            speed_ = q[hit - keys];
            recompute();
        }
    }
    const char* footer() const override { return "w walk  j jog  n run   ` back"; }

private:
    float speed_ = 1.34f, angleDeg_ = 90, lead_ = 0;
    rb::TrajectoryPoint tp_;
};
LeadScreen s_lead;

// ---------------------------------------------------------------- reticle holdover view

const char* const kReticles[] = {"Mil grid", "MOA grid"};

class ReticleScreen : public Screen {
public:
    void onEnter() override { solve(); }
    void onKey(const Key& k) override {
        if (k.esc) { app::pop(); return; }
        if (k.ch == 'm') {
            g_settings.reticle ^= 1;
            settingsSave();
        }
        if (k.ch == '+' || k.ch == '=') g_settings.currentMag += 1;
        if (k.ch == '-' && g_settings.currentMag > 1) g_settings.currentMag -= 1;
        if (k.ch == 's') {
            g_settings.sfp ^= 1;
            settingsSave();
        }
        app::invalidate();
    }
    void draw(M5Canvas& c) override {
        const bool moa = g_settings.reticle == 1;
        // Reticle subtension at the current magnification (SFP marks grow at lower power).
        float scale = 1.0f;
        if (g_settings.sfp && g_settings.currentMag > 0) scale = g_settings.sfpTrueMag / g_settings.currentMag;
        const float unitRad = moa ? rb::moaToRad(1.0f) : rb::milToRad(1.0f);
        const float markRad = unitRad * scale * (moa ? 2.0f : 1.0f);   // MOA grid: hashes every 2 MOA
        // Holds in reticle marks (hold point = where the target goes).
        const float hx = -tp_.windRad / markRad, hy = tp_.elevRad / markRad;
        const int cx = 80, cy = 46;
        const float maxMarks = fmaxf(fmaxf(fabsf(hx), fabsf(hy)) + 1.0f, 5.0f);
        const float px = 60.0f / maxMarks;   // pixels per mark (fit the hold on screen)
        c.fillScreen(theme::bg);
        // crosshair
        c.drawFastHLine(0, cy, 160, theme::dim);
        c.drawFastVLine(cx, 0, 135, theme::dim);
        for (int i = 1; i <= (int)maxMarks; ++i) {
            const int d = (int)(i * px);
            const int len = (i % 5 == 0) ? 5 : 3;
            c.drawFastVLine(cx + d, cy - len, 2 * len, theme::fg);
            c.drawFastVLine(cx - d, cy - len, 2 * len, theme::fg);
            c.drawFastHLine(cx - len, cy + d, 2 * len, theme::fg);
            c.drawFastHLine(cx - len, cy - d, 2 * len, theme::fg);
            // christmas-tree dots below centre
            if (i >= 2)
                for (int j = -(i / 2); j <= i / 2; ++j)
                    if (j) c.drawPixel(cx + (int)(j * px), cy + d, theme::dim);
        }
        // hold point
        const int hpx = cx + (int)(hx * px), hpy = cy + (int)(hy * px);
        c.drawCircle(hpx, hpy, 5, theme::accent);
        c.drawCircle(hpx, hpy, 4, theme::accent);
        // side panel
        char b[40];
        c.fillRect(162, 0, 78, 135, theme::bg);
        c.setFont(&fonts::Font2);
        c.setTextDatum(top_left);
        c.setTextColor(theme::fg);
        snprintf(b, sizeof(b), "%.0f%s", toDisplay(FK::RangeLen, g_settings.env.rangeM), unitLabel(FK::RangeLen));
        c.drawString(b, 166, 2);
        c.setTextColor(theme::accent);
        snprintf(b, sizeof(b), "%.1f %s", hy, moa ? "x2MOA" : "mil");
        c.drawString(b, 166, 22);
        c.drawString(hy >= 0 ? "low mark" : "high mark", 166, 38);
        snprintf(b, sizeof(b), "%.1f %s", fabsf(hx), hx < 0 ? "left" : "right");
        c.drawString(b, 166, 58);
        c.setTextColor(theme::dim);
        snprintf(b, sizeof(b), "%s%s", kReticles[g_settings.reticle & 1], g_settings.sfp ? "" : " FFP");
        c.drawString(b, 166, 80);
        if (g_settings.sfp) {
            snprintf(b, sizeof(b), "SFP %.0fx/%.0fx", g_settings.currentMag, g_settings.sfpTrueMag);
            c.drawString(b, 166, 96);
        }
        c.drawString("m s +/- `", 166, 118);
    }

private:
    void solve() {
        rb::Solver s = makeSolver();
        tp_ = s.solveAt(buildConditions(g_settings.env), g_settings.env.rangeM);
    }
    rb::TrajectoryPoint tp_;
};
ReticleScreen s_reticle;

// ---------------------------------------------------------------- MPBR & hunting

float s_minEnergyDisp = 0;   // in ft-lbf or J (display units)

void huntChanged() {
    const bool imp = g_settings.imperial != 0;
    g_settings.minEnergyJ = imp ? s_minEnergyDisp * rb::kJoulePerFtLbf : s_minEnergyDisp;
}

class HuntScreen : public ToolScreen {
public:
    HuntScreen() : ToolScreen("MPBR / HUNTING", 3) {
        form.fields.push_back(Field::num("Vital zone", FK::SmallLen, &g_settings.vitalM, 1, 0.5f, 200));
        form.fields.push_back(Field::num("Min energy", FK::Plain, &s_minEnergyDisp, 0, 0, 20000));
        form.fields.push_back(Field::num("Min velocity", FK::Velocity, &g_settings.minVelMps, 0, 0, 5000));
    }
    void onEnter() override {
        s_minEnergyDisp = g_settings.imperial ? g_settings.minEnergyJ / rb::kJoulePerFtLbf : g_settings.minEnergyJ;
        ToolScreen::onEnter();
    }

protected:
    void recompute() override {
        huntChanged();
        const Profile& p = g_settings.profile;
        const rb::Atmosphere a = buildAtmo(g_settings.env);
        mpbr_ = rb::maxPointBlankRange(buildRifle(p), buildLoad(p), a, g_settings.vitalM, zero_, ord_);
        // ethical limit: first range where energy or velocity drops below the minimum
        limit_ = 0;
        if (g_settings.minEnergyJ > 0 || g_settings.minVelMps > 0) {
            constexpr int kN = 60;
            float r[kN];
            rb::TrajectoryPoint pts[kN];
            for (int i = 0; i < kN; ++i) r[i] = 25.0f * (i + 1);
            rb::Solver s = makeSolver();
            const size_t n = s.solve(buildConditions(g_settings.env), r, kN, pts);
            limit_ = -1;   // beyond the table
            for (size_t i = 0; i < n; ++i) {
                if ((g_settings.minEnergyJ > 0 && pts[i].energyJ < g_settings.minEnergyJ) ||
                    (g_settings.minVelMps > 0 && pts[i].velocityMps < g_settings.minVelMps)) {
                    limit_ = i ? pts[i - 1].rangeM : 0;
                    break;
                }
            }
        }
    }
    void drawResult(M5Canvas& c, int y) override {
        char b[56];
        c.setTextColor(theme::accent);
        snprintf(b, sizeof(b), "MPBR %.0f%s  zero @%.0f", toDisplay(FK::RangeLen, mpbr_), unitLabel(FK::RangeLen),
                 toDisplay(FK::RangeLen, zero_));
        c.drawString(b, 4, y);
        c.setTextColor(theme::dim);
        snprintf(b, sizeof(b), "max ordinate @%.0f%s  (%s)", toDisplay(FK::RangeLen, ord_), unitLabel(FK::RangeLen),
                 g_settings.imperial ? "ft-lbf" : "J");
        c.drawString(b, 4, y + 16);
        if (limit_ != 0) {
            c.setTextColor(theme::good);
            if (limit_ < 0) snprintf(b, sizeof(b), "Limits OK past 1500 m");
            else snprintf(b, sizeof(b), "Ethical limit %.0f%s", toDisplay(FK::RangeLen, limit_), unitLabel(FK::RangeLen));
            c.drawString(b, 4, y + 32);
        }
    }

private:
    float mpbr_ = 0, zero_ = 0, ord_ = 0, limit_ = 0;
};
HuntScreen s_hunt;

// ---------------------------------------------------------------- stability

class StabilityScreen : public Screen {
public:
    void onKey(const Key& k) override {
        if (k.esc || k.enter) app::pop();
    }
    void draw(M5Canvas& c) override {
        int y = drawHeader(c, "STABILITY");
        const rb::Atmosphere a = buildAtmo(g_settings.env);
        rb::Solver s = makeSolver();
        const float sg = s.stabilityFactor(a);
        const rb::Load l = buildLoad(g_settings.profile);
        const float mv = s.muzzleVelocity(a.temperatureK);
        char b[48];
        c.setFont(&fonts::Font4);
        c.setTextColor(sg >= 1.4f ? theme::good : (sg >= 1.0f ? theme::accent : theme::bad));
        snprintf(b, sizeof(b), "Sg %.2f", sg);
        c.drawString(b, 4, y);
        c.setFont(&fonts::Font2);
        c.setTextColor(theme::dim);
        c.drawString(sg >= 1.4f ? "stable" : (sg >= 1.0f ? "marginal (BC loss)" : "UNSTABLE"), 120, y + 6);
        y += 30;
        c.setTextColor(theme::fg);
        const float t15 = rb::twistForStability(l, mv, a, 1.5f);
        const float t20 = rb::twistForStability(l, mv, a, 2.0f);
        snprintf(b, sizeof(b), "Twist now 1:%.1f %s", toDisplay(FK::Twist, g_settings.profile.twistM), unitLabel(FK::Twist));
        c.drawString(b, 4, y);
        snprintf(b, sizeof(b), "Sg 1.5 needs 1:%.1f  Sg 2.0: 1:%.1f", toDisplay(FK::Twist, t15),
                 toDisplay(FK::Twist, t20));
        c.drawString(b, 4, y + 16);
        c.setTextColor(theme::dim);
        c.drawString("Miller formula, current air & MV", 4, y + 34);
        drawFooter(c, "` back");
    }
};
StabilityScreen s_stability;

// ---------------------------------------------------------------- advanced load data

void advChanged() {
    ProfileExt& x = g_settings.profileExt;
    auto clampN = [](int32_t& n, int mx) { n = n < 0 ? 0 : (n > mx ? mx : n); };
    clampN(x.bcN, 5);
    clampN(x.dsfN, 6);
    clampN(x.mvTabN, 5);
    // keep tables ordered as the solver expects
    for (int i = 1; i < x.bcN; ++i)
        for (int j = i; j > 0 && x.bcVel[j] > x.bcVel[j - 1]; --j) {
            float t = x.bcVel[j]; x.bcVel[j] = x.bcVel[j - 1]; x.bcVel[j - 1] = t;
            t = x.bcVal[j]; x.bcVal[j] = x.bcVal[j - 1]; x.bcVal[j - 1] = t;
        }
    for (int i = 1; i < x.dsfN; ++i)
        for (int j = i; j > 0 && x.dsfMach[j] < x.dsfMach[j - 1]; --j) {
            float t = x.dsfMach[j]; x.dsfMach[j] = x.dsfMach[j - 1]; x.dsfMach[j - 1] = t;
            t = x.dsfFactor[j]; x.dsfFactor[j] = x.dsfFactor[j - 1]; x.dsfFactor[j - 1] = t;
        }
    for (int i = 1; i < x.mvTabN; ++i)
        for (int j = i; j > 0 && x.mvTabK[j] < x.mvTabK[j - 1]; --j) {
            float t = x.mvTabK[j]; x.mvTabK[j] = x.mvTabK[j - 1]; x.mvTabK[j - 1] = t;
            t = x.mvTabMps[j]; x.mvTabMps[j] = x.mvTabMps[j - 1]; x.mvTabMps[j - 1] = t;
        }
    markDirty();
}

class AdvLoadForm : public FormScreen {
public:
    AdvLoadForm() : FormScreen("ADVANCED LOAD DATA", advChanged) {}
    void onExit() override {
        FormScreen::onExit();
        profiles::syncActive();
    }
};
AdvLoadForm s_adv;
const char* kBandLbl[5][2] = {{"BC1 above v", "BC1"}, {"BC2 above v", "BC2"}, {"BC3 above v", "BC3"},
                              {"BC4 above v", "BC4"}, {"BC5 below", "BC5"}};
const char* kDsfLbl[6][2] = {{"DSF1 Mach", "DSF1 factor"}, {"DSF2 Mach", "DSF2 factor"}, {"DSF3 Mach", "DSF3 factor"},
                             {"DSF4 Mach", "DSF4 factor"}, {"DSF5 Mach", "DSF5 factor"}, {"DSF6 Mach", "DSF6 factor"}};
const char* kMvLbl[5][2] = {{"MV1 temp", "MV1"}, {"MV2 temp", "MV2"}, {"MV3 temp", "MV3"},
                            {"MV4 temp", "MV4"}, {"MV5 temp", "MV5"}};

Screen* advLoadForm() {
    auto& f = s_adv.form.fields;
    if (f.empty()) {
        ProfileExt& x = g_settings.profileExt;
        f.push_back(Field::integer("BC bands (0=off)", &x.bcN, 0, 5));
        for (int i = 0; i < 5; ++i) {
            f.push_back(Field::num(kBandLbl[i][0], FK::Velocity, &x.bcVel[i], 0, 0, 5000));
            f.push_back(Field::num(kBandLbl[i][1], FK::Plain, &x.bcVal[i], 3, 0, 2));
        }
        f.push_back(Field::integer("DSF points", &x.dsfN, 0, 6));
        for (int i = 0; i < 6; ++i) {
            f.push_back(Field::num(kDsfLbl[i][0], FK::Plain, &x.dsfMach[i], 2, 0, 5));
            f.push_back(Field::num(kDsfLbl[i][1], FK::Plain, &x.dsfFactor[i], 3, 0.3f, 3));
        }
        f.push_back(Field::integer("MV table rows", &x.mvTabN, 0, 5));
        for (int i = 0; i < 5; ++i) {
            f.push_back(Field::num(kMvLbl[i][0], FK::Temp, &x.mvTabK[i], 0, -60, 160));
            f.push_back(Field::num(kMvLbl[i][1], FK::Velocity, &x.mvTabMps[i], 0, 0, 5000));
        }
    }
    return &s_adv;
}

// ---------------------------------------------------------------- tools menu

Screen* truingScreen() { return &s_truing; }
Screen* zeroAssistScreen() { return &s_zeroAssist; }
Screen* zeroConvertScreen() { return &s_zeroConvert; }
Screen* rangefinderScreen() { return &s_rangefinder; }
Screen* leadScreen() { return &s_lead; }
Screen* huntScreen() { return &s_hunt; }
Screen* stabilityScreen() { return &s_stability; }

const char* const kOffOnR[] = {"Off", "On"};
FormScreen s_scopeForm("SCOPE / RETICLE", markDirty);
Screen* scopeForm() {
    auto& f = s_scopeForm.form.fields;
    if (f.empty()) {
        f.push_back(Field::choice("Reticle", &g_settings.reticle, kReticles, 2));
        f.push_back(Field::choice("Second focal pl.", &g_settings.sfp, kOffOnR, 2));
        f.push_back(Field::num("True at mag", FK::Plain, &g_settings.sfpTrueMag, 0, 1, 100));
        f.push_back(Field::num("Current mag", FK::Plain, &g_settings.currentMag, 0, 1, 100));
        f.push_back(Field::integer("Clicks / rev", &g_settings.clicksPerRev, 0, 400));
        f.push_back(Field::num("Max elev (0=off)", FK::Plain, &g_settings.maxElev, 1, 0, 300));
    }
    return &s_scopeForm;
}

const MenuItem kToolItems[] = {
    {"Profiles (f)", bal::profilesScreen},
    {"Targets / stage card (g)", bal::targetsScreen},
    {"Wind: zones, gusts (w)", bal::windScreen},
    {"Reticle holdover (r)", bal::reticleScreen},
    {"Rangefinder (mil/MOA)", rangefinderScreen},
    {"Moving target lead", leadScreen},
    {"Truing: MV / DSF", truingScreen},
    {"Zeroing assistant", zeroAssistScreen},
    {"Zero conversion", zeroConvertScreen},
    {"MPBR / hunting limits", huntScreen},
    {"Stability / twist", stabilityScreen},
    {"Advanced load data", advLoadForm},
    {"Scope / reticle setup", scopeForm},
};
MenuScreen s_tools("BALLISTIC TOOLS", kToolItems, sizeof(kToolItems) / sizeof(kToolItems[0]));

}  // namespace

namespace bal {
Screen* toolsMenu() { return &s_tools; }
Screen* profilesScreen() { return &s_profiles; }
Screen* reticleScreen() { return &s_reticle; }
Screen* targetsScreen() { return &s_targets; }
Screen* windScreen() { return &s_wind; }
}  // namespace bal
