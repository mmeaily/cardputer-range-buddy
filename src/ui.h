// Minimal UI framework: key decoding, a screen stack, theme and a unit-aware form widget.
#pragma once
#include <M5Cardputer.h>

#include <vector>

// ------------------------------------------------------------------ keys
struct Key {
    char ch = 0;          // printable character (no fn), 0 if none
    bool enter = false, del = false, esc = false, tab = false, space = false;
    bool up = false, down = false, left = false, right = false;
    bool fn = false;
    bool bareArrow = false;  // arrow came from a plain ; . , / key (ch is still set)
    bool any() const { return ch || enter || del || esc || tab || space || up || down || left || right; }
};
// Poll the keyboard; returns true and fills `k` on a new key press.
bool readKey(Key& k);

// ------------------------------------------------------------------ theme
// Runtime colours so the night (red) theme can swap them.
namespace theme {
extern uint16_t bg, fg, dim, accent, good, bad, sel;
void apply(int which);   // 0 = day, 1 = night (red, preserves dark adaptation)
}  // namespace theme

// ------------------------------------------------------------------ screens
class Screen {
public:
    virtual ~Screen() = default;
    virtual void onEnter() {}
    virtual void onExit() {}
    virtual void onKey(const Key& k) = 0;
    virtual void update() {}
    virtual void draw(M5Canvas& c) = 0;
    // Redraw continuously (e.g. a running timer) instead of only after input.
    virtual bool live() const { return false; }
    // Help text for the ? overlay: lines separated by newline characters, or nullptr.
    virtual const char* help() const { return nullptr; }
};

namespace app {
void push(Screen* s);
void pop();
void replace(Screen* s);
Screen* top();
void invalidate();
void loop(M5Canvas& c);
// Remote control from the serial CLI (`key`, `shot`): queue a key press as if typed, and
// access the frame buffer last drawn.
void injectKey(const Key& k);
M5Canvas* canvas();
}  // namespace app

// Draw a title bar with the battery level at the right. Returns the y below it.
int drawHeader(M5Canvas& c, const char* title, const char* right = nullptr);
void drawFooter(M5Canvas& c, const char* text);
void drawHint(M5Canvas& c, const char* text);   // highlighted footer, e.g. unit hint
void toast(const char* msg);   // brief message drawn over the current screen

// ------------------------------------------------------------------ units & form
enum class FK : uint8_t {
    Plain, Int, Choice, MsAsSec, Percent,
    RangeLen,   // yd | m
    SmallLen,   // in | cm
    Diam,       // in | mm
    Altitude,   // ft | m
    Twist,      // in | mm (per turn)
    Velocity,   // fps | m/s
    Wind,       // mph | m/s
    Mass,       // gr | g
    Temp,       // F | C
    Pressure,   // inHg | hPa
    TempSens,   // fps/F | m/s/C
    Count
};
static_assert((int)FK::Count <= 16, "Settings::unitPref holds 16 kinds");

// True if this kind has an imperial/metric choice.
bool hasUnits(FK k);
// Effective unit system for a kind: its own preference, else the global setting.
bool unitImperial(FK k);
// Flip a kind's preferred unit (persisted in Settings::unitPref).
void toggleUnit(FK k);
// Unit label of the *other* system, for hints.
const char* otherUnitLabel(FK k);
float toDisplay(FK k, float si);
float fromDisplay(FK k, float v);
const char* unitLabel(FK k);

struct Field {
    const char* label;
    FK kind;
    float* f = nullptr;
    int32_t* i = nullptr;
    uint8_t decimals = 0;
    const char* const* choices = nullptr;  // for Choice
    uint8_t nChoices = 0;
    float minV = -1e9f, maxV = 1e9f;       // in display units

    static Field num(const char* l, FK k, float* p, uint8_t dec, float mn = -1e9f, float mx = 1e9f) {
        Field f{l, k}; f.f = p; f.decimals = dec; f.minV = mn; f.maxV = mx; return f;
    }
    static Field integer(const char* l, int32_t* p, float mn, float mx, FK k = FK::Int, uint8_t dec = 0) {
        Field f{l, k}; f.i = p; f.minV = mn; f.maxV = mx; f.decimals = dec; return f;
    }
    static Field choice(const char* l, int32_t* p, const char* const* ch, uint8_t n) {
        Field f{l, FK::Choice}; f.i = p; f.choices = ch; f.nChoices = n; return f;
    }
};

class FormView {
public:
    std::vector<Field> fields;
    int selected = 0;
    int scroll = 0;

    // Returns true if the key was consumed. Sets `changed` when a value was committed.
    bool handleKey(const Key& k, bool& changed);
    void draw(M5Canvas& c, int x, int y, int w, int h, int rowH = 16);
    void formatValue(const Field& f, char* out, size_t n) const;
    bool editing() const { return editing_; }
    // Hint for the footer while editing (e.g. "TAB: enter in m"), or nullptr.
    const char* editHint() const;
    void cancelEdit() { editing_ = false; editLen_ = 0; }

private:
    void commit(bool& changed);
    void beginEdit(const Field& f, bool prefill);
    char edit_[16] = {0};
    int editLen_ = 0;
    bool editing_ = false;
    bool pristine_ = false;   // buffer still holds the prefilled value, untouched
    mutable char hint_[40] = {0};
};

// A full-screen form; calls onChange after every committed edit.
class FormScreen : public Screen {
public:
    FormScreen(const char* title, void (*onChange)() = nullptr) : title_(title), onChange_(onChange) {}
    FormView form;
    void onKey(const Key& k) override;
    void draw(M5Canvas& c) override;
    void onExit() override;
    const char* help() const override;
private:
    const char* title_;
    void (*onChange_)();
};

// ------------------------------------------------------------------ text input
// Single-line text editor. Enter accepts (calls onDone with the text), Esc cancels.
class TextInputScreen : public Screen {
public:
    void open(const char* title, const char* initial, size_t maxLen, void (*onDone)(const char*));
    void onKey(const Key& k) override;
    bool live() const override { return true; }   // cursor blink
    void draw(M5Canvas& c) override;
private:
    const char* title_ = "";
    char buf_[48] = {0};
    size_t len_ = 0, max_ = 0;
    void (*onDone_)(const char*) = nullptr;
};
// Shared instance: textInput().open(...) then app::push(&textInput()).
TextInputScreen& textInput();

// ------------------------------------------------------------------ menu / confirm
struct MenuItem {
    const char* label;
    Screen* (*screen)() = nullptr;   // push this screen...
    void (*action)() = nullptr;      // ...or run this
};
class MenuScreen : public Screen {
public:
    MenuScreen(const char* title, const MenuItem* items, int n) : title_(title), items_(items), n_(n) {}
    void onKey(const Key& k) override;
    void draw(M5Canvas& c) override;
    const char* help() const override;
private:
    const char* title_;
    const MenuItem* items_;
    int n_;
    int sel_ = 0;
};

// "Are you sure?" screen: y / Enter runs onYes, anything else cancels.
void confirm(const char* question, void (*onYes)());

// Firmware version string.
#define RB_VERSION "0.5.0"
