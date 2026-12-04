#include "cli.h"

#include <Arduino.h>
#include <SD.h>
#include <sys/time.h>

#include "audio_hal.h"
#include "backup.h"
#include "ballistics_common.h"
#include "rb_units.h"
#include "settings.h"
#include "storage.h"
#include "ui.h"

namespace cli {

namespace {

// Long enough for a one-line JSON backup.
constexpr size_t kMax = 16384;
String s_line;

void help() {
    Serial.println("Range Buddy " RB_VERSION " commands:");
    Serial.println("  version              firmware and audio engine");
    Serial.println("  backup               print settings/profiles/drills as JSON");
    Serial.println("  restore <json>       apply a one-line JSON backup (restarts)");
    Serial.println("  solve <range_m>      solution with the current profile and environment");
    Serial.println("  dope                 DOPE table for the current settings");
    Serial.println("  ls [dir]             list SD files (default /rangebuddy)");
    Serial.println("  cat <path>           print an SD file");
    Serial.println("  time <unix_seconds>  set the clock for log timestamps");
    Serial.println("  beep                 test beep");
    Serial.println("  key <k> [k...]       press keys: a char, or up down left right enter esc tab del space");
    Serial.println("  shot                 dump the screen: 'SHOT w h' line, then w*h RGB565 big-endian bytes");
    Serial.println("  restart");
}

void solveAt(float r) {
    rb::Solver s = bal::makeSolver();
    const rb::TrajectoryPoint tp = s.solveAt(buildConditions(g_settings.env), r);
    if (tp.rangeM <= 0) {
        Serial.println("range not reached");
        return;
    }
    Serial.printf("range %.1f m: elev %.2f %s, wind %.2f %s, drop %.3f m, v %.1f m/s, tof %.3f s, E %.0f J\n", r,
                  bal::angleOut(tp.elevRad), bal::angleUnit(), bal::angleOut(tp.windRad), bal::angleUnit(), tp.dropM,
                  tp.velocityMps, tp.timeS, tp.energyJ);
}

void listDir(const char* dir) {
    File d = SD.open(dir);
    if (!d || !d.isDirectory()) {
        Serial.println("no such directory");
        return;
    }
    for (File f = d.openNextFile(); f; f = d.openNextFile()) {
        Serial.printf("%s%s  %lu\n", f.name(), f.isDirectory() ? "/" : "", (unsigned long)f.size());
        f.close();
    }
}

void run(String cmd) {
    cmd.trim();
    if (!cmd.length()) return;
    const int sp = cmd.indexOf(' ');
    const String verb = sp < 0 ? cmd : cmd.substring(0, sp);
    String arg = sp < 0 ? String() : cmd.substring(sp + 1);
    arg.trim();

    if (verb == "help" || verb == "?") {
        help();
    } else if (verb == "version") {
        Serial.printf("Range Buddy %s, audio %s%s, SD %s, heap %u\n", RB_VERSION,
                      audio::engine() == audio::Engine::Duplex ? "duplex" : "compat", audio::fellBack() ? " (fallback)" : "",
                      storage::available() ? "ok" : "none", (unsigned)ESP.getFreeHeap());
    } else if (verb == "backup") {
        String s;
        backup::toJson(s);
        Serial.println(s);
    } else if (verb == "restore") {
        String err;
        if (backup::fromJson(arg.c_str(), arg.length(), &err)) {
            Serial.println("restored, restarting");
            delay(200);
            ESP.restart();
        } else {
            Serial.println("error: " + err);
        }
    } else if (verb == "solve") {
        const float r = arg.toFloat();
        if (r > 0) solveAt(r);
        else Serial.println("usage: solve <range_m>");
    } else if (verb == "dope") {
        const Environment& e = g_settings.env;
        for (int i = 0; i < e.dopeRows && i < 60; ++i) solveAt(e.dopeStartM + i * e.dopeStepM);
    } else if (verb == "ls") {
        if (!storage::available()) Serial.println("no SD card");
        else listDir(arg.length() ? arg.c_str() : "/rangebuddy");
    } else if (verb == "cat") {
        if (!storage::available() || !SD.exists(arg)) {
            Serial.println("not found");
            return;
        }
        File f = SD.open(arg, FILE_READ);
        while (f.available()) Serial.write(f.read());
        f.close();
        Serial.println();
    } else if (verb == "time") {
        const long t = arg.toInt();
        if (t > 1600000000L) {
            timeval tv{(time_t)t, 0};
            settimeofday(&tv, nullptr);
            char ts[24];
            storage::timestamp(ts, sizeof(ts));
            Serial.printf("clock set: %s\n", ts);
        } else {
            Serial.println("usage: time <unix_seconds>");
        }
    } else if (verb == "beep") {
        audio::beep((uint16_t)g_settings.timer.beepHz, (uint16_t)g_settings.timer.beepMs, false);
    } else if (verb == "key") {
        int from = 0;
        while (from < (int)arg.length()) {
            int to = arg.indexOf(' ', from);
            if (to < 0) to = arg.length();
            const String t = arg.substring(from, to);
            from = to + 1;
            if (!t.length()) continue;
            Key k;
            if (t == "up") k.up = true;
            else if (t == "down") k.down = true;
            else if (t == "left") k.left = true;
            else if (t == "right") k.right = true;
            else if (t == "enter") k.enter = true;
            else if (t == "esc") k.esc = true;
            else if (t == "tab") k.tab = true;
            else if (t == "del") k.del = true;
            else if (t == "space") k.space = true;
            else if (t.length() == 1) k.ch = t[0];
            else continue;
            app::injectKey(k);
        }
        Serial.println("ok");
    } else if (verb == "shot") {
        M5Canvas* c = app::canvas();
        if (!c || !c->getBuffer()) {
            Serial.println("no frame");
            return;
        }
        const int w = c->width(), h = c->height();
        Serial.printf("SHOT %d %d\n", w, h);
        const uint8_t* p = (const uint8_t*)c->getBuffer();
        const size_t n = (size_t)w * h * 2;
        // USB CDC drops bytes when its TX buffer overflows: wait for room before each chunk.
        size_t i = 0;
        const uint32_t t0 = millis();
        while (i < n && millis() - t0 < 4000) {
            const int room = Serial.availableForWrite();
            if (room < 64) {
                delay(1);
                continue;
            }
            const size_t len = n - i < (size_t)room ? n - i : (size_t)room;
            i += Serial.write(p + i, len);
        }
        Serial.flush();
    } else if (verb == "restart") {
        ESP.restart();
    } else {
        Serial.println("unknown command, type help");
    }
}

}  // namespace

void poll() {
    while (Serial.available()) {
        const char c = (char)Serial.read();
        if (c == '\n' || c == '\r') {
            if (s_line.length()) {
                const String cmd = s_line;
                s_line = "";
                run(cmd);
            }
        } else if (s_line.length() < kMax) {
            s_line += c;
        }
    }
}

}  // namespace cli
