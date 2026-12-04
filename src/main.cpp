// Range Buddy — shot timer + ballistic calculator for the M5Stack Cardputer-ADV.
#include <M5Cardputer.h>
#include <driver/gpio.h>

#include "audio_hal.h"
#include "cli.h"
#include "screens.h"
#include "settings.h"
#include "storage.h"
#include "ui.h"

static M5Canvas s_canvas(&M5Cardputer.Display);

// The ADV keyboard (TCA8418) signals events on GPIO 11, and M5Cardputer only reads the
// keyboard after an edge on that pin. The TCA8418 is not reset with the ESP32, so if an edge
// is missed (e.g. events pending across a reset), INT stays low and the keyboard looks dead.
// If INT has been low for a while, briefly switch the pin to a level interrupt: the library's
// ISR fires, and it drains the FIFO normally (no key events are lost).
static void keyboardWatchdog() {
    constexpr gpio_num_t kInt = GPIO_NUM_11;
    static uint32_t lowSince = 0;
    if (gpio_get_level(kInt) != 0) {
        lowSince = 0;
        return;
    }
    const uint32_t now = millis();
    if (lowSince == 0) {
        lowSince = now;
    } else if (now - lowSince > 200) {
        gpio_set_intr_type(kInt, GPIO_INTR_LOW_LEVEL);
        delayMicroseconds(50);
        gpio_set_intr_type(kInt, GPIO_INTR_ANYEDGE);
        lowSince = now;
    }
}

void setup() {
    auto cfg = M5.config();
    Serial.begin(115200);   // USB CDC: serial CLI (cli.cpp)
    M5Cardputer.begin(cfg, true);
    Serial.println("Range Buddy boot");
    // Newer M5GFX already applies the panel's rotation offset (rotation 0 = landscape), while
    // older versions needed setRotation(1). Pick whichever rotation gives landscape.
    if (M5Cardputer.Display.width() < M5Cardputer.Display.height()) {
        M5Cardputer.Display.setRotation(M5Cardputer.Display.getRotation() ^ 1);
    }

    settingsLoad();
    M5Cardputer.Display.setBrightness((uint8_t)g_settings.brightness);
    theme::apply(g_settings.theme);

    s_canvas.setColorDepth(16);
    s_canvas.createSprite(M5Cardputer.Display.width(), M5Cardputer.Display.height());

    storage::begin();
    audio::begin(g_settings.audioEngine == 1 ? audio::Engine::Compat : audio::Engine::Duplex);

    app::push(homeScreen());
    enableLoopWDT();   // a hung UI loop resets with a backtrace instead of freezing
    Serial.println("Range Buddy ready");
}

void loop() {
    {
        audio::I2CGuard bus;   // keyboard reads share the bus with the audio task
        keyboardWatchdog();
        M5Cardputer.update();
    }
    app::loop(s_canvas);
    cli::poll();
    delay(1);
}
