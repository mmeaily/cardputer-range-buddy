// Wi-Fi companion: soft AP + small web app. Edit settings/profiles/drills as JSON, download SD
// logs, upload a bullet CSV, set the clock from the browser, and update firmware (OTA).
#include <SD.h>
#include <Update.h>
#include <WebServer.h>
#include <WiFi.h>
#include <esp_random.h>
#include <sys/time.h>

#include "backup.h"
#include "screens.h"
#include "settings.h"
#include "storage.h"

namespace {

WebServer* s_srv = nullptr;
char s_ssid[24] = "";
char s_pass[12] = "";
bool s_restart = false;   // restart when leaving the screen
bool s_otaDone = false;   // restart right away
File s_upFile;

const char kPage[] PROGMEM = R"HTML(<!DOCTYPE html><html><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1"><title>Range Buddy</title>
<style>body{font-family:system-ui,sans-serif;max-width:860px;margin:auto;padding:12px;background:#111;color:#eee}
h1{color:#fa0;font-size:1.4em}h2{font-size:1.1em;color:#fa0;margin-top:1.4em}a{color:#6cf}
textarea{width:100%;height:50vh;background:#000;color:#cfc;font-family:monospace;font-size:12px}
button,input[type=submit]{background:#fa0;border:0;padding:8px 14px;font-weight:bold;cursor:pointer;margin:4px 0}
li{margin:3px 0}#msg{color:#6f6}</style></head><body>
<h1>Range Buddy companion</h1><div id="msg"></div>
<h2>Settings, profiles and drills (JSON)</h2>
<button onclick="load()">Reload from device</button> <button onclick="save()">Save to device</button>
<a href="/backup.json" download="rangebuddy-backup.json">Download</a>
<textarea id="j" spellcheck="false"></textarea>
<h2>SD card files</h2><ul id="files"></ul>
<h2>Upload to SD (/rangebuddy)</h2>
<p>bullets.csv columns: caliber,name,model(G1|G7),bc,grains,diameter_in,length_in,mv_fps</p>
<form method="POST" action="/upload" enctype="multipart/form-data"><input type="file" name="f">
<input type="submit" value="Upload"></form>
<h2>Firmware update</h2>
<form method="POST" action="/update" enctype="multipart/form-data"><input type="file" name="fw" accept=".bin">
<input type="submit" value="Flash firmware"></form>
<script>
const m=t=>document.getElementById('msg').textContent=t;
async function load(){const r=await fetch('/backup.json');document.getElementById('j').value=await r.text();}
async function save(){try{JSON.parse(document.getElementById('j').value)}catch(e){m('JSON error: '+e);return}
const r=await fetch('/backup.json',{method:'POST',body:document.getElementById('j').value});m(await r.text());}
async function files(){const r=await fetch('/files');const l=await r.json();const u=document.getElementById('files');
u.innerHTML='';for(const f of l){const li=document.createElement('li');const a=document.createElement('a');
a.href='/dl?f='+encodeURIComponent(f.n);a.textContent=f.n+' ('+f.s+' B)';li.appendChild(a);u.appendChild(li);}}
fetch('/time',{method:'POST',body:String(Date.now())}).then(r=>r.text()).then(m);
load();files();
</script></body></html>)HTML";

bool safePath(const String& p) {
    return p.startsWith("/rangebuddy/") && p.indexOf("..") < 0;
}

void listDir(String& out, const char* dir) {
    File d = SD.open(dir);
    if (!d || !d.isDirectory()) return;
    for (File f = d.openNextFile(); f; f = d.openNextFile()) {
        String path = String(dir) + "/" + f.name();
        if (f.isDirectory()) {
            listDir(out, path.c_str());
        } else {
            if (out.length() > 1) out += ",";
            out += "{\"n\":\"" + path + "\",\"s\":" + String((unsigned long)f.size()) + "}";
        }
        f.close();
    }
}

void setupRoutes(WebServer& w) {
    // Handlers use s_srv (the same object) so nothing captures the parameter.
    w.on("/", HTTP_GET, []() { s_srv->send_P(200, "text/html", kPage); });
    w.on("/backup.json", HTTP_GET, []() {
        String s;
        backup::toJson(s);
        s_srv->send(200, "application/json", s);
    });
    w.on("/backup.json", HTTP_POST, []() {
        const String body = s_srv->arg("plain");
        String err;
        if (backup::fromJson(body.c_str(), body.length(), &err)) {
            s_srv->send(200, "text/plain", "Saved. Device restarts when you leave the companion screen.");
            s_restart = true;
        } else {
            s_srv->send(400, "text/plain", "Rejected: " + err);
        }
    });
    w.on("/files", HTTP_GET, []() {
        String out = "[";
        if (storage::available()) listDir(out, "/rangebuddy");
        out += "]";
        s_srv->send(200, "application/json", out);
    });
    w.on("/dl", HTTP_GET, []() {
        const String p = s_srv->arg("f");
        if (!storage::available() || !safePath(p) || !SD.exists(p)) {
            s_srv->send(404, "text/plain", "not found");
            return;
        }
        File f = SD.open(p, FILE_READ);
        const String name = p.substring(p.lastIndexOf('/') + 1);
        s_srv->sendHeader("Content-Disposition", "attachment; filename=\"" + name + "\"");
        s_srv->streamFile(f, p.endsWith(".wav") ? "audio/wav" : (p.endsWith(".json") ? "application/json" : "text/csv"));
        f.close();
    });
    w.on("/time", HTTP_POST, []() {
        const double ms = s_srv->arg("plain").toDouble();
        if (ms > 1.6e12) {
            timeval tv;
            tv.tv_sec = (time_t)(ms / 1000.0);
            tv.tv_usec = 0;
            settimeofday(&tv, nullptr);
            s_srv->send(200, "text/plain", "Connected - clock set from this browser.");
        } else {
            s_srv->send(400, "text/plain", "bad time");
        }
    });
    w.on(
        "/upload", HTTP_POST, []() { s_srv->send(200, "text/plain", s_upFile ? "Upload failed" : "Uploaded."); },
        []() {
            HTTPUpload& u = s_srv->upload();
            if (u.status == UPLOAD_FILE_START) {
                String name = u.filename;
                name.replace("/", "_");
                name.replace("\\", "_");
                if (storage::available() && name.length()) s_upFile = SD.open("/rangebuddy/" + name, FILE_WRITE);
            } else if (u.status == UPLOAD_FILE_WRITE) {
                if (s_upFile) s_upFile.write(u.buf, u.currentSize);
            } else if (u.status == UPLOAD_FILE_END || u.status == UPLOAD_FILE_ABORTED) {
                if (s_upFile) s_upFile.close();
                s_upFile = File();
            }
        });
    w.on(
        "/update", HTTP_POST,
        []() {
            const bool ok = !Update.hasError();
            s_srv->send(200, "text/plain", ok ? "Firmware updated. Restarting..." : "Update FAILED");
            if (ok) s_otaDone = true;
        },
        []() {
            HTTPUpload& u = s_srv->upload();
            if (u.status == UPLOAD_FILE_START) {
                Update.begin(UPDATE_SIZE_UNKNOWN);
            } else if (u.status == UPLOAD_FILE_WRITE) {
                Update.write(u.buf, u.currentSize);
            } else if (u.status == UPLOAD_FILE_END) {
                Update.end(true);
            } else if (u.status == UPLOAD_FILE_ABORTED) {
                Update.abort();
            }
        });
    w.onNotFound([]() { s_srv->send(404, "text/plain", "not found"); });
}

class CompanionScreen : public Screen {
public:
    void onEnter() override {
        if (s_srv) return;
        uint8_t mac[6];
        WiFi.macAddress(mac);
        snprintf(s_ssid, sizeof(s_ssid), "RangeBuddy-%02X%02X", mac[4], mac[5]);
        // Fresh 8-digit password each session, shown on screen.
        snprintf(s_pass, sizeof(s_pass), "%08lu", (unsigned long)(esp_random() % 100000000UL));
        WiFi.mode(WIFI_AP);
        WiFi.softAP(s_ssid, s_pass);
        s_srv = new WebServer(80);
        setupRoutes(*s_srv);
        s_srv->begin();
    }
    void onExit() override {
        if (!s_srv) return;
        s_srv->stop();
        delete s_srv;
        s_srv = nullptr;
        WiFi.softAPdisconnect(true);
        WiFi.mode(WIFI_OFF);
        if (s_restart) ESP.restart();
    }
    bool live() const override { return true; }
    void update() override {
        if (s_srv) s_srv->handleClient();
        if (s_otaDone) {   // OTA done: reboot into the new image
            delay(500);
            ESP.restart();
        }
    }
    void onKey(const Key& k) override {
        if (k.esc) app::pop();
    }
    void draw(M5Canvas& c) override {
        int y = drawHeader(c, "WI-FI COMPANION");
        c.setFont(&fonts::Font2);
        c.setTextColor(theme::dim);
        c.drawString("Network", 4, y);
        c.drawString("Password", 4, y + 20);
        c.drawString("Open", 4, y + 40);
        c.setTextColor(theme::accent);
        c.drawString(s_ssid, 80, y);
        c.drawString(s_pass, 80, y + 20);
        c.drawString("http://192.168.4.1", 80, y + 40);
        c.setTextColor(theme::fg);
        char b[40];
        snprintf(b, sizeof(b), "Clients: %d", WiFi.softAPgetStationNum());
        c.drawString(b, 4, y + 62);
        if (s_restart) {
            c.setTextColor(theme::good);
            c.drawString("Changes saved - restart on exit", 4, y + 80);
        }
        drawFooter(c, "` stop Wi-Fi and go back");
    }
    const char* help() const override {
        return "Join the network with the password shown,\n"
               "then open http://192.168.4.1 in a browser.\n"
               "Edit settings/profiles/drills as JSON,\n"
               "download logs/WAVs, upload bullets.csv,\n"
               "flash firmware (.bin). Opening the page\n"
               "sets the device clock for log timestamps.\n"
               "Wi-Fi is off again when you leave.";
    }
};
CompanionScreen s_companion;

}  // namespace

Screen* companionScreen() { return &s_companion; }
