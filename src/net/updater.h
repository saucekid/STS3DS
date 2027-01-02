#pragma once
// A newer version of the port, as the code-only update CIA (tools/make_update.py) from the newest GitHub release: looked for once behind
// the main menu, fetched and installed when the player asks for it. Only an installed game (.cia) can take one.
#include "net.h"
namespace updater {
enum State { OFF, LOOKING, SAME, NEWER, REBUILD, GETTING, PLACING, DONE, FAILED, WAITS };   // WAITS: it is installed already, but this is still the old program; REBUILD: newer, but its art is packed another way: the builder's turn
State state();
void look();                                      // once; later calls do nothing
void get();                                       // NEWER or FAILED
const char* newest(); const char* note();         // "1.2.0", and what is in it, a change a line
net::Error why();
uint32_t size();
void tend();                                      // once a frame: awake while it works, and no HOME button while it installs
void restart();                                   // after DONE, as the program ends: the system starts the new one
}
