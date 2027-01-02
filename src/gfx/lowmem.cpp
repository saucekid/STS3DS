// Small memory (an Old 3DS's 64 MB; the New 3DS's 124 MB never comes here). Nearly every sheet has a copy for it in
// romfs/low (ETC1A4, 8 bits a texel; tools/pack_proto.py convert), loaded in its place. A 32-bit sheet without one is
// kept at 16 bits a texel once loaded, the kind picked by what the picture holds:
//   only white to black (the fonts)  LA8: nothing lost
//   no clear pixels (backdrops)      RGB565
//   next to no half-clear ones       RGBA5551 (the map's parchment)
//   else                             RGBA4444
// Colours are dithered over 4 x 4 texels, so soft gradients don't fall into bands; transparency is rounded.
#include "pace.h"
#include "audio/sfx.h"
#include <3ds.h>
#include <citro2d.h>
#include <cstdio>
#include <cstring>
#include <initializer_list>

namespace pace {
bool small = false;

bool low() { return !small && linearSpaceFree() < 10 * 1024 * 1024; }
bool tight() { return small && linearSpaceFree() < 6 * 1024 * 1024; }

void toVram(C3D_Tex* t) {
    if (!small || !t || !t->data || t->maxLevel || vramSpaceFree() < t->size + 256 * 1024) return;
    C3D_Tex v;
    if (!C3D_TexInitVRAM(&v, t->width, t->height, t->fmt)) return;
    C3D_TexFlush(t);
    C3D_TexLoadImage(&v, t->data, GPU_TEXFACE_2D, 0);          // the GPU copies it, and is waited for
    v.param = (v.param & 0xF0000000) | (t->param & 0x0FFFFFFF); v.border = t->border;
    C3D_TexDelete(t);
    *t = v;
}

std::string lowPath(const char* path) {
    if (!small || std::strncmp(path, "romfs:/", 7)) return {};
    const std::string p = std::string("romfs:/low/") + (path + 7);
    FILE* f = std::fopen(p.c_str(), "rb");
    if (!f) return {};
    std::fclose(f);
    return p;
}

void shrink(C3D_Tex* t) {
    if (!small || !t || !t->data || t->fmt != GPU_RGBA8 || t->maxLevel) return;
    const u32 n = (u32)t->width * t->height; const u32* s = (const u32*)t->data;   // 0xRRGGBBAA, in the GPU's tiled order
    bool grey = true, solid = true; u32 ink = 0, soft = 0;
    for (u32 i = 0; i < n; i++) {
        const u32 c = s[i], a = c & 0xFF;
        if (a != 0xFF) solid = false;
        if (a) ink++;
        if (a && a != 0xFF) soft++;
        if (a && ((c >> 24) != ((c >> 16) & 0xFF) || (c >> 24) != ((c >> 8) & 0xFF))) grey = false;
    }
    const bool sharp = soft * 50 < ink;
    C3D_Tex o;
    if (!C3D_TexInit(&o, t->width, t->height, grey ? GPU_LA8 : solid ? GPU_RGB565 : sharp ? GPU_RGBA5551 : GPU_RGBA4)) return;   // no room beside it: as it was
    u16* d = (u16*)o.data;
    // Bayer's 4 x 4 thresholds along the tile's own (Morton) order, 0 to 254; and v (0-255) to `top` levels by one
    static const u8 kBayer[16] = {8, 136, 200, 72, 40, 168, 232, 104, 56, 184, 248, 120, 24, 152, 216, 88};
    static u8 lut4[16][256], lut5[16][256], lut6[16][256]; static bool made = false;
    if (!made) {
        made = true;
        for (int k = 0; k < 16; k++) for (int v = 0; v < 256; v++) {
            lut4[k][v] = (u8)((v * 15 + kBayer[k]) / 255); lut5[k][v] = (u8)((v * 31 + kBayer[k]) / 255); lut6[k][v] = (u8)((v * 63 + kBayer[k]) / 255);
        }
    }
    if (grey) for (u32 i = 0; i < n; i++) { const u32 c = s[i]; d[i] = (u16)((c >> 24) << 8 | (c & 0xFF)); }
    else if (solid) for (u32 i = 0; i < n; i++) { const u32 c = s[i], k = i & 15; d[i] = (u16)(lut5[k][c >> 24] << 11 | lut6[k][(c >> 16) & 0xFF] << 5 | lut5[k][(c >> 8) & 0xFF]); }
    else if (sharp) for (u32 i = 0; i < n; i++) { const u32 c = s[i], k = i & 15; d[i] = (u16)(lut5[k][c >> 24] << 11 | lut5[k][(c >> 16) & 0xFF] << 6 | lut5[k][(c >> 8) & 0xFF] << 1 | (c & 0xFF) >> 7); }
    else for (u32 i = 0; i < n; i++) {
        const u32 c = s[i], k = i & 15; const u8* l = lut4[k];
        d[i] = (u16)(l[c >> 24] << 12 | l[(c >> 16) & 0xFF] << 8 | l[(c >> 8) & 0xFF] << 4 | ((c & 0xFF) * 15 + 127) / 255);
    }
    C3D_TexFlush(&o);
    o.param = (o.param & 0xF0000000) | (t->param & 0x0FFFFFFF);   // its filter and wrap
    o.border = t->border;
    C3D_TexDelete(t);
    *t = o;
}
} // namespace pace

// Every sheet the UI loads comes through here (-Wl,--wrap, see the Makefile)
extern "C" C2D_SpriteSheet __real_C2D_SpriteSheetLoad(const char* path);
extern "C" C2D_SpriteSheet __wrap_C2D_SpriteSheetLoad(const char* path) {
    const std::string low = pace::lowPath(path);
    if (!low.empty()) path = low.c_str();
    C2D_SpriteSheet sh = __real_C2D_SpriteSheetLoad(path);
    if (!sh) { sfx::purge(); sh = __real_C2D_SpriteSheetLoad(path); }   // no room: the sounds go first
    // The main sheet, the character and the acts' rooms stay as they are: always on screen, and there is room for them
    for (const char* k : {"/sprites.t3x", "/char_", "/scene.t3x", "/city.t3x", "/beyond.t3x"}) if (std::strstr(path, k)) return sh;
    if (sh && pace::small && C2D_SpriteSheetCount(sh)) pace::shrink(C2D_SpriteSheetGetImage(sh, 0).tex);
    return sh;
}
