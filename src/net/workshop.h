#pragma once
// The mod workshop: converted PC mods that people share, listed in a GitHub repository (tools/workshop.py) and put on the SD card from the
// Mods screen. They hold nothing of the game: the cards' frames are added here, from this game's own romfs:/frames.bin.
#include <vector>
#include "net.h"
namespace workshop {
struct Item { std::string id, name, author, version, about; uint32_t size = 0; uint8_t sha[32] = {}; int cards = 0, relics = 0, format = 0; };
enum State { OFF, LOOKING, READY, GETTING, FAILED };
State state();
net::Error why();
void look();                                      // fetches the list (again)
const std::vector<Item>& items();                 // READY, GETTING and after: not while it is LOOKING
bool get(int i);                                  // into mods/<id>.new, which takes its place at the next start
int getting();                                    // which one is on its way, or -1
bool waiting(const std::string& id);              // fetched or to be removed: done at the next start
bool leaving(const std::string& id);              // ...to be removed
void remove(const std::string& id, bool yes);     // at the next start
bool changed();                                   // something waits for it
void settle(const char* mods);                    // at the start, before the mods are read: what was waiting
bool goodId(const std::string& s);
}
