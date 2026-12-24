// Act map generation: MapGenerator + RoomTypeAssigner + the orchestration in AbstractDungeon.generateMap, ported
// quirk for quirk (including the `node1.x < node2.y` comparison in getCommonAncestor) so a seed gives the same map.
// Cosmetic jitter (MapRoomNode.offsetX/Y, MapEdge dots) uses an unseeded RNG in the original and is not part of this.
// No 3DS or rendering headers: src/core builds on the PC for tests.
#pragma once
#include <cstdint>
#include <vector>
#include "core/jrandom.h"

namespace sts {

enum class RoomType : uint8_t { None, Monster, Elite, Rest, Shop, Treasure, Event, Boss };   // Boss: the act's last room, off the grid

struct MapEdge {
    int srcX, srcY, dstX, dstY;
    uint32_t id;                         // identity (Java removes edges by reference, not by value)
};

struct MapNode {
    int x = 0, y = 0;
    std::vector<MapEdge> edges;          // kept sorted by (dstX, dstY) like the original
    std::vector<MapNode*> parents;       // duplicates are kept: the original adds a parent per incoming path
    RoomType room = RoomType::None;
    bool hasEdges() const { return !edges.empty(); }
};

constexpr int MAP_HEIGHT = 15, MAP_WIDTH = 7, MAP_PATH_DENSITY = 6;

struct DungeonMap {
    std::vector<std::vector<MapNode>> rows;     // rows[y][x]; fixed size once built, so parent pointers stay valid
    uint32_t nextEdgeId = 1;
    int emeraldX = -1, emeraldY = -1;           // the elite that carries the emerald key (-1: none)
    int eliteCount = 0, shopCount = 0, restCount = 0, eventCount = 0, nodeCount = 0;   // what generateRoomTypes decided
    DungeonMap() = default;
    DungeonMap(const DungeonMap&) = delete;
    DungeonMap& operator=(const DungeonMap&) = delete;
    DungeonMap(DungeonMap&&) = default;
    DungeonMap& operator=(DungeonMap&&) = default;
};

struct MapParams {
    int ascension = 0;                  // >= 1 makes 1.6x as many elites
    bool placeEmeraldKey = false;       // Settings.isFinalActAvailable && !Settings.hasEmeraldKey
    bool eliteSwarm = false;            // modifier: 2.5x as many elites
    bool onePath = false;               // modifier Uncertain Future: a single path
    bool mimicInfestation = false;      // endless-mode blight: row 8 holds elites instead of a treasure room
};

// TheEnding.generateSpecialMap: a rest site, a shop and an elite one above the other in column 3 (rows 0 to 2; the Heart
// is off the grid, as the other acts' bosses). Draws nothing.
constexpr int ENDING_ROWS = 3;
void generateEndingMap(DungeonMap& out);

// The seed of the act's map stream: Exordium seed+1, TheCity seed+200, TheBeyond seed+600, TheEnding seed+1200
// (actNum * 1, *100, *200, *300).
int64_t mapRngSeed(int64_t runSeed, int actNum);

// AbstractDungeon.generateMap() for acts 1 to 3. `mapRng` is consumed exactly like the original's.
// Returns false if the generator would have thrown (never seen; the 3DS build has no exceptions).
bool generateMap(DungeonMap& out, StsRandom& mapRng, const MapParams& p);

} // namespace sts
