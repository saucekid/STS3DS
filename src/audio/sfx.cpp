#include "audio/sfx.h"
#include "gfx/pace.h"
#include <3ds.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <string>
#include <unordered_map>

namespace sfx {
namespace {

constexpr int kRate = 22050;              // the packer's sample rate (tools/pack_proto.py SFX_RATE)
constexpr int kChannels = 16;                // libGDX's 16 simultaneous sources
constexpr int chOf(int i) { return i < 12 ? 4 + i : 6 + i; }   // channels 4-15 and 18-21: 0-3 are music's, 16 the loop, 17 the ambiance
constexpr int kLoopCh = 16;                  // the one looping sound
float kVolume = 0.5f * 0.5f * 2.0f;  // SOUND_VOLUME * MASTER_VOLUME (0.5 * 0.5 by default), x2 for the 3DS speaker (setGain)
float kMusicVol = 0.5f * 0.5f * 2.0f;
bool g_ok = false;
struct Clip { s16* data = nullptr; u32 samples = 0, used = 0; };   // used: the update it last played at
std::unordered_map<std::string, Clip> g_clips;
ndspWaveBuf g_wave[kChannels];
int g_next = 0;
u32 g_tick = 0;                              // updates so far
// How much sound is kept (all of it is 37 MB: on a New 3DS too, a few hours of play filled the memory with it)
u32 keep() { constexpr u32 M = 1024 * 1024; return pace::small ? (pace::tight() ? M : 2 * M) : pace::low() ? 4 * M : 12 * M; }
bool looping(const Clip& c);

// Lets go of the sounds played longest ago until the rest fit in `most`. Never one that is playing, or was
// a second ago (the DSP may still be reading it).
void trim(u32 most) {
    u32 sum = 0; for (auto& kv : g_clips) sum += kv.second.samples * 2;
    while (sum > most) {
        auto old = g_clips.end();
        for (auto it = g_clips.begin(); it != g_clips.end(); ++it) {
            const Clip& c = it->second;
            if (!c.data || g_tick - c.used < 60 || looping(c) || (old != g_clips.end() && old->second.used <= c.used)) continue;
            bool on = false;
            for (int i = 0; i < kChannels; i++) on |= g_wave[i].data_vaddr == c.data && (g_wave[i].status == NDSP_WBUF_QUEUED || g_wave[i].status == NDSP_WBUF_PLAYING);
            if (!on) old = it;
        }
        if (old == g_clips.end()) return;
        sum -= old->second.samples * 2; linearFree(old->second.data); g_clips.erase(old);
    }
}

const Clip* load(const char* key) {
    auto it = g_clips.find(key);
    if (it != g_clips.end()) { it->second.used = g_tick; return it->second.data ? &it->second : nullptr; }
    trim(keep());
    Clip& c = g_clips[key];
    char path[96]; std::snprintf(path, sizeof path, "romfs:/sfx/%s.pcm", key);
    FILE* f = std::fopen(path, "rb");
    if (!f) return nullptr;
    std::fseek(f, 0, SEEK_END); long n = std::ftell(f); std::fseek(f, 0, SEEK_SET);
    c.data = (s16*)linearAlloc(n); c.used = g_tick;
    if (!c.data) { trim(0); if (!(c.data = (s16*)linearAlloc(n))) { std::fclose(f); g_clips.erase(key); return nullptr; } }   // full: tried again the next time
    if (c.data && std::fread(c.data, 1, n, f) == (size_t)n) { c.samples = (u32)(n / 2); DSP_FlushDataCache(c.data, n); }
    else { if (c.data) linearFree(c.data); c.data = nullptr; }
    std::fclose(f);
    return c.data ? &c : nullptr;
}

} // namespace

bool init() {
    g_ok = R_SUCCEEDED(ndspInit());
    if (!g_ok) return false;
    ndspSetOutputMode(NDSP_OUTPUT_STEREO);
    for (int i = 0; i < kChannels; i++) {
        int ch = chOf(i);
        ndspChnReset(ch);
        ndspChnSetInterp(ch, NDSP_INTERP_LINEAR);
        ndspChnSetFormat(ch, NDSP_FORMAT_MONO_PCM16);
        std::memset(&g_wave[i], 0, sizeof g_wave[i]);
    }
    ndspChnReset(kLoopCh); ndspChnSetInterp(kLoopCh, NDSP_INTERP_LINEAR); ndspChnSetFormat(kLoopCh, NDSP_FORMAT_MONO_PCM16);
    return true;
}

void exit() {
    if (!g_ok) return;
    for (int i = 0; i < kChannels; i++) ndspChnWaveBufClear(chOf(i));
    ndspChnWaveBufClear(kLoopCh);
    ambienceStop();
    ndspExit();
    for (auto& kv : g_clips) if (kv.second.data) linearFree(kv.second.data);
    g_clips.clear();
    g_ok = false;
}

void purge() { trim(0); }

void stop(const char* key) {
    if (!g_ok) return;
    auto it = g_clips.find(key);
    if (it == g_clips.end() || !it->second.data) return;
    for (int i = 0; i < kChannels; i++)
        if (g_wave[i].data_vaddr == it->second.data && ndspChnIsPlaying(chOf(i))) ndspChnWaveBufClear(chOf(i));
}

void play(const char* key, float vol, float pitch) {
    if (!g_ok) return;
    const Clip* c = load(key);
    if (!c) return;
    // a free channel, else the oldest one (round robin)
    int pick = -1;
    for (int i = 0; i < kChannels; i++) { int k = (g_next + i) % kChannels; if (!ndspChnIsPlaying(chOf(k))) { pick = k; break; } }
    if (pick < 0) pick = g_next;
    g_next = (pick + 1) % kChannels;
    int ch = chOf(pick);
    ndspChnWaveBufClear(ch);
    ndspChnSetRate(ch, kRate * pitch);
    float mix[12] = {}; mix[0] = mix[1] = kVolume * vol;
    ndspChnSetMix(ch, mix);
    ndspWaveBuf& w = g_wave[pick];
    std::memset(&w, 0, sizeof w);
    w.data_vaddr = c->data; w.nsamples = c->samples;
    ndspChnWaveBufAdd(ch, &w);
}

// The loop goes out in short pieces of the clip, three queued at a time and re-queued as each finishes (update),
// rather than as one looping buffer: Azahar's DSP made a looping buffer of a long ambience (the menu's 16 s of
// wind) cost a quarter of its speed, every frame. The pieces point into the clip; nothing is copied.
namespace {
constexpr u32 kPiece = 4096; constexpr int kPieces = 3;
ndspWaveBuf g_loopWave[kPieces]; float g_loopVol = 1, g_loopFade = -1; const Clip* g_loopClip = nullptr; u32 g_loopPos = 0;
bool looping(const Clip& c) { return g_loopClip == &c; }
void queuePiece(ndspWaveBuf& w) {
    const u32 n = std::min(kPiece, g_loopClip->samples - g_loopPos);
    std::memset(&w, 0, sizeof w);
    w.data_vaddr = g_loopClip->data + g_loopPos; w.nsamples = n;
    ndspChnWaveBufAdd(kLoopCh, &w);
    g_loopPos += n; if (g_loopPos >= g_loopClip->samples) g_loopPos = 0;
}
}
void loop(const char* key, float vol) {
    if (!g_ok) return;
    const Clip* c = load(key);
    if (!c) return;
    ndspChnWaveBufClear(kLoopCh);
    ndspChnSetRate(kLoopCh, kRate);
    g_loopVol = vol; g_loopFade = -1; loopVolume(1);
    g_loopClip = c; g_loopPos = 0;
    for (auto& w : g_loopWave) queuePiece(w);
}
void ambienceUpdate(float dt);
void loopFadeOut() { if (g_loopClip && g_loopFade < 0) g_loopFade = 5; }
void update() {
    g_tick++;
    ambienceUpdate(1.0f / 60);
    if (!g_ok || !g_loopClip) return;
    if (g_loopFade >= 0) {                       // SoundInfo.update
        g_loopFade -= 1.0f / 60;
        if (g_loopFade <= 0) { stopLoop(); return; }
        const float u = 1 - g_loopFade / 5; loopVolume(1 - u * u * u * (u * (u * 6 - 15) + 10));
    }
    for (auto& w : g_loopWave) if (w.status == NDSP_WBUF_DONE) queuePiece(w);
}
float g_loopV = 1;
void loopVolume(float v) {
    g_loopV = v;
    if (!g_ok) return;
    float mix[12] = {}; mix[0] = mix[1] = kVolume * g_loopVol * v;
    ndspChnSetMix(kLoopCh, mix);
}
namespace {
constexpr int kAmbCh = 17; constexpr u32 kAmbPiece = 4096; constexpr int kAmbPieces = 3;
FILE* g_ambF = nullptr; long g_ambBytes = 0; s16* g_ambBuf = nullptr; ndspWaveBuf g_ambWave[kAmbPieces];
std::string g_ambKey; float g_ambFade = -1, g_ambK = 1;   // seconds of the fade-out left; -1: not fading
void ambMix(float k) { g_ambK = k; float mix[12] = {}; mix[0] = mix[1] = kVolume * k; ndspChnSetMix(kAmbCh, mix); }
void ambQueue(int i) {
    s16* dst = g_ambBuf + i * kAmbPiece; u32 got = 0;
    for (int tries = 0; got < kAmbPiece && tries < 3; tries++) {
        const size_t n = std::fread(dst + got, 2, kAmbPiece - got, g_ambF);
        got += (u32)n;
        if (got < kAmbPiece) { std::clearerr(g_ambF); std::fseek(g_ambF, 0, SEEK_SET); }   // the loop's seam: back to the start
    }
    if (got < kAmbPiece) std::memset(dst + got, 0, (kAmbPiece - got) * 2);   // a failed read: silence, never a stall
    DSP_FlushDataCache(dst, kAmbPiece * 2);
    ndspWaveBuf& w = g_ambWave[i]; std::memset(&w, 0, sizeof w);
    w.data_vaddr = dst; w.nsamples = kAmbPiece;
    ndspChnWaveBufAdd(kAmbCh, &w);
}
}
void ambienceStop() {
    if (g_ok) ndspChnWaveBufClear(kAmbCh);
    if (g_ambF) std::fclose(g_ambF);
    g_ambF = nullptr; g_ambKey.clear(); g_ambFade = -1;
}
void ambience(const char* key) {
    if (!g_ok || !key) return;
    if (g_ambF && g_ambKey == key) { g_ambFade = -1; ambMix(1); return; }
    ambienceStop();
    char path[96]; std::snprintf(path, sizeof path, "romfs:/sfx/%s.pcm", key);
    FILE* f = std::fopen(path, "rb");
    if (!f) return;
    std::fseek(f, 0, SEEK_END); g_ambBytes = std::ftell(f); std::fseek(f, 0, SEEK_SET);
    if (g_ambBytes < 2) { std::fclose(f); return; }
    if (!g_ambBuf) g_ambBuf = (s16*)linearAlloc(kAmbPiece * kAmbPieces * 2);
    if (!g_ambBuf) { std::fclose(f); return; }
    g_ambF = f; g_ambKey = key; g_ambFade = -1;
    ndspChnReset(kAmbCh); ndspChnSetInterp(kAmbCh, NDSP_INTERP_LINEAR); ndspChnSetFormat(kAmbCh, NDSP_FORMAT_MONO_PCM16);
    ndspChnSetRate(kAmbCh, kRate); ambMix(1);
    for (int i = 0; i < kAmbPieces; i++) ambQueue(i);
}
void ambienceFadeOut() { if (g_ambF && g_ambFade < 0) g_ambFade = 5; }
void ambienceUpdate(float dt) {
    if (!g_ok || !g_ambF) return;
    if (g_ambFade >= 0) {
        g_ambFade -= dt;
        if (g_ambFade <= 0) { ambienceStop(); return; }
        const float u = 1 - g_ambFade / 5, f = u * u * u * (u * (u * 6 - 15) + 10);   // Interpolation.fade(1 -> 0)
        ambMix(1 - f);
    }
    for (int i = 0; i < kAmbPieces; i++) if (g_ambWave[i].status == NDSP_WBUF_DONE) ambQueue(i);
}
void setGain(float g) { kVolume = g * 2.0f; loopVolume(g_loopV); if (g_ambF) ambMix(g_ambK); }
void setMusicGain(float g) { kMusicVol = g * 2.0f; }
void playMusicVol(const char* key) { if (kVolume > 0) play(key, kMusicVol / kVolume); else { const float v = kVolume; kVolume = kMusicVol; play(key); kVolume = v; } }
void stopLoop() { if (g_ok) ndspChnWaveBufClear(kLoopCh); g_loopClip = nullptr; g_loopFade = -1; }
void playVar(const char* key, float var) {
    float r = (std::rand() / (float)RAND_MAX) * 2 - 1;
    play(key, 1, 1 + r * var);
}

} // namespace sfx
