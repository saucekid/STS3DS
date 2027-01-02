#include "updater.h"
#include <3ds.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#ifndef VERSION
#define VERSION "0.0.0"
#endif
namespace updater {
namespace {
constexpr char AT[] = "https://github.com/saucekid/STS3DS/releases/latest/download/", TEMP[] = "sdmc:/3ds/sts3ds/update.tmp";
std::atomic<int> st{OFF}, err{net::NONE};
char newest_[16] = "", note_[140] = "", url_[200] = ""; u32 size_ = 0; u8 sha_[32];
int number(const char* s) { int a = 0, b = 0, c = 0; return std::sscanf(s, "%d.%d.%d", &a, &b, &c) == 3 ? a * 10000 + b * 100 + c : -1; }
// The version of the installed update title, as its TMD has it (tools/words.py's stamp); 0 without one.
int placed() {
    u64 me = 0; AM_TitleEntry t = {}; if (R_FAILED(APT_GetProgramID(&me)) || R_FAILED(amInit())) return 0;
    me |= 0xEull << 32; const Result r = AM_GetTitleInfo(MEDIATYPE_SD, 1, &me, &t); amExit(); return R_SUCCEEDED(r) ? t.version : 0;
}
int stamp(const char* s) { int a = 0, b = 0, c = 0; return std::sscanf(s, "%d.%d.%d", &a, &b, &c) == 3 ? (a * 10 + b) * 1024 + c + (a * 10 + b == 11 ? 8 : 0) : 1 << 30; }
u64 layout() {                                    // how this game's art is packed (tools/words.py)
    u64 v = 0; if (FILE* f = std::fopen("romfs:/words.bin", "rb")) { if (std::fseek(f, 24, SEEK_SET) || std::fread(&v, 1, 8, f) != 8) v = 0; std::fclose(f); } return v;
}
void lookJob(void*) {
    std::string t; const net::Error e = net::text(net::address(AT, "sts3ds-update.txt").c_str(), t, 4096);
    std::remove(TEMP);
    if (e != net::NONE || t.compare(0, 16, "sts3ds update 1\n")) { st = SAME; return; }      // nobody asked: no word about it
    unsigned long long lay = 0; bool have = false;
    for (size_t p = 0; p < t.size();) {
        const size_t q = t.find('\n', p); const std::string l = t.substr(p, q - p); p = q + 1; char h[65];
        if (!l.compare(0, 8, "version ")) std::snprintf(newest_, sizeof newest_, "%s", l.c_str() + 8);
        else if (!l.compare(0, 5, "note ")) { const size_t n = std::strlen(note_); std::snprintf(note_ + n, sizeof note_ - n, "%s%s", n ? "\n" : "", l.c_str() + 5); }
        else if (!l.compare(0, 7, "layout ")) lay = std::strtoull(l.c_str() + 7, nullptr, 16);
        else if (!l.compare(0, 4, "cia ")) { unsigned long z = 0; have = std::sscanf(l.c_str(), "cia %lu %64s %199s", &z, h, url_) == 3 && z && z < (16u << 20) && std::strlen(h) == 64 && net::hex(h, sha_, 32); size_ = z; }
    }
    st = number(newest_) <= number(VERSION) || !have ? SAME : layout() != lay ? REBUILD : placed() >= stamp(newest_) ? WAITS : NEWER;
}
bool ours() {                                     // the update of this very title
    u8 h[0x20], id[8] = {}; u64 me = 0, it = 0; FILE* f = std::fopen(TEMP, "rb"); if (!f) return false;
    auto w = [&](int k) { return (u32)h[k] | (u32)h[k + 1] << 8 | (u32)h[k + 2] << 16 | (u32)h[k + 3] << 24; }; auto up = [](u32 n) { return (n + 63) & ~63u; };
    const bool ok = std::fread(h, 1, sizeof h, f) == sizeof h && !std::fseek(f, up(w(0)) + up(w(8)) + up(w(12)) + 0x18C, SEEK_SET) && std::fread(id, 1, 8, f) == 8; std::fclose(f);
    for (u8 b : id) it = it << 8 | b;
    return ok && R_SUCCEEDED(APT_GetProgramID(&me)) && it == (me | 0xEull << 32);
}
bool install() {
    FILE* f = std::fopen(TEMP, "rb"); u8* b = (u8*)std::malloc(0x10000); Handle to = 0; Result r = f && b ? amInit() : -1; const bool am = R_SUCCEEDED(r);
    if (am) r = AM_StartCiaInstall(MEDIATYPE_SD, &to);
    if (R_SUCCEEDED(r)) {
        u64 at = 0; size_t k;
        while (R_SUCCEEDED(r) && (k = std::fread(b, 1, 0x10000, f)) > 0) { u32 put = 0; r = FSFILE_Write(to, &put, at, b, k, FS_WRITE_FLUSH); if (R_SUCCEEDED(r) && put != k) r = -1; at += k; net::permille = (int)(at * 1000 / size_); }
        if (R_SUCCEEDED(r) && at != size_) r = -1;
        if (R_FAILED(r)) AM_CancelCIAInstall(to); else r = AM_FinishCiaInstall(to);
    }
    if (am) amExit();
    if (f) std::fclose(f);
    std::free(b); return R_SUCCEEDED(r);
}
void getJob(void*) {
    const std::string u = net::address("", ""); const char* n = std::strrchr(url_, '/');
    net::Error e = net::file(u.empty() ? url_ : (u + (n ? n + 1 : "")).c_str(), TEMP, size_, sha_);
    if (e == net::NONE) { if (!ours()) e = net::REFUSED; else { st = PLACING; if (!install()) e = net::REFUSED; } }
    std::remove(TEMP); err = e; st = e == net::NONE ? DONE : FAILED;
}
}
State state() { return (State)st.load(); }
void look() { if (st != OFF || envIsHomebrew()) return; if (net::run(lookJob, nullptr)) st = LOOKING; }
void get() { if (st != NEWER && st != FAILED) return; const int was = st; st = GETTING; if (!net::run(getJob, nullptr)) st = was; }
const char* newest() { return newest_; }
const char* note() { return note_; }
net::Error why() { return (net::Error)err.load(); }
uint32_t size() { return size_; }
void tend() {
    static bool awake = false, held = false; const bool a = st == GETTING || st == PLACING, h = st == PLACING;
    if (a != awake) { awake = a; aptSetSleepAllowed(!a); }
    if (h != held) { held = h; aptSetHomeAllowed(!h); }
}
void restart() { aptSetSleepAllowed(true); aptSetHomeAllowed(true); if (!envIsHomebrew()) aptSetChainloaderToSelf(); }
}
