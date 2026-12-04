#include "storage.h"

#include <SD.h>
#include <SPI.h>
#include <time.h>

#include "rb_units.h"

namespace storage {

namespace {
// Cardputer / Cardputer-ADV microSD wiring
constexpr int kSck = 40, kMiso = 39, kMosi = 14, kCs = 12;
bool s_ok = false;
const char* kDir = "/rangebuddy";
}  // namespace

bool begin() {
    SPI.begin(kSck, kMiso, kMosi, kCs);
    s_ok = SD.begin(kCs, SPI, 20000000);
    if (s_ok && !SD.exists(kDir)) SD.mkdir(kDir);
    return s_ok;
}

bool available() { return s_ok; }

void timestamp(char* out, size_t n) {
    const time_t t = time(nullptr);
    if (t < 1600000000) {   // clock not set (no RTC; set from the companion page or CLI)
        if (n) out[0] = 0;
        return;
    }
    struct tm tmv;
    localtime_r(&t, &tmv);
    strftime(out, n, "%Y-%m-%dT%H:%M:%S", &tmv);
}

int16_t* loadWav(const char* path, uint32_t& n, uint32_t& rate, float maxSec) {
    n = 0;
    if (!s_ok || !SD.exists(path)) return nullptr;
    File f = SD.open(path, FILE_READ);
    if (!f) return nullptr;
    uint8_t h[12];
    if (f.read(h, 12) != 12 || memcmp(h, "RIFF", 4) || memcmp(h + 8, "WAVE", 4)) {
        f.close();
        return nullptr;
    }
    uint16_t fmt = 0, ch = 0, bits = 0;
    rate = 0;
    int16_t* out = nullptr;
    while (f.available() >= 8) {
        uint8_t c[8];
        f.read(c, 8);
        const uint32_t len = c[4] | (c[5] << 8) | (c[6] << 16) | ((uint32_t)c[7] << 24);
        if (!memcmp(c, "fmt ", 4)) {
            uint8_t b[16];
            f.read(b, 16);
            fmt = b[0] | (b[1] << 8);
            ch = b[2] | (b[3] << 8);
            rate = b[4] | (b[5] << 8) | (b[6] << 16) | ((uint32_t)b[7] << 24);
            bits = b[14] | (b[15] << 8);
            if (len > 16) f.seek(f.position() + len - 16);
        } else if (!memcmp(c, "data", 4)) {
            if (fmt != 1 || bits != 16 || ch < 1 || ch > 2 || rate < 4000 || rate > 48000) break;
            uint32_t frames = len / (2u * ch);
            const uint32_t cap = (uint32_t)(maxSec * rate);
            if (frames > cap) frames = cap;
            out = (int16_t*)malloc(frames * 2);
            if (!out) break;
            for (uint32_t i = 0; i < frames; ++i) {
                int16_t s[2] = {0, 0};
                f.read((uint8_t*)s, 2 * ch);
                out[i] = s[0];
            }
            n = frames;
            break;
        } else {
            f.seek(f.position() + len + (len & 1));
        }
    }
    f.close();
    return out;
}

size_t loadBullets(rb::CustomBullet* out, size_t max) {
    if (!s_ok) return 0;
    File f = SD.open("/rangebuddy/bullets.csv", FILE_READ);
    if (!f) return 0;
    size_t n = 0;
    char line[160];
    while (f.available() && n < max) {
        const size_t len = f.readBytesUntil('\n', line, sizeof(line) - 1);
        line[len] = 0;
        if (rb::parseBulletCsv(line, out[n])) ++n;
    }
    f.close();
    return n;
}

bool logString(uint32_t session, uint32_t stringNo, const char* mode, const rb::ShotString& s) {
    if (!s_ok || s.count() == 0) return false;
    const char* path = "/rangebuddy/strings.csv";
    const bool fresh = !SD.exists(path);
    File f = SD.open(path, FILE_APPEND);
    if (!f) return false;
    if (fresh) f.println("session,string,mode,shot,time_s,split_s,timestamp");
    char ts[24];
    timestamp(ts, sizeof(ts));
    for (size_t i = 0; i < s.count(); ++i) {
        f.printf("%lu,%lu,%s,%u,%.3f,%.3f,%s\n", (unsigned long)session, (unsigned long)stringNo, mode,
                 (unsigned)(i + 1), s.at(i) / 1e6, s.split(i) / 1e6, ts);
    }
    f.close();
    return true;
}

bool wavPath(char* out, size_t n, uint32_t session, uint32_t stringNo) {
    if (!s_ok) return false;
    if (!SD.exists("/rangebuddy/wav")) SD.mkdir("/rangebuddy/wav");
    snprintf(out, n, "/rangebuddy/wav/s%03lu_%03lu.wav", (unsigned long)session, (unsigned long)stringNo);
    return true;
}

bool logDrill(const char* name, const char* scoring, float rawTimeS, float finalTimeS, float points, float hf) {
    if (!s_ok) return false;
    const char* path = "/rangebuddy/drills.csv";
    const bool fresh = !SD.exists(path);
    File f = SD.open(path, FILE_APPEND);
    if (!f) return false;
    if (fresh) f.println("drill,scoring,raw_time_s,final_time_s,points,hit_factor,timestamp");
    char ts[24];
    timestamp(ts, sizeof(ts));
    f.printf("%s,%s,%.3f,%.3f,%.1f,%.4f,%s\n", name, scoring, rawTimeS, finalTimeS, points, hf, ts);
    f.close();
    return true;
}

bool saveDope(const rb::TrajectoryPoint* pts, size_t n, bool imperial, bool moa) {
    if (!s_ok) return false;
    File f = SD.open("/rangebuddy/dope.csv", FILE_WRITE);
    if (!f) return false;
    f.printf("range_%s,elev_%s,wind_%s,drop_%s,velocity_%s,energy_%s,tof_s\n", imperial ? "yd" : "m",
             moa ? "moa" : "mil", moa ? "moa" : "mil", imperial ? "in" : "cm", imperial ? "fps" : "mps",
             imperial ? "ftlbf" : "J");
    for (size_t i = 0; i < n; ++i) {
        const rb::TrajectoryPoint& p = pts[i];
        const float r = imperial ? p.rangeM / rb::kMetersPerYard : p.rangeM;
        const float e = moa ? rb::radToMoa(p.elevRad) : rb::radToMil(p.elevRad);
        const float w = moa ? rb::radToMoa(p.windRad) : rb::radToMil(p.windRad);
        const float d = imperial ? p.dropM / rb::kMetersPerInch : p.dropM * 100.0f;
        const float v = imperial ? p.velocityMps / rb::kMetersPerFoot : p.velocityMps;
        const float en = imperial ? p.energyJ / rb::kJoulePerFtLbf : p.energyJ;
        f.printf("%.0f,%.2f,%.2f,%.1f,%.0f,%.0f,%.3f\n", r, e, w, d, v, en, p.timeS);
    }
    f.close();
    return true;
}

}  // namespace storage
