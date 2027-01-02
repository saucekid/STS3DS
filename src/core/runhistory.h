#pragma once
// The run history (MetricData, RunData): what each floor of a run held, and the finished runs on disk.
//
// The original writes a JSON file a run and fills MetricData from every place a card, relic or choice happens. The port
// notes the floor's room, fight, event and rest choice, and finds the cards and relics by comparing the deck and the relics
// between two moments of the floor (diffDeck, diffRelics): whatever gave them, they are there. One text file a profile,
// a run a block, appended when a run ends; a block without its last line (the power went) is passed over.
#include <cstdint>
#include <string>
#include <vector>

namespace sts {
// A note is its kind and an id: 'a' card added, '-' card removed, '+' card upgraded, 'r' relic obtained, 'l' relic lost,
// 'p' potion obtained, 's' card reward passed over, 'b' Singing Bowl. An upgraded card's id ends in '+'.
struct FloorRecord {
    int floor = 0;
    char node = '?';               // the room as the map has it: M E R $ T ?, B a boss, C its chest, H the Spire Heart
    char room = '?';               // what a ? turned out to be
    int hp0 = 0, maxHp0 = 0, gold0 = 0;   // on the way in
    int hp = 0, maxHp = 0, gold = 0;      // on the way out
    std::string fight;             // the encounter's key ("" none), the damage taken and the turns
    int damage = 0, turns = 0;
    std::string event;             // the event's key
    std::string rest;              // REST DIG LIFT RECALL (a card upgraded or removed is in the notes); LIFT's count after a space
    std::vector<std::string> notes;
};
struct RunHeader {
    int cls = 0; bool victory = false; int score = 0, floor = 0;
    int64_t seed = 0; bool seedSet = false; int asc = 0;
    int mode = 0; std::string mods;                      // 0 Standard, 1 Daily Climb, 2 Custom; its modifiers' ids, commas between
    int64_t time = 0; int playtime = 0;                 // when it ended (the console's clock), its length in seconds
    int gold = 0, hp = 0, maxHp = 0;
    std::string killedBy;                               // the encounter's key; "" not in a fight
    long at = 0;                                        // where its block starts in the file
};
struct RunRecord : RunHeader {
    std::vector<std::string> deck, relics;              // ids, in order; an upgraded card's ends in '+'
    std::vector<FloorRecord> path;
};

void diffDeck(const std::vector<std::string>& before, const std::vector<std::string>& after, std::vector<std::string>& notes);
void diffRelics(const std::vector<std::string>& before, const std::vector<std::string>& after, std::vector<std::string>& notes);

std::string writeFloor(const FloorRecord& f);           // one line, tabs between the fields
bool readFloor(const std::string& s, FloorRecord& f);

std::string runText(const RunRecord& r);                // its block, as the file holds it
bool appendRun(const char* path, const RunRecord& r);   // false: not (wholly) written
std::vector<RunHeader> listRuns(const char* path);      // newest first
bool loadRun(const char* path, const RunHeader& h, RunRecord& r);
}
