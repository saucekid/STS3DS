#include <algorithm>
#include "font.h"
#include "gfx/pace.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace ui {
namespace {

struct Glyph { Tex3DS_SubTexture fill, ring; short xo, yo, w, h; float adv; bool ink; };
struct FontData { short asc = 0, desc = 0; std::vector<Glyph> g; C3D_Tex *tex = nullptr, *lin = nullptr; bool ok = false; };   // g: one for each of g_chars
std::vector<unsigned short> g_chars;   // the sheet's code points in order (bake_fonts.py): ASCII from 32 on, then its script's letters

C2D_SpriteSheet g_fonts, g_big;   // g_big: another script's large faces, a sheet of their own
u32 g_ring = 0; float g_ringA = 0.85f;   // setOutlineAlpha: the ring's alpha x the text's
int g_shadowOff = 0; float g_shadowA = 0;   // setShadow   // outline rgb (C2D colours are 0xAABBGGRR)
FontData g_f[F_COUNT];
float g_sx = 1;   // Fit: the glyphs' width
C3D_Tex g_lin[2]; bool g_smooth = false;   // the sheets again, read bilinear (the same texels): for text between pixels or off its size. In 3D an eye's
                                          // view is shifted by parts of a pixel, so still text must not be smoothed: it would blur

short rd16(FILE* f) { unsigned char b[2]; if (std::fread(b, 1, 2, f) != 2) return 0; return (short)(b[0] | b[1] << 8); }

const Glyph* glyph(const FontData& fd, unsigned cp) {
    static const Glyph none{};
    if (fd.g.size() < 95) return &none;
    if (cp >= 32 && cp < 127) return &fd.g[cp - 32];
    if (cp == 0xA0 || cp == 0x202F || cp == 0x2009) return &fd.g[0];   // spaces that don't break
    auto it = std::lower_bound(g_chars.begin() + 95, g_chars.end(), cp);
    if (it != g_chars.end() && *it == cp && fd.g[it - g_chars.begin()].ink) return &fd.g[it - g_chars.begin()];
    if (cp == 0x2018 || cp == 0x2019) return &fd.g['\'' - 32];         // typographic marks the face lacks, as their plain ones
    if (cp == 0x201c || cp == 0x201d || cp == 0x201e) return &fd.g['"' - 32];
    if (cp == 0x2013 || cp == 0x2014) return &fd.g['-' - 32];
    return &fd.g['?' - 32];
}
// The glyph at p (one UTF-8 character; a stray byte reads as itself), p moved past it.
const Glyph* nextGlyph(const FontData& fd, const char*& p, const char* end) {
    const unsigned char c = (unsigned char)*p++;
    if (c < 0x80) return glyph(fd, c);
    int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
    unsigned cp = c & (0x3F >> more);
    if (!more || end - p < more) return glyph(fd, '?');
    for (int k = 0; k < more; k++) {
        const unsigned char b = (unsigned char)p[k];
        if ((b & 0xC0) != 0x80) return glyph(fd, '?');
        cp = cp << 6 | (b & 0x3F);
    }
    p += more;
    return glyph(fd, cp);
}

// Text at rest sits on whole pixels, where it is sharp; text that moves would tick along a pixel at a time there. So each
// line drawn is remembered (its letters, where it was): while it moves it is drawn between the pixels, bilinear, and once it
// stops it eases onto its pixel over a few frames.
struct Seen { unsigned key = 0, frame = 0; float x = 0, y = 0, snap = 1; int still = 99; };
Seen g_seen[1024]; unsigned g_frame = 16;
float snapOf(const FontData& fd, const char* s, size_t n, float x, float y, bool moving = false) {   // 1 on the pixels .. 0 between them
    unsigned h = 2166136261u ^ (unsigned)(&fd - g_f) * 97; for (size_t i = 0; i < n; i++) h = (h ^ (unsigned char)s[i]) * 16777619u;
    h ^= h >> 15; h |= 1;
    Seen *best = nullptr, *spare = nullptr; float bd = 12;
    for (unsigned i = 0; i < 8; i++) {
        Seen& e = g_seen[(h + i) & 1023];
        if (g_frame - e.frame > 2) { if (!spare) spare = &e; continue; }
        const float d = std::fabs(e.x - x) + std::fabs(e.y - y);
        if (e.key == h && d < bd) { bd = d; best = &e; }
    }
    if (!best) { if (spare) { *spare = Seen{}; spare->key = h; spare->frame = g_frame; spare->x = x; spare->y = y; if (moving) { spare->snap = 0; spare->still = 0; } } return moving ? 0 : 1; }
    if (best->frame != g_frame) {                            // once a frame: the other eye's draw takes what the first one found
        best->still = moving || bd > 0.004f ? 0 : best->still + 1;
        best->snap = best->still < 3 ? std::max(0.0f, best->snap - 0.34f) : std::min(1.0f, best->snap + 0.1f);
        best->frame = g_frame; best->x = x; best->y = y;
    }
    return best->snap;
}
inline float onPixel(float v, float snap) { const float r = std::floor(v + 0.5f); return snap >= 1 ? r : v + (r - v) * snap; }

// One line (no '\n').
void drawLine(const FontData& fd, const char* s, size_t n, float x, float y, float z, u32 col, bool outline) {
    if (pace::dry) return;
    const float snap = snapOf(fd, s, n, x, y), Y = onPixel(y, snap);
    C3D_Tex* const tex = snap < 1 || g_sx < 1 || g_smooth ? fd.lin : fd.tex;
    C2D_ImageTint t;
    if (g_shadowOff > 0) {   // the font's drop shadow: the fill in black, down-right, under everything
        C2D_PlainImageTint(&t, (u32)(u8)(((col >> 24) & 0xFF) * g_shadowA) << 24, 1.0f);
        float pen = x;
        for (const char *q = s, *qe = s + n; q < qe;) {
            const Glyph* g = nextGlyph(fd, q, qe);
            if (g->ink) C2D_DrawImageAt({tex, &g->fill}, onPixel(pen, snap) + g->xo + g_shadowOff, Y + g->yo + g_shadowOff, z - 0.0002f, &t, g_sx, 1);
            pen += g->adv * g_sx;
        }
    }
    for (int pass = outline ? 0 : 1; pass < 2; pass++) {
        u32 c = pass ? col : (g_ring & 0x00FFFFFF) | ((u32)(u8)(((col >> 24) & 0xFF) * g_ringA) << 24);
        C2D_PlainImageTint(&t, c, 1.0f);
        float pen = x;
        for (const char *q = s, *qe = s + n; q < qe;) {
            const Glyph* g = nextGlyph(fd, q, qe);
            if (g->ink) {
                C2D_Image im = {tex, pass ? &g->fill : &g->ring};
                C2D_DrawImageAt(im, g_sx < 1 ? pen + g->xo * g_sx : onPixel(pen, snap) + g->xo, Y + g->yo, z + pass * 0.0002f, &t, g_sx, 1);
            }
            pen += g->adv * g_sx;
        }
    }
}

float lineWidth(const FontData& fd, const char* s, size_t n) {
    float w = 0;
    for (const char *q = s, *qe = s + n; q < qe;) w += nextGlyph(fd, q, qe)->adv;
    return w * g_sx;
}

// Splits s into lines no wider than w (words kept whole unless a word alone is wider).
void wrap(const FontData& fd, const char* s, float w, std::vector<std::pair<const char*, size_t>>& out) {
    const char* p = s;
    while (*p) {
        const char* lineStart = p; const char* lastBreak = nullptr; float width = 0;
        while (*p && *p != '\n') {
            const char* q = p; float a = nextGlyph(fd, q, p + 4)->adv * g_sx;   // a NUL stops the decode (not a continuation byte)
            if (*p == ' ') lastBreak = p;
            if (width + a > w && p > lineStart) {
                if (lastBreak) p = lastBreak;
                break;
            }
            width += a; p = q;
        }
        size_t n = p - lineStart;
        while (n && lineStart[n - 1] == ' ') n--;
        out.push_back({lineStart, n});
        if (*p == ' ' || *p == '\n') p++;
        while (*p == ' ') p++;
    }
}

} // namespace

bool fontsLoad(const char* set) {
    fontsFree();
    char path[40]; std::snprintf(path, sizeof path, "romfs:/gfx/fonts%s.t3x", set);
    g_fonts = C2D_SpriteSheetLoad(path);
    if (*set) {
        std::snprintf(path, sizeof path, "romfs:/gfx/fonts%s_big.t3x", set);
        if (!(g_big = C2D_SpriteSheetLoad(path))) return false;
        std::snprintf(path, sizeof path, "romfs:/gfx/fonts%s.t3x", set);
    }
    std::strcpy(std::strrchr(path, '.'), ".bin");
    FILE* f = std::fopen(path, "rb");
    if (!g_fonts || !f) { if (f) std::fclose(f); return false; }
    char magic[4]; if (std::fread(magic, 1, 4, f) != 4 || std::memcmp(magic, "STF2", 4)) { std::fclose(f); return false; }
    int count = rd16(f), n = rd16(f), at[2] = {};
    g_chars.resize(n); for (unsigned short& ch : g_chars) ch = (unsigned short)rd16(f);
    for (int i = 0; i < count && i < F_COUNT; i++) {
        FontData& fd = g_f[i];
        fd.asc = rd16(f); fd.desc = rd16(f);
        float W = rd16(f), H = rd16(f); fd.g.assign(n, Glyph{});
        const bool big = g_big && (i == F_BIG || i == F_BANNER || i == F_REG || i == F_LABEL);
        C2D_Image img = C2D_SpriteSheetGetImage(big ? g_big : g_fonts, at[big]++);
        fd.tex = img.tex; C3D_TexSetFilter(fd.tex, GPU_NEAREST, GPU_NEAREST);
        fd.lin = &g_lin[big]; *fd.lin = *fd.tex; C3D_TexSetFilter(fd.lin, GPU_LINEAR, GPU_LINEAR);
        const Tex3DS_SubTexture& s = *img.subtex;
        auto sub = [&](int px, int py, int w, int h) {
            Tex3DS_SubTexture t;
            t.width = w; t.height = h;
            t.left = s.left + (s.right - s.left) * px / W; t.right = s.left + (s.right - s.left) * (px + w) / W;
            t.top = s.top + (s.bottom - s.top) * py / H; t.bottom = s.top + (s.bottom - s.top) * (py + h) / H;
            return t;
        };
        for (int k = 0; k < n; k++) {
            short r[9]; for (short& v : r) v = rd16(f);
            Glyph& g = fd.g[k];
            g.w = r[4]; g.h = r[5]; g.xo = r[6]; g.yo = r[7]; g.adv = r[8] / 64.0f; g.ink = g.w > 0;
            if (g.ink) { g.fill = sub(r[0], r[1], g.w, g.h); g.ring = sub(r[2], r[3], g.w, g.h); }
        }
        fd.ok = true;
    }
    std::fclose(f);
    return true;
}

void fontsFree() {
    for (C2D_SpriteSheet* s : {&g_fonts, &g_big}) { if (*s) C2D_SpriteSheetFree(*s); *s = nullptr; }
    for (FontData& fd : g_f) fd.ok = false;
}

Fit::Fit(float k) { g_sx = g_big ? k : 1; }
Fit::Fit(Font f, const char* s, float maxW, float least) {
    g_sx = 1; const float w = g_big ? textWidth(f, s) : 0;
    if (w > maxW) g_sx = std::max(least, maxW / w);
}
Fit::~Fit() { g_sx = 1; }
float lineHeight(Font f) { return g_f[f].asc + g_f[f].desc; }
void textFrame() { g_frame++; }
void textSmooth(bool on) { g_smooth = on; }
void setOutlineColor(u32 rgb) { g_ring = rgb & 0x00FFFFFF; }
void setOutlineAlpha(float a) { g_ringA = a; }
void setShadow(int off, float alpha) { g_shadowOff = off; g_shadowA = alpha; }
float inkBottom(Font f, char c) { const Glyph* g = glyph(g_f[f], (unsigned char)c); return g->yo + g->h; }
float inkMid(Font f, char c) { const Glyph* g = glyph(g_f[f], (unsigned char)c); return g->yo + g->h / 2.0f; }

float textWidth(Font f, const char* s) {
    float best = 0; const char* p = s;
    while (true) {
        const char* e = std::strchr(p, '\n'); size_t n = e ? (size_t)(e - p) : std::strlen(p);
        float w = lineWidth(g_f[f], p, n);
        if (w > best) best = w;
        if (!e) break;
        p = e + 1;
    }
    return best;
}

void drawText(Font f, const char* s, float x, float y, float z, u32 col, int align, bool outline) {
    if (pace::dry) return;
    const FontData& fd = g_f[f];
    if (!fd.ok || !s) return;
    const char* p = s;
    while (true) {
        const char* e = std::strchr(p, '\n'); size_t n = e ? (size_t)(e - p) : std::strlen(p);
        float lx = x;
        if (align) { float w = lineWidth(fd, p, n); lx -= align == 1 ? w / 2 : w; }
        drawLine(fd, p, n, lx, y, z, col, outline);
        if (!e) break;
        p = e + 1; y += fd.asc + fd.desc;
    }
}

// Centred on the string's ink rather than its line box: from the first glyph's left ink to the last one's right ink,
// and from the highest ink top to the lowest ink bottom. For numbers in badges (the energy orb, block).
void drawTextInkCentred(Font f, const char* s, float cx, float cy, float z, u32 col, float scale, bool outline) {
    if (pace::dry) return;
    const FontData& fd = g_f[f];
    if (!fd.ok || !s || !*s) return;
    size_t n = std::strlen(s);
    float pen = 0, l = 1e9f, r = -1e9f, t = 1e9f, b = -1e9f;
    for (const char *q = s, *qe = s + n; q < qe;) {
        const Glyph* g = nextGlyph(fd, q, qe);
        if (g->ink) { l = std::min(l, pen + g->xo * g_sx); r = std::max(r, pen + (g->xo + g->w) * g_sx); t = std::min<float>(t, g->yo); b = std::max<float>(b, g->yo + g->h); }
        pen += g->adv * g_sx;
    }
    if (l > r) return;
    float lw = lineWidth(fd, s, n);
    // drawTextScaled centres the advance box on x and the line box on cy; shift so the ink box lands centred instead
    float dx = (lw / 2 - (l + r) / 2) * scale, dy = ((fd.asc + fd.desc) / 2.0f - (t + b) / 2) * scale;
    drawTextScaled(f, s, cx + dx, cy + dy, z, col, scale, outline);
}

void drawTextScaled(Font f, const char* s, float x, float cy, float z, u32 col, float scale, bool outline) {
    if (pace::dry) return;
    const FontData& fd = g_f[f];
    if (!fd.ok || !s) return;
    if (scale > 0.995f && scale < 1.005f) { drawText(f, s, x, cy - (fd.asc + fd.desc) / 2.0f, z, col, 1, outline); return; }
    size_t n = std::strlen(s);
    const float full = lineWidth(fd, s, n), pen = x - full * scale / 2, top = cy - (fd.asc + fd.desc) * scale / 2;
    snapOf(fd, s, n, x - full / 2, cy - (fd.asc + fd.desc) / 2.0f, true);   // it eases onto its pixel once it is full size
    C2D_ImageTint t;
    for (int pass = outline ? 0 : 1; pass < 2; pass++) {
        C2D_PlainImageTint(&t, pass ? col : (g_ring & 0x00FFFFFF) | ((u32)(u8)(((col >> 24) & 0xFF) * g_ringA) << 24), 1.0f);
        float px = pen;
        for (const char *q = s, *qe = s + n; q < qe;) {
            const Glyph* g = nextGlyph(fd, q, qe);
            if (g->ink) {
                C2D_Image im = {fd.lin, pass ? &g->fill : &g->ring};
                C2D_DrawImageAt(im, px + g->xo * scale * g_sx, top + g->yo * scale, z + pass * 0.0002f, &t, scale * g_sx, scale);
            }
            px += g->adv * scale * g_sx;
        }
    }
}

float drawWrapped(Font f, const char* s, float x, float y, float w, float z, u32 col, int align, bool outline, float lineGap) {
    const FontData& fd = g_f[f];
    if (!fd.ok || !s) return 0;
    std::vector<std::pair<const char*, size_t>> lines; wrap(fd, s, w, lines);
    float lh = fd.asc + fd.desc + lineGap, y0 = y;
    for (auto& [p, n] : lines) {
        float lx = x;
        if (align) { float lw = lineWidth(fd, p, n); lx += align == 1 ? (w - lw) / 2 : w - lw; }
        drawLine(fd, p, n, lx, y, z, col, outline);
        y += lh;
    }
    return y - y0;
}

int wrappedLines(Font f, const char* s, float w) {
    std::vector<std::pair<const char*, size_t>> lines; wrap(g_f[f], s, w, lines); return (int)lines.size();
}

} // namespace ui
