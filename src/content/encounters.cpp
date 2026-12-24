#include <cstdlib>
// MonsterHelper.getEncounter for the ported encounters. Every miscRng draw and every monster constructor (each one
// draws its HP from monsterHpRng) happens in the original's order; the strong "bottom" helpers build all their
// candidates and then pick one, so the candidates that lose still cost their HP draws. The x/y jitter of
// randomXOffset / randomYOffset comes from MathUtils (unseeded, visual only) and is left out.
#include "core/unlocks.h"
#include "content/content.h"
#include "core/mods.h"
#include <string>
#include <vector>

namespace sts {

const char* const kAct1WeakEncounters[] = {"Cultist", "Jaw Worm", "2 Louse", "Small Slimes"};
const int kAct1WeakEncounterCount = 4;
const char* const kAct1StrongEncounters[] = {"Blue Slaver", "Gremlin Gang", "Looter", "Large Slime", "Lots of Slimes",
                                             "Exordium Thugs", "Exordium Wildlife", "Red Slaver", "3 Louse", "2 Fungi Beasts"};
const int kAct1StrongEncounterCount = 10;
const char* const kAct1EliteEncounters[] = {"Gremlin Nob", "Lagavulin", "3 Sentries"};
const int kAct1EliteEncounterCount = 3;

namespace {
using MonsterPtr = std::unique_ptr<Monster>;
template <class M, class... A> MonsterPtr make(Combat& c, A&&... a) { return std::make_unique<M>(c, std::forward<A>(a)...); }
template <class M> MonsterPtr placed(MonsterPtr m, float x, float y) { m->posX = x; m->posY = y; return m; }

// java.util.ArrayList.remove(int) after miscRng.random(size - 1)
std::string takeFrom(Combat& c, std::vector<std::string>& pool) {
    int i = c.rng->miscRng.random((int32_t)pool.size() - 1);
    std::string k = pool[(size_t)i]; pool.erase(pool.begin() + i); return k;
}
MonsterPtr pickOne(Combat& c, std::vector<MonsterPtr>& v) {   // monsters.get(miscRng.random(0, size - 1))
    return std::move(v[(size_t)c.rng->miscRng.random(0, (int32_t)v.size() - 1)]);
}

MonsterPtr louse(Combat& c, float x, float y) { bool normal = c.rng->miscRng.randomBoolean(); return make<Louse>(c, !normal, x, y); }
MonsterPtr slaver(Combat& c, float x, float y) {
    if (c.rng->miscRng.randomBoolean()) return make<SlaverRed>(c, x, y);
    return make<SlaverBlue>(c, x, y);
}
} // namespace
MonsterPtr makeGremlin(Combat& c, const std::string& k, float x, float y) {   // MonsterHelper.getGremlin
    if (k == "GremlinWarrior") return make<GremlinWarrior>(c, x, y);
    if (k == "GremlinThief") return make<GremlinThief>(c, x, y);
    if (k == "GremlinFat") return make<GremlinFat>(c, x, y);
    if (k == "GremlinTsundere") return make<GremlinTsundere>(c, x, y);
    return make<GremlinWizard>(c, x, y);
}
namespace {
MonsterPtr gremlin(Combat& c, const std::string& k, float x, float y) { return makeGremlin(c, k, x, y); }
MonsterPtr smallSlime(Combat& c, const std::string& k, float x, float y) {
    if (k == "SpikeSlime_S") return make<SpikeSlimeS>(c, x, y);
    return make<AcidSlimeS>(c, x, y);
}
MonsterPtr weakWildlife(Combat& c, float x, float y) {      // bottomGetWeakWildlife
    std::vector<MonsterPtr> v;
    v.push_back(louse(c, x, y)); v.push_back(make<SpikeSlimeM>(c, x, y)); v.push_back(make<AcidSlimeM>(c, x, y));
    return pickOne(c, v);
}
MonsterPtr strongWildlife(Combat& c, float x, float y) {    // bottomGetStrongWildlife
    std::vector<MonsterPtr> v;
    v.push_back(make<FungiBeast>(c, x, y)); v.push_back(placed<JawWorm>(make<JawWorm>(c), x, y));
    return pickOne(c, v);
}
MonsterPtr strongHumanoid(Combat& c, float x, float y) {    // bottomGetStrongHumanoid
    std::vector<MonsterPtr> v;
    v.push_back(placed<Cultist>(make<Cultist>(c), x, y)); v.push_back(slaver(c, x, y)); v.push_back(make<Looter>(c, x, y));
    return pickOne(c, v);
}
float byrdY() { return 25.0f + (float)(std::rand() % 4501) / 100.0f; }
MonsterPtr cultist(Combat& c, float x, float y, bool talky) {
    auto m = placed<Cultist>(make<Cultist>(c), x, y); static_cast<Cultist*>(m.get())->talky = talky; return m;
}
} // namespace

bool buildEncounter(Combat& c, const char* key) {
    std::string k = key;
    std::vector<MonsterPtr> g;
    if (k == "Cultist") g.push_back(placed<Cultist>(make<Cultist>(c), 0.0f, -10.0f));
    else if (k == "Jaw Worm") g.push_back(placed<JawWorm>(make<JawWorm>(c), 0.0f, 25.0f));
    else if (k == "2 Louse") { g.push_back(louse(c, -200.0f, 10.0f)); g.push_back(louse(c, 80.0f, 30.0f)); }
    else if (k == "3 Louse") { g.push_back(louse(c, -350.0f, 25.0f)); g.push_back(louse(c, -125.0f, 10.0f)); g.push_back(louse(c, 80.0f, 30.0f)); }
    else if (k == "Small Slimes") {
        if (c.rng->miscRng.randomBoolean()) { g.push_back(make<SpikeSlimeS>(c, -230.0f, 32.0f)); g.push_back(make<AcidSlimeM>(c, 35.0f, 8.0f)); }
        else { g.push_back(make<AcidSlimeS>(c, -230.0f, 32.0f)); g.push_back(make<SpikeSlimeM>(c, 35.0f, 8.0f)); }
    }
    else if (k == "Blue Slaver") g.push_back(make<SlaverBlue>(c, 0.0f, 0.0f));
    else if (k == "Red Slaver") g.push_back(make<SlaverRed>(c, 0.0f, 0.0f));
    else if (k == "Looter") g.push_back(make<Looter>(c, 0.0f, 0.0f));
    else if (k == "Large Slime") {
        bool acid = c.rng->miscRng.randomBoolean();
        g.push_back(make<LargeSlime>(c, acid, 0.0f, 0.0f));
    }
    else if (k == "2 Fungi Beasts") { g.push_back(make<FungiBeast>(c, -400.0f, 30.0f)); g.push_back(make<FungiBeast>(c, -40.0f, 20.0f)); }
    else if (k == "Gremlin Gang") {                          // spawnGremlins
        std::vector<std::string> pool = {"GremlinWarrior", "GremlinWarrior", "GremlinThief", "GremlinThief", "GremlinFat", "GremlinFat",
                                         "GremlinTsundere", "GremlinWizard"};
        const float xy[4][2] = {{-320.0f, 25.0f}, {-160.0f, -12.0f}, {25.0f, -35.0f}, {205.0f, 40.0f}};
        for (auto& p : xy) { std::string key2 = takeFrom(c, pool); g.push_back(gremlin(c, key2, p[0], p[1])); }
    }
    else if (k == "Lots of Slimes") {                        // spawnManySmallSlimes
        std::vector<std::string> pool = {"SpikeSlime_S", "SpikeSlime_S", "SpikeSlime_S", "AcidSlime_S", "AcidSlime_S"};
        const float xy[5][2] = {{-480.0f, 30.0f}, {-320.0f, 2.0f}, {-160.0f, 32.0f}, {10.0f, -12.0f}, {200.0f, 9.0f}};
        for (auto& p : xy) { std::string key2 = takeFrom(c, pool); g.push_back(smallSlime(c, key2, p[0], p[1])); }
    }
    else if (k == "Exordium Thugs") {                        // bottomHumanoid
        g.push_back(weakWildlife(c, -160.0f, 20.0f));
        g.push_back(strongHumanoid(c, 130.0f, 20.0f));
    }
    else if (k == "Exordium Wildlife") {                     // bottomWildlife (numMonster is always 2)
        g.push_back(strongWildlife(c, -150.0f, 20.0f));
        g.push_back(weakWildlife(c, 150.0f, 20.0f));
    }
    // The City (MonsterHelper.getEncounter); the Byrds' heights are MathUtils.random(25, 70), a display roll
    else if (k == "Spheric Guardian") g.push_back(make<SphericGuardian>(c, 0.0f, 0.0f));
    else if (k == "Chosen") g.push_back(make<Chosen>(c, 0.0f, 0.0f));
    else if (k == "Shell Parasite") g.push_back(make<ShelledParasite>(c, -20.0f, 10.0f));
    else if (k == "3 Byrds") { for (float x : {-360.0f, -80.0f, 200.0f}) g.push_back(make<Byrd>(c, x, byrdY())); }
    else if (k == "4 Byrds") { for (float x : {-470.0f, -210.0f, 50.0f, 310.0f}) g.push_back(make<Byrd>(c, x, byrdY())); }
    else if (k == "2 Thieves") { g.push_back(make<Looter>(c, -200.0f, 15.0f)); g.push_back(make<Mugger>(c, 80.0f, 0.0f)); }
    else if (k == "Chosen and Byrds") { g.push_back(make<Byrd>(c, -170.0f, byrdY())); g.push_back(make<Chosen>(c, 80.0f, 0.0f)); }
    else if (k == "Sentry and Sphere") { g.push_back(make<Sentry>(c, -305.0f, 30.0f)); g.push_back(make<SphericGuardian>(c, 0.0f, 0.0f)); }
    else if (k == "Cultist and Chosen") { g.push_back(cultist(c, -230.0f, 15.0f, false)); g.push_back(make<Chosen>(c, 100.0f, 25.0f)); }
    else if (k == "3 Cultists") {
        g.push_back(cultist(c, -465.0f, -20.0f, false)); g.push_back(cultist(c, -130.0f, 15.0f, false)); g.push_back(cultist(c, 200.0f, -5.0f, true));
    }
    // The Beyond (MonsterHelper.getEncounter / spawnShapes)
    else if (k == "3 Darklings") { g.push_back(make<Darkling>(c, -440.0f, 10.0f)); g.push_back(make<Darkling>(c, -140.0f, 30.0f)); g.push_back(make<Darkling>(c, 180.0f, -5.0f)); }
    else if (k == "Orb Walker") g.push_back(make<OrbWalker>(c, -30.0f, 20.0f));
    else if (k == "2 Orb Walkers") { g.push_back(make<OrbWalker>(c, -250.0f, 32.0f)); g.push_back(make<OrbWalker>(c, 150.0f, 26.0f)); }
    else if (k == "Spire Growth") g.push_back(std::make_unique<SpireGrowth>(c));
    else if (k == "Transient") g.push_back(std::make_unique<Transient>(c));
    else if (k == "Maw") g.push_back(make<Maw>(c, -70.0f, 20.0f));
    else if (k == "Writhing Mass") g.push_back(std::make_unique<WrithingMass>(c));
    else if (k == "Giant Head") g.push_back(std::make_unique<GiantHead>(c));
    else if (k == "Time Eater") g.push_back(std::make_unique<TimeEater>(c));
    else if (k == "Donu and Deca") { g.push_back(std::make_unique<Deca>(c)); g.push_back(std::make_unique<Donu>(c)); }
    else if (k == "Awakened One") {
        g.push_back(cultist(c, -590.0f, 10.0f, false)); g.push_back(cultist(c, -298.0f, -10.0f, false));
        g.push_back(std::make_unique<AwakenedOne>(c, 100.0f, 15.0f));
    }
    // The Ending
    else if (k == "Shield and Spear") {
        c.surroundedFight = true;                            // nextRoomTransition: the player stands at WIDTH / 2
        g.push_back(std::make_unique<SpireShield>(c)); g.push_back(std::make_unique<SpireSpear>(c));
    }
    else if (k == "The Heart") g.push_back(std::make_unique<CorruptHeart>(c));
    else if (k == "Nemesis") g.push_back(std::make_unique<Nemesis>(c));
    else if (k == "Reptomancer") {                           // the dagger at POSX[1], the Reptomancer, the dagger at POSX[0]
        g.push_back(std::make_unique<SnakeDagger>(c, Reptomancer::POSX[1], Reptomancer::POSY[1]));
        g.push_back(std::make_unique<Reptomancer>(c));
        g.push_back(std::make_unique<SnakeDagger>(c, Reptomancer::POSX[0], Reptomancer::POSY[0]));
    }
    else if (k == "Jaw Worm Horde") {
        g.push_back(placed<JawWorm>(make<JawWorm>(c, true), -490.0f, -5.0f));
        g.push_back(placed<JawWorm>(make<JawWorm>(c, true), -150.0f, 20.0f));
        g.push_back(placed<JawWorm>(make<JawWorm>(c, true), 175.0f, 5.0f));
    }
    else if (k == "Sphere and 2 Shapes") {                   // getAncientShape twice (miscRng.random(2)), then the Sphere
        auto shape = [&](float x, float y) -> MonsterPtr {
            switch (c.rng->miscRng.random((int32_t)2)) {
            case 0: return make<Spiker>(c, x, y);
            case 1: return make<Repulsor>(c, x, y);
            default: return make<Exploder>(c, x, y);
            }
        };
        g.push_back(shape(-435.0f, 10.0f)); g.push_back(shape(-210.0f, 0.0f));
        g.push_back(make<SphericGuardian>(c, 110.0f, 10.0f));
    }
    else if (k == "3 Shapes" || k == "4 Shapes") {
        std::vector<std::string> pool = {"Repulsor", "Repulsor", "Exploder", "Exploder", "Spiker", "Spiker"};
        const float xy[4][2] = {{-480.0f, 6.0f}, {-240.0f, -6.0f}, {0.0f, -12.0f}, {240.0f, 12.0f}};
        for (int i = 0; i < (k == "3 Shapes" ? 3 : 4); i++) {
            std::string s = takeFrom(c, pool);
            if (s == "Repulsor") g.push_back(make<Repulsor>(c, xy[i][0], xy[i][1]));
            else if (s == "Spiker") g.push_back(make<Spiker>(c, xy[i][0], xy[i][1]));
            else g.push_back(make<Exploder>(c, xy[i][0], xy[i][1]));
        }
    }
    else if (k == "Champ") g.push_back(std::make_unique<Champ>(c));
    else if (k == "Automaton") g.push_back(std::make_unique<BronzeAutomaton>(c));
    else if (k == "Collector") g.push_back(std::make_unique<TheCollector>(c));
    else if (k == "Gremlin Leader") {                        // spawnGremlin twice (the full pool each time), then the leader
        static const char* const pool[] = {"GremlinWarrior", "GremlinWarrior", "GremlinThief", "GremlinThief", "GremlinFat",
                                           "GremlinFat", "GremlinTsundere", "GremlinWizard"};
        for (int i = 0; i < 2; i++) { const char* gk = pool[c.rng->miscRng.random(0, 7)]; g.push_back(gremlin(c, gk, i ? -170.0f : -366.0f, i ? 6.0f : -4.0f)); }
        g.push_back(std::make_unique<GremlinLeader>(c));
    }
    else if (k == "Slavers") {
        g.push_back(make<SlaverBlue>(c, -385.0f, -15.0f)); g.push_back(make<Taskmaster>(c, -133.0f, 0.0f)); g.push_back(make<SlaverRed>(c, 125.0f, -30.0f));
    }
    else if (k == "Book of Stabbing") g.push_back(std::make_unique<BookOfStabbing>(c));
    else if (k == "Snake Plant") g.push_back(make<SnakePlant>(c, -30.0f, -30.0f));
    else if (k == "Snecko") g.push_back(make<Snecko>(c, 0.0f, 0.0f));
    else if (k == "Centurion and Healer") { g.push_back(make<Centurion>(c, -200.0f, 15.0f)); g.push_back(make<Healer>(c, 120.0f, 0.0f)); }
    else if (k == "Shelled Parasite and Fungi") { g.push_back(make<ShelledParasite>(c, -260.0f, 15.0f)); g.push_back(make<FungiBeast>(c, 120.0f, 0.0f)); }
    else if (k == "Slime Boss") g.push_back(make<SlimeBoss>(c));
    else if (k == "The Guardian") g.push_back(make<TheGuardian>(c));
    else if (k == "Hexaghost") g.push_back(make<Hexaghost>(c));
    else if (k == "Gremlin Nob") g.push_back(make<GremlinNob>(c, 0.0f, 0.0f));
    // the City events' fights
    else if (k == "Masked Bandits") {
        g.push_back(make<BanditPointy>(c, -320.0f, 0.0f)); g.push_back(make<BanditLeader>(c, -75.0f, -6.0f)); g.push_back(make<BanditBear>(c, 150.0f, -6.0f));
    }
    else if (k == "Colosseum Nobs") { g.push_back(make<Taskmaster>(c, -270.0f, 15.0f)); g.push_back(make<GremlinNob>(c, 130.0f, 0.0f)); }
    else if (k == "Colosseum Slavers") { g.push_back(make<SlaverBlue>(c, -270.0f, 15.0f)); g.push_back(make<SlaverRed>(c, 130.0f, 0.0f)); }
    else if (k == "Lagavulin") g.push_back(make<Lagavulin>(c, true));
    else if (k == "Lagavulin Event") g.push_back(make<Lagavulin>(c, false));
    else if (k == "The Mushroom Lair") {   // the Mushrooms event's fight
        g.push_back(make<FungiBeast>(c, -450.0f, 30.0f)); g.push_back(make<FungiBeast>(c, -145.0f, 20.0f)); g.push_back(make<FungiBeast>(c, 180.0f, 15.0f));
    }
    else if (k == "3 Sentries") { g.push_back(make<Sentry>(c, -330.0f, 25.0f)); g.push_back(make<Sentry>(c, -85.0f, 10.0f)); g.push_back(make<Sentry>(c, 140.0f, 30.0f)); }
    else return false;
    for (auto& m : g) c.adopt(std::move(m));
    return true;
}

// ---- Exordium's fight order (dungeons/Exordium.java)
static std::vector<std::string> exordiumExclusions(const MonsterLists& l) {
    if (l.monsters.empty()) return {};               // (the original would throw here; it never happens in a run)
    const std::string& last = l.monsters.back();
    // the switch falls through from Looter into the empty Jaw Worm / Cultist / default cases
    if (last == "Looter") return {"Exordium Thugs"};
    if (last == "Blue Slaver") return {"Red Slaver", "Exordium Thugs"};
    if (last == "2 Louse") return {"3 Louse"};
    if (last == "Small Slimes") return {"Large Slime", "Lots of Slimes"};
    return {};
}
static void exordiumWeak(MonsterLists& out, StsRandom& rng, int count) {
    std::vector<MonsterInfo> m = {{"Cultist", 2.0f}, {"Jaw Worm", 2.0f}, {"2 Louse", 2.0f}, {"Small Slimes", 2.0f}};
    normalizeWeights(m);
    populateMonsterList(out, m, count, false, rng);
}
void generateExordiumStrong(MonsterLists& out, StsRandom& rng, int count) {
    std::vector<MonsterInfo> m = {{"Blue Slaver", 2.0f}, {"Gremlin Gang", 1.0f}, {"Looter", 2.0f}, {"Large Slime", 2.0f},
                                  {"Lots of Slimes", 1.0f}, {"Exordium Thugs", 1.5f}, {"Exordium Wildlife", 1.5f},
                                  {"Red Slaver", 1.0f}, {"3 Louse", 2.0f}, {"2 Fungi Beasts", 2.0f}};
    normalizeWeights(m);
    populateFirstStrongEnemy(out, m, exordiumExclusions(out), rng);
    populateMonsterList(out, m, count, false, rng);
}
void generateExordiumElites(MonsterLists& out, StsRandom& rng, int count) {
    std::vector<MonsterInfo> m = {{"Gremlin Nob", 1.0f}, {"Lagavulin", 1.0f}, {"3 Sentries", 1.0f}};
    normalizeWeights(m);
    populateMonsterList(out, m, count, true, rng);
}
void generateExordiumMonsters(MonsterLists& out, StsRandom& rng) {
    exordiumWeak(out, rng, 3);
    generateExordiumStrong(out, rng, 12);
    generateExordiumElites(out, rng, 10);
}

std::vector<std::string> initializeExordiumBoss(StsRandom& rng) {
    std::vector<std::string> b = {"The Guardian", "Hexaghost", "Slime Boss"};
    rng.shuffleLikeCardGroup(b.data(), (int)b.size());
    return b;
}

// ---- The City's fight order (dungeons/TheCity.java)
static std::vector<std::string> cityExclusions(const MonsterLists& l) {
    if (l.monsters.empty()) return {};
    const std::string& last = l.monsters.back();
    if (last == "Spheric Guardian") return {"Sentry and Sphere"};
    if (last == "3 Byrds") return {"Chosen and Byrds"};
    if (last == "Chosen") return {"Chosen and Byrds", "Cultist and Chosen"};
    return {};
}
static void cityWeak(MonsterLists& out, StsRandom& rng, int count) {
    std::vector<MonsterInfo> m = {{"Spheric Guardian", 2.0f}, {"Chosen", 2.0f}, {"Shell Parasite", 2.0f}, {"3 Byrds", 2.0f},
                                  {"2 Thieves", 2.0f}};
    normalizeWeights(m);
    populateMonsterList(out, m, count, false, rng);
}
void generateCityStrong(MonsterLists& out, StsRandom& rng, int count) {
    std::vector<MonsterInfo> m = {{"Chosen and Byrds", 2.0f}, {"Sentry and Sphere", 2.0f}, {"Snake Plant", 6.0f}, {"Snecko", 4.0f},
                                  {"Centurion and Healer", 6.0f}, {"Cultist and Chosen", 3.0f}, {"3 Cultists", 3.0f},
                                  {"Shelled Parasite and Fungi", 3.0f}};
    normalizeWeights(m);
    populateFirstStrongEnemy(out, m, cityExclusions(out), rng);
    populateMonsterList(out, m, count, false, rng);
}
void generateCityElites(MonsterLists& out, StsRandom& rng, int count) {
    std::vector<MonsterInfo> m = {{"Gremlin Leader", 1.0f}, {"Slavers", 1.0f}, {"Book of Stabbing", 1.0f}};
    normalizeWeights(m);
    populateMonsterList(out, m, count, true, rng);
}
void generateCityMonsters(MonsterLists& out, StsRandom& rng) {
    cityWeak(out, rng, 2);
    generateCityStrong(out, rng, 12);
    generateCityElites(out, rng, 10);
}
std::vector<std::string> initializeCityBoss(StsRandom& rng) {
    std::vector<std::string> b = {"Automaton", "Collector", "Champ"};
    rng.shuffleLikeCardGroup(b.data(), (int)b.size());
    return b;
}

// ---- The Beyond's fight order (dungeons/TheBeyond.java). Its fights are not ported yet: startFight stands them in.
static std::vector<std::string> beyondExclusions(const MonsterLists& l) {
    if (l.monsters.empty()) return {};
    const std::string& last = l.monsters.back();
    if (last == "3 Darklings") return {"3 Darklings"};
    if (last == "Orb Walker") return {"Orb Walker"};
    if (last == "3 Shapes") return {"4 Shapes"};
    return {};
}
static void beyondWeak(MonsterLists& out, StsRandom& rng, int count) {
    std::vector<MonsterInfo> m = {{"3 Darklings", 2.0f}, {"Orb Walker", 2.0f}, {"3 Shapes", 2.0f}};
    normalizeWeights(m);
    populateMonsterList(out, m, count, false, rng);
}
void generateBeyondStrong(MonsterLists& out, StsRandom& rng, int count) {
    std::vector<MonsterInfo> m = {{"Spire Growth", 1.0f}, {"Transient", 1.0f}, {"4 Shapes", 1.0f}, {"Maw", 1.0f},
                                  {"Sphere and 2 Shapes", 1.0f}, {"Jaw Worm Horde", 1.0f}, {"3 Darklings", 1.0f},
                                  {"Writhing Mass", 1.0f}};
    normalizeWeights(m);
    populateFirstStrongEnemy(out, m, beyondExclusions(out), rng);
    populateMonsterList(out, m, count, false, rng);
}
void generateBeyondElites(MonsterLists& out, StsRandom& rng, int count) {
    std::vector<MonsterInfo> m = {{"Giant Head", 2.0f}, {"Nemesis", 2.0f}, {"Reptomancer", 2.0f}};
    normalizeWeights(m);
    populateMonsterList(out, m, count, true, rng);
}
void generateBeyondMonsters(MonsterLists& out, StsRandom& rng) {
    beyondWeak(out, rng, 2);
    generateBeyondStrong(out, rng, 12);
    generateBeyondElites(out, rng, 10);
}
std::vector<std::string> initializeBeyondBoss(StsRandom& rng) {   // every boss seen: the three, shuffled
    std::vector<std::string> b = {"Awakened One", "Time Eater", "Donu and Deca"};
    rng.shuffleLikeCardGroup(b.data(), (int)b.size());
    return b;
}

// ---- By act (AbstractDungeon's overridden generators)
void generateActMonsters(int act, MonsterLists& out, StsRandom& rng) {
    out = MonsterLists{};                              // dungeonTransitionSetup: monsterList / eliteMonsterList.clear()
    if (act >= 4) { out.monsters.assign(3, "Shield and Spear"); out.elites = out.monsters; return; }   // TheEnding: no draw
    if (act >= 3) generateBeyondMonsters(out, rng); else if (act == 2) generateCityMonsters(out, rng); else generateExordiumMonsters(out, rng);
}
void generateActStrong(int act, MonsterLists& out, StsRandom& rng, int count) {
    if (act >= 4) return;                              // TheEnding's generators are empty
    if (act >= 3) generateBeyondStrong(out, rng, count); else if (act == 2) generateCityStrong(out, rng, count); else generateExordiumStrong(out, rng, count);
}
void generateActElites(int act, MonsterLists& out, StsRandom& rng, int count) {
    if (act >= 4) return;
    if (act >= 3) generateBeyondElites(out, rng, count); else if (act == 2) generateCityElites(out, rng, count); else generateExordiumElites(out, rng, count);
}
std::vector<std::string> initializeActBoss(int act, StsRandom& rng, bool (*seen)(const char* key)) {
    if (act >= 4) return {"The Heart", "The Heart", "The Heart"};
    if (seen && !g_rules.daily) for (const BossKey *b = actBossKeys(act), *e = b + 3; b != e; b++)
        if (!seen(b->key)) return {b->boss, b->boss};      // bossList.size() == 1: added twice; nothing drawn
    return act >= 3 ? initializeBeyondBoss(rng) : act == 2 ? initializeCityBoss(rng) : initializeExordiumBoss(rng);
}

} // namespace sts
