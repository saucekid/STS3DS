#include "audio/music.h"
#include <3ds.h>
#include <tremor/ivorbisfile.h>
#include <cstdio>
#include <cstring>
#include <string>
#include <algorithm>

namespace music {
namespace {

// The game's default MUSIC_VOLUME * MASTER_VOLUME (0.5 * 0.5), x2 for the 3DS speaker as the sounds are
float kVolume = 0.5f * 0.5f * 2.0f;   // setGain
constexpr int kSlots = 4, kBufs = 3, kBufSamples = 4096;   // per buffer, per channel
constexpr int kFirstCh = 0;                                 // channels 0-3 (sfx uses 8 and up)

float fadeI(float a, float b, float t) { t = t < 0 ? 0 : t > 1 ? 1 : t; return a + (b - a) * (t * t * t * (t * (t * 6 - 15) + 10)); }   // Interpolation.fade

struct Track {
    // state shared with the decoder thread (guarded by g_lock)
    bool used = false, open = false, loop = true, ended = false;
    FILE* f = nullptr; OggVorbis_File vf{}; int channels = 2; long rate = 44100;
    s16* pcm = nullptr; ndspWaveBuf wave[kBufs]{};
    // MainMusic / TempMusic (main thread)
    bool temp = false, fadingOut = false, silenced = false, isDone = false;
    float vol = 0, fadeTimer = 0, fadeTime = 4, fadeOutStart = 0, silenceTimer = 0, silenceTime = 4, silenceStart = 0;
};
Track g_t[kSlots];
LightLock g_lock;
Thread g_thread = nullptr;
volatile bool g_run = false;
bool g_ok = false;
std::string g_precached;   // precacheTempBgm's key: TempMusic(key, fast, loop, precache) waits for playPrecached

int ch(int slot) { return kFirstCh + slot; }

// Decodes into one buffer; at the end it loops (or stops). Called with g_lock held.
bool fill(Track& t, ndspWaveBuf& w) {
    s16* out = w.data_pcm16; long want = kBufSamples * t.channels * 2, got = 0;
    while (got < want) {
        int bs;
        long n = ov_read(&t.vf, (char*)out + got, (int)(want - got), &bs);
        if (n > 0) { got += n; continue; }
        if (n == 0 && t.loop) { ov_pcm_seek(&t.vf, 0); continue; }
        if (n < 0) continue;   // a hole in the data: skip it
        break;
    }
    if (got == 0) { t.ended = true; return false; }
    w.nsamples = (u32)(got / (2 * t.channels));
    DSP_FlushDataCache(out, got);
    ndspChnWaveBufAdd(ch((int)(&t - g_t)), &w);
    return true;
}

void decoder(void*) {
    while (g_run) {
        LightLock_Lock(&g_lock);
        for (Track& t : g_t) {
            if (!t.open || t.ended) continue;
            for (auto& w : t.wave)
                if (w.status == NDSP_WBUF_DONE || w.status == NDSP_WBUF_FREE) { if (!fill(t, w)) break; }
        }
        LightLock_Unlock(&g_lock);
        svcSleepThread(8 * 1000 * 1000);
    }
}

void closeTrack(Track& t) {
    LightLock_Lock(&g_lock);
    if (t.open) {
        ndspChnWaveBufClear(ch((int)(&t - g_t)));
        ov_clear(&t.vf);   // closes the file
        t.f = nullptr;
    }
    if (t.pcm) { linearFree(t.pcm); t.pcm = nullptr; }
    t = Track();
    LightLock_Unlock(&g_lock);
}

std::string songFile(const char* key) {   // TempMusic.getSong
    static const struct { const char* k; const char* f; } kTemp[] = {
        {"SHOP", "STS_Merchant_NewMix_v1"}, {"SHRINE", "STS_Shrine_NewMix_v1"}, {"MINDBLOOM", "STS_Boss1MindBloom_v1"},
        {"BOSS_BOTTOM", "STS_Boss1_NewMix_v1"}, {"BOSS_CITY", "STS_Boss2_NewMix_v1"}, {"BOSS_BEYOND", "STS_Boss3_NewMix_v1"},
        {"BOSS_ENDING", "STS_Boss4_v6"}, {"ELITE", "STS_EliteBoss_NewMix_v1"}, {"CREDITS", "STS_Credits_v5"}};
    for (auto& e : kTemp) if (!std::strcmp(e.k, key)) return e.f;
    std::string s = key;
    if (s.size() > 4 && s.compare(s.size() - 4, 4, ".ogg") == 0) s.resize(s.size() - 4);
    return s;
}

Track* start(const char* file, bool temp, bool loop) {
    if (!g_ok) return nullptr;
    int slot = -1;
    for (int i = 0; i < kSlots; i++) if (!g_t[i].used) { slot = i; break; }
    if (slot < 0) return nullptr;
    char path[128]; std::snprintf(path, sizeof path, "romfs:/music/%s.ogg", file);
    FILE* f = std::fopen(path, "rb");
    if (!f) return nullptr;
    Track& t = g_t[slot];
    LightLock_Lock(&g_lock);
    t = Track(); t.used = true; t.temp = temp; t.loop = loop; t.f = f;
    if (ov_open(f, &t.vf, nullptr, 0) != 0) { std::fclose(f); t = Track(); LightLock_Unlock(&g_lock); return nullptr; }
    vorbis_info* vi = ov_info(&t.vf, -1);
    t.channels = vi->channels; t.rate = vi->rate;
    t.pcm = (s16*)linearAlloc(kBufs * kBufSamples * t.channels * sizeof(s16));
    int c = ch(slot);
    ndspChnReset(c);
    ndspChnSetInterp(c, NDSP_INTERP_LINEAR);
    ndspChnSetRate(c, (float)t.rate);
    ndspChnSetFormat(c, t.channels == 2 ? NDSP_FORMAT_STEREO_PCM16 : NDSP_FORMAT_MONO_PCM16);
    float mix[12] = {0}; ndspChnSetMix(c, mix);
    for (int i = 0; i < kBufs; i++) {
        t.wave[i] = ndspWaveBuf{}; t.wave[i].data_pcm16 = t.pcm + i * kBufSamples * t.channels; t.wave[i].status = NDSP_WBUF_FREE;
    }
    t.open = true;
    LightLock_Unlock(&g_lock);
    return &t;
}

void setVolume(int slot, float v) {
    float mix[12] = {0}; mix[0] = mix[1] = v * kVolume;
    ndspChnSetMix(ch(slot), mix);
}

void silence(Track& t, float time) { t.silenced = true; t.silenceTimer = t.silenceTime = time; t.silenceStart = t.vol; }
void fadeOut(Track& t) { t.fadingOut = true; t.fadeOutStart = t.vol; t.fadeTimer = 4; }

} // namespace

void setGain(float g) { kVolume = g * 2.0f; }   // the tracks pick it up in update

bool init() {
    LightLock_Init(&g_lock);
    g_ok = true;   // ndsp is started by sfx::init
    g_run = true;
    s32 prio = 0x30; svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
    // On the New 3DS's spare core, so that decoding a stretch (several ms) does not hold up the frame it falls in; where
    // that core is refused, on the game's own as before.
    bool isNew = false; APT_CheckNew3DS(&isNew);
    if (isNew) g_thread = threadCreate(decoder, nullptr, 32 * 1024, prio - 1, 2, false);
    // An Old 3DS has only the system's core beside the game's (never ask it for core 2): a share of that one
    else if (R_SUCCEEDED(APT_SetAppCpuTimeLimit(30))) g_thread = threadCreate(decoder, nullptr, 32 * 1024, prio - 1, 1, false);
    if (!g_thread) g_thread = threadCreate(decoder, nullptr, 32 * 1024, prio - 1, -2, false);
    if (!g_thread) { g_run = false; g_ok = false; }
    return g_ok;
}

void exit() {
    if (!g_ok) return;
    g_run = false;
    threadJoin(g_thread, U64_MAX); threadFree(g_thread); g_thread = nullptr;
    for (auto& t : g_t) if (t.used) closeTrack(t);
    g_ok = false;
}

bool drained(const Track& t) { for (auto& w : t.wave) if (w.status == NDSP_WBUF_QUEUED || w.status == NDSP_WBUF_PLAYING) return false; return true; }

void update(float dt) {
    for (int i = 0; i < kSlots; i++) {
        Track& t = g_t[i];
        if (!t.used) continue;
        if (!t.temp) {                                       // MainMusic.update
            if (!t.fadingOut) {
                if (!t.silenced) { t.fadeTimer = std::max(0.0f, t.fadeTimer - dt); t.vol = fadeI(0, 1, 1 - t.fadeTimer / 4); }
                else { t.silenceTimer = std::max(0.0f, t.silenceTimer - dt); t.vol = fadeI(t.silenceStart, 0, 1 - t.silenceTimer / t.silenceTime); }
            } else if (!t.silenced) {
                t.fadeTimer -= dt;
                if (t.fadeTimer < 0) t.isDone = true; else t.vol = fadeI(t.fadeOutStart, 0, 1 - t.fadeTimer / 4);
            } else {                                         // silenced first (a boss room), then let go: the original keeps it
                t.silenceTimer = std::max(0.0f, t.silenceTimer - dt);   // running unheard; here it gives its slot back
                t.vol = fadeI(t.silenceStart, 0, 1 - t.silenceTimer / t.silenceTime);
                if (t.silenceTimer <= 0) t.isDone = true;
            }
        } else {                                             // TempMusic.update
            if (t.ended && drained(t)) { if (t.fadingOut || !t.loop) t.isDone = true; }   // !isPlaying: the last buffers played out
            else if (!t.fadingOut) {
                if (!t.silenced) { t.fadeTimer = std::max(0.0f, t.fadeTimer - dt); t.vol = fadeI(0, 1, 1 - t.fadeTimer / t.fadeTime); }
                else { t.silenceTimer = std::max(0.0f, t.silenceTimer - dt); t.vol = fadeI(t.silenceStart, 0, 1 - t.silenceTimer / t.silenceTime); }
            } else {
                t.fadeTimer -= dt;
                if (t.fadeTimer < 0) t.isDone = true; else t.vol = fadeI(t.fadeOutStart, 0, 1 - t.fadeTimer / 4);
            }
        }
        if (t.isDone) { closeTrack(t); continue; }
        setVolume(i, t.vol);
    }
}

void changeBGM(const char* file) {   // MainMusic(key): fadeTimer 4, looping
    if (Track* t = start(file, false, true)) t->fadeTimer = 4;
}
void fadeOutBGM() { for (auto& t : g_t) if (t.used && !t.temp && !t.fadingOut) fadeOut(t); }
void silenceBGM() { for (auto& t : g_t) if (t.used && !t.temp) silence(t, 4); }
void silenceBGMInstantly() { for (auto& t : g_t) if (t.used && !t.temp) silence(t, 0.25f); }
void unsilenceBGM() { for (auto& t : g_t) if (t.used && !t.temp && t.silenced) { t.silenced = false; t.fadeTimer = 4; } }

void playTempBGM(const char* key) {
    if (!key) return;
    if (Track* t = start(songFile(key).c_str(), true, true)) { t->fadeTimer = t->fadeTime = 4; }
    silenceBGM();
}
void dispose() { if (g_ok) for (auto& t : g_t) if (t.used) closeTrack(t); g_precached.clear(); }   // MusicMaster.dispose
void playTempBgmInstantly(const char* key, bool loop) {
    if (!key) return;
    if (Track* t = start(songFile(key).c_str(), true, loop)) { t->fadeTimer = t->fadeTime = 0.25f; }
    silenceBGMInstantly();
}
void precacheTempBgm(const char* key) { if (key) g_precached = key; }
void playPrecachedTempBgm() { if (!g_precached.empty()) { std::string k = g_precached; g_precached.clear(); playTempBgmInstantly(k.c_str()); } }
void justFadeOutTempBGM() {
    g_precached.clear();   // a precached track goes with the temp tracks
    for (auto& t : g_t) if (t.used && t.temp && !t.fadingOut) fadeOut(t);
}
void fadeOutTempBGM() { justFadeOutTempBGM(); unsilenceBGM(); }
void silenceTempBgmInstantly() {
    for (auto& t : g_t) if (t.used && t.temp) { t.fadingOut = true; t.fadeOutStart = 0; }   // isFadingOut alone: fadeTimer is what the fade-in left, so a track already up ends at once
}

} // namespace music
