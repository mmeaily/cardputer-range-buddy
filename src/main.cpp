// Range Buddy — shot timer + ballistic calculator for the M5Stack Cardputer-ADV.
#include <M5Cardputer.h>

#include "audio_hal.h"
#include "cli.h"
#include "screens.h"
#include "settings.h"
#include "storage.h"
#include "ui.h"

static M5Canvas s_canvas(&M5Cardputer.Display);

void setup() {
    auto cfg = M5.config();
    M5Cardputer.begin(cfg, true);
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
}

void loop() {
    M5Cardputer.update();
    app::loop(s_canvas);
    cli::poll();
    delay(1);
}
