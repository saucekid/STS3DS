// Stereoscopic 3D for the top screen, without drawing it twice. The draw code also moves its animations on, so running it
// again for the other eye would play them at double speed; instead the GPU commands of the one pass are kept, and after it
// they run again into the right eye's target. Each eye's copy has its projection patched so that a pixel moves sideways by
// its depth: every shader that draws here (citro2d's, the skeletons') gets the same 400 x 240 projection, whose
// horizontal row is [w z y x] = [1 0 0 -2/400], so z and w there become a shift of (base + slope * z) pixels.
//
// Depth is the draw order's z, which is not a distance, so the passes say what it means with Plane: px towards the viewer
// (negative: into the screen) at z = 0, and per unit of z. The room lies behind the screen, the creatures on it, the
// cards and numbers in front; a screen over a dimmed room starts from its own dim, flat on the screen.
//
// A frame's commands stay in one piece from SceneBegin(top) to the next C2D_TargetClear (which splits the buffer).
// Included by proto.cpp, after soft().
namespace stereo {
C3D_RenderTarget* right = nullptr;
bool on = false;                                          // this frame is drawn for both eyes
float depth = 0;                                          // the 3D slider, 0 to 1
u32 start = 0; u32* buf = nullptr;                        // the top pass's first command
int draws = 0; u32 words = 0;                             // dev: the last pass's draw calls and command words
struct Mark { u32 at; float base, slope; };
std::vector<Mark> marks; std::vector<u32> copy_;
float curB = 0, curS = 0;

void init() { right = C2D_CreateScreenTarget(GFX_TOP, GFX_RIGHT); }
void set(float base, float slope) {
    curB = base; curS = slope;
    if (!on) return;
    C2D_Flush();
    marks.push_back({gpuCmdBufOffset, base, slope});
    C2D_Prepare();                                        // the projection goes out again with the next draw, after the mark
    stateAgain();
}
struct Plane {                                            // a pass's depths, until it ends
    float b, s;
    Plane(float base, float slope) : b(curB), s(curS) { set(base, slope); }
    ~Plane() { set(b, s); }
};
inline Plane battle() { return Plane(-3, 6); }            // the creatures' z, 0.5, on the screen
inline Plane over(float z) { const float s = 2.5f / (1.01f - z); return Plane(-z * s, s); }   // a dim at z and what stands on it
inline Plane flat(float d = 0) { return Plane(d, 0); }
// Art behind the screen, as wide as the screen, drawn a little larger so its edges stay outside both eyes' views.
struct Overscan {
    C3D_Mtx m;
    Overscan() { if (!on) return; C2D_Flush(); C2D_ViewSave(&m); const float k = 1 + 10 * depth / 400;
                 C2D_ViewTranslate(200, 120); C2D_ViewScale(k, k); C2D_ViewTranslate(-200, -120); }
    ~Overscan() { if (on) { C2D_Flush(); C2D_ViewRestore(&m); } }
};
// One picture as wide as the screen (its left edge at x, its top at y) on a plane before or behind it: 2% larger in 3D, so
// neither eye sees past its edges. In 2D as it is.
inline void wide(C2D_Image im, float x, float y, float z, const C2D_ImageTint* t) {
    const float k = on ? 1.02f : 1;
    C2D_DrawImageAt(im, x - im.subtex->width * (k - 1) / 2, y - im.subtex->height * (k - 1) / 2, z, t, k, k);
}
// After C2D_SceneBegin(top).
void begin() {
    float sl = right ? osGet3DSliderState() : 0;
    const bool want = sl > 0.02f;
    if (want != on) { gfxSet3D(want); on = want; }
    depth = sl; marks.clear();
    buf = gpuCmdBuf; start = gpuCmdBufOffset;
    if (on) { C2D_Prepare(); stateLost(); g_bAdd = -1; additive(false); }   // the pass sets all of its state itself: it runs twice
    set(-3, 6);
}
// Walks the commands: counts the draws and, for two eyes, moves the projections in both copies (l the left's, r the right's)
// and turns the right's to its own target.
void walk(u32* l, u32* r, u32 n, const C3D_RenderTarget* from) {
    size_t mk = 0; float base = -3, slope = 6;
    const u32* p = r ? r : l;                             // the copy is in ordinary memory, faster to read
    u32 fc = 0, fd = 0, tc = 0, td = 0, one, dx; { const float a = 1, b = -2 / 400.0f; std::memcpy(&one, &a, 4); std::memcpy(&dx, &b, 4); }
    if (r) { auto loc = [](const void* a) { return osConvertVirtToPhys(a) >> 3; };
             fc = loc(from->frameBuf.colorBuf); fd = loc(from->frameBuf.depthBuf); tc = loc(right->frameBuf.colorBuf); td = loc(right->frameBuf.depthBuf); }
    for (u32 i = 0; i + 1 < n;) {
        const u32 h = p[i + 1], extra = (h >> 20) & 0x7FF, id = h & 0xFFFF;
        if (id == GPUREG_DRAWELEMENTS || id == GPUREG_DRAWARRAYS) draws++;
        else if (r && id == GPUREG_VSH_FLOATUNIFORM_DATA) {
            auto at = [&](u32 k) { return k ? i + 1 + k : i; };
            for (u32 k = 0; k + 3 <= extra; k += 4) {
                if (p[at(k)] != one || p[at(k + 3)] - dx + 2 > 4 || (p[at(k + 1)] << 1) || (p[at(k + 2)] << 1)) continue;   // the row [1 0 0 -2/400]
                while (mk < marks.size() && start + i >= marks[mk].at) { base = marks[mk].base; slope = marks[mk].slope; mk++; }
                const float kx = -2 / 400.0f * depth, z = kx * slope, w = kx * base;
                const float lw = 1 + w, rw = 1 - w, rz = -z;
                std::memcpy(&l[at(k)], &lw, 4); std::memcpy(&l[at(k + 1)], &z, 4);
                std::memcpy(&r[at(k)], &rw, 4); std::memcpy(&r[at(k + 1)], &rz, 4);
            }
        } else if (r && id == GPUREG_DEPTHBUFFER_LOC) {
            for (u32 k = 0; k <= extra; k++) { u32& v = r[k ? i + 1 + k : i]; if (v == fc) v = tc; else if (v == fd) v = td; }
        }
        i += (2 + extra + 1) & ~1u;
    }
}
// After the last top-screen draw, before the touch screen's target is cleared.
void end(C3D_RenderTarget* top) {
    PROF("stereo");
    if (pace::dry) return;                                // nothing was drawn (pace.h)
    C2D_Flush();
    draws = 0; words = 0;
    if (gpuCmdBuf != buf) return;                         // split on the way: nothing to run again (does not happen)
    u32* p = buf + start; const u32 n = gpuCmdBufOffset - start; words = n;
    if (!on) {
#if defined(STS3DS_DEV)
        walk(p, nullptr, n, nullptr);
#endif
        return;
    }
    if (gpuCmdBufOffset + n + 64 > gpuCmdBufSize) return;
    copy_.assign(p, p + n);
    walk(p, copy_.data(), n, top);
    C2D_TargetClear(right, C2D_Color32(0, 0, 0, 255));
    C3D_FrameDrawOn(right);                               // marks it to be shown
    GPUCMD_AddRawCommands(copy_.data(), n);
    // what citro3d does after a target it drew on itself: write the caches out
    GPUCMD_AddWrite(GPUREG_FRAMEBUFFER_FLUSH, 1); GPUCMD_AddWrite(GPUREG_FRAMEBUFFER_INVALIDATE, 1); GPUCMD_AddWrite(GPUREG_EARLYDEPTH_CLEAR, 1);
    C2D_Prepare(); stateLost();
}
} // namespace stereo
