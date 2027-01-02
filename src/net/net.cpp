#include "net.h"
#include <3ds.h>
#include <algorithm>
#include <curl/curl.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <malloc.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/statvfs.h>
#include <unistd.h>
#include "release_key.h"
#include "signature.h"
namespace net {
std::atomic<int> permille{0};
namespace {
constexpr u32 ROOM = 0x80000;
Thread g_th = nullptr; std::atomic<bool> g_busy{false}, g_stop{false}; u32* g_room = nullptr;
struct Task { void (*job)(void*); void* arg; } g_task;
bool open() {
    g_room = (u32*)memalign(0x1000, ROOM); if (!g_room) return false;
    if (R_FAILED(sslcInit(0))) { std::free(g_room); return false; }          // the random numbers come from there
    if (R_FAILED(socInit(g_room, ROOM))) { sslcExit(); std::free(g_room); return false; }
    if (curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK) { socExit(); sslcExit(); std::free(g_room); return false; }
    return true;
}
std::atomic<bool> g_open{false};
void work(void*) {
    for (int k = 0; k < 80 && !wifi() && !g_stop; k++) svcSleepThread(100'000'000);      // it may still be coming up
    g_open = open(); g_task.job(g_task.arg);
    if (g_open) { curl_global_cleanup(); socExit(); sslcExit(); std::free(g_room); g_open = false; }
    g_busy = false;
}
struct Load { CURL* c; std::string* text; size_t most; FILE* f; u32 size, had; bool wrong, card, first, none = false; };      // none: the server says there is no such file
size_t take(char* p, size_t one, size_t k, void* to) {
    Load& l = *(Load*)to; k *= one; long st = 0; curl_easy_getinfo(l.c, CURLINFO_RESPONSE_CODE, &st);
    if (l.text) { if (st != 200 || l.text->size() + k > l.most) return 0; l.text->append(p, k); return k; }
    if (l.first && l.had && st == 200) { if (std::fseek(l.f, 0, SEEK_SET)) return 0; l.had = 0; }      // it would not go on from the middle
    l.first = false;
    if ((st != 200 && st != 206) || k > l.size - l.had) { l.wrong = st == 200 || st == 206; return 0; }
    if (std::fwrite(p, 1, k, l.f) != k) { l.card = true; return 0; }
    l.had += k; permille = (int)((u64)l.had * 1000 / l.size); return k;
}
bool fetch(const char* url, Load& l) {
    CURL* c = l.c = curl_easy_init(); if (!c) return false;
    l.first = true;
#if defined(STS3DS_DEV)
    const char* safe = "http,https";
#else
    const char* safe = "https";
#endif
    curl_easy_setopt(c, CURLOPT_URL, url); curl_easy_setopt(c, CURLOPT_PROTOCOLS_STR, safe); curl_easy_setopt(c, CURLOPT_REDIR_PROTOCOLS_STR, safe);
    curl_easy_setopt(c, CURLOPT_USERAGENT, "sts3ds"); curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L); curl_easy_setopt(c, CURLOPT_MAXREDIRS, 5L); curl_easy_setopt(c, CURLOPT_FAILONERROR, 1L);
    // Who answers is not asked: the console has no list of authorities, and its clock is often wrong. What counts is the list's signature,
    // and the list has each file's checksum.
    curl_easy_setopt(c, CURLOPT_SSL_VERIFYPEER, 0L); curl_easy_setopt(c, CURLOPT_SSL_VERIFYHOST, 0L);
    curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 30L); curl_easy_setopt(c, CURLOPT_HTTP_VERSION, (long)CURL_HTTP_VERSION_1_1);
    curl_easy_setopt(c, CURLOPT_LOW_SPEED_LIMIT, 512L); curl_easy_setopt(c, CURLOPT_LOW_SPEED_TIME, 20L); curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
    // 48 K: with 64 and more a console's connections break during the greeting
    curl_easy_setopt(c, CURLOPT_SOCKOPTFUNCTION, +[](void*, curl_socket_t s, curlsocktype) { int n = 0xC000; setsockopt(s, SOL_SOCKET, SO_RCVBUF, &n, sizeof n); return (int)CURL_SOCKOPT_OK; });
    curl_easy_setopt(c, CURLOPT_NOPROGRESS, 0L); curl_easy_setopt(c, CURLOPT_XFERINFOFUNCTION, +[](void*, curl_off_t, curl_off_t, curl_off_t, curl_off_t) { return (int)g_stop; });
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, take); curl_easy_setopt(c, CURLOPT_WRITEDATA, &l);
    if (l.had) curl_easy_setopt(c, CURLOPT_RESUME_FROM_LARGE, (curl_off_t)l.had);
    const CURLcode k = curl_easy_perform(c); long st = 0; curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &st); l.none = st == 404; curl_easy_cleanup(c);
#if defined(STS3DS_DEV)
    if (FILE* f = std::fopen("sdmc:/sts3ds_net.txt", "a")) { std::fprintf(f, "%s: curl %d %s, %lu bytes\n", url, (int)k, curl_easy_strerror(k), (unsigned long)(l.text ? l.text->size() : l.had)); std::fclose(f); }
#endif
    return k == CURLE_OK;
}
void nap() { for (int k = 0; k < 20 && !g_stop; k++) svcSleepThread(100'000'000); }
}
bool wifi() { u32 to = 0; if (R_FAILED(acInit())) return true; const Result r = ACU_GetWifiStatus(&to); acExit(); return R_FAILED(r) || to; }
bool busy() { return g_busy; }
bool stopping() { return g_stop; }
bool run(void (*job)(void*), void* arg) {
    if (g_busy || g_stop) return false;
    if (g_th) { threadJoin(g_th, U64_MAX); threadFree(g_th); g_th = nullptr; }
    g_busy = true; permille = 0; g_task = {job, arg};
    s32 p = 0x30; svcGetThreadPriority(&p, CUR_THREAD_HANDLE); bool isNew = false; APT_CheckNew3DS(&isNew);
    if (isNew) g_th = threadCreate(work, nullptr, 0x18000, std::min<s32>(0x3F, p + 1), 2, false);      // a core nothing else uses, where it is let in
    if (!g_th) g_th = threadCreate(work, nullptr, 0x18000, std::min<s32>(0x3F, p + 1), -2, false);
    if (!g_th) g_busy = false;
    return g_th;
}
void stop() { g_stop = true; if (g_th && R_SUCCEEDED(threadJoin(g_th, 40'000'000'000))) { threadFree(g_th); g_th = nullptr; } }
std::string address(const char* real, const char* name) {
#if defined(STS3DS_DEV)
    if (FILE* f = std::fopen("sdmc:/sts3ds_local.txt", "rb")) { std::fclose(f); return std::string("http://127.0.0.1:8123/") + name; }
#endif
    return std::string(real) + name;
}
bool hex(const char* s, uint8_t* out, int bytes) {
    auto d = [](char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; };
    for (int k = 0; k < bytes; k++) { const int a = d(s[2 * k]), b = a < 0 ? -1 : d(s[2 * k + 1]); if (b < 0) return false; out[k] = (uint8_t)(a << 4 | b); }
    return true;
}
Error text(const char* url, std::string& out, size_t most) {
    if (!wifi()) return NO_WIFI;
    if (!g_open) return NO_ANSWER;
    bool got = false;
    for (int go = 0; go < 3 && !got && !g_stop; go++) { if (go) nap(); out.clear(); Load l = {nullptr, &out, most, nullptr, 0, 0, false, false, true}; got = fetch(url, l); if (l.none) break; }
    if (!got) return NO_ANSWER;
    constexpr size_t L = 5 + 2 * KEY + 1;                        // "sign ", the digits, the line's end
    uint8_t sign[KEY]; const size_t n = out.size();
    if (n <= L || out[n - 1] != '\n' || out[n - L - 1] != '\n' || out.compare(n - L, 5, "sign ") || !hex(out.data() + n - L + 5, sign, KEY) || !signedBy(OURS, out.data(), n - L, sign)) return DAMAGED;
    out.resize(n - L); return NONE;
}
Error file(const char* url, const char* path, uint32_t size, const uint8_t (&sha)[32]) {
    if (!wifi()) return NO_WIFI;
    if (!g_open) return NO_ANSWER;
    struct statvfs s; if (!statvfs("sdmc:/", &s) && (u64)s.f_bavail * s.f_frsize < (u64)size * 2 + 0x400000) return NO_SPACE;
    FILE* f = std::fopen(path, "wb"); if (!f) return CARD;
    std::setvbuf(f, nullptr, _IOFBF, 0x8000); permille = 0;
    Load l = {nullptr, nullptr, 0, f, size, 0, false, false, true};
    for (int go = 0; go < 5 && l.had < size && !l.wrong && !l.card && !l.none && !g_stop; go++) { if (go) nap(); fetch(url, l); }      // it goes on where the line broke
    bool card = l.card || std::fflush(f); card = std::fclose(f) || card;
    Error e = card ? CARD : l.wrong ? DAMAGED : l.had < size ? BROKEN : NONE;
    if (e == NONE) {                                             // what counts is what lies on the card
        u8* b = (u8*)std::malloc(0x8000); f = std::fopen(path, "rb"); Sha256 h; u32 n = 0; size_t k; u8 is[32];
        if (b && f) { std::setvbuf(f, nullptr, _IONBF, 0); while ((k = std::fread(b, 1, 0x8000, f)) > 0) { h.add(b, k); n += k; } }
        if (f) std::fclose(f);
        std::free(b); h.end(is); if (n != size || std::memcmp(is, sha, 32)) e = DAMAGED;
    }
    if (e != NONE) std::remove(path);
    return e;
}
}
// curl's poll() too comes through here (-Wl,--wrap=poll): the network service answers one call at a time and turns down a poll() without
// sockets, so it is only asked for the state of things and the waiting is done out here.
extern "C" {
int __real_poll(pollfd* p, nfds_t n, int ms);
int __wrap_poll(pollfd* p, nfds_t n, int ms) {
    if (!n) { if (ms > 0) svcSleepThread((s64)ms * 1'000'000); return 0; }
    const u64 t0 = osGetTime();
    for (;;) {
        const int k = __real_poll(p, n, 0); const s64 t = (s64)(osGetTime() - t0);
        if (k || !ms || (ms > 0 && t >= ms)) return k;
        s64 w = t < 5 ? 1 : t < 50 ? 5 : 20; if (ms > 0 && w > ms - t) w = ms - t;
        svcSleepThread(w * 1'000'000);
    }
}
}
