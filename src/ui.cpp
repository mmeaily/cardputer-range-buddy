#include "ui.h"

#include <math.h>
#include <stdlib.h>

#include "rb_units.h"
#include "settings.h"

// ------------------------------------------------------------------ keys

bool readKey(Key& k) {
    auto& kb = M5Cardputer.Keyboard;
    if (!kb.isChange() || !kb.isPressed()) return false;
    const auto& st = kb.keysState();
    k = Key();
    k.fn = st.fn;
    k.enter = st.enter;
    k.del = st.del;
    k.tab = st.tab;
    k.space = st.space;
    for (char c : st.word) {
        if (c == ' ') continue;  // reported via .space
        if (st.fn) {
            // Cardputer arrow cluster: fn + ; . , /   and fn + ` = Esc
            if (c == ';') k.up = true;
            else if (c == '.') k.down = true;
            else if (c == ',') k.left = true;
            else if (c == '/') k.right = true;
            else if (c == '`') k.esc = true;
            else k.ch = c;
        } else if (c == '`') {
            k.esc = true;   // top-left key doubles as Esc
        } else {
            k.ch = c;
            // The arrow keys always navigate. `ch` is kept so a form that is editing a
            // number can still take '.' as a decimal point.
            if (c == ';') { k.up = true; k.bareArrow = true; }
            else if (c == '.') { k.down = true; k.bareArrow = true; }
            else if (c == ',') { k.left = true; k.bareArrow = true; }
            else if (c == '/') { k.right = true; k.bareArrow = true; }
        }
    }
    return k.any();
}

// ------------------------------------------------------------------ theme

namespace theme {
uint16_t bg = TFT_BLACK, fg = TFT_WHITE, dim = 0x8410, accent = 0xFD20, good = 0x07E0, bad = 0xF800, sel = 0x2945;
void apply(int which) {
    if (which == 1) {   // night: everything in reds, low luminance
        bg = TFT_BLACK; fg = 0xC000; dim = 0x6000; accent = 0xFA00; good = 0xFB20; bad = 0xF800; sel = 0x2000;
    } else {
        bg = TFT_BLACK; fg = TFT_WHITE; dim = 0x8410; accent = 0xFD20; good = 0x07E0; bad = 0xF800; sel = 0x2945;
    }
}
}  // namespace theme

// ------------------------------------------------------------------ app stack

namespace app {
namespace {
std::vector<Screen*> s_stack;
bool s_dirty = true;
char s_toast[40] = {0};
uint32_t s_toastUntil = 0;
uint32_t s_lastDraw = 0;
uint32_t s_lastInput = 0;
bool s_dimmed = false;
bool s_lowBatWarned = false;
uint32_t s_lastBatCheck = 0;
const char* s_help = nullptr;   // help overlay text while shown
M5Canvas* s_canvas = nullptr;
Key s_injected[16];
uint8_t s_injHead = 0, s_injTail = 0;

bool popInjected(Key& k) {
    if (s_injHead == s_injTail) return false;
    k = s_injected[s_injTail];
    s_injTail = (s_injTail + 1) % 16;
    return true;
}

void drawHelp(M5Canvas& c, const char* text) {
    c.fillRoundRect(4, 4, 232, 127, 6, theme::sel);
    c.drawRoundRect(4, 4, 232, 127, 6, theme::accent);
    c.setFont(&fonts::Font0);
    c.setTextDatum(top_left);
    c.setTextColor(theme::accent);
    c.drawString("HELP  (any key closes)", 10, 9);
    c.setTextColor(theme::fg);
    int y = 22;
    const char* p = text;
    constexpr int kMaxW = 220;   // inside the box
    while (*p && y < 124) {
        const char* e = strchr(p, '\n');
        size_t len = e ? (size_t)(e - p) : strlen(p);
        // Word-wrap: take the longest prefix that fits, breaking at a space when possible.
        char line[64];
        size_t take = len < sizeof(line) - 1 ? len : sizeof(line) - 1;
        for (;;) {
            memcpy(line, p, take);
            line[take] = 0;
            if (c.textWidth(line) <= kMaxW || take <= 1) break;
            size_t cut = take - 1;
            while (cut > 0 && p[cut] != ' ') --cut;
            take = cut > 0 ? cut : take - 1;
        }
        c.drawString(line, 10, y);
        y += 10;
        if (take < len) {   // continue the same source line, indented
            p += take;
            while (*p == ' ') ++p;
            const char* rest = p;
            len = e ? (size_t)(e - rest) : strlen(rest);
            if (len == 0 && e) p = e + 1;
            continue;
        }
        if (!e) break;
        p = e + 1;
    }
}
}  // namespace

void push(Screen* s) {
    s_stack.push_back(s);
    s->onEnter();
    s_dirty = true;
}
void pop() {
    if (s_stack.size() <= 1) return;
    s_stack.back()->onExit();
    s_stack.pop_back();
    s_stack.back()->onEnter();
    s_dirty = true;
}
void replace(Screen* s) {
    if (!s_stack.empty()) {
        s_stack.back()->onExit();
        s_stack.pop_back();
    }
    push(s);
}
Screen* top() { return s_stack.empty() ? nullptr : s_stack.back(); }
void invalidate() { s_dirty = true; }

void injectKey(const Key& k) {
    const uint8_t next = (s_injHead + 1) % 16;
    if (next == s_injTail) return;   // full
    s_injected[s_injHead] = k;
    s_injHead = next;
}
M5Canvas* canvas() { return s_canvas; }

void setToast(const char* m) {
    strncpy(s_toast, m, sizeof(s_toast) - 1);
    s_toastUntil = millis() + 1500;
    s_dirty = true;
}

void loop(M5Canvas& c) {
    Screen* s = top();
    if (!s) return;
    s_canvas = &c;
    Key k;
    const uint32_t t0 = millis();
    if (readKey(k) || popInjected(k)) {
        s_lastInput = t0;
        if (s_dimmed) {   // first key only wakes the screen
            s_dimmed = false;
            M5Cardputer.Display.setBrightness((uint8_t)g_settings.brightness);
        } else if (s_help) {
            s_help = nullptr;   // any key closes help
        } else if ((k.ch == '?' || (k.fn && k.ch == 'h')) && s->help()) {
            s_help = s->help();
        } else {
            s->onKey(k);
        }
        s_dirty = true;
        s = top();
    }
    s->update();
    const uint32_t now = millis();
    // Auto-dim when idle (never while a live screen such as a running timer is up).
    if (s->live()) s_lastInput = now;
    if (!s_dimmed && g_settings.autoDimSec > 0 && now - s_lastInput > (uint32_t)g_settings.autoDimSec * 1000u) {
        s_dimmed = true;
        M5Cardputer.Display.setBrightness((uint8_t)(g_settings.brightness / 8 + 2));
    }
    // Low battery warning once per boot (below 10 %).
    if (now - s_lastBatCheck > 10000) {
        s_lastBatCheck = now;
        const int bat = M5.Power.getBatteryLevel();
        if (!s_lowBatWarned && bat >= 0 && bat < 10 && !M5.Power.isCharging()) {
            s_lowBatWarned = true;
            setToast("Battery low");
        }
    }
    const bool toastOn = s_toast[0] && now < s_toastUntil;
    if (s_toast[0] && !toastOn) {
        s_toast[0] = 0;
        s_dirty = true;
    }
    if ((s_dirty || s->live() || toastOn) && now - s_lastDraw >= 33) {
        s_lastDraw = now;
        s_dirty = false;
        c.fillScreen(theme::bg);
        s->draw(c);
        if (s_help) drawHelp(c, s_help);
        if (toastOn) {
            c.setFont(&fonts::Font2);
            const int w = c.textWidth(s_toast) + 12;
            const int x = (240 - w) / 2;
            c.fillRoundRect(x, 52, w, 26, 4, theme::accent);
            c.setTextColor(TFT_BLACK);
            c.setTextDatum(middle_center);
            c.drawString(s_toast, 120, 65);
            c.setTextDatum(top_left);
        }
        c.pushSprite(0, 0);
    }
}
}  // namespace app

void toast(const char* msg) { app::setToast(msg); }

int drawHeader(M5Canvas& c, const char* title, const char* right) {
    c.fillRect(0, 0, 240, 16, theme::sel);
    c.setFont(&fonts::Font2);
    c.setTextDatum(top_left);
    char buf[24];
    const int bat = M5.Power.getBatteryLevel();
    if (right) snprintf(buf, sizeof(buf), "%s %d%%", right, bat);
    else snprintf(buf, sizeof(buf), "%d%%", bat);
    // Clip long titles (e.g. load names) so they never run into the right-hand text.
    char t[40];
    snprintf(t, sizeof(t), "%s", title);
    const int maxW = 236 - c.textWidth(buf) - 10;
    size_t len = strlen(t);
    while (len > 1 && c.textWidth(t) > maxW) {
        t[--len] = 0;
        if (len > 1) t[len - 1] = '.';
    }
    c.setTextColor(theme::accent);
    c.drawString(t, 4, 0);
    c.setTextColor(theme::fg);
    c.setTextDatum(top_right);
    c.drawString(buf, 236, 0);
    c.setTextDatum(top_left);
    return 18;
}

// Footer/hint line: Font0 (6 px/char) fits 39 characters. Keep strings within that; as a safety
// net, runs of spaces are squeezed when the text is too wide, and anything still too wide is
// reported once on serial so it can be shortened.
static void drawBottomLine(M5Canvas& c, const char* text) {
    constexpr int kMaxW = 236;
    c.setFont(&fonts::Font0);
    c.setTextDatum(bottom_left);
    if (c.textWidth(text) <= kMaxW) {
        c.drawString(text, 2, 134);
    } else {
        char buf[96];
        size_t n = 0;
        for (const char* p = text; *p && n < sizeof(buf) - 1; ++p)
            if (!(*p == ' ' && n > 0 && buf[n - 1] == ' ')) buf[n++] = *p;
        buf[n] = 0;
        static const char* s_reported = nullptr;
        if (c.textWidth(buf) > kMaxW && s_reported != text) {
            s_reported = text;
            Serial.printf("UI: footer too wide: \"%s\"\n", text);
        }
        c.drawString(buf, 2, 134);
    }
    c.setTextDatum(top_left);
}

void drawHint(M5Canvas& c, const char* text) {
    c.fillRect(0, 125, 240, 10, theme::accent);
    c.setTextColor(TFT_BLACK);
    drawBottomLine(c, text);
}

void drawFooter(M5Canvas& c, const char* text) {
    c.setTextColor(theme::dim);
    drawBottomLine(c, text);
}

// ------------------------------------------------------------------ units

bool hasUnits(FK k) {
    switch (k) {
        case FK::Plain: case FK::Int: case FK::Choice: case FK::MsAsSec: case FK::Percent: case FK::Count:
            return false;
        default:
            return true;
    }
}

bool unitImperial(FK k) {
    const int8_t p = g_settings.unitPref[(int)k];
    if (p == 1) return true;
    if (p == 2) return false;
    return g_settings.imperial != 0;
}

void toggleUnit(FK k) {
    if (!hasUnits(k)) return;
    g_settings.unitPref[(int)k] = unitImperial(k) ? 2 : 1;
}

const char* otherUnitLabel(FK k) {
    toggleUnit(k);
    const char* l = unitLabel(k);
    toggleUnit(k);
    return l;
}

float toDisplay(FK k, float si) {
    const bool imp = unitImperial(k);
    switch (k) {
        case FK::Percent:  return si * 100.0f;
        case FK::RangeLen: return imp ? si / rb::kMetersPerYard : si;
        case FK::SmallLen: return imp ? si / rb::kMetersPerInch : si * 100.0f;
        case FK::Diam:     return imp ? si / rb::kMetersPerInch : si * 1000.0f;
        case FK::Altitude: return imp ? si / rb::kMetersPerFoot : si;
        case FK::Twist:    return imp ? si / rb::kMetersPerInch : si * 1000.0f;
        case FK::Velocity: return imp ? si / rb::kMetersPerFoot : si;
        case FK::Wind:     return imp ? si / rb::kMpsPerMph : si;
        case FK::Mass:     return imp ? si / rb::kKgPerGrain : si * 1000.0f;
        case FK::Temp:     return imp ? rb::kToF(si) : rb::kToC(si);
        case FK::Pressure: return imp ? si / rb::kPaPerInHg : si / rb::kPaPerHpa;
        case FK::TempSens: return imp ? si / rb::kMetersPerFoot * (5.0f / 9.0f) : si;
        default:           return si;
    }
}

float fromDisplay(FK k, float v) {
    const bool imp = unitImperial(k);
    switch (k) {
        case FK::Percent:  return v / 100.0f;
        case FK::RangeLen: return imp ? v * rb::kMetersPerYard : v;
        case FK::SmallLen: return imp ? v * rb::kMetersPerInch : v / 100.0f;
        case FK::Diam:     return imp ? v * rb::kMetersPerInch : v / 1000.0f;
        case FK::Altitude: return imp ? v * rb::kMetersPerFoot : v;
        case FK::Twist:    return imp ? v * rb::kMetersPerInch : v / 1000.0f;
        case FK::Velocity: return imp ? v * rb::kMetersPerFoot : v;
        case FK::Wind:     return imp ? v * rb::kMpsPerMph : v;
        case FK::Mass:     return imp ? v * rb::kKgPerGrain : v / 1000.0f;
        case FK::Temp:     return imp ? rb::fToK(v) : rb::cToK(v);
        case FK::Pressure: return imp ? v * rb::kPaPerInHg : v * rb::kPaPerHpa;
        case FK::TempSens: return imp ? v * rb::kMetersPerFoot * (9.0f / 5.0f) : v;
        default:           return v;
    }
}

const char* unitLabel(FK k) {
    const bool imp = unitImperial(k);
    switch (k) {
        case FK::MsAsSec:  return "s";
        case FK::Percent:  return "%";
        case FK::RangeLen: return imp ? "yd" : "m";
        case FK::SmallLen: return imp ? "in" : "cm";
        case FK::Diam:     return imp ? "in" : "mm";
        case FK::Altitude: return imp ? "ft" : "m";
        case FK::Twist:    return imp ? "in/t" : "mm/t";
        case FK::Velocity: return imp ? "fps" : "m/s";
        case FK::Wind:     return imp ? "mph" : "m/s";
        case FK::Mass:     return imp ? "gr" : "g";
        case FK::Temp:     return imp ? "F" : "C";
        case FK::Pressure: return imp ? "inHg" : "hPa";
        case FK::TempSens: return imp ? "fps/F" : "m/s/C";
        default:           return "";
    }
}

// ------------------------------------------------------------------ form

void FormView::formatValue(const Field& f, char* out, size_t n) const {
    if (f.kind == FK::Choice) {
        const int v = *f.i;
        snprintf(out, n, "%s", (v >= 0 && v < f.nChoices) ? f.choices[v] : "?");
    } else if (f.kind == FK::MsAsSec) {
        snprintf(out, n, "%.2f", *f.i / 1000.0f);
    } else if (f.i) {
        snprintf(out, n, "%ld", (long)*f.i);
    } else {
        snprintf(out, n, "%.*f", f.decimals, toDisplay(f.kind, *f.f));
    }
}

void FormView::beginEdit(const Field& f, bool prefill) {
    editing_ = true;
    pristine_ = prefill;
    editLen_ = 0;
    if (prefill) {
        char buf[24];
        formatValue(f, buf, sizeof(buf));
        for (const char* p = buf; *p && editLen_ < (int)sizeof(edit_) - 1; ++p) edit_[editLen_++] = *p;
    }
}

void FormView::commit(bool& changed) {
    if (!editing_) return;
    editing_ = false;
    if (editLen_ == 0) return;   // emptied buffer = cancel
    edit_[editLen_] = 0;
    editLen_ = 0;
    Field& f = fields[selected];
    char* end = nullptr;
    float v = strtof(edit_, &end);
    if (end == edit_) return;    // nothing numeric typed
    if (v < f.minV) v = f.minV;
    if (v > f.maxV) v = f.maxV;
    if (f.kind == FK::MsAsSec) *f.i = (int32_t)lroundf(v * 1000.0f);
    else if (f.i) *f.i = (int32_t)lroundf(v);
    else *f.f = fromDisplay(f.kind, v);
    changed = true;
}

// Navigation model: the arrow keys (; . , / with or without fn) and Tab always move between
// rows. Enter starts editing with the current value; typing a digit or '-' starts editing with
// a fresh value. While editing, '.' types a decimal point, Del erases, Enter commits, Esc
// cancels, and up/down/Tab commit and move.
bool FormView::handleKey(const Key& k, bool& changed) {
    if (fields.empty()) return false;
    Field& f = fields[selected];
    const int n = (int)fields.size();
    auto move = [&](int d) { selected = (selected + d + n) % n; };

    if (editing_) {
        const bool decimal = k.ch == '.';   // '.' is the down arrow only when not editing
        if (k.ch && (isdigit((unsigned char)k.ch) || k.ch == '-' || decimal)) {
            if (pristine_) editLen_ = 0;   // typing over a prefilled value replaces it
            pristine_ = false;
            if (editLen_ < (int)sizeof(edit_) - 1) edit_[editLen_++] = k.ch;
            return true;
        }
        if (k.del) {
            pristine_ = false;
            if (editLen_ > 0) --editLen_;
            return true;
        }
        if (k.tab && hasUnits(f.kind) && f.f) {
            // Switch this field's unit. A prefilled value is converted so it keeps its
            // meaning; digits the user typed stay as typed, now read in the new unit.
            if (pristine_) {
                edit_[editLen_] = 0;
                const float si = fromDisplay(f.kind, strtof(edit_, nullptr));
                toggleUnit(f.kind);
                char buf[24];
                snprintf(buf, sizeof(buf), "%.*f", f.decimals, toDisplay(f.kind, si));
                editLen_ = 0;
                for (const char* p = buf; *p && editLen_ < (int)sizeof(edit_) - 1; ++p) edit_[editLen_++] = *p;
            } else {
                toggleUnit(f.kind);
            }
            return true;
        }
        if (k.esc) {
            cancelEdit();
            return true;
        }
        if (k.enter) {
            commit(changed);
            return true;
        }
        if (k.up || (k.down && !k.bareArrow) || k.tab) {
            commit(changed);
            move(k.up ? -1 : 1);
            return true;
        }
        return true;   // swallow everything else (letters, left/right) while editing
    }

    if (k.up || k.down || k.tab) {
        move(k.up ? -1 : 1);
        return true;
    }
    if (f.kind == FK::Choice) {
        if (k.enter || k.space || k.right || k.left) {
            const int d = k.left ? -1 : 1;
            *f.i = (*f.i + d + f.nChoices) % f.nChoices;
            changed = true;
            return true;
        }
        return false;
    }
    if (k.enter) {
        beginEdit(f, true);
        return true;
    }
    if (k.ch && (isdigit((unsigned char)k.ch) || k.ch == '-')) {
        beginEdit(f, false);
        edit_[editLen_++] = k.ch;
        return true;
    }
    return false;
}

const char* FormView::editHint() const {
    if (!editing_ || fields.empty()) return nullptr;
    const Field& f = fields[selected];
    if (!hasUnits(f.kind) || !f.f) return nullptr;
    snprintf(hint_, sizeof(hint_), "TAB: enter in %s instead of %s", otherUnitLabel(f.kind), unitLabel(f.kind));
    return hint_;
}

void FormView::draw(M5Canvas& c, int x, int y, int w, int h, int rowH) {
    const int rows = h / rowH;
    if (selected < scroll) scroll = selected;
    if (selected >= scroll + rows) scroll = selected - rows + 1;
    c.setFont(&fonts::Font2);
    char val[24];
    for (int r = 0; r < rows && scroll + r < (int)fields.size(); ++r) {
        const int i = scroll + r;
        const Field& f = fields[i];
        const int yy = y + r * rowH;
        const bool isSel = i == selected;
        if (isSel) c.fillRect(x, yy, w, rowH, theme::sel);
        c.setTextDatum(top_left);
        c.setTextColor(isSel ? theme::accent : theme::dim);
        c.drawString(f.label, x + 2, yy);
        if (isSel && editing_) {
            edit_[editLen_] = 0;
            snprintf(val, sizeof(val), "%s_", edit_);
            c.setTextColor(theme::good);
        } else {
            formatValue(f, val, sizeof(val));
            c.setTextColor(theme::fg);
        }
        const char* u = unitLabel(f.kind);
        c.setTextDatum(top_right);
        const int uw = u[0] ? 36 : 0;
        c.drawString(val, x + w - uw - 2, yy);
        if (u[0]) {
            c.setTextColor(theme::dim);
            c.setTextDatum(top_left);
            c.drawString(u, x + w - uw + 2, yy);
        }
    }
    c.setTextDatum(top_left);
    // scrollbar
    if ((int)fields.size() > rows) {
        const int bh = h * rows / (int)fields.size();
        const int by = y + (h - bh) * scroll / ((int)fields.size() - rows);
        c.fillRect(x + w - 2, by, 2, bh, theme::dim);
    }
}

void FormScreen::onKey(const Key& k) {
    bool changed = false;
    if (form.handleKey(k, changed)) {
        if (changed && onChange_) onChange_();
        return;
    }
    if (k.esc) app::pop();
}

void FormScreen::onExit() {
    form.cancelEdit();
    settingsSave();
}

void FormScreen::draw(M5Canvas& c) {
    const int y = drawHeader(c, title_);
    form.draw(c, 0, y, 240, 135 - y - 10);
    const char* hint = form.editHint();
    if (hint) drawHint(c, hint);
    else if (form.editing()) drawFooter(c, "ENT save DEL erase `:cancel ;:save+up");
    else drawFooter(c, ";. move  ENT/type: edit  `:back");
}

// ------------------------------------------------------------------ text input

void TextInputScreen::open(const char* title, const char* initial, size_t maxLen, void (*onDone)(const char*)) {
    title_ = title;
    max_ = maxLen < sizeof(buf_) - 1 ? maxLen : sizeof(buf_) - 1;
    strncpy(buf_, initial ? initial : "", max_);
    buf_[max_] = 0;
    len_ = strlen(buf_);
    onDone_ = onDone;
}

void TextInputScreen::onKey(const Key& k) {
    if (k.esc) { app::pop(); return; }
    if (k.enter) {
        void (*cb)(const char*) = onDone_;
        static char out[48];
        strncpy(out, buf_, sizeof(out));
        app::pop();
        if (cb) cb(out);
        return;
    }
    if (k.del) {
        if (len_) buf_[--len_] = 0;
        app::invalidate();
        return;
    }
    char ch = k.space ? ' ' : k.ch;
    if (ch >= 32 && ch < 127 && len_ < max_) {
        buf_[len_++] = ch;
        buf_[len_] = 0;
        app::invalidate();
    }
}

void TextInputScreen::draw(M5Canvas& c) {
    drawHeader(c, title_);
    c.setFont(&fonts::Font4);
    c.setTextDatum(top_left);
    c.drawRect(4, 44, 232, 34, theme::accent);
    // show the tail if the text is wider than the box
    const char* shown = buf_;
    while (*shown && c.textWidth(shown) > 220) ++shown;
    c.setTextColor(theme::fg);
    c.drawString(shown, 10, 50);
    const int cx = 10 + c.textWidth(shown);
    if ((millis() / 500) % 2 == 0) c.fillRect(cx + 1, 50, 2, 24, theme::accent);
    c.setFont(&fonts::Font2);
    c.setTextColor(theme::dim);
    char b[24];
    snprintf(b, sizeof(b), "%u/%u", (unsigned)len_, (unsigned)max_);
    c.drawString(b, 6, 84);
    drawFooter(c, "ENT ok  DEL erase  ` cancel");
}

TextInputScreen& textInput() {
    static TextInputScreen s;
    return s;
}

// ------------------------------------------------------------------ menu / confirm

void MenuScreen::onKey(const Key& k) {
    if (k.esc) { app::pop(); return; }
    if (k.down) sel_ = (sel_ + 1) % n_;
    if (k.up) sel_ = (sel_ + n_ - 1) % n_;
    int pick = -1;
    if (k.enter || k.space || k.right) pick = sel_;
    if (k.ch >= '1' && k.ch <= '9' && k.ch - '1' < n_ && !k.bareArrow) pick = k.ch - '1';
    if (pick >= 0) {
        sel_ = pick;
        if (items_[pick].screen) app::push(items_[pick].screen());
        else if (items_[pick].action) items_[pick].action();
    }
    app::invalidate();
}

void MenuScreen::draw(M5Canvas& c) {
    int y = drawHeader(c, title_);
    c.setFont(&fonts::Font2);
    const int rows = 6;
    int top = sel_ - rows + 1;
    if (top < 0) top = 0;
    for (int r = 0; r < rows && top + r < n_; ++r) {
        const int i = top + r;
        if (i == sel_) c.fillRect(0, y - 1, 240, 17, theme::sel);
        char b[48];
        snprintf(b, sizeof(b), "%d  %s", i + 1, items_[i].label);
        c.setTextColor(i == sel_ ? theme::accent : theme::fg);
        c.drawString(b, 6, y);
        if (items_[i].screen) {
            c.setTextColor(theme::dim);
            c.drawString(">", 228, y);
        }
        y += 17;
    }
    drawFooter(c, "arrows/1-9 select  ENT open  ` back");
}

namespace {
class ConfirmScreen : public Screen {
public:
    const char* q = "";
    void (*yes)() = nullptr;
    void onKey(const Key& k) override {
        void (*cb)() = yes;
        app::pop();
        if ((k.ch == 'y' || k.ch == 'Y') && cb) cb();
    }
    void draw(M5Canvas& c) override {
        drawHeader(c, "CONFIRM");
        c.setFont(&fonts::Font2);
        c.setTextColor(theme::fg);
        c.setTextDatum(middle_center);
        c.drawString(q, 120, 55);
        c.setTextColor(theme::accent);
        c.drawString("y = yes   any other key = no", 120, 85);
        c.setTextDatum(top_left);
    }
};
ConfirmScreen s_confirm;
}  // namespace

void confirm(const char* question, void (*onYes)()) {
    s_confirm.q = question;
    s_confirm.yes = onYes;
    app::push(&s_confirm);
}

const char* FormScreen::help() const {
    return "Arrows (; . , /) move between fields\n"
           "ENTER edit the value, ENTER again to save\n"
           "Type a digit or - to start a new value\n"
           "Choices: ENTER or left/right cycles\n"
           "TAB while editing: switch imperial/metric\n"
           "DEL erase a digit, ` cancel / back\n"
           "Values are saved when you leave";
}

const char* MenuScreen::help() const {
    return "Arrows move, ENTER or right opens\n"
           "1-9 jump straight to an item\n"
           "` goes back";
}
