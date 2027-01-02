// Only in the update CIA (make update): a program without the game's words, which puts them back as it starts, from the
// installed game's own romfs:/words.bin (tools/words.py). tools/make_update.py cuts them out and fills g_blanks: where
// each goes, by its text's hash. Runs before every other constructor (libctru is up by then: __appInit comes first).
// Its own texts are char arrays in .data: the cut only looks in .rodata, so they are never blanked themselves.
#include <3ds.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {
struct Blanks { char magic[8]; u32 texts, holes, tables, stamp; u64 layout, check; };   // then u64 hash[texts], u32 at[holes], u32 table[tables][2], u16 text[holes]
struct Words { char magic[8]; u32 version, count, stamp, size; u64 layout; u8 key[32]; };   // then {u64 hash; u32 off, len}[count], the texts
struct Entry { u64 hash; u32 off, len; };
}
extern "C" __attribute__((used, section(".data.blanks"), aligned(8))) u8 g_blanks[96 << 10] = {'S', 'T', 'S', 'B', 'L', 'A', 'N', 'K'};

namespace {
// SHA-256, for the card and relic tables' lock (tools/builder/template.py: lock)
void sha256(const u8* in, u32 n, u8* out) {      // n < 56: one block
    static u32 K[64], H0[8]; static bool ready = false;
    if (!ready) {                                // the first 64 primes' roots, as the standard has them
        ready = true; int k = 0;
        for (u32 p = 2; k < 64; p++) {
            bool prime = true; for (u32 d = 2; d * d <= p; d++) if (p % d == 0) { prime = false; break; }
            if (!prime) continue;
            auto frac = [&](int root) {          // the 32 bits after the point, by bisection in whole numbers
                u64 lo = 0, hi = 1ull << 37;     // root(p) * 2^32 < 2^37 for p <= 311
                while (hi - lo > 1) {
                    const u64 m = (lo + hi) / 2; unsigned long long a = m; bool over;
                    u64 h = 0, l = 1; for (int i = 0; i < root; i++) {   // (h:l) *= a, 128 bits
                        const u64 l0 = (l & 0xFFFFFFFF) * (a & 0xFFFFFFFF), l1 = (l >> 32) * (a & 0xFFFFFFFF), l2 = (l & 0xFFFFFFFF) * (a >> 32), l3 = (l >> 32) * (a >> 32);
                        const u64 mid = (l0 >> 32) + (l1 & 0xFFFFFFFF) + (l2 & 0xFFFFFFFF); const u64 nl = (l0 & 0xFFFFFFFF) | (mid << 32), nh = l3 + (l1 >> 32) + (l2 >> 32) + (mid >> 32);
                        h = h * a + nh; l = nl;
                    }
                    const int sh = 32 * root - 64; over = h > ((u64)p << sh) || (h == ((u64)p << sh) && l > 0);   // against p * 2^(32 root)
                    if (over) hi = m; else lo = m;
                }
                return (u32)lo;
            };
            if (k < 8) H0[k] = frac(2);
            K[k++] = frac(3);
        }
    }
    u8 b[64] = {}; std::memcpy(b, in, n); b[n] = 0x80; b[62] = (u8)(n * 8 >> 8); b[63] = (u8)(n * 8);
    u32 w[64], s[8]; std::memcpy(s, H0, 32);
    auto r = [](u32 x, int c) { return x >> c | x << (32 - c); };
    for (int i = 0; i < 16; i++) w[i] = b[4 * i] << 24 | b[4 * i + 1] << 16 | b[4 * i + 2] << 8 | b[4 * i + 3];
    for (int i = 16; i < 64; i++) w[i] = w[i - 16] + (r(w[i - 15], 7) ^ r(w[i - 15], 18) ^ w[i - 15] >> 3) + w[i - 7] + (r(w[i - 2], 17) ^ r(w[i - 2], 19) ^ w[i - 2] >> 10);
    for (int i = 0; i < 64; i++) {
        const u32 t1 = s[7] + (r(s[4], 6) ^ r(s[4], 11) ^ r(s[4], 25)) + ((s[4] & s[5]) ^ (~s[4] & s[6])) + K[i] + w[i], t2 = (r(s[0], 2) ^ r(s[0], 13) ^ r(s[0], 22)) + ((s[0] & s[1]) ^ (s[0] & s[2]) ^ (s[1] & s[2]));
        for (int q = 7; q > 0; q--) s[q] = s[q - 1];
        s[4] += t1; s[0] = t1 + t2;
    }
    for (int i = 0; i < 8; i++) { const u32 v = s[i] + H0[i]; out[4 * i] = v >> 24; out[4 * i + 1] = v >> 16; out[4 * i + 2] = v >> 8; out[4 * i + 3] = v; }
}
u64 fnv(u64 h, const u8* p, u32 n) { while (n--) h = (h ^ *p++) * 1099511628211ull; return h; }

[[noreturn]] void stop(const char* why) {        // nothing else can run without its words
    gfxInitDefault(); consoleInit(GFX_TOP, nullptr); std::fputs(why, stdout);
    while (aptMainLoop()) { hidScanInput(); if (hidKeysDown() & KEY_START) break; gfxFlushBuffers(); gfxSwapBuffers(); gspWaitForVBlank(); }
    gfxExit(); std::exit(0);
}
char kOld[] = "\n\n  This update needs a newer full game.\n\n  Build the game once more with the newest\n  STS3DS Builder and install it. Updates\n  like this one will work from then on.\n\n  Your saves are kept.\n\n  START: close";
char kNewer[] = "\n\n  The installed game is newer than this\n  update.\n\n  Delete the update in FBI (Titles), or\n  install the latest one.\n\n  Your saves are kept.\n\n  START: close";
char kBroken[] = "\n\n  The update doesn't fit the installed game.\n\n  Build the game once more with the newest\n  STS3DS Builder, or install the update\n  again.\n\n  Your saves are kept.\n\n  START: close";
char kFile[] = "romfs:/words.bin", kMode[] = "rb";

__attribute__((constructor(101))) void fillBlanks() {
    const Blanks& b = *(const Blanks*)g_blanks; const u64* hash = (const u64*)(g_blanks + sizeof b); const u32* at = (const u32*)(hash + b.texts); const u32* tab = at + b.holes; const u16* text = (const u16*)(tab + 2 * b.tables);
    if (R_FAILED(romfsInit())) stop(kOld);
    FILE* f = std::fopen(kFile, kMode); if (!f) stop(kOld);
    std::fseek(f, 0, SEEK_END); const long n = std::ftell(f); std::rewind(f);
    u8* d = (u8*)std::malloc(n > 0 ? n : 1); const bool got = d && n > (long)sizeof(Words) && std::fread(d, 1, n, f) == (size_t)n; std::fclose(f); romfsExit();
    const Words& w = *(const Words*)d;
    if (!got || w.version != 1 || w.size != (u32)n || sizeof w + (u64)w.count * sizeof(Entry) > (u64)n) stop(kOld);
    if (w.stamp > b.stamp) stop(kNewer);
    if (w.layout != b.layout) stop(kOld);        // art packed another way
    const Entry* e = (const Entry*)(d + sizeof w); const Entry** of = (const Entry**)std::malloc(b.texts * sizeof(void*) + 4); if (!of) stop(kBroken);
    for (u32 i = 0; i < b.texts; i++) {
        u32 lo = 0, hi = w.count; while (lo < hi) { const u32 m = (lo + hi) / 2; if (e[m].hash < hash[i]) lo = m + 1; else hi = m; }
        if (lo >= w.count || e[lo].hash != hash[i] || (u64)e[lo].off + e[lo].len > (u64)n) stop(kOld);
        of[i] = &e[lo];
    }
    for (u32 i = 0; i < b.holes; i++) std::memcpy((void*)at[i], d + of[text[i]]->off, of[text[i]]->len);
    for (u32 i = 0; i < b.tables; i++) {         // the key made from the player's own game
        u8* p = (u8*)tab[2 * i]; const u32 size = tab[2 * i + 1]; u8 in[40], k[32]; std::memcpy(in, w.key, 32); std::memcpy(in + 32, &tab[2 * i], 4);
        for (u32 o = 0; o < size; o += 32) { const u32 c = o / 32; std::memcpy(in + 36, &c, 4); sha256(in, 40, k); for (u32 j = 0; j < 32 && o + j < size; j++) p[o + j] ^= k[j]; }
    }
    u64 h = 14695981039346656037ull;             // all of it, as the build it was cut from had it
    for (u32 i = 0; i < b.holes; i++) h = fnv(h, (const u8*)at[i], of[text[i]]->len);
    for (u32 i = 0; i < b.tables; i++) h = fnv(h, (const u8*)tab[2 * i], tab[2 * i + 1]);
    std::free(of); std::free(d);
    if (h != b.check) stop(kBroken);
}
}
