// Old 3DS: keeps the game at its speed when the machine cannot draw 60 frames a second.
//
// The game moves on one sixtieth of a second a frame, in its logic and in its draw code (stereo.h). A frame that comes
// late is made up for with a whole step whose drawing is switched off: everything moves on, nothing reaches the GPU. When
// frames keep coming late the picture settles at a steady 30 with two steps a frame, and goes back to 60 once there is
// room for it. On a New 3DS none of this runs.
#pragma once
#include <3ds.h>
#include <citro3d.h>
#include <string>
namespace pace {
extern bool dry;                 // this step is not drawn: the calls listed in the Makefile's WRAPS do nothing
extern bool stale; extern void (*stateNow)();   // the UI's blend state has changed since the last draw: sent before the next one
extern int rate;                 // steps a drawn frame: 1, or 2 at 30 frames a second
extern int extra;                // steps more for each, never drawn: the game so many times faster (Super Fast Mode)
extern bool old;                 // an Old 3DS (2DS): slower, 64 MB
extern bool small;               // little memory: 16-bit textures (lowmem.cpp), few sounds kept (sfx.cpp)
#if defined(STS3DS_DEV)
extern double ms[3]; extern int n[2], force;
#endif
void init(bool isNew);
bool low();                      // a New 3DS with little linear memory left
bool tight();                    // small memory, and little of it left: the caches let go of what was used longest ago
void toVram(C3D_Tex* t);         // small memory: a texture that stays for good into the video memory, where it fits
std::string lowPath(const char* path);   // small memory: the sheet's copy in romfs/low, or empty
void shrink(C3D_Tex* t);         // where memory is small: a 32-bit texture to 16 bits
void step();                     // at the top of the main loop: decides `dry`
}
