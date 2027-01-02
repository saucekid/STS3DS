// Draws src/spine skeletons on the 3DS with citro3d, between citro2d batches (it flushes citro2d first and hands the
// GPU back with C2D_Prepare). Skeleton files come from romfs/spine (tools/pack_proto.py).
#pragma once
#include <3ds.h>
#include <atomic>
#include <citro3d.h>
#include <functional>
#include <memory>
#include <string>
#include "spine/spine.h"

namespace gfx {

struct SpineAsset {
    std::string name;
    spine::Atlas atlas;
    spine::SkeletonData data;
    mutable C3D_Tex tex{};
    mutable bool out = false; mutable u32 drawn = 0;   // small memory: its texture is let go until it is drawn again; the frame it last was
    bool ok = false;
    std::atomic<int> state{0};       // 0 waiting for the worker, 1 being read, 2 read (no texture yet), 3 done
    bool parsed = false; std::string t3x; const char* fail = nullptr;
};

// romfs:/spine/<name>.{json,atlas,t3x}, loaded once and kept (the Act 1 set is small).
const SpineAsset* spineAsset(const char* name);
// Reads an asset ahead of its use, on a worker thread (the parsing is most of a fight's loading pause); spinePump, once a
// frame while nothing moves, gives one that is ready its texture. spineAsset takes over whatever is not done yet.
void spinePrefetch(const char* name);
void spinePump();
bool spineReading();              // the worker still has some to read
const char* spineLastFail();     // dev: the step the last failed spineAsset stopped at (nullptr once one loads)

struct SpineTint { float r = 1, g = 1, b = 1, a = 1; float flash = 0; float fr = 1, fg = 1, fb = 1;
                   float flipX = 1; };   // -1: mirrored about x (AbstractCreature.flipHorizontal)

bool spineInit();
void spineFini();
// Call once per frame before the first spineDraw (recycles the vertex buffer of two frames ago).
void spineBeginFrame();
void spineForget(const std::function<bool(const std::string&)>& keep);   // as much heap as is over the limit: whole skeletons, the one drawn longest ago first. None of them may be in use
void spinePurge();               // small memory: every skeleton's texture goes (none drawn in the last frames)
int spineEpoch();                // how many draws so far: each leaves citro2d's plain blend and depth state behind
// The screen the next spineDraw goes to: 400 (top, the default) or 320 (touch). Set it back to 400 after.
void spineTarget(int width);
// The depth the next spineDraw writes (0.5 by default: the room's creatures). Set it back to 0.5 after.
void spineDepth(float z);
// Draws the skeleton's last pose with its origin at screen (x, y), scaled (y up in the skeleton, down on screen).
// tint multiplies; flash blends toward (fr, fg, fb) by `flash` (hit flashes).
void spineDraw(const spine::Skeleton& sk, const SpineAsset& asset, float x, float y, float scale, const SpineTint& tint = {});

} // namespace gfx
