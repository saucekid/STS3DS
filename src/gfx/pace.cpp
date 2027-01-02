#include "pace.h"
#include <3ds.h>
#include <citro2d.h>
#include <algorithm>

namespace pace {
bool dry = false, old = false, stale = false;
void (*stateNow)() = nullptr;
#if defined(STS3DS_DEV)
double ms[3] = {}; int n[2] = {}, force = 0;     // dev: the time in drawn steps, in the others, and waiting; how many of each
#endif
int rate = 1, extra = 0;
namespace {
constexpr double kVbl = 268111856.0 / 59.8261;   // ticks a refresh
u64 g_last = 0, g_start = 0, g_wait = 0, g_sync = 0;   // the last drawn frame's end; this one's start, its wait for the screen, and when that ended
int g_owed = 0, g_late = 0, g_since = 0, g_calm = 0, g_hold = 120;
double g_work = 0;                               // a drawn step's own time, in refreshes

void setRate(int r) {
    rate = r;
    g_late = g_calm = g_since = 0; g_work = 1;
}

void drawn() {                                   // a drawn frame is out: how long since the last one, and what is owed
    const u64 now = svcGetSystemTick();
    const double el = (now - g_last) / kVbl;
    const bool first = !g_last; g_last = now;
    if (first) return;
    const int n = (int)(el + 0.5);
    g_owed = rate - 1;
    if (n > 8) return;                           // a load: the game waits for it, as it always has
    g_owed += std::clamp(n - rate, 0, 3);
    if (g_since < 100000) g_since++;
    g_work += ((now - g_start - g_wait) / kVbl - g_work) * 0.1;
    if (rate == 1) {
        // Late now and then in frames it has time for (a file, a sound): the undrawn step makes up for it, 60 stays
        const bool busy = g_work > 0.8 || C3D_GetDrawingTime() > 14;
        g_late = n > 1 ? g_late + (busy ? 8 : 2) : std::max(0, g_late - 1);
        if (g_late < 24) { if (g_since > 600) g_hold = 120; return; }
        if (g_since < 300) g_hold = std::min(g_hold * 2, 1800);   // 60 did not last: longer before the next try
        setRate(2);
    } else {
        g_calm = g_work < 0.7 && C3D_GetDrawingTime() < 13 ? g_calm + 1 : 0;
        if (g_calm >= g_hold) setRate(1);
    }
}
} // namespace

void init(bool isNew) { old = !isNew; small = osGetMemRegionSize(MEMREGION_APPLICATION) < 90u * 1024 * 1024; }
void step() {
#if defined(STS3DS_DEV)
    { const u64 t = svcGetSystemTick(); static u64 t0 = 0; static bool was = false;
      if (t0) { ms[was] += (t - t0 - (was ? 0 : g_wait)) / 268111.856; n[was]++; if (!was) ms[2] += g_wait / 268111.856; }
      t0 = t; was = old && g_owed > 0; }
#endif
#if defined(STS3DS_DEV)
    if (force) { static int f = 0; dry = ++f % (force + 1) != 0; if (!dry) { g_start = svcGetSystemTick(); g_wait = 0; } return; }   // dev: `dry=N`: N steps undrawn for each drawn
#endif
    static int more = 0;
    if (more > extra) more = extra;
    if (more > 0) { more--; dry = true; return; }
    more = extra;
    dry = old && g_owed > 0;
    if (dry) g_owed--; else { g_start = svcGetSystemTick(); g_wait = 0; }
}
} // namespace pace

// The graphics calls the UI makes (-Wl,--wrap, see the Makefile): as they are, or nothing in a step that is not drawn.
#define WRAP(name, params, args) \
    extern "C" void __real_##name params; \
    extern "C" void __wrap_##name params { if (!pace::dry) __real_##name args; }
#define WRAPB(name, params, args) \
    extern "C" bool __real_##name params; \
    extern "C" bool __wrap_##name params { if (pace::dry) return true; if (pace::stale) pace::stateNow(); return __real_##name args; }

WRAPB(C2D_DrawImage, (C2D_Image a, const C2D_DrawParams* b, const C2D_ImageTint* c), (a, b, c))
WRAPB(C2D_DrawTriangle, (float a, float b, u32 c, float d, float e, u32 f, float g, float h, u32 i, float j), (a, b, c, d, e, f, g, h, i, j))
WRAPB(C2D_DrawRectangle, (float a, float b, float c, float d, float e, u32 f, u32 g, u32 h, u32 i), (a, b, c, d, e, f, g, h, i))
WRAPB(C2D_DrawEllipse, (float a, float b, float c, float d, float e, u32 f, u32 g, u32 h, u32 i), (a, b, c, d, e, f, g, h, i))
WRAPB(C3D_FrameDrawOn, (C3D_RenderTarget* a), (a))
extern "C" void __real_C2D_Flush(void);
extern "C" void __wrap_C2D_Flush(void) { if (pace::dry) return; if (pace::stale) pace::stateNow(); __real_C2D_Flush(); }
WRAP(C2D_Prepare, (void), ())
WRAP(C2D_TargetClear, (C3D_RenderTarget* a, u32 b), (a, b))
WRAP(C2D_SceneSize, (u32 a, u32 b, bool c), (a, b, c))
WRAP(C3D_FrameBufClear, (C3D_FrameBuf* a, C3D_ClearBits b, u32 c, u32 d), (a, b, c, d))

extern "C" bool __real_C3D_FrameBegin(u8 flags);
extern "C" bool __wrap_C3D_FrameBegin(u8 flags) {
    if (pace::dry) return true;
    const u64 t = svcGetSystemTick();
    // At 30: a refresh is let by first when there is time for it. (C3D_FrameRate(30) would make a frame that is only just
    // late wait for the next thirtieth.)
    if (pace::rate == 2 && t - pace::g_sync < pace::kVbl * 0.95) gspWaitForVBlank();
    const bool ok = __real_C3D_FrameBegin(flags);
    pace::g_sync = svcGetSystemTick(); pace::g_wait += pace::g_sync - t;
    return ok;
}
extern "C" void __real_C3D_FrameEnd(u8 flags);
extern "C" void __wrap_C3D_FrameEnd(u8 flags) {
    if (pace::dry) return;
    __real_C3D_FrameEnd(flags);
    if (pace::old) pace::drawn();
}
