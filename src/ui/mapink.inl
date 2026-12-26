// Drawing on the map (port; the game has none). Included inside Screen.
//
// Everything is the game's own: the Pen Nib waits in the touch screen's corner; it unrolls the map legend's scroll on the
// right edge with four Ink Bottles (the map's ink, and the three keys' colours), the map's scribble to rub out and its
// cross to clear. A tap on a room brushes MapCircleEffect's ring round it in the ink picked; the rest is the stylus's.
//
// The ink lies on the sheet: under the rooms, over the paths, scrolling with them on both screens. It is a picture of
// its own (512 x 1024, RGBA4), made at the first stroke, so a full page costs one quad a frame. Kept beside the save, for
// the act it was drawn in.
// A smoothed sprite's own pixels only: its outermost ring of texels (clear) left out, or the sheet's next picture shows
// along the edge as specks. `st` lives until the draw.
static C2D_Image inkArt(int id, Tex3DS_SubTexture& st) {
    C2D_Image im = img(g_map, id); st = *im.subtex;
    if (st.width < 12) return im;                            // the path's dot has no ring
    const bool turned = st.top < st.bottom;                  // laid on its side in the sheet: left / right run down it then
    const float u = 1.0f / (turned ? im.tex->height : im.tex->width), v = 1.0f / (turned ? im.tex->width : im.tex->height);
    st.left += st.left < st.right ? u : -u; st.right += st.left < st.right ? -u : u;
    st.top += turned ? v : -v; st.bottom += turned ? -v : v; st.width -= 2; st.height -= 2; im.subtex = &st; return im;
}
struct InkMark { int8_t x, y; uint8_t col; float t, ang; };
struct MapInk {
    C3D_Tex tex{}; bool have = false;
    std::vector<InkMark> marks;
    bool on = false, dirty = false, any = false;             // the pen out; to be written; anything drawn
    int col = 0;                                             // 0-3 the inks, 4 the rubber
    float slide = 0;                                         // the scroll, 0 rolled up .. 1
    float k[7] = {1, 1, 1, 1, 1, 1, 1};                      // each item's size, easing
    bool touch = false, moved = false; int press = -1;       // this touch is the pen's; the scroll's item under it
    float px = 0, py = 0, mx = 0, my = 0, r = 0, tx = 0, ty = 0;   // the stroke's last point (on the picture) and the middle before it, its width; the nib
    bool wiped = false; float fade = 1;                      // cleared: the ink fades, and stays to be brought back
    ~MapInk() { if (have) C3D_TexDelete(&tex); }
} ink;
static constexpr int kInkW = 512, kInkH = 1024, kInkSee = 320;
static constexpr float kInkTop = 890;                        // the picture's first row, over the sheet's units 0
static constexpr float kInkX = 301.5f;                          // the scroll's middle, on the touch screen
static constexpr float kInkNibY = 217;
// the paper runs from y 18, under its curl, to 182, over its roll: the four inks 27 apart, a line of the map's path, the two tools
static float inkItemY(int i) { return i < 4 ? 34 + i * 27.0f : 145 + (i - 4) * 23.0f; }   // 4 the rubber, 5 the cross
static u16 inkNib(int c) { static const u16 k[4] = {0x1230, 0xA230, 0x2730, 0x2590}; return k[c & 3]; }   // RGBA4, no alpha
static u32 inkCol(int c, float a) { const u16 k = inkNib(c); return C((k >> 12) * 17, (k >> 8 & 15) * 17, (k >> 4 & 15) * 17, (u8)(255 * a)); }
static float inkNoise(int x, int y) { uint32_t h = (uint32_t)x * 73856093u ^ (uint32_t)y * 19349663u; h ^= h >> 13; h *= 0x5bd1e995u; h ^= h >> 15; return (h & 255) / 255.0f; }
u16& inkAt(int x, int y) {                                   // a texel (8 x 8 tiles, Morton order inside)
    const int m = (x & 1) | (y & 1) << 1 | (x & 2) << 1 | (y & 2) << 2 | (x & 4) << 2 | (y & 4) << 3;
    return ((u16*)ink.tex.data)[((y >> 3) * (kInkW / 8) + (x >> 3)) * 64 + m];
}
bool inkReady() {
    if (!ink.have) {
        if (!C3D_TexInit(&ink.tex, kInkW, kInkH, GPU_RGBA4)) return false;
        C3D_TexSetFilter(&ink.tex, GPU_LINEAR, GPU_LINEAR); ink.have = true; ink.wiped = true;
    }
    if (ink.wiped) { std::memset(ink.tex.data, 0, ink.tex.size); ink.marks.clear(); ink.wiped = false; ink.fade = 1; ink.any = false; }
    return true;
}
void inkForget() { if (ink.have) { C3D_FrameSync(); C3D_TexDelete(&ink.tex); } ink = MapInk{}; }   // a new act's map
// A quill's line from a to b: its edge and body a little uneven, so it sits with the map's brushwork
void inkLine(float ax, float ay, float ar, float bx, float by, float br, int col) {
    const bool rub = col == 4; const float R = std::max(ar, br) + 2, dx = bx - ax, dy = by - ay, len2 = dx * dx + dy * dy;
    const int x0 = std::max(0, (int)(std::min(ax, bx) - R)), x1 = std::min(kInkSee - 1, (int)(std::max(ax, bx) + R) + 1);
    const int y0 = std::max(0, (int)(std::min(ay, by) - R)), y1 = std::min(kInkH - 1, (int)(std::max(ay, by) + R) + 1);
    const u16 rgb = inkNib(col);
    for (int y = y0; y <= y1; y++) for (int x = x0; x <= x1; x++) {
        const float X = x + 0.5f - ax, Y = y + 0.5f - ay, u = len2 > 0 ? std::max(0.0f, std::min(1.0f, (X * dx + Y * dy) / len2)) : 0;
        const float d = std::hypot(X - dx * u, Y - dy * u), r = ar + (br - ar) * u;
        if (d > r + 2) continue;
        u16& p = inkAt(x, y); const int oa = p & 15;
        if (rub) { const int a = (int)(15 * std::max(0.0f, std::min(1.0f, (d - r + 1) / 2))); if (a < oa) p = (p & 0xFFF0) | a; continue; }
        const float cov = std::max(0.0f, std::min(1.0f, r + (inkNoise(x >> 1, y >> 1) - 0.5f) * 0.5f - d + 0.5f)) * (0.82f + 0.18f * inkNoise(x, y));
        const int a = (int)(15 * cov + 0.5f);
        if (!oa) p = rgb | a;                                // clear texels take the colour too: no dark rim where it is smoothed
        else if ((p & 0xFFF0) == rgb) { if (a > oa) p = rgb | a; }
        else if (a) {                                        // over another ink
            const float k = a / (a + oa * (1 - a / 15.0f)); u16 q = (u16)std::min(15, a + oa * (15 - a) / 15);
            for (int s = 12; s > 0; s -= 4) q |= (u16)((int)((p >> s & 15) * (1 - k) + (rgb >> s & 15) * k + 0.5f) << s);
            p = q;
        }
    }
    ink.dirty = true; if (!rub) ink.any = true;
}
// the touch screen's (x, y) on the picture: its row 0 is kInkTop over the sheet's units 0
float inkRow(float y) const { return y + 240 + kScreenGap - (kMapY0 + viewScroll + kMapScrollLo) + kInkTop; }
void inkDown(float x, float y) {
    if (!inkReady()) { sfx::play("CARD_REJECT"); ink.touch = false; return; }
    ink.moved = false; ink.px = ink.mx = x; ink.py = ink.my = inkRow(y); ink.r = 0.9f; ink.tx = x; ink.ty = y;
    if (ink.col == 4) inkMove(x, y);
}
void inkMove(float x, float y) {
    const float nx = x, ny = inkRow(y), d = std::hypot(nx - ink.px, ny - ink.py);
    ink.tx = x; ink.ty = y;
    if (ink.col == 4) {
        inkLine(ink.px, ink.py, 8, nx, ny, 8, 4); ink.px = nx; ink.py = ny; ink.moved = true;
        for (size_t i = 0; i < ink.marks.size();) {          // a ring goes whole, where the rubber meets it
            float mx, my; mapNodePos(ink.marks[i].x, ink.marks[i].y, -40, viewScroll + kMapScrollLo - (240 + kScreenGap), mx, my);
            const float q = std::hypot(mx - x, my - y); if (q < 18) { ink.marks.erase(ink.marks.begin() + i); ink.dirty = true; } else i++;
        }
        return;
    }
    if (d < (ink.moved ? 1.0f : 4.0f)) return;               // still a tap
    ink.moved = true;
    const float r = ink.r + (ease::lerp(2.0f, 1.15f, std::min(1.0f, d / 14)) - ink.r) * 0.35f;   // slow is broad, quick is fine
    // from the last middle to the next, bent round the point between: a curve, however far apart the stylus was read
    const float qx = (ink.px + nx) / 2, qy = (ink.py + ny) / 2; const int n = std::max(1, std::min(12, (int)(d / 3)));
    float ax = ink.mx, ay = ink.my, ar = ink.r;
    for (int i = 1; i <= n; i++) {
        const float u = (float)i / n, v = 1 - u, bx = v * v * ink.mx + 2 * v * u * ink.px + u * u * qx, by = v * v * ink.my + 2 * v * u * ink.py + u * u * qy, br = ink.r + (r - ink.r) * u;
        inkLine(ax, ay, ar, bx, by, br, ink.col); ax = bx; ay = by; ar = br;
    }
    ink.mx = qx; ink.my = qy; ink.px = nx; ink.py = ny; ink.r = r;
}
void inkUp() {
    if (ink.col == 4) return;
    if (ink.moved) { inkLine(ink.mx, ink.my, ink.r, ink.px, ink.py, 0.5f, ink.col); return; }   // lifted: drawn out fine
    int x, y;                                                // a tap: a ring round a room (again: gone), or a dot
    if (mapNodeAt((int)ink.tx, (int)ink.ty, x, y)) {
        static const char* k[] = {"MAP_SELECT_1", "MAP_SELECT_2", "MAP_SELECT_3", "MAP_SELECT_4"};
        for (size_t i = 0; i < ink.marks.size(); i++) if (ink.marks[i].x == x && ink.marks[i].y == y) {
            const bool same = ink.marks[i].col == ink.col; ink.marks.erase(ink.marks.begin() + i); ink.dirty = true;
            if (same) { sfx::play("UI_HOVER"); return; }
            break;
        }
        ink.marks.push_back({(int8_t)x, (int8_t)y, (uint8_t)ink.col, 0, frand(0, 360)}); ink.dirty = ink.any = true; sfx::play(k[std::rand() & 3]);
    } else inkLine(ink.px, ink.py, 2.3f, ink.px + 0.1f, ink.py, 2.3f, ink.col);
}
void inkToggle() { ink.on = !ink.on; ink.touch = false; ink.press = -1; mapHoverX = mapHoverY = -1; sfx::play(ink.on ? "MAP_OPEN" : "MAP_CLOSE", 1, 1.3f); if (!ink.on) inkSave(); }
int inkItemAt(float x, float y) const {                      // 0-5 the scroll's, 6 the nib
    if (std::fabs(x - 300) < 20 && std::fabs(y - kInkNibY) < 20) return 6;
    if (ink.on && x > kInkX - 20) for (int i = 0; i < 6; i++) if (std::fabs(y - inkItemY(i)) < (i < 4 ? 13.5f : 12)) return i;
    return -1;
}
void inkPress(int i) {
    if (i == 6) { inkToggle(); return; }
    if (i < 5) { ink.col = i; ink.k[i] = 1.3f; sfx::play("UI_CLICK_1"); return; }
    if (ink.any && !ink.wiped) { ink.wiped = ink.dirty = true; sfx::play("CARD_EXHAUST"); }
    else if (ink.any) { ink.wiped = false; ink.dirty = true; sfx::play("MAP_SELECT_1"); }   // cleared by mistake: again, and it is back
    else sfx::play("CARD_REJECT");
}
bool inkShown() const { return scrollWait <= 0; }
// Takes the pen's touches out of the map's input; the buttons still scroll and pick (the other hand can turn the sheet)
bool inkInput(u32& down, u32& up, u32& held, const touchPosition& t) {
    if (!inkShown()) return false;
    if (down & KEY_X) { inkToggle(); return true; }
    if ((down & KEY_B) && ink.on) { inkToggle(); return true; }
    if (down & KEY_TOUCH) {
        ink.press = inkItemAt(t.px, t.py);
        const bool scroll = ink.on && t.px > kInkX - 20 && t.py < 204;
        ink.touch = ink.press >= 0 || scroll || (ink.on && !(mapDismissable && onReturn(t.px, t.py)));
        ink.tx = t.px; ink.ty = t.py;
        if (ink.touch && ink.press < 0) { if (scroll) ink.press = -2; else inkDown(t.px, t.py); }
    } else if (ink.touch && (held & KEY_TOUCH)) {
        if (ink.press == -1) inkMove(t.px, t.py); else { ink.tx = t.px; ink.ty = t.py; }
    }
    if (!ink.touch) return false;
    if (up & KEY_TOUCH) {
        ink.touch = false;
        if (ink.press == -1) inkUp(); else if (ink.press >= 0 && inkItemAt(ink.tx, ink.ty) == ink.press) inkPress(ink.press);
        ink.press = -1;
    }
    down &= ~KEY_TOUCH; up &= ~KEY_TOUCH; held &= ~KEY_TOUCH;
    return false;
}
void inkTick() {                                             // once a frame with the map up
    const float dt = 1.0f / 60;
    ink.slide = std::max(0.0f, std::min(1.0f, ink.slide + (ink.on ? 3.2f : -4.5f) * dt));
    for (int i = 0; i < 7; i++) approach(ink.k[i], i == 6 ? 1 : i == ink.col ? 1.08f : i < 4 ? 0.88f : 1, 14 * dt, 0.004f);
    ink.fade = ink.wiped ? std::max(0.0f, ink.fade - 2.5f * dt) : std::min(1.0f, ink.fade + 4 * dt);
    for (InkMark& m : ink.marks) m.t += dt;
}
void drawInk(float a, float ox, float sc) {                  // the lines, over the paths and under the rooms
    if (!ink.have || !ink.any || ink.fade <= 0) return;
    static const Tex3DS_SubTexture st = {(u16)kInkSee, (u16)kInkH, 0, 1, (float)kInkSee / kInkW, 0};
    C2D_ImageTint t; C2D_AlphaImageTint(&t, 0.92f * a * ink.fade);
    soft(true); C2D_DrawImageAt({&ink.tex, &st}, 40 + ox, kMapY0 + sc - kInkTop, 0.9458f, &t, 1, 1); soft(false);
}
void drawInkMarks(float a, float ox, float sc) {             // MapCircleEffect's: circle1 to 5 over 0.2 s, settling from 3x
    if (ink.fade <= 0) return;
    static const int kC[5] = {spr::map::map_circle1, spr::map::map_circle2, spr::map::map_circle3, spr::map::map_circle4, spr::map::map_circle5};
    if (ink.marks.empty()) return;
    const C2D_Image one = img(g_map, kC[4]); imageFilter(one, true, true);
    for (const InkMark& m : ink.marks) {
        float x, y; mapNodePos(m.x, m.y, ox, sc, x, y); if (y < -30 || y > 270) continue;
        const float f = (1.15f + 0.6f * std::pow(0.5f, m.t * 14)) * 192 * kMapK / 96;
        C2D_ImageTint t; C2D_PlainImageTint(&t, inkCol(m.col, 0.95f * a * ink.fade), 1);
        Tex3DS_SubTexture st; C2D_DrawImageAtRotated(inkArt(kC[std::min(4, (int)(m.t / 0.05f))], st), x, y, 0.9467f, -m.ang * 3.14159265f / 180, &t, f, f);
    }
    imageFilter(one, false, true);
}
void drawInkTools(float a) {
    if (!inkShown()) return;
    const float s = ink.slide, z = 0.9572f;
    static const int kB[4] = {spr::map::map_ink0, spr::map::map_ink1, spr::map::map_ink2, spr::map::map_ink3};
    C2D_ImageTint at; C2D_AlphaImageTint(&at, a);
    const u32 dark = C(23, 33, 43);
    auto tinted = [&](int id, float x, float y, float zz, u32 col, float al, float k, float ang = 0) {
        C2D_ImageTint t; C2D_PlainImageTint(&t, (col & 0x00FFFFFF) | (u32)(255 * a * al) << 24, 1); Tex3DS_SubTexture st; C2D_DrawImageAtRotated(inkArt(id, st), x, y, zz, ang, &t, k, k); };
    const C2D_Image one = img(g_map, spr::map::map_nib); imageFilter(one, true, true);   // sizes that move: smoothed
    if (s > 0) {
        const float open = ease::fade(s);                    // it unrolls in place
        C2D_AlphaImageTint(&at, a * std::min(1.0f, s * 6));
        const C2D_Image head = img(g_map, spr::map::map_inkroll), body = img(g_map, spr::map::map_inkroll_m), foot = img(g_map, spr::map::map_inkroll_f);
        const float x0 = 337.0f - head.subtex->width, y0 = 4, h = std::floor(body.subtex->height * open);
        const float y1 = y0 + head.subtex->height, fy = y1 + h;
        soft(true);
        C2D_DrawImageAt(head, x0, y0, z, &at, 1, 1);
        if (h > 0) C2D_DrawImageAt(body, x0, y1, z, &at, 1, h / body.subtex->height);
        C2D_DrawImageAt(foot, x0, fy, z, &at, 1, 1);
        const float cx = kInkX;
        auto seen = [&](float y) { return s >= 1 ? 1.0f : std::max(0.0f, std::min(1.0f, (fy + 18 - y - 8) / 10)); };   // once the foot is past it
        for (int i = 0; i < 4; i++) tinted(spr::map::map_dot, cx - 10.5f + i * 7, 131, z + 0.0001f, dark, 0.75f * seen(130), 1.15f, 1.5708f);
        for (int i = 0; i < 6; i++) {
            const float y = inkItemY(i), v = seen(y), k = ink.k[i]; if (v <= 0) continue;
            if (i == ink.col) tinted(spr::map::map_circle5, cx, y, z + 0.0001f, i < 4 ? inkCol(i, 1) : dark, 0.9f * v, i < 4 ? 0.54f : 0.47f, 0.6f);   // the one in hand
            if (i < 4) {
                tinted(kB[i], cx + 1, y + 1.5f, z + 0.0002f, 0, 0.28f * v, k);
                C2D_ImageTint t; C2D_AlphaImageTint(&t, a * v); Tex3DS_SubTexture st; C2D_DrawImageAtRotated(inkArt(kB[i], st), cx, y, z + 0.0003f, 0, &t, k, k);
            } else if (i == 4) tinted(spr::map::map_rub, cx, y, z + 0.0003f, dark, v, k * 0.9f);
            else tinted(spr::map::map_cross, cx, y, z + 0.0003f, dark, v * (!ink.any ? 0.3f : ink.wiped ? 0.55f : 1), k);   // pale with nothing to clear, half while a tap brings it back
        }
        soft(false);
    }
    C2D_AlphaImageTint(&at, a);
    // the nib: in the corner, or in the hand (its point on the stylus's), wet with the ink
    const float w = one.subtex->width, h = one.subtex->height;
    const bool writing = ink.on && ink.touch && ink.press == -1;
    soft(true);
    if (writing && ink.col == 4) tinted(spr::map::map_circle5, ink.tx, ink.ty, z + 0.0004f, dark, 0.6f, 0.29f);
    else {
        const float k = writing ? 1 : ink.k[6], x = writing ? ink.tx + w / 2 - 2.5f : 300, y = writing ? ink.ty - h / 2 + 2.5f : kInkNibY;
        tinted(spr::map::map_nib, x + 1.5f, y + 2, z + 0.0003f, 0, 0.35f, k);
        Tex3DS_SubTexture st; C2D_DrawImageAtRotated(inkArt(spr::map::map_nib, st), x, y, z + 0.0004f, 0, &at, k, k);
        if (ink.on && ink.col < 4) C2D_DrawCircleSolid(x - (w / 2 - 3.5f) * k, y + (h / 2 - 3.5f) * k, z + 0.0005f, 1.8f, inkCol(ink.col, a));
    }
    soft(false);
    imageFilter(one, false, true);
    if (buttonsMode && !ink.on) C2D_DrawImageAt(img(g_sheet, spr::btn_x), 268, kInkNibY - 7, z + 0.0003f, &at, 1, 1);
}
// ---- kept beside the save: "INK1", the run and the act, the rings, then the picture's visible columns in runs
std::string inkPath() const { return savePath(saveSlot(), run.cls) + ".ink"; }
uint32_t inkKey() const { return (uint32_t)run.seed ^ (uint32_t)((uint64_t)run.seed >> 32) ^ (uint32_t)(run.act * 0x9E3779B9u) ^ (uint32_t)run.loop << 20; }
void inkSave() {
    if (!ink.dirty || !run.active) return;
    ink.dirty = false;
    if (!ink.any || ink.wiped) { std::remove(inkPath().c_str()); return; }
    FILE* f = std::fopen(inkPath().c_str(), "wb"); if (!f) return;
    std::vector<u16> out = {0x4E49, 0x314B, (u16)inkKey(), (u16)(inkKey() >> 16), (u16)ink.marks.size()};
    for (auto& m : ink.marks) { out.push_back((u16)((u8)m.x << 8 | (u8)m.y)); out.push_back((u16)(m.col << 12 | ((int)m.ang & 0xFFF))); }
    u16 was = 0; int n = 0;
    for (int y = 0; y < kInkH; y++) for (int x = 0; x < kInkSee; x++) {
        u16 p = inkAt(x, y); if (!(p & 15)) p = 0;
        if (n && (p != was || n == 65535)) { out.push_back((u16)n); out.push_back(was); n = 0; }
        was = p; n++;
    }
    out.push_back((u16)n); out.push_back(was);
    std::fwrite(out.data(), 2, out.size(), f); std::fclose(f);
}
void inkLoad() {
    FILE* f = std::fopen(inkPath().c_str(), "rb"); if (!f) return;
    std::vector<u16> v; std::fseek(f, 0, SEEK_END); const long len = std::ftell(f); std::rewind(f);
    if (len >= 10 && len < 2 << 20) { v.resize(len / 2); if (std::fread(v.data(), 2, v.size(), f) != v.size()) v.clear(); }
    std::fclose(f);
    if (v.size() < 5 || v[0] != 0x4E49 || v[1] != 0x314B || (v[2] | (uint32_t)v[3] << 16) != inkKey() || !inkReady()) return;
    size_t at = 5;
    for (int i = 0; i < v[4] && at + 1 < v.size(); i++, at += 2) {
        const int x = v[at] >> 8, y = v[at] & 255;
        if (x < MAP_WIDTH && y < MAP_HEIGHT) ink.marks.push_back({(int8_t)x, (int8_t)y, (uint8_t)(v[at + 1] >> 12 & 3), 1, (float)(v[at + 1] & 0xFFF)});
    }
    int i = 0;
    for (; at + 1 < v.size(); at += 2) for (int n = v[at]; n-- && i < kInkSee * kInkH; i++) if (v[at + 1]) inkAt(i % kInkSee, i / kInkSee) = v[at + 1];
    // smoothed edges: a clear texel beside the ink takes its colour
    for (int y = 1; y < kInkH - 1; y++) for (int x = 1; x < kInkSee - 1; x++) { u16& p = inkAt(x, y); if (p & 15) continue;
        for (u16 q : {inkAt(x - 1, y), inkAt(x + 1, y), inkAt(x, y - 1), inkAt(x, y + 1)}) if (q & 15) { p = q & 0xFFF0; break; } }
    ink.any = true; ink.dirty = false;
}
#ifdef STS3DS_DEVFILE
void inkDemo() {                                             // ink=1: a page drawn by itself, the pen left out
    ink.on = true; const float s0 = viewScroll;
    auto line = [&](int col, std::vector<std::pair<float, float>> p) { ink.col = col; inkDown(p[0].first, p[0].second); for (auto& q : p) for (int k = 1; k <= 4; k++) { const float ax = ink.tx, ay = ink.ty; inkMove(ax + (q.first - ax) * k / 4, ay + (q.second - ay) * k / 4); } inkUp(); };
    std::vector<std::pair<float, float>> w; for (int i = 0; i < 40; i++) w.push_back({60 + i * 4.5f, 120 + 22 * std::sin(i * 0.35f)});
    line(0, w); line(1, {{70, 60}, {110, 40}, {150, 70}, {120, 100}, {80, 90}, {70, 60}}); line(2, {{180, 190}, {195, 205}, {230, 160}}); line(3, {{60, 180}, {100, 220}}); line(3, {{100, 180}, {60, 220}});
    line(4, {{130, 150}, {150, 90}});
    int n = 0; for (auto& row : actMap.rows) for (auto& nd : row) if (nd.hasEdges() && n < 6 && nd.y < 3) { ink.marks.push_back({(int8_t)nd.x, (int8_t)nd.y, (uint8_t)(n % 4), 0, n * 50.0f}); n++; }
    ink.any = true; ink.col = 1; viewScroll = viewVel = s0;
    ink.dirty = true; inkSave(); const size_t was = ink.marks.size(); inkForget(); inkLoad(); ink.on = true; ink.col = 1;   // and through its file
    if (ink.marks.size() != was) ink.col = 4;
}
#endif
