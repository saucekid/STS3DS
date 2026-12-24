// STS3DS entry point: speedup, memory-mode relaunch, then hand over to the UI.
#include <3ds.h>
#include <citro3d.h>
#include <sys/stat.h>
#include <cstdio>
#include "gfx/pace.h"
#include "ui/proto.h"

extern "C" {
// The regular heap is fixed and the linear heap takes the rest, so the system can never panic before main()
// when it starts us in a smaller memory mode. Tune after measuring.
u32 __ctru_heap_size = 12 * 1024 * 1024;
}

int main() {
    bool isNew = false; APT_CheckNew3DS(&isNew);
    if (isNew) osSetSpeedupEnable(true);   // 804 MHz + L2 (the CIA also asks for it in the .rsf)
    pace::init(isNew);                     // an Old 3DS (2DS): 268 MHz and 64 MB, which hold the game as it is; see pace.h
    // An installed title asks for the 124 MB mode in its exheader, but a New 3DS only applies it when the system itself
    // launches the title. Relaunch once through the system; a flag on the SD card stops a loop if that still gets the
    // small mode. A .3dsx can't be relaunched this way and keeps what the launcher gave it.
    const char* flag = "sdmc:/sts3ds/relaunch.flag";
    if (isNew && osGetMemRegionSize(MEMREGION_APPLICATION) < 90u * 1024 * 1024 && !envIsHomebrew()) {
        if (FILE* f = std::fopen(flag, "rb")) std::fclose(f);
        else {
            mkdir("sdmc:/sts3ds", 0777);
            if (FILE* w = std::fopen(flag, "wb")) { std::fputs("1\n", w); std::fclose(w); }
            aptSetChainloaderToSelf();
            return 0;
        }
    }
    std::remove(flag);   // started (or gave up): the next small-mode start may relaunch again
    return proto::run();
}
