#include "core/mapgen.h"
#include "core/mods.h"
#include <algorithm>
#include <cmath>

namespace sts {
namespace {

constexpr float SHOP_CHANCE = 0.05F, REST_CHANCE = 0.12F, TREASURE_CHANCE = 0.0F, EVENT_CHANCE = 0.22F, ELITE_CHANCE = 0.08F;

using Rows = std::vector<std::vector<MapNode>>;

int cmpEdge(const MapEdge& a, const MapEdge& b) {            // MapEdge.compareTo
    if (a.dstX > b.dstX) return 1;
    if (a.dstX < b.dstX) return -1;
    if (a.dstY > b.dstY) return 1;
    if (a.dstY < b.dstY) return -1;
    return 0;
}
void sortEdges(std::vector<MapEdge>& e) {                     // Collections.sort is stable
    std::stable_sort(e.begin(), e.end(), [](const MapEdge& a, const MapEdge& b) { return cmpEdge(a, b) < 0; });
}
void addEdge(MapNode& n, const MapEdge& e) {                  // MapRoomNode.addEdge: skips an equal destination
    for (const MapEdge& o : n.edges) if (cmpEdge(e, o) == 0) return;
    n.edges.push_back(e);
}
int randRange(StsRandom& rng, int mn, int mx) { return rng.random((int32_t)(mx - mn)) + mn; }
int javaRound(float f) { return (int)std::floor((double)f + 0.5); }     // Math.round(float)

bool inRange(const Rows& r, int x, int y) { return y >= 0 && y < (int)r.size() && x >= 0 && x < (int)r[y].size(); }
MapNode& at(Rows& r, int x, int y) { return r[y][x]; }

const MapEdge& maxEdge(std::vector<MapEdge>& e) { sortEdges(e); return e.back(); }
const MapEdge& minEdge(std::vector<MapEdge>& e) { sortEdges(e); return e.front(); }

MapNode* nodeMaxX(const std::vector<MapNode*>& v) { MapNode* m = v[0]; for (MapNode* n : v) if (n->x > m->x) m = n; return m; }
MapNode* nodeMinX(const std::vector<MapNode*>& v) { MapNode* m = v[0]; for (MapNode* n : v) if (n->x < m->x) m = n; return m; }

MapNode* commonAncestor(MapNode* node1, MapNode* node2, int maxDepth) {
    MapNode *l, *r;
    if (node1->x < node2->y) { l = node1; r = node2; }        // sic: x against y. Kept, it changes which side is "left".
    else { l = node2; r = node1; }
    for (int cy = node1->y; cy >= 0 && cy >= node1->y - maxDepth; cy--) {
        if (l->parents.empty() || r->parents.empty()) return nullptr;
        l = nodeMaxX(l->parents);
        r = nodeMinX(r->parents);
        if (l == r) return l;
    }
    return nullptr;
}

// MapGenerator._createPaths, with the tail recursion turned into a loop.
bool createPath(DungeonMap& dm, Rows& nodes, MapEdge edge, StsRandom& rng) {
    for (;;) {
        if (!inRange(nodes, edge.dstX, edge.dstY)) return false;
        MapNode* cur = &at(nodes, edge.dstX, edge.dstY);
        if (edge.dstY + 1 >= (int)nodes.size()) {                // top row: the edge to the boss
            addEdge(*cur, MapEdge{edge.dstX, edge.dstY, 3, edge.dstY + 2, dm.nextEdgeId++});
            sortEdges(cur->edges);
            return true;
        }
        int rowWidth = (int)nodes[edge.dstY].size();
        int rowEnd = rowWidth - 1;
        int mn, mx;
        if (edge.dstX == 0) { mn = 0; mx = 1; }
        else if (edge.dstX == rowEnd) { mn = -1; mx = 0; }
        else { mn = -1; mx = 1; }

        int newX = edge.dstX + randRange(rng, mn, mx);
        int newY = edge.dstY + 1;
        if (!inRange(nodes, newX, newY)) return false;
        MapNode* target = &at(nodes, newX, newY);
        const int minGap = 3, maxGap = 5;
        const std::vector<MapNode*>& parents = target->parents;      // the original keeps iterating the first target's list
        if (!parents.empty()) {
            for (size_t pi = 0; pi < parents.size(); pi++) {
                MapNode* parent = parents[pi];
                if (parent == cur) continue;
                MapNode* anc = commonAncestor(parent, cur, maxGap);
                if (!anc) continue;
                int gap = newY - anc->y;
                if (gap < minGap) {
                    if (target->x > cur->x) {
                        newX = edge.dstX + randRange(rng, -1, 0);
                        if (newX < 0) newX = edge.dstX;
                    } else if (target->x == cur->x) {
                        newX = edge.dstX + randRange(rng, -1, 1);
                        if (newX > rowEnd) newX = edge.dstX - 1;
                        else if (newX < 0) newX = edge.dstX + 1;
                    } else {
                        newX = edge.dstX + randRange(rng, 0, 1);
                        if (newX > rowEnd) newX = edge.dstX;
                    }
                    if (!inRange(nodes, newX, newY)) return false;
                    target = &at(nodes, newX, newY);
                }
            }
        }
        if (edge.dstX != 0) {
            MapNode& left = nodes[edge.dstY][edge.dstX - 1];
            if (left.hasEdges()) { const MapEdge& re = maxEdge(left.edges); if (re.dstX > newX) newX = re.dstX; }
        }
        if (edge.dstX < rowEnd) {
            MapNode& right = nodes[edge.dstY][edge.dstX + 1];
            if (right.hasEdges()) { const MapEdge& le = minEdge(right.edges); if (le.dstX < newX) newX = le.dstX; }
        }
        if (!inRange(nodes, newX, newY)) return false;
        target = &at(nodes, newX, newY);
        MapEdge ne{edge.dstX, edge.dstY, newX, newY, dm.nextEdgeId++};
        addEdge(*cur, ne);
        sortEdges(cur->edges);
        target->parents.push_back(cur);
        edge = ne;
    }
}

bool createPaths(DungeonMap& dm, Rows& nodes, int density, StsRandom& rng) {
    int rowSize = (int)nodes[0].size() - 1;
    int first = -1;
    for (int i = 0; i < density; i++) {
        int start = randRange(rng, 0, rowSize);
        if (i == 0) first = start;
        while (start == first && i == 1) start = randRange(rng, 0, rowSize);
        if (!createPath(dm, nodes, MapEdge{start, -1, start, 0, 0}, rng)) return false;
    }
    return true;
}

void filterRedundantEdgesFromRow(Rows& map) {
    std::vector<MapEdge> existing, del;
    for (MapNode& node : map[0]) {
        if (!node.hasEdges()) continue;
        for (const MapEdge& e : node.edges) {
            for (const MapEdge& prev : existing) if (e.dstX == prev.dstX && e.dstY == prev.dstY) del.push_back(e);
            existing.push_back(e);
        }
        for (const MapEdge& d : del) {                          // ArrayList.remove(Object): first identical element
            for (size_t i = 0; i < node.edges.size(); i++) if (node.edges[i].id == d.id) { node.edges.erase(node.edges.begin() + i); break; }
        }
        del.clear();
    }
}

// ---- RoomTypeAssigner ----
bool in(RoomType r, std::initializer_list<RoomType> l) { for (RoomType x : l) if (x == r) return true; return false; }

std::vector<MapNode*> siblingsOf(Rows& map, const std::vector<MapNode*>& parents, const MapNode* n) {
    std::vector<MapNode*> s;
    for (MapNode* p : parents)
        for (const MapEdge& e : p->edges) {
            MapNode* sib = &map[e.dstY][e.dstX];
            if (sib != n) s.push_back(sib);
        }
    return s;
}
bool ruleSiblingMatches(const std::vector<MapNode*>& sibs, RoomType r) {
    for (MapNode* s : sibs)
        if (s->room != RoomType::None && in(r, {RoomType::Rest, RoomType::Monster, RoomType::Event, RoomType::Elite, RoomType::Shop}) && r == s->room) return true;
    return false;
}
bool ruleParentMatches(const std::vector<MapNode*>& parents, RoomType r) {
    for (MapNode* p : parents)
        if (p->room != RoomType::None && in(r, {RoomType::Rest, RoomType::Treasure, RoomType::Shop, RoomType::Elite}) && r == p->room) return true;
    return false;
}
bool ruleAssignableToRow(const MapNode& n, RoomType r) {
    if (n.y <= 4 && in(r, {RoomType::Rest, RoomType::Elite})) return false;
    return n.y < 13 || r != RoomType::Rest;
}
int nextRoomIndex(Rows& map, MapNode& n, const std::vector<RoomType>& list) {
    std::vector<MapNode*> sibs = siblingsOf(map, n.parents, &n);
    for (size_t i = 0; i < list.size(); i++) {
        RoomType r = list[i];
        if (!ruleAssignableToRow(n, r)) continue;
        if (!ruleParentMatches(n.parents, r) && !ruleSiblingMatches(sibs, r)) return (int)i;
        if (n.y == 0) return (int)i;
    }
    return -1;
}

} // namespace

int64_t mapRngSeed(int64_t runSeed, int actNum) {
    // Endless: actNum goes on past 3 (Exordium seed + actNum, TheCity seed + actNum * 100, TheBeyond seed + actNum * 200)
    if (actNum > 4 || (actNum == 4 && g_rules.endless)) return runSeed + (int64_t)actNum * ((actNum - 1) % 3 == 0 ? 1 : (actNum - 1) % 3 == 1 ? 100 : 200);
    switch (actNum) { case 1: return runSeed + 1; case 2: return runSeed + 2 * 100; case 3: return runSeed + 3 * 200; default: return runSeed + 4 * 300; }
}

bool generateMap(DungeonMap& out, StsRandom& rng, const MapParams& p) {
    out.rows.assign(MAP_HEIGHT, {});
    for (int y = 0; y < MAP_HEIGHT; y++) {
        out.rows[y].resize(MAP_WIDTH);
        for (int x = 0; x < MAP_WIDTH; x++) { out.rows[y][x].x = x; out.rows[y][x].y = y; }
    }
    out.nextEdgeId = 1;
    Rows& map = out.rows;
    if (!createPaths(out, map, p.onePath ? 1 : MAP_PATH_DENSITY, rng)) return false;
    filterRedundantEdgesFromRow(map);

    // AbstractDungeon.generateMap: count the nodes that will be given a type (all but row size-2), then generateRoomTypes.
    int count = 0;
    for (auto& row : map) for (MapNode& n : row) if (n.hasEdges() && n.y != (int)map.size() - 2) count++;
    float fc = (float)count;
    int shop = javaRound(fc * SHOP_CHANCE), rest = javaRound(fc * REST_CHANCE);
    int elite = p.eliteSwarm ? javaRound(fc * (ELITE_CHANCE * 2.5F)) : p.ascension >= 1 ? javaRound(fc * ELITE_CHANCE * 1.6F) : javaRound(fc * ELITE_CHANCE);
    int event = javaRound(fc * EVENT_CHANCE);
    (void)TREASURE_CHANCE;
    out.nodeCount = count; out.shopCount = shop; out.restCount = rest; out.eliteCount = elite; out.eventCount = event;

    std::vector<RoomType> list;
    for (int i = 0; i < shop; i++) list.push_back(RoomType::Shop);
    for (int i = 0; i < rest; i++) list.push_back(RoomType::Rest);
    for (int i = 0; i < elite; i++) list.push_back(RoomType::Elite);
    for (int i = 0; i < event; i++) list.push_back(RoomType::Event);

    auto assignRow = [&](int y, RoomType t) { for (MapNode& n : map[y]) if (n.room == RoomType::None) n.room = t; };
    assignRow((int)map.size() - 1, RoomType::Rest);
    assignRow(0, RoomType::Monster);
    assignRow(8, p.mimicInfestation ? RoomType::Elite : RoomType::Treasure);

    // RoomTypeAssigner.distributeRoomsAcrossMap
    int unassigned = 0;
    for (auto& row : map) for (MapNode& n : row) if (n.hasEdges() && n.room == RoomType::None) unassigned++;
    while ((int)list.size() < unassigned) list.push_back(RoomType::Monster);
    // Collections.shuffle(list, rng.random): goes straight to the XS128, so the counter is NOT advanced.
    for (int i = (int)list.size(); i > 1; i--) std::swap(list[i - 1], list[rng.raw().nextInt(i)]);
    for (auto& row : map)
        for (MapNode& n : row) {
            if (!n.hasEdges() || n.room != RoomType::None) continue;
            int idx = nextRoomIndex(map, n, list);
            if (idx >= 0) { n.room = list[idx]; list.erase(list.begin() + idx); }
        }
    for (auto& row : map) for (MapNode& n : row) if (n.hasEdges() && n.room == RoomType::None) n.room = RoomType::Monster;

    // setEmeraldElite
    if (p.placeEmeraldKey) {
        std::vector<MapNode*> elites;
        for (auto& row : map) for (MapNode& n : row) if (n.room == RoomType::Elite) elites.push_back(&n);
        if (!elites.empty()) {
            MapNode* c = elites[rng.random((int32_t)0, (int32_t)elites.size() - 1)];
            out.emeraldX = c->x; out.emeraldY = c->y;
        }
    }
    return true;
}

void generateEndingMap(DungeonMap& out) {
    out = DungeonMap{};
    out.rows.assign(MAP_HEIGHT, std::vector<MapNode>(MAP_WIDTH));       // the grid the callers index; only column 3 is used
    for (int y = 0; y < MAP_HEIGHT; y++) for (int x = 0; x < MAP_WIDTH; x++) { out.rows[y][x].x = x; out.rows[y][x].y = y; }
    const RoomType kinds[ENDING_ROWS] = {RoomType::Rest, RoomType::Shop, RoomType::Elite};
    for (int y = 0; y < ENDING_ROWS; y++) {
        MapNode& n = out.rows[y][3]; n.room = kinds[y];
        n.edges.push_back({3, y, 3, y + 1, out.nextEdgeId++});
        if (y) n.parents.push_back(&out.rows[y - 1][3]);
    }
    out.eliteCount = out.shopCount = out.restCount = 1; out.nodeCount = ENDING_ROWS;
}

} // namespace sts
