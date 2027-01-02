#include <set>
// Host tests for src/core. Build: `make test` (MSVC via tools/host_build.cmd).
// Golden values must come from the ORIGINAL game's Java (see docs/testing.md); until then only invariants are checked.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdint>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>
#include "core/jrandom.h"
#include "core/mapgen.h"
#include "core/card.h"
#include <algorithm>
#include <memory>
#if __has_include("content/cards.gen.cpp")
#include "content/cards.gen.cpp"      // generated from the user's game (tools/gen_cards.py); absent on a fresh clone
#define HAVE_CARD_DEFS 1
#include "core/combat.h"
#include "core/mods.h"
#include "core/potion.h"
#include "core/rewards.h"
#include "core/character.h"
#include <cmath>
#include "content/content.h"
#include "core/relic.h"
#include "core/seed.h"
#include "core/rooms.h"
#include "core/events.h"
#include "core/shop.h"
#include "core/runhistory.h"
#include "core/score.h"
#include "core/unlocks.h"
#endif

static int fails = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

// Golden check against output dumped from the original game classes (tools/gen_golden_random.sh).
static int goldenRandom() {
    using namespace sts;
    std::ifstream in("tests/host/golden_random.txt");
    if (!in) { std::printf("SKIP golden_random.txt missing (run tools/gen_golden_random.sh)\n"); return -1; }
    std::string line; int lines = 0, vals = 0;
    while (std::getline(in, line)) {
        std::istringstream ss(line); std::string op; long long seed; ss >> seed >> op;
        std::vector<std::string> t; std::string w; while (ss >> w) t.push_back(w);
        auto hex = [](const std::string& x) { return (uint64_t)std::strtoull(x.c_str(), nullptr, 16); };
        auto dec = [](const std::string& x) { return (int64_t)std::strtoll(x.c_str(), nullptr, 10); };
        auto bad = [&](size_t i) { std::printf("FAIL seed %lld %s value #%zu (%s)\n", seed, op.c_str(), i, t[i].c_str()); fails++; };
        auto fbits = [](float f) { uint32_t u; std::memcpy(&u, &f, 4); return u; };
        auto dbits = [](double d) { uint64_t u; std::memcpy(&u, &d, 8); return u; };
        lines++;
        size_t n = t.size();
        if (op.rfind("ju_", 0) == 0) {
            JavaRandom j(seed);
            for (size_t i = 0; i < n; i++) {
                bool ok = false;
                if (op == "ju_int10") ok = j.nextInt(10) == dec(t[i]);
                else if (op == "ju_int16") ok = j.nextInt(16) == dec(t[i]);
                else if (op == "ju_int1000003") ok = j.nextInt(1000003) == dec(t[i]);
                else if (op == "ju_long") ok = j.nextLong() == dec(t[i]);
                else if (op == "ju_double") ok = dbits(j.nextDouble()) == hex(t[i]);
                else if (op == "ju_float") ok = fbits(j.nextFloat()) == (uint32_t)hex(t[i]);
                else if (op == "ju_bool") ok = (int)j.nextBoolean() == dec(t[i]);
                vals++; if (!ok) { bad(i); break; }
            }
        } else if (op.rfind("shuffle", 0) == 0) {          // "counter C v v v ..." the shuffled list of 0..n-1
            int cnt = std::atoi(op.c_str() + 7);
            StsRandom r(seed);
            std::vector<int> v(cnt); for (int i = 0; i < cnt; i++) v[i] = i;
            r.shuffleLikeCardGroup(v.data(), cnt);
            vals++; if (t[0] != "counter" || r.counter != dec(t[1])) bad(1);
            for (int i = 0; i < cnt; i++) { vals++; if (v[i] != dec(t[2 + i])) { bad(2 + i); break; } }
        } else if (op.rfind("xs_", 0) == 0) {
            XS128 x(seed);
            for (size_t i = 0; i < n; i++) {
                bool ok = false;
                if (op == "xs_long") ok = x.nextLong() == dec(t[i]);
                else if (op == "xs_int100") ok = x.nextInt(100) == dec(t[i]);
                else if (op == "xs_int_big") ok = x.nextInt(1000000007) == dec(t[i]);
                else if (op == "xs_long_n") ok = x.nextLong(3000000000000LL) == dec(t[i]);
                else if (op == "xs_double") ok = dbits(x.nextDouble()) == hex(t[i]);
                else if (op == "xs_float") ok = fbits(x.nextFloat()) == (uint32_t)hex(t[i]);
                else if (op == "xs_bool") ok = (int)x.nextBoolean() == dec(t[i]);
                vals++; if (!ok) { bad(i); break; }
            }
        } else {
            StsRandom r(seed);
            size_t i = 0;
            if (op == "sts_ctor17" || op == "sts_setcounter10") {   // "counter N v v v ..."
                if (op == "sts_ctor17") r = StsRandom(seed, 17); else r.setCounter(10);
                if (t[0] != "counter" || r.counter != dec(t[1])) { bad(1); continue; }
                i = 2;
                for (; i < n; i++) { vals++; if (r.random((int32_t)99) != dec(t[i])) { bad(i); break; } }
                continue;
            }
            for (; i < n; i++) {
                if (t[i] == "counter") { vals++; if (r.counter != dec(t[i + 1])) bad(i + 1); break; }
                bool ok = false;
                if (op == "sts_r99") ok = r.random((int32_t)99) == dec(t[i]);
                else if (op == "sts_r5_9") ok = r.random((int32_t)5, (int32_t)9) == dec(t[i]);
                else if (op == "sts_rlong") ok = r.random((int64_t)1000) == dec(t[i]);
                else if (op == "sts_randomLong") ok = r.randomLong() == dec(t[i]);
                else if (op == "sts_bool03") ok = (int)r.randomBoolean(0.3f) == dec(t[i]);
                else if (op == "sts_boolplain") ok = (int)r.randomBoolean() == dec(t[i]);
                else if (op == "sts_float") ok = fbits(r.random()) == (uint32_t)hex(t[i]);
                else if (op == "sts_fr10") ok = fbits(r.randomF(10.0f)) == (uint32_t)hex(t[i]);
                else if (op == "sts_fr_range") ok = fbits(r.randomF(-2.5f, 7.25f)) == (uint32_t)hex(t[i]);
                vals++; if (!ok) { bad(i); break; }
            }
        }
    }
    std::printf("golden: %d lines, %d values compared\n", lines, vals);
    return vals;
}

// Golden check of act-map generation against maps dumped from the original classes (tools/gen_golden_map.sh).
static std::string mapText(int64_t seed, int act, int asc, bool emerald) {
    using namespace sts;
    StsRandom rng(mapRngSeed(seed, act));
    DungeonMap dm; MapParams p; p.ascension = asc; p.placeEmeraldKey = emerald;
    bool ok = generateMap(dm, rng, p);
    char buf[256];
    std::string o;
    int counterBefore = rng.counter, nextDraw = (int)rng.random((int32_t)999);   // argument order is unspecified: read separately
    std::snprintf(buf, sizeof buf, "MAP %lld %d %d %d count %d emerald %d %d counter %d next %d\n", (long long)seed, act, asc, emerald ? 1 : 0,
                  dm.nodeCount, dm.emeraldX, dm.emeraldY, counterBefore, nextDraw);
    o += buf;
    if (!ok) o += "GENERATION FAILED\n";
    const char sym[] = ".ME R$T?"; (void)sym;
    for (auto& row : dm.rows) for (auto& n : row) {
        if (!n.hasEdges() && n.room == RoomType::None) continue;
        char c = ".MER$T?"[(int)n.room == 0 ? 0 : (n.room == RoomType::Monster ? 1 : n.room == RoomType::Elite ? 2 : n.room == RoomType::Rest ? 3 : n.room == RoomType::Shop ? 4 : n.room == RoomType::Treasure ? 5 : 6)];
        std::snprintf(buf, sizeof buf, "%d %d %c >", n.y, n.x, c); o += buf;
        for (auto& e : n.edges) { std::snprintf(buf, sizeof buf, " %d,%d", e.dstX, e.dstY); o += buf; }
        std::snprintf(buf, sizeof buf, " <%d\n", (int)n.parents.size()); o += buf;
    }
    return o;
}

static int goldenMap() {
    std::ifstream in("tests/host/golden_map.txt");
    if (!in) { std::printf("SKIP golden_map.txt missing (run tools/gen_golden_map.sh)\n"); return -1; }
    std::string line, want; int maps = 0, nodes = 0;
    long long seed = 0; int act = 0, asc = 0, em = 0;
    auto flush = [&]() {
        if (want.empty()) return;
        std::string got = mapText(seed, act, asc, em != 0);
        maps++;
        if (got != want) {
            fails++;
            std::printf("FAIL map seed %lld act %d asc %d\n", seed, act, asc);
            std::istringstream a(got), b(want); std::string la, lb; int n = 0;
            while (n < 3 && (std::getline(a, la), std::getline(b, lb), la != lb)) { std::printf("  got:  %s\n  want: %s\n", la.c_str(), lb.c_str()); n++; }
        }
        want.clear();
    };
    while (std::getline(in, line)) {
        if (line.rfind("MAP ", 0) == 0) { flush(); std::sscanf(line.c_str(), "MAP %lld %d %d %d", &seed, &act, &asc, &em); }
        else nodes++;
        want += line + "\n";
    }
    flush();
    std::printf("golden: %d maps, %d node lines compared\n", maps, nodes);
    return maps;
}

#ifdef HAVE_CARD_DEFS
// Golden check of Exordium's fight order (monsterList / eliteMonsterList, then one refill of each) against the
// original MonsterInfo and Random (tools/gen_golden_monsters.sh).
static int goldenMonsters() {
    std::ifstream in("tests/host/golden_monsters.txt");
    if (!in) { std::printf("SKIP golden_monsters.txt missing (run tools/gen_golden_monsters.sh)\n"); return -1; }
    auto join = [](const std::vector<std::string>& v) { std::string o; for (size_t i = 0; i < v.size(); i++) o += (i ? "|" : "") + v[i]; return o; };
    std::string l1, l2, l3, l4; int seeds = 0;
    while (std::getline(in, l1) && std::getline(in, l2) && std::getline(in, l3) && std::getline(in, l4)) {
        long long seed = 0; int counter = 0;
        std::sscanf(l1.c_str(), "SEED %lld counter %d", &seed, &counter);
        sts::StsRandom rng((int64_t)seed); sts::MonsterLists ml;
        sts::generateExordiumMonsters(ml, rng);
        std::string b = "B " + join(sts::initializeExordiumBoss(rng));     // Exordium's constructor: the boss right after
        sts::generateExordiumStrong(ml, rng, 12); sts::generateExordiumElites(ml, rng, 10);
        std::string m = "M " + join(ml.monsters), e = "E " + join(ml.elites);
        seeds++;
        if (m != l2 || e != l3 || b != l4 || rng.counter != counter) {
            fails++;
            std::printf("FAIL monsters seed %lld (counter %d, want %d)\n  got:  %s\n  want: %s\n", seed, rng.counter, counter,
                        (m != l2 ? m : e != l3 ? e : b).c_str(), (m != l2 ? l2 : e != l3 ? l3 : l4).c_str());
        }
    }
    std::printf("golden: %d fight orders compared\n", seeds);
    return seeds;
}
// Golden check of The City's fight order and boss list, from a fresh monsterRng and from one 37 draws in (in a run it
// carries on from Act 1), against the original MonsterInfo and Random (tools/gen_golden_monsters.sh).
static int goldenCityMonsters() {
    std::ifstream in("tests/host/golden_city_monsters.txt");
    if (!in) { std::printf("SKIP golden_city_monsters.txt missing (run tools/gen_golden_monsters.sh)\n"); return -1; }
    auto join = [](const std::vector<std::string>& v) { std::string o; for (size_t i = 0; i < v.size(); i++) o += (i ? "|" : "") + v[i]; return o; };
    std::string l1, l2, l3, l4; int seeds = 0;
    while (std::getline(in, l1) && std::getline(in, l2) && std::getline(in, l3) && std::getline(in, l4)) {
        long long seed = 0; int skip = 0, counter = 0;
        std::sscanf(l1.c_str(), "SEED %lld skip %d counter %d", &seed, &skip, &counter);
        sts::StsRandom rng((int64_t)seed, skip); sts::MonsterLists ml;
        sts::generateActMonsters(2, ml, rng);
        std::string b = "B " + join(sts::initializeActBoss(2, rng));
        sts::generateActStrong(2, ml, rng, 12); sts::generateActElites(2, ml, rng, 10);
        std::string m = "M " + join(ml.monsters), e = "E " + join(ml.elites);
        seeds++;
        if (m != l2 || e != l3 || b != l4 || rng.counter != counter) {
            fails++;
            std::printf("FAIL city monsters seed %lld skip %d (counter %d, want %d)\n  got:  %s\n  want: %s\n", seed, skip, rng.counter, counter,
                        (m != l2 ? m : e != l3 ? e : b).c_str(), (m != l2 ? l2 : e != l3 ? l3 : l4).c_str());
        }
    }
    std::printf("golden: %d City fight orders compared\n", seeds);
    return seeds;
}
// Golden check of the relic pools (initializeRelicList for the Ironclad: HashMap order, then the shuffles) and of
// returnRandomRelicTier, against the real HashMap / Collections.shuffle / Random (tools/gen_golden_relics.sh).
static const char* tierName(sts::RelicTier t) {
    switch (t) { case sts::RelicTier::Common: return "COMMON"; case sts::RelicTier::Uncommon: return "UNCOMMON"; case sts::RelicTier::Rare: return "RARE";
                 case sts::RelicTier::Shop: return "SHOP"; case sts::RelicTier::Boss: return "BOSS"; default: return "?"; }
}
static int goldenRelics() {
    using namespace sts;
    std::ifstream in("tests/host/golden_relics.txt");
    if (!in) { std::printf("SKIP golden_relics.txt missing (run tools/gen_golden_relics.sh)\n"); return -1; }
    std::string line; int seeds = 0; StsRandom rng(0LL); RelicPools p; std::string got; RelicColor col = RelicColor::Red;
    while (std::getline(in, line)) {
        if (line.rfind("CLASS ", 0) == 0) {   // each class's own map after the shared one
            const std::string k = line.substr(6);
            col = k == "Green" ? RelicColor::Green : k == "Blue" ? RelicColor::Blue : k == "Purple" ? RelicColor::Purple : RelicColor::Red;
        } else if (line.rfind("SEED ", 0) == 0) {
            long long seed = std::atoll(line.c_str() + 5);
            rng = StsRandom((int64_t)seed); initRelicPools(p, col, rng); seeds++;
        } else if (line.rfind("TIERS", 0) == 0) {
            got = "TIERS";
            for (int i = 0; i < 30; i++) { RelicTier t = returnRandomRelicTier(rng); got += t == RelicTier::Common ? " C" : t == RelicTier::Uncommon ? " U" : " R"; }
            if (got != line) { fails++; std::printf("FAIL relic tiers seed #%d\n  got:  %s\n  want: %s\n", seeds, got.c_str(), line.c_str()); }
        } else if (line.rfind("COUNTER ", 0) == 0) {
            if (rng.counter != std::atoi(line.c_str() + 8)) { fails++; std::printf("FAIL relicRng counter %d, want %s\n", rng.counter, line.c_str() + 8); }
        } else {
            size_t sp = line.find(' '); std::string tier = line.substr(0, sp);
            got = tier + " ";
            for (RelicTier t : {RelicTier::Common, RelicTier::Uncommon, RelicTier::Rare, RelicTier::Shop, RelicTier::Boss})
                if (tier == tierName(t)) { auto* v = p.pool(t); for (size_t i = 0; i < v->size(); i++) got += std::string(i ? "|" : "") + (*v)[i]->id; }
            if (got != line) { fails++; std::printf("FAIL relic pool seed #%d %s\n  got:  %s\n  want: %s\n", seeds, tier.c_str(), got.c_str(), line.c_str()); }
        }
    }
    std::printf("golden: %d seeds of relic pools compared\n", seeds);
    return seeds;
}
// SeedHelper.getString / getLong, against the original's own values (tools: the jar's SeedHelper)
static void seedTests() {
    using namespace sts;
    struct V { int64_t v; const char* s; } vs[] = {{0, ""}, {1, "1"}, {34, "Z"}, {35, "10"}, {-1, "5G24A25UXKXFF"}, {42, "17"},
        {123456789, "2C9G1U"}, {INT64_MIN, "2QIJMIKEYSYQ8"}, {INT64_MAX, "2QIJMIKEYSYQ7"}, {987654321987LL, "FC9LZB3X"}, {-55555, "5G24A25UXJM36"}};
    for (auto& v : vs) { CHECK(seedToString(v.v) == v.s); CHECK(seedFromString(v.s) == v.v); }
    CHECK(seedFromString("ABC") == 12647); CHECK(seedFromString("0OO1") == 1); CHECK(seedFromString("abc") == 12647);
    CHECK(seedFromString("ZZZZZZZZZZZZZ") == 7592253339725112178LL); CHECK(seedFromString("HELLO") == 26137335);
    CHECK((int)seedToString(INT64_MIN).size() == kSeedMaxLength);
    // TrialHelper's words, as SeedPanel hands them over (upper case, O as 0)
    CHECK(trialSeedMods(seedFromString("PRAISESNECK0")) == modBit(MOD_SNECKO)); CHECK(trialSeedMods(seedFromString("YOURET00SL0W")) == modBit(MOD_TIME_DILATION));
    CHECK(trialSeedMods(seedFromString("megadraft")) == (modBit(MOD_DIVERSE) | modBit(MOD_DRAFT))); CHECK(trialSeedMods(seedFromString("1HITW0NDER")) == modBit(MOD_ONE_HP));
    CHECK(trialSeedMods(0) == 0); CHECK(trialSeedMods(seedFromString("HELLO")) == 0);
    CHECK(seedValidChar('o') == '0'); CHECK(seedValidChar('q') == 'Q'); CHECK(seedValidChar('-') == 0);
}
static void relicTests() {
    using namespace sts;
    // String.hashCode
    CHECK(javaStringHash("") == 0); CHECK(javaStringHash("a") == 97); CHECK(javaStringHash("Anchor") == 1965534933);
    CHECK(findRelicDef("Burning Blood") && findRelicDef("Burning Blood")->tier == RelicTier::Starter);
    // draws: front for returnRandomRelic, back for returnEndRandomRelic; an empty tier falls through
    RelicPools p; StsRandom r(42LL); initRelicPools(p, RelicColor::Red, r);
    RelicSpawnContext ctx; ctx.floorNum = 3; ctx.owned = {"Burning Blood"};
    const RelicDef* front = p.common.front(); const RelicDef* back = p.shop.back();
    if (relicCanSpawn(front, ctx)) CHECK(returnRandomRelic(p, RelicTier::Common, ctx) == front);
    if (relicCanSpawn(back, ctx)) CHECK(returnEndRandomRelic(p, RelicTier::Shop, ctx) == back);
    p.common.clear(); size_t u = p.uncommon.size();
    const RelicDef* g = returnRandomRelic(p, RelicTier::Common, ctx);
    CHECK(g && g->tier == RelicTier::Uncommon && p.uncommon.size() < u);
    p.rare.clear(); p.uncommon.clear();
    CHECK(returnRandomRelic(p, RelicTier::Common, ctx) == findRelicDef("Circlet"));
    // canSpawn
    RelicSpawnContext none; none.floorNum = 3;
    CHECK(!relicCanSpawn(findRelicDef("Black Blood"), none)); CHECK(relicCanSpawn(findRelicDef("Black Blood"), ctx));
    CHECK(!relicCanSpawn(findRelicDef("Bottled Flame"), none));
    RelicSpawnContext shop = none; shop.inShop = true; CHECK(!relicCanSpawn(findRelicDef("The Courier"), shop));
    RelicSpawnContext late = none; late.floorNum = 36; CHECK(!relicCanSpawn(findRelicDef("Tiny Chest"), late));
    RelicSpawnContext two = none; two.owned = {"Shovel", "Girya"}; CHECK(!relicCanSpawn(findRelicDef("Peace Pipe"), two));
    // a relic that can't spawn is dropped and the draw redone from the back
    RelicPools q; q.common = {findRelicDef("Black Blood"), findRelicDef("Anchor"), findRelicDef("Vajra")};
    CHECK(returnRandomRelic(q, RelicTier::Common, none) == findRelicDef("Vajra") && q.common.size() == 1);
}
// Golden check of EventHelper.roll (60 `?` rooms in a row) and the chests (getRandomChest, randomizeReward, open's
// gold) against the game's Random and Java floats (tools/gen_golden_rooms.sh).
static int goldenRooms() {
    using namespace sts;
    std::ifstream in("tests/host/golden_rooms.txt");
    if (!in) { std::printf("SKIP golden_rooms.txt missing (run tools/gen_golden_rooms.sh)\n"); return -1; }
    std::string l0, le, lc; int seeds = 0;
    while (std::getline(in, l0) && std::getline(in, le) && std::getline(in, lc)) {
        long long seed = std::atoll(l0.c_str() + 5); seeds++;
        StsRandom ev((int64_t)seed); EventChances ch; std::string got = "EVENTS"; RoomResult prev = RoomResult::Event;
        for (int i = 0; i < 60; i++) {
            EventRollContext ctx; ctx.inShop = prev == RoomResult::Shop;
            prev = rollEventRoom(ch, ev, ctx);
            got += prev == RoomResult::Event ? " E" : prev == RoomResult::Monster ? " M" : prev == RoomResult::Shop ? " S" : prev == RoomResult::Treasure ? " T" : " E";
        }
        got += " " + std::to_string(ev.counter);
        if (got != le) { fails++; std::printf("FAIL event rolls seed %lld\n  got:  %s\n  want: %s\n", seed, got.c_str(), le.c_str()); }
        StsRandom tr((int64_t)seed); got = "CHESTS";
        for (int i = 0; i < 40; i++) {
            ChestSize sz = getRandomChest(tr); ChestRoll r = randomizeChestReward(sz, tr);
            int amt = r.gold ? chestGold(sz, tr) : 0;
            got += std::string(" ") + "SML"[(int)sz] + (r.tier == RelicTier::Common ? "C" : r.tier == RelicTier::Uncommon ? "U" : "R") + std::to_string(amt);
        }
        got += " " + std::to_string(tr.counter);
        if (got != lc) { fails++; std::printf("FAIL chests seed %lld\n  got:  %s\n  want: %s\n", seed, got.c_str(), lc.c_str()); }
    }
    std::printf("golden: %d seeds of event rolls and chests compared\n", seeds);
    return seeds;
}
static void cardDefTests() {
    using namespace sts;
    CHECK(kCardDefCount > 300);
    // ids unique
    for (int i = 0; i < kCardDefCount; i++) for (int j = i + 1; j < kCardDefCount; j++) CHECK(std::strcmp(kCardDefs[i].id, kCardDefs[j].id) != 0);
    const CardDef* b = findCardDef("Bash");
    CHECK(b && b->type == CardType::Attack && b->color == CardColor::Red && b->rarity == CardRarity::Basic && b->target == CardTarget::Enemy);
    CHECK(b && b->cost == 2 && b->baseDamage == 8 && b->baseMagic == 2 && b->baseBlock == -1);
    CHECK(b && b->upCount == 2 && kUpgradeOps[b->upFirst].kind == UpgradeKind::Damage && kUpgradeOps[b->upFirst].arg == 2
          && kUpgradeOps[b->upFirst + 1].kind == UpgradeKind::Magic && kUpgradeOps[b->upFirst + 1].arg == 1);
    const CardDef* s = findCardDef("Strike_R");
    CHECK(s && (s->flags & CF_TAG_STRIKE) && (s->flags & CF_TAG_STARTER_STRIKE) && s->baseDamage == 6);
    const CardDef* d = findCardDef("Defend_R");
    CHECK(d && d->target == CardTarget::Self && d->baseBlock == 5 && (d->flags & CF_TAG_STARTER_DEFEND));
    const CardDef* w = findCardDef("Whirlwind");
    CHECK(w && w->cost == -1);                                  // X cost
    CHECK(findCardDef("Slimed") && findCardDef("Slimed")->type == CardType::Status);
    int handWritten = 0; for (int i = 0; i < kCardDefCount; i++) if (kCardDefs[i].flags & CF_HAND_WRITTEN) handWritten++;
    std::printf("card defs: %d (%d need hand-finishing)\n", kCardDefCount, handWritten);
}

// ---- Combat core. Expected values follow the original's rules (see src/core/combat.cpp for the methods).
static sts::Combat* newIronclad(sts::RunRngs& r, int64_t seed) {
    using namespace sts;
    r = RunRngs{StsRandom(seed), StsRandom(seed), StsRandom(seed), StsRandom(seed), StsRandom(seed)};
    auto* c = new Combat(); c->rng = &r;
    c->player.maxHealth = c->player.currentHealth = 80;
    for (int i = 0; i < 5; i++) c->masterDeck.push_back(c->makeCard(findCardDef("Strike_R")));
    for (int i = 0; i < 4; i++) c->masterDeck.push_back(c->makeCard(findCardDef("Defend_R")));
    c->masterDeck.push_back(c->makeCard(findCardDef("Bash")));
    return c;
}
static int findInHand(sts::Combat& c, const char* id) {
    for (int i = 0; i < (int)c.hand.size(); i++) if (std::strcmp(c.hand[i]->def->id, id) == 0) return i;
    return -1;
}
static int cardTotal(sts::Combat& c) { return (int)(c.drawPile.size() + c.hand.size() + c.discardPile.size() + c.exhaustPile.size() + c.limbo.size()); }

static void combatTests() {
    using namespace sts;
    registerRedCards(); registerColorlessCards(); registerGreenCards(); registerBlueCards(); registerPurpleCards();
    CHECK(gdxFloor(8.999f) == 8 && gdxFloor(-0.5f) == -1 && gdxFloor(4.5f) == 4 && gdxFloor(0.0f) == 0);

    // Potions: the effects and amounts of AbstractPotion subclasses, queued and settled like a played card.
    { RunRngs r; std::unique_ptr<Combat> c(newIronclad(r, 3)); auto* m = c->addMonster<JawWorm>(); c->start();
      int hp = m->currentHealth;
      CHECK(usePotion(*c, *findPotion("Fire Potion"), m)); CHECK(m->currentHealth == hp - 20);          // flat 20 (THORNS)
      CHECK(usePotion(*c, *findPotion("Block Potion"), nullptr)); CHECK(c->player.currentBlock == 12);
      int e = c->energy; CHECK(usePotion(*c, *findPotion("Energy Potion"), nullptr)); CHECK(c->energy == e + 2);
      size_t h = c->hand.size(); CHECK(usePotion(*c, *findPotion("Swift Potion"), nullptr)); CHECK(c->hand.size() == std::min<size_t>(h + 3, 10));
      CHECK(usePotion(*c, *findPotion("Strength Potion"), nullptr)); CHECK(c->player.powerAmount("Strength") == 2);
      CHECK(usePotion(*c, *findPotion("FearPotion"), m)); CHECK(m->powerAmount("Vulnerable") == 3);
      CHECK(!usePotion(*c, *findPotion("Weak Potion"), nullptr));                                      // needs a target
      c->player.currentHealth = 50; CHECK(usePotion(*c, *findPotion("BloodPotion"), nullptr)); CHECK(c->player.currentHealth == 66);
      CHECK(usePotion(*c, *findPotion("Fruit Juice"), nullptr)); CHECK(c->player.maxHealth == 85 && c->player.currentHealth == 71);
      CHECK(kPotionCount == 42);                                                                       // the Ironclad's 33 and the Silent's 3
    }
    // The rest of the Ironclad's pool
    { auto fresh = [](RunRngs& r) { Combat* c = newIronclad(r, 3); c->addMonster<JawWorm>(); c->start(); return c; };
      { RunRngs r; std::unique_ptr<Combat> c(fresh(r)); CHECK(usePotion(*c, *findPotion("SteroidPotion"), nullptr));
        CHECK(c->player.powerAmount("Strength") == 5); c->hand.clear(); c->endTurn(); c->settle(); CHECK(c->player.powerAmount("Strength") == 0); }
      { RunRngs r; std::unique_ptr<Combat> c(fresh(r)); CHECK(usePotion(*c, *findPotion("SpeedPotion"), nullptr));
        CHECK(c->player.powerAmount("Dexterity") == 5); c->hand.clear(); c->endTurn(); c->settle(); CHECK(c->player.powerAmount("Dexterity") == 0); }
      { RunRngs r; std::unique_ptr<Combat> c(fresh(r)); c->player.currentHealth = 50; CHECK(usePotion(*c, *findPotion("Regen Potion"), nullptr));
        c->hand.clear(); c->endTurn(); c->settle(); CHECK(c->player.powerAmount("Regeneration") == 4); }
      { RunRngs r; std::unique_ptr<Combat> c(fresh(r)); CHECK(usePotion(*c, *findPotion("LiquidBronze"), nullptr)); CHECK(c->player.powerAmount("Thorns") == 3); }
      { RunRngs r; std::unique_ptr<Combat> c(fresh(r)); CHECK(usePotion(*c, *findPotion("EssenceOfSteel"), nullptr)); CHECK(c->player.powerAmount("Plated Armor") == 4); }
      { RunRngs r; std::unique_ptr<Combat> c(fresh(r)); CHECK(usePotion(*c, *findPotion("BlessingOfTheForge"), nullptr));
        bool all = true; for (Card* k : c->hand) all &= k->upgraded != 0 || !k->canUpgrade(); CHECK(all); }
      { RunRngs r; std::unique_ptr<Combat> c(fresh(r)); CHECK(usePotion(*c, *findPotion("AttackPotion"), nullptr));
        CHECK(c->choice.open && c->choice.from.size() == 3);
        for (Card* k : c->choice.from) CHECK(k->type == CardType::Attack);
        Card* pick = c->choice.from[0]; c->choice.picked = {pick}; c->choice.answered = true; size_t h = c->hand.size(); c->settle();
        CHECK(c->hand.size() == h + 1 && c->hand.back()->def == pick->def && c->hand.back()->costForTurn == 0); }
      { RunRngs r; std::unique_ptr<Combat> c(fresh(r)); CHECK(usePotion(*c, *findPotion("ElixirPotion"), nullptr)); CHECK(c->choice.open && c->choice.anyNumber);
        c->choice.picked = {c->hand[0], c->hand[1]}; c->choice.answered = true; c->settle(); CHECK(c->exhaustPile.size() == 2 && c->hand.size() == 3); }
      { RunRngs r; std::unique_ptr<Combat> c(fresh(r)); CHECK(usePotion(*c, *findPotion("GamblersBrew"), nullptr));
        c->choice.picked = {c->hand[0]}; c->choice.answered = true; c->settle(); CHECK(c->hand.size() == 5 && c->discardPile.size() == 1); }
      { RunRngs r; std::unique_ptr<Combat> c(fresh(r)); c->energy = 3;
        CHECK(usePotion(*c, *findPotion("DuplicationPotion"), nullptr)); int hp = c->monsters[0]->currentHealth;
        int i = findInHand(*c, "Strike_R"); if (i >= 0) { CHECK(c->play(i, c->monsters[0].get())); CHECK(hp - c->monsters[0]->currentHealth == 12 && !c->player.hasPower("DuplicationPower")); } }
      { RunRngs r; std::unique_ptr<Combat> c(fresh(r)); size_t d = c->drawPile.size();
        CHECK(usePotion(*c, *findPotion("DistilledChaos"), nullptr)); CHECK(c->drawPile.size() == d - 3); }
      { RunRngs r; std::unique_ptr<Combat> c(fresh(r)); Card* k = c->hand[0]; c->moveToDiscardPile(k);
        CHECK(usePotion(*c, *findPotion("LiquidMemories"), nullptr)); CHECK(c->hand.size() == 5 && c->hand.back() == k && k->costForTurn == 0); }
      { RunRngs r; std::unique_ptr<Combat> c(fresh(r)); CHECK(usePotion(*c, *findPotion("SneckoOil"), nullptr));
        CHECK(c->hand.size() == 10); bool ok = true; for (Card* k : c->hand) ok &= k->cost >= 0 && k->cost <= 3; CHECK(ok); }
      { RunRngs r; std::unique_ptr<Combat> c(fresh(r)); const PotionDef* belt[3] = {findPotion("FairyPotion"), nullptr, nullptr};
        c->belt = belt; c->beltSlots = 3; CHECK(!usePotion(*c, *findPotion("FairyPotion"), nullptr));
        DamageInfo d(c->monsters[0].get(), 200, DamageType::HpLoss); c->player.damage(*c, d);
        CHECK(!c->player.isDead && c->player.currentHealth == 24 && !belt[0]); }
      { RunRngs r; std::unique_ptr<Combat> c(fresh(r)); StsRandom pr(9); const PotionDef* belt[3] = {nullptr, nullptr, nullptr};
        c->belt = belt; c->beltSlots = 3; c->potionRng = &pr; CHECK(usePotion(*c, *findPotion("EntropicBrew"), nullptr));
        CHECK(belt[0] && belt[1] && belt[2]); for (auto* p : belt) CHECK(std::strcmp(p->id, "Fruit Juice")); }
      { RunRngs r; std::unique_ptr<Combat> c(fresh(r)); CHECK(usePotion(*c, *findPotion("SmokeBomb"), nullptr));
        CHECK(c->smoked && c->player.isEscaping && c->outcome() == Combat::Outcome::Ongoing && !c->play(0, c->monsters[0].get()));
        c->player.isEscaping = false; CHECK(c->outcome() == Combat::Outcome::Victory); }
      {   // out of combat: a run-backed combat with no monsters (the rooms')
        RunRngs r; Combat c; c.rng = &r; c.player.maxHealth = 80; c.player.currentHealth = 40;
        StsRandom pr(9); const PotionDef* belt[3] = {nullptr, nullptr, nullptr};
        c.belt = belt; c.beltSlots = 3; c.potionRng = &pr;
        CHECK(canUsePotionOutside(*findPotion("BloodPotion"), false) && !canUsePotionOutside(*findPotion("BloodPotion"), true));
        CHECK(!canUsePotionOutside(*findPotion("Strength Potion"), false) && !canUsePotionOutside(*findPotion("FairyPotion"), false));
        CHECK(usePotionOutside(c, *findPotion("BloodPotion")) && c.player.currentHealth == 56);            // 20% of 80
        CHECK(usePotionOutside(c, *findPotion("Fruit Juice")) && c.player.maxHealth == 85 && c.player.currentHealth == 61);
        CHECK(usePotionOutside(c, *findPotion("EntropicBrew")) && belt[0] && belt[1] && belt[2]);
        CHECK(!usePotionOutside(c, *findPotion("Block Potion")));
      }
      std::printf("potions: %d in the pool, all with effects\n", kPotionCount);
    }
    { RunRngs r; std::unique_ptr<Combat> c(newIronclad(r, 3)); c->addMonster<JawWorm>(); c->start();
      StsRandom pr(5); int mod = 0, drops = 0;
      for (int i = 0; i < 1000; i++) if (rollPotionDrop(pr, mod, false)) drops++;
      CHECK(drops > 350 && drops < 650);                                                               // ~40%, self-correcting
      CHECK(!rollPotionDrop(pr, mod, true) || mod > 60);                                               // escaped: no chance
    }

    // The relics' pulse, grey and used-up states, as the RelicFlash events tell the bar
    {
        auto fight = [&](RunRngs& r, const char* id, int counter, bool elite = false) {
            std::unique_ptr<Combat> c(newIronclad(r, 3)); c->addMonster<JawWorm>(); c->eliteRoom = elite;
            CHECK(findRelicDef(id) != nullptr); c->addRelic(findRelicDef(id), counter); c->start(); return c; };
        auto last = [](Combat& c, int slot) { std::string s = "none"; for (auto& e : c.events) if (e.kind == CombatEvent::RelicFlash && e.value == slot && !e.text.empty()) s = e.text; return s; };
        auto count = [](Combat& c, int slot, CombatEvent::Kind k) { int n = 0; for (auto& e : c.events) n += e.kind == k && e.value == slot && e.text.empty(); return n; };
        { RunRngs r; auto c = fight(r, "Pen Nib", 9); CHECK(last(*c, 0) == "pulse"); }
        { RunRngs r; auto c = fight(r, "InkBottle", 9); CHECK(last(*c, 0) == "pulse"); }
        { RunRngs r; auto c = fight(r, "Orichalcum", -1); CHECK(last(*c, 0) == "pulse"); c->player.addBlock(*c, 5); CHECK(last(*c, 0) == "stop"); }
        { RunRngs r; auto c = fight(r, "Centennial Puzzle", -1); CHECK(last(*c, 0) == "pulse");
          { DamageInfo hit(c->monsters[0].get(), 5, DamageType::Normal); c->player.damage(*c, hit); } CHECK(last(*c, 0) == "gray"); }
        { RunRngs r; auto c = fight(r, "Meat on the Bone", -1); CHECK(last(*c, 0) == "none"); c->player.currentHealth = 42;
          { DamageInfo hit(c->monsters[0].get(), 5, DamageType::Normal); c->player.damage(*c, hit); } CHECK(last(*c, 0) == "pulseon"); relicEndBattle(*c); CHECK(last(*c, 0) == "stop"); }
        { RunRngs r; auto c = fight(r, "Pocketwatch", -1); CHECK(last(*c, 0) == "pulse"); CHECK(count(*c, 0, CombatEvent::RelicFlash) == 0); }
        { RunRngs r; auto c = fight(r, "SlaversCollar", -1, true); CHECK(last(*c, 0) == "pulse"); relicOnVictory(*c, 0); CHECK(last(*c, 0) == "stop"); }
        { RunRngs r; auto c = fight(r, "Black Star", -1, true); CHECK(count(*c, 0, CombatEvent::RelicFlash) == 0); relicOnVictory(*c, 0); CHECK(count(*c, 0, CombatEvent::RelicFlash) == 1); }
        for (const char* id : {"Bottled Flame", "Bottled Lightning", "Bottled Tornado", "FossilizedHelix"}) {
            RunRngs r; auto c = fight(r, id, -1); CHECK(count(*c, 0, CombatEvent::RelicFlash) == 1 && count(*c, 0, CombatEvent::RelicAbove) == 1); }
        CHECK(relicUsedUp(findRelicDef("Omamori"), 0) && !relicUsedUp(findRelicDef("Omamori"), 1));
        CHECK(relicUsedUp(findRelicDef("Lizard Tail"), -2) && relicUsedUp(findRelicDef("NeowsBlessing"), -2) && !relicUsedUp(findRelicDef("Ancient Tea Set"), -2));
        { RunRngs r; auto c = fight(r, "Toy Ornithopter", -1); c->player.currentHealth = 40; const PotionDef* p = nullptr;   // a potion drunk outside a fight: 5 more
          for (int i = 0; i < kPotionCount; i++) if (!std::strcmp(kPotions[i].id, "BloodPotion")) p = &kPotions[i];
          CHECK(p && usePotionOutside(*c, *p)); CHECK(c->player.currentHealth == 40 + 16 + 5); }
        std::printf("relic pulses ok\n");
    }

    // Relic battle-start hooks (applyStartOfCombatPreDrawLogic / applyStartOfCombatLogic) and onVictory.
    { RunRngs r; std::unique_ptr<Combat> c(newIronclad(r, 3)); c->addMonster<JawWorm>();
      for (const char* id : {"Burning Blood", "Anchor", "Vajra", "Oddly Smooth Stone"}) c->relics.push_back(findRelicDef(id));
      c->start();
      CHECK(c->player.currentBlock == 10); CHECK(c->player.powerAmount("Strength") == 1); CHECK(c->player.powerAmount("Dexterity") == 1);
      int flashes = 0; for (auto& e : c->events) flashes += e.kind == CombatEvent::RelicFlash && e.text.empty();
      CHECK(flashes == 3);
      c->player.currentHealth = 40; relicOnVictory(*c, 0); CHECK(c->player.currentHealth == 46);
      RelicRun run{70, 80, 99}; relicOnEquip(findRelicDef("Strawberry"), run); CHECK(run.maxHp == 87 && run.hp == 77);
      int ported = 0, all = 0; std::string missing;
      for (int i = 0; i < kRelicDefCount; i++) {
          const RelicDef& d = kRelicDefs[i];
          if (d.tier == RelicTier::Deprecated || d.tier == RelicTier::Special || (d.color != RelicColor::Shared && d.color != RelicColor::Red)) continue;
          all++; if (relicPorted(&d)) ported++;
          else { static const char* kT = "SCURPB"; missing += std::string(missing.empty() ? "" : ", ") + kT[(int)d.tier] + ":" + d.id; }
      }
      std::printf("relics: %d of %d Ironclad relics have their effects ported\n", ported, all);
      if (std::getenv("STS_RELICS_MISSING")) std::printf("  missing (tier:id): %s\n", missing.c_str());
    }
    // The common relics' fight hooks
    { auto fight = [](std::initializer_list<const char*> ids, int counter = -99, bool elite = false) {
          RunRngs* r = new RunRngs; Combat* c = newIronclad(*r, 3); auto* m = c->addMonster<JawWorm>(); (void)m;
          for (const char* id : ids) { CHECK(findRelicDef(id)); c->addRelic(findRelicDef(id), counter == -99 ? relicInitialCounter(findRelicDef(id)) : counter); }
          c->eliteRoom = elite; c->start(); return c; };
      { std::unique_ptr<Combat> c(fight({"Akabeko"})); CHECK(c->player.powerAmount("Vigor") == 8);
        int hp = c->monsters[0]->currentHealth; Card* k = c->makeCard(findCardDef("Strike_R")); c->hand.push_back(k); c->energy = 3;
        CHECK(c->play((int)c->hand.size() - 1, c->monsters[0].get())); CHECK(hp - c->monsters[0]->currentHealth == 14 && !c->player.hasPower("Vigor")); }
      { std::unique_ptr<Combat> c(fight({"Bag of Marbles"})); CHECK(c->monsters[0]->powerAmount("Vulnerable") == 1); }
      { std::unique_ptr<Combat> c(fight({"Bag of Preparation"})); CHECK(c->hand.size() == 7); }
      { std::unique_ptr<Combat> c(fight({"Bronze Scales"})); CHECK(c->player.powerAmount("Thorns") == 3); }
      { std::unique_ptr<Combat> c(fight({"Lantern"})); CHECK(c->energy == 4); }
      { std::unique_ptr<Combat> c(fight({"Ancient Tea Set"}, -2)); CHECK(c->energy == 5 && c->relicCounter[0] == -1); }
      { std::unique_ptr<Combat> c(fight({"Ancient Tea Set"})); CHECK(c->energy == 3); }
      { std::unique_ptr<Combat> c(fight({"Happy Flower"}, 2)); CHECK(c->energy == 4 && c->relicCounter[0] == 0); }
      { std::unique_ptr<Combat> c(fight({"Art of War"})); CHECK(c->energy == 3); c->endTurn(); c->settle(); CHECK(c->energy == 4); }
      { std::unique_ptr<Combat> c(fight({"Pen Nib"}, 9)); CHECK(c->player.hasPower("Pen Nib")); }
      { std::unique_ptr<Combat> c(fight({"Nunchaku"}, 9)); c->energy = 3; int i = findInHand(*c, "Strike_R");
        if (i >= 0) { CHECK(c->play(i, c->monsters[0].get())); CHECK(c->energy == 3 - 1 + 1 && c->relicCounter[0] == 0); } }
      { std::unique_ptr<Combat> c(fight({"Orichalcum"})); c->hand.clear(); c->endTurn(); c->settle(); CHECK(c->player.currentHealth >= 80 - 11 + 6 - 6); }
      { std::unique_ptr<Combat> c(fight({"Centennial Puzzle"})); size_t h = c->hand.size();
        DamageInfo d(c->monsters[0].get(), 5); c->player.damage(*c, d); c->settle(); CHECK(c->hand.size() == h + 3);
        c->player.damage(*c, d); c->settle(); CHECK(c->hand.size() == h + 3); }
      { std::unique_ptr<Combat> c(fight({"PreservedInsect"}, -99, true)); CHECK(c->monsters[0]->currentHealth <= (int)(c->monsters[0]->maxHealth * 0.75f)); }
      { std::unique_ptr<Combat> c(fight({"Red Skull"})); CHECK(c->player.powerAmount("Strength") == 0);
        DamageInfo d(c->monsters[0].get(), 45, DamageType::HpLoss); c->player.damage(*c, d); c->settle(); CHECK(c->player.powerAmount("Strength") == 3);
        c->player.heal(*c, 30); c->settle(); CHECK(c->player.powerAmount("Strength") == 0); }
      { std::unique_ptr<Combat> c(fight({"Blood Vial"})); CHECK(c->player.currentHealth == 80); }
      { std::unique_ptr<Combat> c(fight({"Boot"})); DamageInfo d(&c->player, 2); int hp = c->monsters[0]->currentHealth;
        c->monsters[0]->currentBlock = 0; c->monsters[0]->damage(*c, d); CHECK(hp - c->monsters[0]->currentHealth == 5); }
      std::printf("common relics ok\n");

      // The boss relics and the Ironclad's
      auto handHas = [](Combat& c, const char* id) { int n = 0; for (Card* k : c.hand) n += !std::strcmp(k->def->id, id); return n; };
      for (const char* id : {"Busted Crown", "Coffee Dripper", "Cursed Key", "Ectoplasm", "Fusion Hammer", "Runic Dome", "Sozu"}) {
          std::unique_ptr<Combat> c(fight({id})); CHECK(c->player.energyMaster == 4 && c->energy == 4); }
      { std::unique_ptr<Combat> c(fight({"Snecko Eye"})); CHECK(c->hand.size() == 7 && c->player.hasPower("Confusion"));
        bool ok = true; for (Card* k : c->hand) ok &= k->costForTurn >= 0 && k->costForTurn <= 3; CHECK(ok);
        c->endTurn(); c->settle(); CHECK(c->hand.size() == 7); }
      { std::unique_ptr<Combat> c(fight({"Velvet Choker"})); CHECK(c->energy == 4 && c->relicCounter[0] == 0);
        for (int i = 0; i < 3; i++) c->hand.push_back(c->makeCard(findCardDef("Defend_R")));
        c->energy = 99; int played = 0;
        for (int i = 0; i < 7; i++) { int k = findInHand(*c, "Defend_R"); if (k < 0) k = findInHand(*c, "Strike_R"); if (k < 0) k = findInHand(*c, "Bash");
            if (k >= 0 && c->play(k, c->monsters[0].get())) played++; }
        CHECK(played == 6 && c->relicCounter[0] == 6);
        c->endTurn(); c->settle(); CHECK(c->relicCounter[0] == 0); relicOnVictory(*c, 0); CHECK(c->relicCounter[0] == -1); }
      { std::unique_ptr<Combat> c(fight({"Runic Pyramid"})); c->endTurn(); c->settle(); CHECK(c->hand.size() == 10); }
      { std::unique_ptr<Combat> c(fight({"Runic Pyramid"})); c->hand.push_back(c->makeCard(findCardDef("Dazed")));
        c->endTurn(); c->settle(); CHECK(handHas(*c, "Dazed") == 0 && c->exhaustPile.size() == 1); }
      { std::unique_ptr<Combat> c(fight({"Runic Cube"})); size_t h = c->hand.size();
        DamageInfo d(c->monsters[0].get(), 5); c->player.damage(*c, d); c->settle(); CHECK(c->hand.size() == h + 1); }
      { std::unique_ptr<Combat> c(fight({"Philosopher's Stone"})); CHECK(c->energy == 4 && c->monsters[0]->powerAmount("Strength") == 1); }
      { std::unique_ptr<Combat> c(fight({"Mark of Pain"})); int w = 0;
        for (auto* pile : {&c->drawPile, &c->hand}) for (Card* k : *pile) w += !std::strcmp(k->def->id, "Wound");
        CHECK(w == 2 && cardTotal(*c) == 12 && c->energy == 4); }
      { std::unique_ptr<Combat> c(fight({"SlaversCollar"})); CHECK(c->energy == 3); }
      { std::unique_ptr<Combat> c(fight({"SlaversCollar"}, -99, true)); CHECK(c->energy == 4); }
      { std::unique_ptr<Combat> c(fight({"Black Blood"})); c->player.currentHealth = 40; relicOnVictory(*c, 0); CHECK(c->player.currentHealth == 52); }
      { std::unique_ptr<Combat> c(fight({"Brimstone"})); CHECK(c->player.powerAmount("Strength") == 2 && c->monsters[0]->powerAmount("Strength") == 1);
        c->endTurn(); c->settle(); CHECK(c->player.powerAmount("Strength") == 4 && c->monsters[0]->powerAmount("Strength") == 2); }
      { std::unique_ptr<Combat> c(fight({"Champion Belt"})); c->hand.push_back(c->makeCard(findCardDef("Bash"))); c->energy = 3;
        CHECK(c->play((int)c->hand.size() - 1, c->monsters[0].get()));
        CHECK(c->monsters[0]->powerAmount("Vulnerable") == 2 && c->monsters[0]->powerAmount("Weakened") == 1); }
      { std::unique_ptr<Combat> c(fight({"Charon's Ashes"})); int hp = c->monsters[0]->currentHealth;
        c->moveToExhaustPile(c->hand[0]); c->settle(); CHECK(hp - c->monsters[0]->currentHealth == 3); }
      { std::unique_ptr<Combat> c(fight({"Magic Flower"})); c->player.currentHealth = 40; c->player.heal(*c, 10); CHECK(c->player.currentHealth == 55);
        relicOnVictory(*c, 0); }
      { std::unique_ptr<Combat> c(fight({"Burning Blood", "Magic Flower"})); c->player.currentHealth = 40; relicOnVictory(*c, 0); CHECK(c->player.currentHealth == 49); }
      { std::unique_ptr<Combat> c(fight({"Paper Frog"})); Monster* m = c->monsters[0].get();
        c->addToBottom(applyPowerAction(*c, m, &c->player, makeVulnerable(*c, m, 1, false), 1)); c->settle();
        DamageInfo d(&c->player, 10); d.applyPowers(*c, &c->player, m); CHECK(d.output == 17); }
      { std::unique_ptr<Combat> c(fight({"Self Forming Clay"}));
        DamageInfo d(c->monsters[0].get(), 5); c->player.damage(*c, d); c->settle(); CHECK(c->player.powerAmount("Next Turn Block") == 3); }
      // the uncommon and rare combat relics
      { std::unique_ptr<Combat> c(fight({"Kunai"})); c->energy = 9; c->hand.clear();
        for (int i = 0; i < 3; i++) c->hand.push_back(c->makeCard(findCardDef("Strike_R")));
        for (int i = 0; i < 3; i++) CHECK(c->play(0, c->monsters[0].get()));
        CHECK(c->player.powerAmount("Dexterity") == 1 && c->relicCounter[0] == 0); }
      { std::unique_ptr<Combat> c(fight({"Mercury Hourglass"})); CHECK(c->monsters[0]->currentHealth == c->monsters[0]->maxHealth - 3); }
      { std::unique_ptr<Combat> c(fight({"FossilizedHelix"})); CHECK(c->player.powerAmount("Buffer") == 1);
        DamageInfo d(c->monsters[0].get(), 9); int hp = c->player.currentHealth; c->player.damage(*c, d); c->settle();
        CHECK(c->player.currentHealth == hp && !c->player.hasPower("Buffer")); }
      { std::unique_ptr<Combat> c(fight({"Thread and Needle"})); CHECK(c->player.powerAmount("Plated Armor") == 4); }
      { std::unique_ptr<Combat> c(fight({"Torii"})); DamageInfo d(c->monsters[0].get(), 4); int hp = c->player.currentHealth;
        c->player.damage(*c, d); CHECK(hp - c->player.currentHealth == 1); }
      { std::unique_ptr<Combat> c(fight({"TungstenRod"})); DamageInfo d(c->monsters[0].get(), 10); int hp = c->player.currentHealth;
        c->player.damage(*c, d); CHECK(hp - c->player.currentHealth == 9); }
      { std::unique_ptr<Combat> c(fight({"Ginger"})); c->addToBottom(applyPowerAction(*c, &c->player, c->monsters[0].get(), makeWeak(&c->player, 2, true), 2));
        c->settle(); CHECK(!c->player.hasPower("Weakened")); }
      { std::unique_ptr<Combat> c(fight({"Lizard Tail"})); DamageInfo d(c->monsters[0].get(), 999, DamageType::HpLoss); c->player.damage(*c, d);
        CHECK(!c->player.isDead && c->player.currentHealth == c->player.maxHealth / 2 && c->relicCounter[0] == -2); }
      { std::unique_ptr<Combat> c(fight({"Meat on the Bone"})); c->player.currentHealth = 30; relicEndBattle(*c); CHECK(c->player.currentHealth == 42); }
      // what a hit did to block, for its sound: BLOCK_ATTACK while some is left, BLOCK_BREAK with the last of it (decrementBlock)
      for (int who = 0; who < 2; who++) { std::unique_ptr<Combat> c(fight({})); Monster* m = c->monsters[0].get(); Creature* to = who ? (Creature*)&c->player : m; Creature* by = who ? (Creature*)m : &c->player;
        const int kinds = CombatEvent::BlockHeld | CombatEvent::BlockBroke;
        auto hit = [&](int block, int dmg, DamageType ty) { to->currentBlock = block; c->events.clear(); DamageInfo d(by, dmg, ty); to->damage(*c, d); int f = -1; for (auto& e : c->events) if (e.kind == CombatEvent::Damage && e.who == to) f = e.flags & kinds; return f; };
        CHECK(hit(10, 4, DamageType::Normal) == CombatEvent::BlockHeld); CHECK(hit(4, 4, DamageType::Normal) == CombatEvent::BlockBroke); CHECK(hit(3, 4, DamageType::Normal) == CombatEvent::BlockBroke);
        CHECK(hit(0, 2, DamageType::Normal) == 0); CHECK(hit(10, 2, DamageType::HpLoss) == 0); }
      { std::unique_ptr<Combat> c(fight({"Calipers"})); c->player.currentBlock = 20; c->hand.clear(); c->endTurn(); c->settle();
        CHECK(c->player.currentBlock <= 5); }
      { std::unique_ptr<Combat> c(fight({"Ice Cream"})); c->hand.clear(); c->endTurn(); c->settle(); CHECK(c->energy == 6); }
      { std::unique_ptr<Combat> c(fight({"StrikeDummy"})); Card* k = c->makeCard(findCardDef("Strike_R")); k->applyPowers(*c); CHECK(k->damage == 9); }
      { std::unique_ptr<Combat> c(fight({"Unceasing Top"})); c->hand.clear(); c->addToBottom(lambdaAction([](Combat&) {})); c->settle(); CHECK(c->hand.size() >= 1); }
      { RelicRun run{70, 80, 99}; relicOnEquip(findRelicDef("Old Coin"), run); CHECK(run.gold == 399); }
      // the shop and remaining uncommon combat relics
      { std::unique_ptr<Combat> c(fight({"Sling"}, -99, true)); CHECK(c->player.powerAmount("Strength") == 2); }
      { std::unique_ptr<Combat> c(fight({"Sling"})); CHECK(!c->player.hasPower("Strength")); }
      { std::unique_ptr<Combat> c(fight({"ClockworkSouvenir"})); CHECK(c->player.powerAmount("Artifact") == 1); }
      { std::unique_ptr<Combat> c(fight({"Bird Faced Urn"})); c->player.currentHealth = 50; c->energy = 3;
        c->hand.push_back(c->makeCard(findCardDef("Inflame"))); CHECK(c->play((int)c->hand.size() - 1, nullptr)); CHECK(c->player.currentHealth == 52); }
      { std::unique_ptr<Combat> c(fight({"TheAbacus"})); c->drawPile.clear(); c->hand.clear();
        c->discardPile.push_back(c->makeCard(findCardDef("Strike_R"))); c->addToBottom(drawCardAction(*c, 1)); c->settle(); CHECK(c->player.currentBlock == 6); }
      { std::unique_ptr<Combat> c(fight({"HandDrill"})); Monster* m = c->monsters[0].get(); m->currentBlock = 3;
        DamageInfo d(&c->player, 6); m->damage(*c, d); c->settle(); CHECK(m->powerAmount("Vulnerable") == 2); }
      { std::unique_ptr<Combat> c(fight({"Blue Candle"})); Card* k = c->makeCard(findCardDef("Injury")); c->hand.push_back(k); c->energy = 3;
        int hp = c->player.currentHealth; CHECK(c->play((int)c->hand.size() - 1, nullptr)); c->settle();
        CHECK(c->player.currentHealth == hp - 1 && std::find(c->exhaustPile.begin(), c->exhaustPile.end(), k) != c->exhaustPile.end()); }
      { RelicRun run{40, 80, 99}; relicOnEquip(findRelicDef("Lee's Waffle"), run); CHECK(run.maxHp == 87 && run.hp == 87); }
      { std::unique_ptr<Combat> c(fight({"Girya"}, 2)); CHECK(c->player.powerAmount("Strength") == 2); }
      { std::unique_ptr<Combat> c(fight({"Girya"}, 0)); CHECK(!c->player.hasPower("Strength")); }
      { std::unique_ptr<Combat> c(fight({"SacredBark"})); c->settle(); int hp = c->monsters[0]->currentHealth;   // potency doubled
        CHECK(usePotion(*c, *findPotion("Block Potion"), nullptr)); c->settle(); CHECK(c->player.currentBlock == 24); (void)hp; }
      { std::unique_ptr<Combat> c(fight({"Gambling Chip"})); c->settle();          // discard 2, draw 2
        CHECK(c->choice.open && c->choice.anyNumber && c->hand.size() == 5);
        c->choice.picked = {c->hand[0], c->hand[1]}; c->choice.answered = true; c->settle();
        CHECK(!c->choice.open && c->hand.size() == 5 && c->discardPile.size() == 2); }
      { std::unique_ptr<Combat> c(fight({"Gambling Chip"})); c->settle();          // none picked: nothing happens
        c->choice.picked.clear(); c->choice.answered = true; c->settle(); CHECK(c->hand.size() == 5 && c->discardPile.empty()); }
      { std::unique_ptr<Combat> c(fight({"Toolbox"})); c->settle();                // 1 of 3 colorless cards into the hand
        CHECK(c->choice.open && c->choice.from.size() == 3);
        bool distinct = c->choice.from[0]->def != c->choice.from[1]->def && c->choice.from[1]->def != c->choice.from[2]->def && c->choice.from[0]->def != c->choice.from[2]->def;
        CHECK(distinct); for (Card* k : c->choice.from) CHECK(k->def->color == CardColor::Colorless && !(k->def->flags & CF_TAG_HEALING));
        const CardDef* want = c->choice.from[1]->def; c->choice.picked = {c->choice.from[1]}; c->choice.answered = true; c->settle();
        CHECK(c->hand.size() == 6 && c->hand.front()->def == want); }   // before the opening draw
      CHECK(relicInitialCounter(findRelicDef("Matryoshka")) == 2 && relicInitialCounter(findRelicDef("WingedGreaves")) == 3);
      std::printf("boss and red relics ok\n");
    }

    // Damage and block maths in power-priority order.
    { RunRngs r; std::unique_ptr<Combat> c(newIronclad(r, 1)); auto* m = c->addMonster<JawWorm>();
      Card* strike = c->masterDeck[0]; Card* defend = c->masterDeck[5]; Card* bash = c->masterDeck[9];
      auto give = [&](Creature* t, std::unique_ptr<Power> p) { t->powers.push_back(std::move(p));
          std::stable_sort(t->powers.begin(), t->powers.end(), [](auto& a, auto& b) { return a->priority < b->priority; }); };
      strike->calculateCardDamage(*c, m); CHECK(strike->damage == 6);
      give(&c->player, makeWeak(&c->player, 1, true)); strike->calculateCardDamage(*c, m); CHECK(strike->damage == 4);   // 4.5
      give(&c->player, makeStrength(&c->player, 2)); strike->calculateCardDamage(*c, m); CHECK(strike->damage == 6);     // (6+2)*.75
      CHECK(c->player.powers.front()->id == "Strength");                                                                  // Weak sorts last (99)
      give(m, makeVulnerable(*c, m, 2, false)); strike->calculateCardDamage(*c, m); CHECK(strike->damage == 9);          // *1.5
      bash->calculateCardDamage(*c, m); CHECK(bash->damage == 11);                                                        // (8+2)*.75*1.5=11.25
      defend->calculateCardDamage(*c, nullptr); CHECK(defend->block == 5);
      give(&c->player, makeFrail(&c->player, 1, true)); defend->applyPowers(*c); CHECK(defend->block == 3);              // 3.75
      give(&c->player, makeDexterity(&c->player, 2)); defend->applyPowers(*c); CHECK(defend->block == 5);                // (5+2)*.75=5.25
      give(&c->player, makeDexterity(&c->player, -9)); defend->applyPowers(*c); CHECK(defend->block == 0);               // floored at 0 by Dexterity
      DamageInfo hit(&c->player, 6); hit.applyPowers(*c, &c->player, m); CHECK(hit.output == 9);
      // Upgrades come from the generated ops.
      Card* b2 = c->makeCard(findCardDef("Bash"), true); CHECK(b2->baseDamage == 10 && b2->baseMagicNumber == 3); }

    // A fight against a Jaw Worm: the opening turn, Bash, end of turn, the Chomp, Vulnerable counting down.
    { RunRngs r; std::unique_ptr<Combat> c(newIronclad(r, 42)); auto* m = c->addMonster<JawWorm>();
      int wormHp = m->currentHealth; CHECK(wormHp >= 40 && wormHp <= 44 && r.monsterHpRng.counter == 1);
      c->start();
      CHECK(c->hand.size() == 5 && c->drawPile.size() == 5 && c->energy == 3 && c->turn == 1);
      CHECK(m->nextMove == 1 && m->intentDmg == 11);                                   // first move is always Chomp
      CHECK(r.shuffleRng.counter == 1 && r.aiRng.counter == 1);
      // Make sure Bash is in hand for the script: swap it in from the draw pile if needed.
      if (findInHand(*c, "Bash") < 0) { for (auto& d : c->drawPile) if (std::strcmp(d->def->id, "Bash") == 0) std::swap(d, c->hand[0]); }
      CHECK(c->play(findInHand(*c, "Bash"), m));
      CHECK(m->currentHealth == wormHp - 8 && m->powerAmount("Vulnerable") == 2 && c->energy == 1 && c->discardPile.size() == 1);
      CHECK(m->intentDmg == 11);
      int s = findInHand(*c, "Strike_R");
      if (s >= 0) { CHECK(c->play(s, m)); CHECK(m->currentHealth == wormHp - 8 - 9 && c->energy == 0); wormHp -= 9; }
      CHECK(!c->play(0, m) || c->hand.empty());                                       // out of energy
      int handLeft = (int)c->hand.size();
      c->endTurn();
      CHECK(c->player.currentHealth == 80 - 11);                                       // Chomp, no block
      CHECK(c->turn == 2 && c->energy == 3 && c->hand.size() == 5 && c->player.currentBlock == 0);
      CHECK(m->powerAmount("Vulnerable") == 1);                                         // applied by the player: counts down at once
      CHECK(cardTotal(*c) == 10 && (int)c->discardPile.size() == 10 - 5 - (int)c->drawPile.size());
      (void)handLeft;
      CHECK(r.aiRng.counter >= 2);                                                     // rolled its next move
      CHECK(m->nextMove == 1 || m->nextMove == 2 || m->nextMove == 3); }

    // Cultist: Incantation, then 6, 9, 12 (Ritual skips its first end of round).
    { RunRngs r; std::unique_ptr<Combat> c(newIronclad(r, 7)); auto* m = c->addMonster<Cultist>();
      c->start();
      CHECK(m->nextMove == 3);
      c->endTurn(); CHECK(m->powerAmount("Ritual") == 3 && m->powerAmount("Strength") == 0 && c->player.currentHealth == 80);
      CHECK(m->nextMove == 1 && m->intentDmg == 6);
      c->endTurn(); CHECK(c->player.currentHealth == 74 && m->powerAmount("Strength") == 3 && m->intentDmg == 9);
      c->endTurn(); CHECK(c->player.currentHealth == 65 && m->powerAmount("Strength") == 6 && m->intentDmg == 12);
      // Block absorbs first.
      int d = findInHand(*c, "Defend_R");
      if (d >= 0) { CHECK(c->play(d, nullptr)); CHECK(c->player.currentBlock == 5); c->endTurn(); CHECK(c->player.currentHealth == 65 - 7); }
      CHECK(cardTotal(*c) == 10); }

    // Louse: Curl Up comes from usePreBattleAction (monsterHpRng after both constructors), triggers once on the first
    // non-lethal normal hit, then the power is gone; the louse closes and opens again when it next bites.
    { RunRngs r; std::unique_ptr<Combat> c(newIronclad(r, 11));
      c->addMonster<Louse>(false, -200.0f, 10.0f); c->addMonster<Louse>(true, 80.0f, 30.0f);
      CHECK(r.monsterHpRng.counter == 4);                                                 // HP + bite for each
      auto* a = static_cast<Louse*>(c->monsters[0].get());
      CHECK(a->currentHealth >= 10 && a->currentHealth <= 15 && a->damageInfos[0].base >= 5 && a->damageInfos[0].base <= 7);
      c->start();
      CHECK(r.monsterHpRng.counter == 6);
      int curl = a->powerAmount("Curl Up"); CHECK(curl >= 3 && curl <= 7 && c->monsters[1]->hasPower("Curl Up"));
      if (findInHand(*c, "Strike_R") < 0) { for (auto& d : c->drawPile) if (std::strcmp(d->def->id, "Strike_R") == 0) std::swap(d, c->hand[0]); }
      int hp = a->currentHealth;
      CHECK(c->play(findInHand(*c, "Strike_R"), a));
      if (hp > 6) { CHECK(a->currentHealth == hp - 6 && a->currentBlock == curl && !a->hasPower("Curl Up") && !a->isOpen); }
      int s2 = findInHand(*c, "Strike_R");
      if (s2 >= 0 && !a->isDying) { int hb = a->currentHealth + a->currentBlock; CHECK(c->play(s2, a));
          CHECK(a->isDying || a->currentHealth + a->currentBlock == hb - 6); CHECK(a->isDying || a->currentBlock == 0 || a->currentBlock == curl - 6); }
      // Moves: Bite or rear; the defensive louse's rear applies Weak 2 to the player.
      for (int t = 0; t < 6 && c->outcome() == Combat::Outcome::Ongoing; t++) {
          auto* d = static_cast<Louse*>(c->monsters[1].get());
          bool rears = !d->isDying && d->nextMove == 4; int weakBefore = c->player.powerAmount("Weakened");
          c->endTurn();
          if (rears && c->outcome() == Combat::Outcome::Ongoing) CHECK(c->player.powerAmount("Weakened") >= 2 || weakBefore > 0);
      }
      CHECK(cardTotal(*c) == 10); }

    // Small Slimes: the encounter's miscRng draw picks the pair; Slimed lands in the discard pile, costs 1 and exhausts.
    { int seen[2] = {0, 0};
      for (int64_t seed = 1; seed <= 40; seed++) {
          RunRngs r; std::unique_ptr<Combat> c(newIronclad(r, seed));
          CHECK(buildEncounter(*c, "Small Slimes") && c->monsters.size() == 2 && r.miscRng.counter == 1);
          bool spikeFirst = c->monsters[0]->id == "SpikeSlime_S"; seen[spikeFirst]++;
          CHECK(c->monsters[1]->id == (spikeFirst ? "AcidSlime_M" : "SpikeSlime_M"));
          CHECK(c->monsters[1]->currentHealth >= 28 && c->monsters[1]->currentHealth <= 32);
          c->start();
          Monster* med = c->monsters[1].get();
          for (int t = 0; t < 8 && c->outcome() == Combat::Outcome::Ongoing; t++) {
              bool slimes = med->nextMove == 1 && !med->isDying; size_t pool = c->cardPool.size();
              c->endTurn();
              if (slimes && c->outcome() == Combat::Outcome::Ongoing) CHECK(c->cardPool.size() == pool + 1 && std::strcmp(c->cardPool.back()->def->id, "Slimed") == 0);
              int sl = findInHand(*c, "Slimed");
              if (sl >= 0) { size_t ex = c->exhaustPile.size(); int e = c->energy;
                  CHECK(c->play(sl, nullptr)); CHECK(c->exhaustPile.size() == ex + 1 && c->energy == e - 1); }
          }
          CHECK(cardTotal(*c) == (int)c->cardPool.size());
      }
      CHECK(seen[0] > 0 && seen[1] > 0); }

    // Acid Slime (S) sets its next move inside takeTurn: Tackle and Lick alternate after the opening roll.
    { RunRngs r; std::unique_ptr<Combat> c(newIronclad(r, 3)); auto* m = c->addMonster<AcidSlimeS>(0.0f, 0.0f);
      c->start(); int ai = r.aiRng.counter; CHECK(ai == 2);                               // random(99) + randomBoolean()
      int8_t prev = m->nextMove;
      for (int t = 0; t < 4; t++) { c->endTurn(); CHECK(m->nextMove != prev && (m->nextMove == 1 || m->nextMove == 2)); prev = m->nextMove; }
      CHECK(r.aiRng.counter == ai); }                                                     // no further rolls

    // Encounters are deterministic per seed and unknown keys add nothing.
    { RunRngs r1, r2; std::unique_ptr<Combat> a(newIronclad(r1, 99)), b(newIronclad(r2, 99));
      CHECK(buildEncounter(*a, "2 Louse") && buildEncounter(*b, "2 Louse"));
      for (int i = 0; i < 2; i++) CHECK(a->monsters[i]->id == b->monsters[i]->id && a->monsters[i]->currentHealth == b->monsters[i]->currentHealth);
      CHECK(!buildEncounter(*a, "No Such Fight") && a->monsters.size() == 2); }

    // Soak over the Act 1 weak pool with random legal play at every ascension: fights end, cards are conserved
    // (cardPool counts Slimed too), nothing goes negative, and targets are always living monsters.
    { int wins = 0, losses = 0, turnsMax = 0;
      for (int64_t seed = 1; seed <= 400; seed++) {
          RunRngs r; std::unique_ptr<Combat> c(newIronclad(r, seed));
          c->ascension = (int)(seed % 21);
          CHECK(buildEncounter(*c, kAct1WeakEncounters[seed % kAct1WeakEncounterCount]));
          c->start();
          StsRandom pick(seed * 17 + 3);
          int guard = 0;
          while (c->outcome() == Combat::Outcome::Ongoing && guard++ < 400) {
              std::vector<Monster*> alive; for (auto& mm : c->monsters) if (!mm->isDeadOrEscaped()) alive.push_back(mm.get());
              bool played = false;
              for (int tries = 0; tries < 6 && !c->hand.empty() && !alive.empty(); tries++) {
                  int i = pick.random((int32_t)c->hand.size() - 1);
                  Monster* tgt = alive[(size_t)pick.random((int32_t)alive.size() - 1)];
                  if (c->play(i, tgt)) { played = true; break; }
              }
              if (!played) c->endTurn();
              CHECK(cardTotal(*c) == (int)c->cardPool.size());
              CHECK(c->player.currentHealth >= 0 && c->energy >= 0 && c->hand.size() <= 10);
              for (auto& mm : c->monsters) CHECK(mm->currentHealth >= 0 && mm->currentBlock >= 0);
          }
          CHECK(c->outcome() != Combat::Outcome::Ongoing);
          if (c->outcome() == Combat::Outcome::Victory) wins++; else losses++;
          if (c->turn > turnsMax) turnsMax = c->turn;
      }
      std::printf("weak pool soak: 400 fights, %d won, %d lost, longest %d turns\n", wins, losses, turnsMax); }

    // ---- Act 1 strong pool ----
    // Draw counts per encounter: the bottom helpers build every candidate (one monsterHpRng draw each, two for a
    // louse) before miscRng picks one.
    { struct Exp { const char* key; int misc, hp; size_t n; };
      const Exp exp[] = {{"Blue Slaver", 0, 1, 1}, {"Red Slaver", 0, 1, 1}, {"Looter", 0, 1, 1}, {"Large Slime", 1, 1, 1},
                         {"2 Fungi Beasts", 0, 2, 2}, {"Gremlin Gang", 4, 4, 4}, {"Lots of Slimes", 5, 5, 5},
                         {"Exordium Thugs", 4, 7, 2}, {"Exordium Wildlife", 3, 6, 2}};
      for (auto& e : exp) for (int64_t seed = 1; seed <= 20; seed++) {
          RunRngs r; std::unique_ptr<Combat> c(newIronclad(r, seed));
          CHECK(buildEncounter(*c, e.key));
          if (r.miscRng.counter != e.misc || r.monsterHpRng.counter != e.hp || c->monsters.size() != e.n)
              std::printf("  %s seed %lld: misc %d hp %d n %zu\n", e.key, (long long)seed, r.miscRng.counter, r.monsterHpRng.counter, c->monsters.size());
          CHECK(r.miscRng.counter == e.misc && r.monsterHpRng.counter == e.hp && c->monsters.size() == e.n);
      }
      for (int i = 0; i < kAct1StrongEncounterCount; i++) { RunRngs r; std::unique_ptr<Combat> c(newIronclad(r, 5));
          CHECK(buildEncounter(*c, kAct1StrongEncounters[i])); } }

    // Large slimes split at half HP: the intent changes at once, and on its turn the slime dies and two medium slimes
    // with its current HP take its place (the fight does not end in between).
    for (int acid = 0; acid < 2; acid++) {
      RunRngs r; std::unique_ptr<Combat> c(newIronclad(r, 21 + acid));
      auto* big = c->adopt(std::make_unique<LargeSlime>(*c, acid != 0, 0.0f, 0.0f));
      CHECK(big->hasPower("Split"));
      c->start();
      DamageInfo hit(&c->player, big->currentHealth - big->maxHealth / 2); big->damage(*c, hit); c->settle();
      CHECK(big->nextMove == 3 && big->intent == Intent::Unknown);
      int hp = big->currentHealth, aiBefore = r.aiRng.counter;
      c->endTurn();
      CHECK(big->isDying && c->outcome() == Combat::Outcome::Ongoing && c->monsters.size() == 3);
      CHECK(c->monsters[0]->id == (acid ? "AcidSlime_M" : "SpikeSlime_M") && c->monsters[2]->id == c->monsters[0]->id);
      CHECK(c->monsters[0]->currentHealth == hp && c->monsters[0]->maxHealth == hp && c->monsters[2]->currentHealth == hp);
      CHECK(c->monsters[0]->posX < c->monsters[2]->posX);
      // Two children roll their first move (init); the spike slime also rolls once more for itself after splitting.
      CHECK(r.aiRng.counter - aiBefore >= (acid ? 2 : 3)); }

    // Slime Boss: Goop Spray (3 Slimed into the discard) -> Preparing -> Slam 35 -> Goop Spray; at half HP the intent
    // turns to Split at once, and on its turn it dies and SpikeSlime_L (-385) and AcidSlime_L (120) take its place with
    // its current HP, the fight going on. Its HP is one monsterHpRng draw (setHp(140)).
    { RunRngs r; std::unique_ptr<Combat> c(newIronclad(r, 31));
      CHECK(buildEncounter(*c, "Slime Boss") && r.monsterHpRng.counter == 1);
      auto* sb = c->monsters[0].get();
      CHECK(sb->id == "SlimeBoss" && sb->maxHealth == 140 && sb->type == EnemyType::Boss && sb->hasPower("Split"));
      c->start();
      CHECK(sb->nextMove == 4 && sb->intent == Intent::StrongDebuff);
      auto slimed = [&] { int n = 0; for (auto* k : c->discardPile) if (k->def->id == std::string("Slimed")) n++; return n; };
      int ai0 = r.aiRng.counter;
      c->endTurn(); CHECK(slimed() == 3 && sb->nextMove == 2 && sb->intent == Intent::Unknown);
      c->endTurn(); CHECK(sb->nextMove == 1 && sb->intent == Intent::Attack && sb->intentDmg == 35);
      int hp0 = c->player.currentHealth, blk = c->player.currentBlock;
      c->endTurn(); CHECK(c->player.currentHealth == hp0 - std::max(0, 35 - blk) && sb->nextMove == 4);
      CHECK(r.aiRng.counter - ai0 <= 1);                       // no RollMoveAction: the moves are set in takeTurn
      DamageInfo hit(&c->player, sb->currentHealth - 70); sb->damage(*c, hit); c->settle();
      CHECK(sb->currentHealth == 70 && sb->nextMove == 3 && sb->intent == Intent::Unknown);
      c->endTurn();
      CHECK(sb->isDying && c->outcome() == Combat::Outcome::Ongoing && c->monsters.size() == 3);
      Monster* l = nullptr; Monster* rr = nullptr;
      for (auto& m : c->monsters) { if (m->id == "SpikeSlime_L") l = m.get(); if (m->id == "AcidSlime_L") rr = m.get(); }
      CHECK(l && rr && l->currentHealth == 70 && l->maxHealth == 70 && rr->currentHealth == 70 && l->posX < rr->posX);
      CHECK(l->hasPower("Split") && rr->hasPower("Split")); }

    // The Guardian: Mode Shift 30; Charge Up (9 Block) -> Fierce Bash 32 -> Vent Steam -> Whirlwind 5x4 -> Charge Up.
    // 30 HP lost shifts it at once to Defensive Mode (20 Block, Close Up intent); Close Up gives Sharp Hide 3 (an Attack
    // played costs 3 HP), Roll Attack 9, Twin Slam 8x2 back to Offensive Mode (Mode Shift 40, Sharp Hide gone, no Block).
    { RunRngs r; std::unique_ptr<Combat> c(newIronclad(r, 32));
      CHECK(buildEncounter(*c, "The Guardian") && r.monsterHpRng.counter == 1);
      auto* g = static_cast<TheGuardian*>(c->monsters[0].get());
      CHECK(g->maxHealth == 240 && g->type == EnemyType::Boss);
      c->start();
      CHECK(g->powerAmount("Mode Shift") == 30 && g->nextMove == 6 && g->intent == Intent::Defend);
      c->endTurn(); CHECK(g->currentBlock == 9 && g->nextMove == 2 && g->intentDmg == 32);
      int hp0 = c->player.currentHealth, blk = c->player.currentBlock;
      c->endTurn(); CHECK(c->player.currentHealth == hp0 - std::max(0, 32 - blk) && g->nextMove == 7);
      c->endTurn(); CHECK(c->player.powerAmount("Weakened") >= 1 && c->player.powerAmount("Vulnerable") >= 1);
      CHECK(g->nextMove == 5 && g->intentDmg > 0 && g->intentMulti == 4);
      g->currentBlock = 0;
      DamageInfo h1(&c->player, 12); g->damage(*c, h1); c->settle();
      CHECK(g->powerAmount("Mode Shift") == 18 && g->isOpen);
      DamageInfo h2(&c->player, 18); g->damage(*c, h2); c->settle();
      CHECK(!g->isOpen && !g->hasPower("Mode Shift") && g->currentBlock == 20 && g->nextMove == 1 && g->intent == Intent::Buff);
      CHECK(g->dmgThreshold == 40);
      int hpG = g->currentHealth;
      DamageInfo h3(&c->player, 50); g->damage(*c, h3); c->settle();   // no second shift while closed
      CHECK(!g->isOpen && g->currentHealth == hpG - 30);
      c->endTurn(); CHECK(g->powerAmount("Sharp Hide") == 3 && g->nextMove == 3 && g->damageInfos[1].base == 9 && g->intent == Intent::Attack);
      int s = findInHand(*c, "Strike_R");
      if (s < 0) { for (auto& x : c->drawPile) if (std::strcmp(x->def->id, "Strike_R") == 0) std::swap(x, c->hand[0]); s = findInHand(*c, "Strike_R"); }
      c->player.currentBlock = 0; int hp1 = c->player.currentHealth;
      if (s >= 0) { CHECK(c->play(s, g)); c->settle(); CHECK(c->player.currentHealth == hp1 - 3); }
      c->endTurn(); CHECK(g->nextMove == 4 && g->intent == Intent::AttackBuff && g->intentMulti == 2);
      c->endTurn();
      CHECK(g->isOpen && g->powerAmount("Mode Shift") == 40 && !g->hasPower("Sharp Hide") && g->currentBlock == 0 && g->nextMove == 5); }

    // Hexaghost: Activate (Unknown) lights all six orbs and sets Divider at player HP / 12 + 1, x6; Divider puts them
    // out; then Sear (6, Burn), Tackle 5x2, Sear, Inflame (12 Block, Strength 2), Tackle, Sear, each lighting an orb;
    // the sixth makes it Inferno (2x6), which upgrades the Burns (later Sears add upgraded ones) and puts them out.
    { RunRngs r; std::unique_ptr<Combat> c(newIronclad(r, 33));
      CHECK(buildEncounter(*c, "Hexaghost") && r.monsterHpRng.counter == 1);
      auto* h = static_cast<Hexaghost*>(c->monsters[0].get());
      CHECK(h->maxHealth == 250 && h->type == EnemyType::Boss);
      c->start();
      CHECK(h->nextMove == 5 && h->intent == Intent::Unknown);
      c->endTurn();
      CHECK(h->orbActiveCount == 6 && h->orbs[5] == 1 && h->nextMove == 1 && h->intentMulti == 6 && h->damageInfos[2].base == 80 / 12 + 1);
      int hp0 = c->player.currentHealth, blk = c->player.currentBlock;
      c->endTurn();
      CHECK(c->player.currentHealth == hp0 - std::max(0, 6 * 7 - blk) && h->orbActiveCount == 0 && h->orbs[0] == 2);
      c->player.maxHealth = c->player.currentHealth = 999;
      auto burns = [&](bool up) { int n = 0; for (auto* pile : {&c->discardPile, &c->drawPile, &c->hand})
                                      for (auto* k : *pile) if (k->def->id == std::string("Burn") && k->upgraded == up) n++; return n; };
      const int8_t seq[] = {4, 2, 4, 3, 2, 4};
      for (int i = 0; i < 6; i++) {
          CHECK(h->nextMove == seq[i] && h->orbActiveCount == i);
          c->endTurn();
      }
      CHECK(burns(false) == 3 && h->powerAmount("Strength") == 2 && h->orbActiveCount == 6);
      CHECK(h->nextMove == 6 && h->intentMulti == 6 && h->damageInfos[3].base == 2);
      c->endTurn();
      CHECK(h->burnUpgraded && h->orbActiveCount == 0 && h->nextMove == 4 && burns(false) == 0 && burns(true) == 6);   // 3 + BurnIncrease's 3
      c->endTurn(); CHECK(burns(true) == 7 && h->orbActiveCount == 1 && h->nextMove == 2); }

    // Looter: steals gold with each hit (stolenGold remembers it), then Smoke Bomb or Lunge, then escapes; an escaped
    // looter counts as gone.
    { RunRngs r; std::unique_ptr<Combat> c(newIronclad(r, 8)); c->player.gold = 99;
      auto* lo = c->addMonster<Looter>(0.0f, 0.0f);
      c->start();
      CHECK(lo->powerAmount("Thievery") == 15 && lo->nextMove == 1);
      c->endTurn(); CHECK(c->player.gold == 84 && lo->stolenGold == 15);
      c->endTurn(); CHECK(c->player.gold == 69 && lo->stolenGold == 30 && (lo->nextMove == 2 || lo->nextMove == 4));
      for (int t = 0; t < 4 && !lo->isEscaping; t++) c->endTurn();
      CHECK(lo->isEscaping && c->outcome() == Combat::Outcome::Victory); }

    // ---- The City, weak pool ----
    // Draw counts: the Spheric Guardian's 20 HP is fixed (no monsterHpRng draw); the Byrds' heights are display rolls.
    { struct Exp { const char* key; int hp; size_t n; };
      const Exp exp[] = {{"Spheric Guardian", 0, 1}, {"Chosen", 1, 1}, {"Shell Parasite", 1, 1}, {"3 Byrds", 3, 3}, {"4 Byrds", 4, 4},
                         {"2 Thieves", 2, 2}, {"Chosen and Byrds", 2, 2}, {"Sentry and Sphere", 1, 2}, {"Cultist and Chosen", 2, 2},
                         {"3 Cultists", 3, 3}, {"Shelled Parasite and Fungi", 2, 2}};
      for (auto& e : exp) { RunRngs r; std::unique_ptr<Combat> c(newIronclad(r, 3));
          CHECK(buildEncounter(*c, e.key));
          if (r.monsterHpRng.counter != e.hp || c->monsters.size() != e.n || r.miscRng.counter != 0)
              std::printf("  %s: hp %d n %zu misc %d\n", e.key, r.monsterHpRng.counter, c->monsters.size(), r.miscRng.counter);
          CHECK(r.monsterHpRng.counter == e.hp && c->monsters.size() == e.n && r.miscRng.counter == 0); } }

    // Spheric Guardian: Barricade, Artifact 3 and 40 block before the fight; Activate (25 block, kept), then Frail 5 on
    // the player, then Slam x2 and Harden in turn.
    { RunRngs r; std::unique_ptr<Combat> c(newIronclad(r, 11)); auto* g = c->addMonster<SphericGuardian>(0.0f, 0.0f);
      c->start();
      CHECK(g->maxHealth == 20 && g->hasPower("Barricade") && g->powerAmount("Artifact") == 3 && g->currentBlock == 40);
      CHECK(g->nextMove == 2 && g->intent == Intent::Defend);
      c->endTurn(); CHECK(g->currentBlock == 65 && g->nextMove == 4 && g->intent == Intent::AttackDebuff);
      c->endTurn(); CHECK(c->player.hasPower("Frail") && g->nextMove == 1 && g->intentMulti == 2);
      c->endTurn(); CHECK(g->nextMove == 3 && g->intent == Intent::AttackDefend);
      c->endTurn(); CHECK(g->nextMove == 1); }

    // Chosen: Poke x2, then Hex; under Hex each non-attack shuffles a Dazed into the draw pile.
    { RunRngs r; std::unique_ptr<Combat> c(newIronclad(r, 12)); auto* ch = c->addMonster<Chosen>(0.0f, 0.0f);
      c->start();
      CHECK(ch->maxHealth >= 95 && ch->maxHealth <= 99 && ch->nextMove == 5 && ch->intentMulti == 2 && ch->intentDmg == 5);
      c->endTurn(); CHECK(ch->nextMove == 4 && ch->intent == Intent::StrongDebuff);
      c->endTurn(); CHECK(c->player.powerAmount("Hex") == 1 && (ch->nextMove == 3 || ch->nextMove == 2));
      auto dazed = [&] { int n = 0; for (Card* k : c->drawPile) n += k->def->id == std::string("Dazed"); return n; };
      int before = dazed(), d = findInHand(*c, "Defend_R");
      if (d >= 0) { CHECK(c->play(d, nullptr)); c->settle(); CHECK(dazed() == before + 1); }
      int s = findInHand(*c, "Strike_R");
      if (s >= 0) { int b2 = dazed(); CHECK(c->play(s, ch)); c->settle(); CHECK(dazed() == b2); } }

    // Shelled Parasite: Plated Armor 14 and 14 block; each unblocked hit takes a stack, and the last one breaks the
    // shell: stunned for its next turn. Its Suck heals what got through.
    { RunRngs r; std::unique_ptr<Combat> c(newIronclad(r, 13)); auto* sp = c->addMonster<ShelledParasite>(0.0f, 0.0f);
      c->start();
      CHECK(sp->powerAmount("Plated Armor") == 14 && sp->currentBlock == 14);
      sp->currentBlock = 0;
      for (int i = 0; i < 14; i++) { DamageInfo hit(&c->player, 1); sp->damage(*c, hit); c->settle(); }
      CHECK(!sp->hasPower("Plated Armor") && sp->nextMove == 4 && sp->intent == Intent::Stun);
      int hp = c->player.currentHealth;
      c->endTurn(); CHECK(c->player.currentHealth == hp && sp->nextMove != 4); }
    { int sucked = 0;
      for (int64_t seed = 1; seed <= 40 && !sucked; seed++) {
          RunRngs r; std::unique_ptr<Combat> c(newIronclad(r, seed)); auto* sp = c->addMonster<ShelledParasite>(0.0f, 0.0f);
          c->start(); if (sp->nextMove != 3) continue;
          sp->currentHealth -= 30; int mhp = sp->currentHealth, php = c->player.currentHealth;
          c->endTurn();
          int lost = php - c->player.currentHealth;
          CHECK(lost == 10 && sp->currentHealth == mhp + lost); sucked++; }
      CHECK(sucked == 1); }

    // Byrd: Flight 3 halves damage; each hit it survives takes a stack; with none left it falls (stunned), then
    // Headbutts and flies again with Flight back.
    { RunRngs r; std::unique_ptr<Combat> c(newIronclad(r, 14)); auto* b = c->addMonster<Byrd>(0.0f, 50.0f);
      c->start();
      CHECK(b->powerAmount("Flight") == 3 && b->isFlying);
      int hp = b->currentHealth;
      DamageInfo h1(&c->player, 6); h1.applyPowers(*c, &c->player, b); b->damage(*c, h1); c->settle();
      CHECK(b->currentHealth == hp - 3 && b->powerAmount("Flight") == 2);
      for (int i = 0; i < 2; i++) { DamageInfo h(&c->player, 2); h.applyPowers(*c, &c->player, b); b->damage(*c, h); c->settle(); }
      CHECK(!b->hasPower("Flight") && !b->isFlying && b->nextMove == 4 && b->intent == Intent::Stun);
      c->endTurn(); CHECK(b->nextMove == 5 && b->intentDmg == 3);
      c->endTurn(); CHECK(b->nextMove == 2);
      c->endTurn(); CHECK(b->isFlying && b->powerAmount("Flight") == 3); }

    // Mugger: the Looter's twin; its voice is an aiRng roll each swing.
    { RunRngs r; std::unique_ptr<Combat> c(newIronclad(r, 15)); c->player.gold = 99;
      auto* mg = c->addMonster<Mugger>(0.0f, 0.0f);
      c->start();
      CHECK(mg->powerAmount("Thievery") == 15 && mg->nextMove == 1 && mg->maxHealth >= 48 && mg->maxHealth <= 52);
      int ai = r.aiRng.counter;
      c->endTurn(); CHECK(c->player.gold == 84 && mg->stolenGold == 15 && r.aiRng.counter == ai + 1);
      c->endTurn(); CHECK(c->player.gold == 69 && (mg->nextMove == 2 || mg->nextMove == 4));
      for (int t = 0; t < 4 && !mg->isEscaping; t++) c->endTurn();
      CHECK(mg->isEscaping && c->outcome() == Combat::Outcome::Victory); }

    // ---- The City, strong pool ----
    { struct Exp { const char* key; int hp; size_t n; };
      const Exp exp[] = {{"Snake Plant", 1, 1}, {"Snecko", 1, 1}, {"Centurion and Healer", 2, 2}};
      for (auto& e : exp) { RunRngs r; std::unique_ptr<Combat> c(newIronclad(r, 3));
          CHECK(buildEncounter(*c, e.key));
          CHECK(r.monsterHpRng.counter == e.hp && c->monsters.size() == e.n && r.miscRng.counter == 0); } }

    // Snake Plant's Malleable: each hit gives 3 block, then 4, then 5 in one turn; back to 3 after its turn.
    { RunRngs r; std::unique_ptr<Combat> c(newIronclad(r, 16)); auto* sp = c->addMonster<SnakePlant>(-30.0f, -30.0f);
      c->start();
      CHECK(sp->powerAmount("Malleable") == 3 && sp->posY == 20.0f && (sp->intentMulti == 3 || sp->nextMove == 2));
      for (int i = 0; i < 3; i++) { DamageInfo h(&c->player, 5); h.applyPowers(*c, &c->player, sp); sp->damage(*c, h); c->settle(); }
      CHECK(sp->currentBlock == 5 && sp->powerAmount("Malleable") == 6);   // each hit eats the last one's block first
      c->endTurn(); CHECK(sp->powerAmount("Malleable") == 3); }

    // Snecko: Perplexing Glare first (the player Confused), then Bite or Tail Whip (Vulnerable).
    { RunRngs r; std::unique_ptr<Combat> c(newIronclad(r, 17)); auto* sk = c->addMonster<Snecko>(0.0f, 0.0f);
      c->start();
      CHECK(sk->nextMove == 1 && sk->intent == Intent::StrongDebuff && sk->maxHealth >= 114 && sk->maxHealth <= 120);
      c->endTurn(); CHECK(c->player.hasPower("Confusion") && (sk->nextMove == 2 || sk->nextMove == 3)); }

    // Centurion and Healer: Protect needs another living monster (an aiRng pick of who gets the 15 block); alone it
    // turns to Fury. The Healer heals the group once it is missing more than 15 HP.
    { int sawProtect = 0, sawHeal = 0;
      for (int64_t seed = 1; seed <= 60 && !(sawProtect && sawHeal); seed++) {
          RunRngs r; std::unique_ptr<Combat> c(newIronclad(r, seed));
          auto* ce = c->addMonster<Centurion>(-200.0f, 15.0f); auto* he = c->addMonster<Healer>(120.0f, 0.0f);
          c->start();
          ce->currentHealth -= 30;
          for (int t = 0; t < 5 && c->outcome() == Combat::Outcome::Ongoing; t++) {
              int heBlock = he->currentBlock;
              bool protect = ce->nextMove == 2, heal = he->nextMove == 2;
              int ceHp = ce->currentHealth;
              c->endTurn();
              if (protect) { sawProtect++; CHECK(he->currentBlock >= heBlock); }
              if (heal) { sawHeal++; CHECK(ce->currentHealth == std::min(ce->maxHealth, ceHp + he->healAmt)); }
          }
      }
      CHECK(sawProtect && sawHeal);
      RunRngs r; std::unique_ptr<Combat> c(newIronclad(r, 9));
      auto* ce = c->addMonster<Centurion>(-200.0f, 15.0f); auto* he = c->addMonster<Healer>(120.0f, 0.0f);
      c->start();
      DamageInfo k(&c->player, 999); he->damage(*c, k); c->settle();
      for (int t = 0; t < 6; t++) { c->endTurn(); CHECK(ce->nextMove != 2); } }

    // ---- The City, elites ----
    // Draw counts: two gremlins from the full pool (miscRng each) and the leader; the Taskmaster's HP is drawn twice.
    { struct Exp { const char* key; int misc, hp; size_t n; };
      const Exp exp[] = {{"Gremlin Leader", 2, 3, 3}, {"Slavers", 0, 4, 3}, {"Book of Stabbing", 0, 1, 1}};
      for (auto& e : exp) { RunRngs r; std::unique_ptr<Combat> c(newIronclad(r, 3));
          CHECK(buildEncounter(*c, e.key));
          if (r.miscRng.counter != e.misc || r.monsterHpRng.counter != e.hp || c->monsters.size() != e.n)
              std::printf("  %s: misc %d hp %d n %zu\n", e.key, r.miscRng.counter, r.monsterHpRng.counter, c->monsters.size());
          CHECK(r.miscRng.counter == e.misc && r.monsterHpRng.counter == e.hp && c->monsters.size() == e.n);
          for (auto& m : c->monsters) if (m->id == "GremlinLeader" || m->id == "SlaverBoss" || m->id == "BookOfStabbing") CHECK(m->type == EnemyType::Elite); } }

    // Gremlin Leader: its two gremlins are Minions; with none left it Rallies two more (Minions too, in x order); when
    // it dies the rest run and the fight is won.
    { int rallied = 0;
      for (int64_t seed = 1; seed <= 40 && !rallied; seed++) {
          RunRngs r; std::unique_ptr<Combat> c(newIronclad(r, seed));
          CHECK(buildEncounter(*c, "Gremlin Leader"));
          c->start();
          auto* gl = static_cast<GremlinLeader*>(c->monsters[2].get());
          CHECK(c->monsters[0]->hasPower("Minion") && c->monsters[1]->hasPower("Minion") && !gl->hasPower("Minion"));
          for (int i = 0; i < 2; i++) { DamageInfo k(&c->player, 999); c->monsters[i]->damage(*c, k); c->settle(); }
          CHECK(gl->numAliveGremlins(*c) == 0 && c->outcome() == Combat::Outcome::Ongoing);
          for (int t = 0; t < 4 && !rallied; t++) {
              bool rally = gl->nextMove == 2;
              c->endTurn();
              if (rally) {
                  rallied++;
                  CHECK(c->monsters.size() == 5 && gl->numAliveGremlins(*c) == 2);
                  for (size_t i = 1; i < c->monsters.size(); i++) CHECK(c->monsters[i - 1]->posX <= c->monsters[i]->posX);
                  for (auto& m : c->monsters) if (m.get() != gl && !m->isDying) CHECK(m->hasPower("Minion") && m->nextMove >= 0);
                  DamageInfo k(&c->player, 999); gl->damage(*c, k); c->settle();
                  for (auto& m : c->monsters) CHECK(m->isDying || m->isEscaping);
                  CHECK(c->outcome() == Combat::Outcome::Victory);
              }
          }
      }
      CHECK(rallied == 1); }

    // Book of Stabbing: Painful Stabs adds a Wound for each stab that takes HP; the stab count grows.
    { RunRngs r; std::unique_ptr<Combat> c(newIronclad(r, 19)); CHECK(buildEncounter(*c, "Book of Stabbing"));
      auto* bk = static_cast<BookOfStabbing*>(c->monsters[0].get());
      c->start();
      int hits = bk->nextMove == 1 ? bk->stabCount : 1;
      for (Card* k : c->discardPile) CHECK(k->def->id != std::string("Wound"));
      c->endTurn();
      int w = 0; for (auto* pile : {&c->discardPile, &c->drawPile, &c->hand}) for (Card* k : *pile) w += k->def->id == std::string("Wound");
      CHECK(w == hits); }

    // Taskmaster: Scouring Whip, 7 damage and a Wound into the discard pile, every turn.
    { RunRngs r; std::unique_ptr<Combat> c(newIronclad(r, 20)); auto* tm = c->addMonster<Taskmaster>(0.0f, 0.0f);
      c->start();
      CHECK(tm->type == EnemyType::Elite && tm->nextMove == 2 && tm->intentDmg == 7 && tm->maxHealth >= 54 && tm->maxHealth <= 60);
      c->endTurn();
      int w = 0; for (auto* pile : {&c->discardPile, &c->drawPile, &c->hand}) for (Card* k : *pile) w += k->def->id == std::string("Wound");
      CHECK(w == 1 && tm->nextMove == 2); }

    // ---- The City, bosses ----
    { const char* keys[] = {"Champ", "Automaton", "Collector"};
      for (auto* k : keys) { RunRngs r; std::unique_ptr<Combat> c(newIronclad(r, 3));
          CHECK(buildEncounter(*c, k) && r.monsterHpRng.counter == 1 && c->monsters.size() == 1 && c->monsters[0]->type == EnemyType::Boss); } }

    // The Champ: under half HP it Angers (Strength x3, debuffs gone), then Executes; every 4th turn before that, Taunt.
    { RunRngs r; std::unique_ptr<Combat> c(newIronclad(r, 21)); CHECK(buildEncounter(*c, "Champ"));
      auto* ch = static_cast<Champ*>(c->monsters[0].get());
      c->start();
      CHECK(ch->maxHealth == 420);
      bool taunted = false;
      for (int t = 0; t < 4; t++) { taunted |= ch->nextMove == 6; c->endTurn(); c->player.currentHealth = c->player.maxHealth; }
      taunted |= ch->nextMove == 6;
      CHECK(taunted);
      c->monsters[0]->powers.push_back(makeWeak(ch, 2, false));
      ch->currentHealth = ch->maxHealth / 2 - 1;
      c->endTurn(); c->player.currentHealth = c->player.maxHealth;
      CHECK(ch->nextMove == 7);
      int str = ch->powerAmount("Strength");
      c->endTurn(); c->player.currentHealth = c->player.maxHealth;
      CHECK(ch->powerAmount("Strength") == str + 6 && !ch->hasPower("Weakened") && ch->nextMove == 3 && ch->intentMulti == 2); }

    // Bronze Automaton: Spawn Orbs first (two Minion orbs, two HP draws each); its death takes the orbs with it.
    // An orb's Stasis takes the rarest card from the draw pile; when the orb dies a copy comes back to the hand.
    { RunRngs r; std::unique_ptr<Combat> c(newIronclad(r, 22)); CHECK(buildEncounter(*c, "Automaton"));
      auto* ba = c->monsters[0].get();
      c->start();
      CHECK(ba->nextMove == 4 && ba->powerAmount("Artifact") == 3);
      int hp0 = r.monsterHpRng.counter;
      c->endTurn();
      CHECK(c->monsters.size() == 3 && r.monsterHpRng.counter == hp0 + 4);
      CHECK(c->monsters[0]->id == "BronzeOrb" && c->monsters[1].get() == ba && c->monsters[2]->id == "BronzeOrb");
      CHECK(c->monsters[0]->hasPower("Minion") && c->monsters[2]->hasPower("Minion") && !ba->hasPower("Minion"));
      DamageInfo k(&c->player, 9999); ba->damage(*c, k); c->settle();
      for (auto& m : c->monsters) CHECK(m->isDying);
      CHECK(c->outcome() == Combat::Outcome::Victory); }
    { int stasis = 0;
      for (int64_t seed = 1; seed <= 30 && !stasis; seed++) {
          RunRngs r; std::unique_ptr<Combat> c(newIronclad(r, seed)); CHECK(buildEncounter(*c, "Automaton"));
          c->start(); c->endTurn();
          for (int t = 0; t < 3 && !stasis; t++) {
              Monster* orb = nullptr;
              for (auto& m : c->monsters) if (m->id == "BronzeOrb" && m->nextMove == 3 && !m->isDying) { orb = m.get(); break; }
              size_t limbo = c->limbo.size();
              c->player.currentHealth = c->player.maxHealth;
              c->endTurn();
              if (orb && orb->hasPower("Stasis")) {
                  stasis++;
                  CHECK(c->limbo.size() == limbo + 1);
                  const Card* held = stasisCard(*orb->getPower("Stasis"));
                  CHECK(held != nullptr);
                  size_t hand = c->hand.size();
                  DamageInfo k(&c->player, 9999); orb->damage(*c, k); c->settle();
                  CHECK(c->hand.size() == hand + 1 && c->hand.back()->def == held->def);
              }
          }
      }
      CHECK(stasis == 1); }

    // The Collector: Spawn two Torch Head minions first; Mega Debuff on its 4th turn; its death takes them with it.
    { RunRngs r; std::unique_ptr<Combat> c(newIronclad(r, 23)); CHECK(buildEncounter(*c, "Collector"));
      auto* co = static_cast<TheCollector*>(c->monsters[0].get());
      c->start();
      CHECK(co->nextMove == 1);
      c->endTurn();
      CHECK(c->monsters.size() == 3 && c->monsters[0]->id == "TorchHead" && c->monsters[1]->id == "TorchHead");
      CHECK(c->monsters[0]->posX == -470.0f && c->monsters[1]->posX == -285.0f && c->monsters[0]->hasPower("Minion"));
      for (int t = 0; t < 3; t++) { c->player.currentHealth = c->player.maxHealth; c->endTurn(); }
      CHECK(co->ultUsed || co->nextMove == 4);
      DamageInfo k(&c->player, 9999); co->damage(*c, k); c->settle();
      for (auto& m : c->monsters) CHECK(m->isDying);
      CHECK(c->outcome() == Combat::Outcome::Victory); }

    // Soak over the City fights built so far.
    { const char* keys[] = {"Spheric Guardian", "Chosen", "Shell Parasite", "3 Byrds", "2 Thieves", "Chosen and Byrds",
                            "Sentry and Sphere", "Cultist and Chosen", "3 Cultists", "Shelled Parasite and Fungi", "4 Byrds",
                            "Snake Plant", "Snecko", "Centurion and Healer", "Gremlin Leader", "Slavers", "Book of Stabbing", "Champ", "Automaton", "Collector",
                            "Masked Bandits", "Colosseum Slavers", "Colosseum Nobs"};
      int wins = 0, losses = 0;
      for (int64_t seed = 1; seed <= 600; seed++) {
          RunRngs r; std::unique_ptr<Combat> c(newIronclad(r, seed)); c->player.gold = 99;
          c->ascension = (int)(seed % 21);
          CHECK(buildEncounter(*c, keys[seed % (int64_t)(sizeof keys / sizeof *keys)]));
          c->start();
          StsRandom pick(seed * 7 + 3);
          int guard = 0;
          while (c->outcome() == Combat::Outcome::Ongoing && guard++ < 600) {
              std::vector<Monster*> alive; for (auto& mm : c->monsters) if (!mm->isDeadOrEscaped()) alive.push_back(mm.get());
              bool played = false;
              for (int tries = 0; tries < 6 && !c->hand.empty() && !alive.empty(); tries++) {
                  int i = pick.random((int32_t)c->hand.size() - 1);
                  Monster* tgt = alive[(size_t)pick.random((int32_t)alive.size() - 1)];
                  if (c->play(i, tgt)) { played = true; break; }
              }
              if (!played) c->endTurn();
              CHECK(cardTotal(*c) == (int)c->cardPool.size());
              CHECK(c->player.currentHealth >= 0 && c->player.gold >= 0 && c->hand.size() <= 10);
              for (auto& mm : c->monsters) CHECK(mm->currentHealth >= 0 && mm->currentHealth <= mm->maxHealth && mm->currentBlock >= 0);
          }
          CHECK(c->outcome() != Combat::Outcome::Ongoing);
          if (c->outcome() == Combat::Outcome::Victory) wins++; else losses++;
      }
      std::printf("city soak: 600 fights, %d won, %d lost\n", wins, losses); }
    { // the Beyond's weak and strong fights, autoplayed with random cards (Darklings' half-dead revive, Explosive, Thorns, Burns)
      const char* keys[] = {"3 Darklings", "Orb Walker", "3 Shapes", "4 Shapes", "Spire Growth", "Transient", "Maw",
                            "Sphere and 2 Shapes", "Jaw Worm Horde", "Writhing Mass", "2 Orb Walkers"};
      int wins = 0, losses = 0, revived = 0, exploded = 0, halfSeen = 0;
      for (int64_t seed = 1; seed <= 400; seed++) {
          RunRngs r; std::unique_ptr<Combat> c(newIronclad(r, seed)); c->player.gold = 99;
          c->ascension = (int)(seed % 21);
          c->player.maxHealth = c->player.currentHealth = 999;   // long fights: the Darklings die and regrow, the Exploders blow
          CHECK(buildEncounter(*c, keys[seed % (int64_t)(sizeof keys / sizeof *keys)]));
          c->start();
          StsRandom pick(seed * 7 + 3);
          std::set<Monster*> wasHalf, primed;
          int guard = 0;
          while (c->outcome() == Combat::Outcome::Ongoing && guard++ < 600) {
              std::vector<Monster*> alive; for (auto& mm : c->monsters) if (!mm->isDeadOrEscaped()) alive.push_back(mm.get());
              bool played = false;
              for (int tries = 0; tries < 6 && !c->hand.empty() && !alive.empty(); tries++) {
                  int i = pick.random((int32_t)c->hand.size() - 1);
                  Monster* tgt = alive[(size_t)pick.random((int32_t)alive.size() - 1)];
                  if (c->play(i, tgt)) { played = true; break; }
              }
              if (!played) c->endTurn();
              for (auto& mm : c->monsters) {               // a Darkling seen half dead and later standing again: a revive
                  if (mm->halfDead && !wasHalf.count(mm.get())) { wasHalf.insert(mm.get()); halfSeen++; }
                  else if (wasHalf.count(mm.get()) && !mm->isDying) { revived++; wasHalf.erase(mm.get()); }
                  if (mm->id == "Exploder" && !mm->isDying) { auto* p = mm->getPower("Explosive"); if (p && p->amount == 1) primed.insert(mm.get()); }
              }
              CHECK(cardTotal(*c) == (int)c->cardPool.size());
              CHECK(c->player.currentHealth >= 0 && c->hand.size() <= 10);
              for (auto& mm : c->monsters) CHECK(mm->currentHealth >= 0 && mm->currentHealth <= mm->maxHealth && mm->currentBlock >= 0);
          }
          for (Monster* m : primed) if (m->isDying) exploded++;
          CHECK(c->outcome() != Combat::Outcome::Ongoing);
          if (c->outcome() == Combat::Outcome::Victory) { wins++; for (auto& mm : c->monsters) CHECK(mm->isDying || mm->isEscaping); } else losses++;
      }
      CHECK(revived > 0 && exploded > 0);
      std::printf("beyond soak: 400 fights, %d won, %d lost (%d half dead, %d revives, %d explosions)\n", wins, losses, halfSeen, revived, exploded); }
    { // the Beyond's elites, autoplayed: Giant Head's countdown and Slow, Nemesis's Intangible, the Reptomancer's daggers
      const char* keys[] = {"Giant Head", "Nemesis", "Reptomancer"};
      int wins = 0, losses = 0, slowSeen = 0, intangibleSeen = 0, spawned = 0, timeHits = 0;
      for (int64_t seed = 1; seed <= 300; seed++) {
          RunRngs r; std::unique_ptr<Combat> c(newIronclad(r, seed)); c->player.gold = 99;
          c->ascension = (int)(seed % 21);
          c->player.maxHealth = c->player.currentHealth = 999;
          CHECK(buildEncounter(*c, keys[seed % 3]));
          c->start();
          StsRandom pick(seed * 11 + 5);
          int guard = 0; size_t most = c->monsters.size();
          while (c->outcome() == Combat::Outcome::Ongoing && guard++ < 800) {
              std::vector<Monster*> alive; for (auto& mm : c->monsters) if (!mm->isDeadOrEscaped()) alive.push_back(mm.get());
              bool played = false;
              for (int tries = 0; tries < 6 && !c->hand.empty() && !alive.empty(); tries++) {
                  int i = pick.random((int32_t)c->hand.size() - 1);
                  Monster* tgt = alive[(size_t)pick.random((int32_t)alive.size() - 1)];
                  if (c->play(i, tgt)) { played = true; break; }
              }
              if (!played) c->endTurn();
              for (auto& mm : c->monsters) {
                  if (mm->powerAmount("Slow") > 0) slowSeen++;
                  if (mm->hasPower("Intangible")) intangibleSeen++;
                  if (mm->id == "GiantHead" && mm->nextMove == 2) timeHits++;
                  if (mm->id == "Dagger" && !mm->isDying) CHECK(mm->hasPower("Minion"));
              }
              if (c->monsters.size() > most) { spawned += (int)(c->monsters.size() - most); most = c->monsters.size(); }
              CHECK(cardTotal(*c) == (int)c->cardPool.size());
              CHECK(c->player.currentHealth >= 0 && c->hand.size() <= 10);
              for (auto& mm : c->monsters) CHECK(mm->currentHealth >= 0 && mm->currentHealth <= mm->maxHealth && mm->currentBlock >= 0);
          }
          CHECK(c->outcome() != Combat::Outcome::Ongoing);
          if (c->outcome() == Combat::Outcome::Victory) { wins++; for (auto& mm : c->monsters) CHECK(mm->isDying || mm->isEscaping); } else losses++;
      }
      CHECK(slowSeen > 0 && intangibleSeen > 0 && spawned > 0 && timeHits > 0);
      std::printf("beyond elite soak: 300 fights, %d won, %d lost (slow %d, intangible %d, daggers spawned %d, It Is Time %d)\n",
                  wins, losses, slowSeen, intangibleSeen, spawned, timeHits); }
    { // the Beyond's bosses: Time Warp ends the turn at 12 cards, the Awakened One's rebirth, Donu and Deca
      const char* keys[] = {"Time Eater", "Awakened One", "Donu and Deca"};
      int wins = 0, losses = 0, warps = 0, reborn = 0, hasted = 0;
      for (int64_t seed = 1; seed <= 300; seed++) {
          RunRngs r; std::unique_ptr<Combat> c(newIronclad(r, seed)); c->player.gold = 99;
          c->ascension = (int)(seed % 21);
          c->player.maxHealth = c->player.currentHealth = 999;
          CHECK(buildEncounter(*c, keys[seed % 3]));
          c->start();
          for (auto& mm : c->monsters) mm->currentHealth = std::min(mm->currentHealth, 40);   // the starter deck can finish them
          StsRandom pick(seed * 13 + 1);
          int guard = 0, lastWarp = 0; bool sawForm2 = false, sawHaste = false;
          while (c->outcome() == Combat::Outcome::Ongoing && guard++ < 1500) {
              std::vector<Monster*> alive; for (auto& mm : c->monsters) if (!mm->isDeadOrEscaped()) alive.push_back(mm.get());
              bool played = false;
              for (int tries = 0; tries < 6 && !c->hand.empty() && !alive.empty(); tries++) {
                  int i = pick.random((int32_t)c->hand.size() - 1);
                  Monster* tgt = alive[(size_t)pick.random((int32_t)alive.size() - 1)];
                  if (c->play(i, tgt)) { played = true; break; }
              }
              if (!played) c->endTurn();
              for (auto& mm : c->monsters) {
                  if (mm->id == "TimeEater") {
                      int w = mm->powerAmount("Time Warp");
                      if (w < lastWarp) warps++;
                      lastWarp = w; CHECK(w >= 0 && w < 12);
                      if (static_cast<TimeEater*>(mm.get())->usedHaste) sawHaste = true;
                  }
                  if (mm->id == "AwakenedOne" && !static_cast<AwakenedOne*>(mm.get())->form1 && !mm->halfDead) sawForm2 = true;
              }
              CHECK(cardTotal(*c) == (int)c->cardPool.size());
              CHECK(c->player.currentHealth >= 0 && c->hand.size() <= 10);
              for (auto& mm : c->monsters) CHECK(mm->currentHealth >= 0 && mm->currentHealth <= mm->maxHealth && mm->currentBlock >= 0);
          }
          if (sawForm2) reborn++;
          if (sawHaste) hasted++;
          CHECK(c->outcome() != Combat::Outcome::Ongoing);
          if (c->outcome() == Combat::Outcome::Victory) { wins++; for (auto& mm : c->monsters) CHECK(mm->isDying || mm->isEscaping); } else losses++;
      }
      CHECK(warps > 0 && reborn > 0 && hasted > 0);
      std::printf("beyond boss soak: 300 fights, %d won, %d lost (time warps %d, rebirths %d, hastes %d)\n", wins, losses, warps, reborn, hasted); }

    // Gremlin Warrior's Angry: an unblocked hit gives it Strength.
    { RunRngs r; std::unique_ptr<Combat> c(newIronclad(r, 4)); auto* g = c->addMonster<GremlinWarrior>(0.0f, 0.0f);
      c->start(); CHECK(g->powerAmount("Angry") == 1);
      DamageInfo hit(&c->player, 3); g->damage(*c, hit); c->settle();
      CHECK(g->powerAmount("Strength") == 1 && g->intentDmg == 5); }

    // Spore Cloud: the first Fungi Beast's death makes the player Vulnerable 2; the last one's (battle ending) does not.
    { RunRngs r; std::unique_ptr<Combat> c(newIronclad(r, 6));
      auto* f1 = c->addMonster<FungiBeast>(-400.0f, 30.0f); auto* f2 = c->addMonster<FungiBeast>(-40.0f, 20.0f);
      c->start();
      DamageInfo k1(&c->player, 99); f1->damage(*c, k1); c->settle();
      CHECK(f1->isDying && c->player.powerAmount("Vulnerable") == 2);
      c->player.powers.clear();
      DamageInfo k2(&c->player, 99); f2->damage(*c, k2); c->settle();
      CHECK(!c->player.hasPower("Vulnerable") && c->outcome() == Combat::Outcome::Victory); }

    // Red Slaver: always Stab first; once Entangled the player cannot play attacks that turn.
    { int sawEntangle = 0;
      for (int64_t seed = 1; seed <= 30 && !sawEntangle; seed++) {
          RunRngs r; std::unique_ptr<Combat> c(newIronclad(r, seed)); auto* m = c->addMonster<SlaverRed>(0.0f, 0.0f);
          c->start(); CHECK(m->nextMove == 1 && m->intentDmg == 13);
          for (int t = 0; t < 6 && c->outcome() == Combat::Outcome::Ongoing; t++) {
              c->endTurn();
              if (c->player.hasPower("Entangled")) {
                  sawEntangle++;
                  int s = findInHand(*c, "Strike_R"); if (s >= 0) CHECK(!c->play(s, m));
                  break;
              }
          }
      }
      CHECK(sawEntangle == 1); }

    // Soak over the strong pool, as for the weak pool.
    { int wins = 0, losses = 0, turnsMax = 0;
      for (int64_t seed = 1; seed <= 500; seed++) {
          RunRngs r; std::unique_ptr<Combat> c(newIronclad(r, seed)); c->player.gold = 99;
          c->ascension = (int)(seed % 21);
          CHECK(buildEncounter(*c, kAct1StrongEncounters[seed % kAct1StrongEncounterCount]));
          c->start();
          StsRandom pick(seed * 13 + 5);
          int guard = 0;
          while (c->outcome() == Combat::Outcome::Ongoing && guard++ < 600) {
              std::vector<Monster*> alive; for (auto& mm : c->monsters) if (!mm->isDeadOrEscaped()) alive.push_back(mm.get());
              bool played = false;
              for (int tries = 0; tries < 6 && !c->hand.empty() && !alive.empty(); tries++) {
                  int i = pick.random((int32_t)c->hand.size() - 1);
                  Monster* tgt = alive[(size_t)pick.random((int32_t)alive.size() - 1)];
                  if (c->play(i, tgt)) { played = true; break; }
              }
              if (!played) c->endTurn();
              CHECK(cardTotal(*c) == (int)c->cardPool.size());
              CHECK(c->player.currentHealth >= 0 && c->player.gold >= 0 && c->energy >= 0 && c->hand.size() <= 10);
              for (auto& mm : c->monsters) CHECK(mm->currentHealth >= 0 && mm->currentBlock >= 0);
          }
          if (c->outcome() == Combat::Outcome::Ongoing) std::printf("  stuck: seed %lld %s turn %d\n", (long long)seed,
                                                                    kAct1StrongEncounters[seed % kAct1StrongEncounterCount], c->turn);
          CHECK(c->outcome() != Combat::Outcome::Ongoing);
          if (c->outcome() == Combat::Outcome::Victory) wins++; else losses++;
          if (c->turn > turnsMax) turnsMax = c->turn;
      }
      std::printf("strong pool soak: 500 fights, %d won, %d lost, longest %d turns\n", wins, losses, turnsMax); }

    // ---- Act 1 elites ----
    // Gremlin Nob: Bellow first (Anger 2), then every Skill the player plays gives it 2 Strength.
    { RunRngs r; std::unique_ptr<Combat> c(newIronclad(r, 12)); auto* n = c->addMonster<GremlinNob>(0.0f, 0.0f);
      CHECK(n->type == EnemyType::Elite && n->currentHealth >= 82 && n->currentHealth <= 86);
      c->start(); CHECK(n->nextMove == 3 && n->intent == Intent::Buff);
      c->endTurn(); CHECK(n->powerAmount("Anger") == 2 && c->player.currentHealth == 80);
      CHECK(n->nextMove == 1 || n->nextMove == 2);
      int d = findInHand(*c, "Defend_R");
      if (d < 0) { for (auto& x : c->drawPile) if (std::strcmp(x->def->id, "Defend_R") == 0) std::swap(x, c->hand[0]); d = findInHand(*c, "Defend_R"); }
      if (d >= 0) { CHECK(c->play(d, nullptr)); CHECK(n->powerAmount("Strength") == 2); }
      int s2 = findInHand(*c, "Strike_R"); if (s2 >= 0) { CHECK(c->play(s2, n)); CHECK(n->powerAmount("Strength") == (d >= 0 ? 2 : 0)); }   // attacks don't
      if (n->nextMove == 1) CHECK(n->intentDmg == 14 + n->powerAmount("Strength")); }

    // Lagavulin asleep: Metallicize 8 and 8 block; idle three turns (rolling only after the first two), then wakes up,
    // loses Metallicize and attacks.
    { RunRngs r; std::unique_ptr<Combat> c(newIronclad(r, 13));
      CHECK(buildEncounter(*c, "Lagavulin")); auto* l = static_cast<Lagavulin*>(c->monsters[0].get());
      c->start();
      CHECK(l->powerAmount("Metallicize") == 8 && l->currentBlock == 8 && l->nextMove == 5 && l->intent == Intent::Sleep);
      int ai = r.aiRng.counter;
      c->endTurn(); CHECK(l->nextMove == 5 && r.aiRng.counter == ai + 1 && l->currentBlock == 8);   // Metallicize: block back to 8
      c->endTurn(); CHECK(l->nextMove == 5 && r.aiRng.counter == ai + 2);
      c->endTurn(); CHECK(l->isOut && l->nextMove == 3 && l->intentDmg == 18 && !l->hasPower("Metallicize") && r.aiRng.counter == ai + 2);
      c->endTurn(); CHECK(c->player.currentHealth == 80 - 18 && l->debuffTurnCount == 1); }   // no cards played: no block

    // Woken by damage: stunned for a turn (no attack), then attacks; two attacks later Siphon Soul takes 1 Strength
    // and 1 Dexterity.
    { RunRngs r; std::unique_ptr<Combat> c(newIronclad(r, 14));
      CHECK(buildEncounter(*c, "Lagavulin")); auto* l = static_cast<Lagavulin*>(c->monsters[0].get());
      c->start();
      DamageInfo hit(&c->player, 9); l->damage(*c, hit); c->settle();            // 8 block + 1
      CHECK(l->nextMove == 4 && l->intent == Intent::Stun && l->isOut && !l->hasPower("Metallicize"));
      c->endTurn(); CHECK(c->player.currentHealth == 80 && l->nextMove == 3);
      c->endTurn(); CHECK(c->player.currentHealth == 62);
      c->endTurn(); CHECK(c->player.currentHealth == 44 && l->nextMove == 1 && l->intent == Intent::StrongDebuff);
      c->endTurn(); CHECK(c->player.powerAmount("Strength") == -1 && c->player.powerAmount("Dexterity") == -1); }

    // Animation events (Combat::animate) where the game calls setAnimation: Lagavulin waking, attacking and draining,
    // then being hit once awake; the Ironclad's Hit only when the attack gets through block.
    { RunRngs r; std::unique_ptr<Combat> c(newIronclad(r, 14));
      CHECK(buildEncounter(*c, "Lagavulin")); auto* l = static_cast<Lagavulin*>(c->monsters[0].get());
      c->start();
      auto played = [&](const Creature* who, const char* spec) {
          for (auto& e : c->events) if (e.kind == CombatEvent::Animate && e.who == who && e.text == spec) return true;
          return false; };
      DamageInfo hit(&c->player, 9); l->damage(*c, hit); c->settle();
      CHECK(played(l, "Coming_out|Idle_2*") && !played(l, "Hit|Idle_2*"));
      DamageInfo hit2(&c->player, 5); l->damage(*c, hit2); CHECK(played(l, "Hit|Idle_2*"));
      c->events.clear();
      c->endTurn(); c->player.currentBlock = 30; c->endTurn();             // stunned, then an 18 into 30 block
      CHECK(played(l, "Attack|Idle_2*") && !played(&c->player, "Hit|Idle*"));
      c->events.clear(); c->player.currentBlock = 0; c->endTurn();
      bool hitAt60 = false;
      for (auto& e : c->events) if (e.kind == CombatEvent::Animate && e.who == &c->player) hitAt60 = e.value == 60 && e.text == "Hit|Idle*";
      CHECK(hitAt60);
      c->events.clear(); c->endTurn(); CHECK(played(l, "Debuff|Idle_2*")); }

    // 3 Sentries: slots 0 and 2 open with Bolt (2 Dazed each), slot 1 with Beam; Artifact 1 blocks the first debuff;
    // Dazed is unplayable and ethereal (exhausted at the end of the turn).
    { RunRngs r; std::unique_ptr<Combat> c(newIronclad(r, 15));
      CHECK(buildEncounter(*c, "3 Sentries") && c->monsters.size() == 3);
      c->start();
      CHECK(c->monsters[0]->nextMove == 3 && c->monsters[1]->nextMove == 4 && c->monsters[2]->nextMove == 3);
      for (auto& m : c->monsters) CHECK(m->powerAmount("Artifact") == 1);
      Monster* mid = c->monsters[1].get();
      if (findInHand(*c, "Bash") < 0) { for (auto& x : c->drawPile) if (std::strcmp(x->def->id, "Bash") == 0) std::swap(x, c->hand[0]); }
      CHECK(c->play(findInHand(*c, "Bash"), mid));
      CHECK(!mid->hasPower("Vulnerable") && !mid->hasPower("Artifact"));
      c->endTurn();
      CHECK(c->player.currentHealth == 80 - 9 && c->cardPool.size() == 14);
      int dz = 0; for (Card* x : c->discardPile) dz += std::strcmp(x->def->id, "Dazed") == 0;
      for (Card* x : c->hand) dz += std::strcmp(x->def->id, "Dazed") == 0;
      for (Card* x : c->drawPile) dz += std::strcmp(x->def->id, "Dazed") == 0;
      CHECK(dz == 4);
      CHECK(c->monsters[0]->nextMove == 4 && c->monsters[1]->nextMove == 3);
      int di = findInHand(*c, "Dazed"); if (di >= 0) CHECK(!c->play(di, nullptr)); }

    // Elite soak.
    { int wins = 0, losses = 0, turnsMax = 0;
      for (int64_t seed = 1; seed <= 300; seed++) {
          RunRngs r; std::unique_ptr<Combat> c(newIronclad(r, seed)); c->player.gold = 99;
          c->ascension = (int)(seed % 21);
          CHECK(buildEncounter(*c, kAct1EliteEncounters[seed % kAct1EliteEncounterCount]));
          c->start();
          StsRandom pick(seed * 11 + 9);
          int guard = 0;
          while (c->outcome() == Combat::Outcome::Ongoing && guard++ < 800) {
              std::vector<Monster*> alive; for (auto& mm : c->monsters) if (!mm->isDeadOrEscaped()) alive.push_back(mm.get());
              bool played = false;
              for (int tries = 0; tries < 6 && !c->hand.empty() && !alive.empty(); tries++) {
                  int i = pick.random((int32_t)c->hand.size() - 1);
                  Monster* tgt = alive[(size_t)pick.random((int32_t)alive.size() - 1)];
                  if (c->play(i, tgt)) { played = true; break; }
              }
              if (!played) c->endTurn();
              CHECK(cardTotal(*c) == (int)c->cardPool.size());
              CHECK(c->player.currentHealth >= 0 && c->energy >= 0 && c->hand.size() <= 10);
              for (auto& mm : c->monsters) CHECK(mm->currentHealth >= 0 && mm->currentBlock >= 0);
          }
          CHECK(c->outcome() != Combat::Outcome::Ongoing);
          if (c->outcome() == Combat::Outcome::Victory) wins++; else losses++;
          if (c->turn > turnsMax) turnsMax = c->turn;
      }
      std::printf("elite soak: 300 fights, %d won, %d lost, longest %d turns\n", wins, losses, turnsMax); }

    // Soak: random legal play over many seeds; the fight always ends, cards are conserved, nothing goes negative.
    { int wins = 0, losses = 0, turnsMax = 0;
      for (int64_t seed = 1; seed <= 400; seed++) {
          RunRngs r; std::unique_ptr<Combat> c(newIronclad(r, seed));
          c->ascension = (int)(seed % 21);                // before the constructors, which read it
          if (seed % 2) c->addMonster<JawWorm>(); else { c->addMonster<Cultist>(); }
          if (seed % 5 == 0) c->addMonster<JawWorm>(true);
          c->start();
          StsRandom pick(seed * 31 + 7);
          int guard = 0;
          while (c->outcome() == Combat::Outcome::Ongoing && guard++ < 400) {
              bool played = false;
              for (int tries = 0; tries < 6 && !c->hand.empty(); tries++) {
                  int i = pick.random((int32_t)c->hand.size() - 1);
                  Monster* tgt = nullptr; for (auto& mm : c->monsters) if (!mm->isDeadOrEscaped()) { tgt = mm.get(); break; }
                  if (c->play(i, tgt)) { played = true; break; }
              }
              if (!played) c->endTurn();
              CHECK(cardTotal(*c) == 10);
              CHECK(c->player.currentHealth >= 0 && c->energy >= 0 && c->hand.size() <= 10);
              for (auto& mm : c->monsters) CHECK(mm->currentHealth >= 0 && mm->currentBlock >= 0);
          }
          CHECK(c->outcome() != Combat::Outcome::Ongoing);
          if (c->outcome() == Combat::Outcome::Victory) wins++; else losses++;
          if (c->turn > turnsMax) turnsMax = c->turn;
      }
      std::printf("combat soak: 400 fights, %d won, %d lost, longest %d turns\n", wins, losses, turnsMax); }

    // Stepped mode (the UI advance()s one action per frame) must end every fight exactly like settle().
    { int same = 0;
      for (int64_t seed = 1; seed <= 60; seed++) {
          std::string out[2];
          for (int mode = 0; mode < 2; mode++) {
              RunRngs r; std::unique_ptr<Combat> c(newIronclad(r, seed));
              c->autoSettle = mode == 0;
              if (seed % 3 == 0) buildEncounter(*c, kAct1WeakEncounters[(seed / 3) % kAct1WeakEncounterCount]);
              else if (seed % 3 == 1) buildEncounter(*c, kAct1StrongEncounters[(seed / 3) % kAct1StrongEncounterCount]);
              else buildEncounter(*c, kAct1EliteEncounters[(seed / 3) % kAct1EliteEncounterCount]);
              auto drain = [&]() { if (!c->autoSettle) while (c->advance()) {} };
              c->start(); drain();
              StsRandom pick(seed);
              for (int guard = 0; guard < 300 && c->outcome() == Combat::Outcome::Ongoing; guard++) {
                  int i = c->hand.empty() ? -1 : pick.random((int32_t)c->hand.size() - 1);
                  Monster* tgt = nullptr; for (auto& mm : c->monsters) if (!mm->isDeadOrEscaped()) { tgt = mm.get(); break; }
                  if (i < 0 || !c->play(i, tgt)) c->endTurn();
                  drain();
              }
              char b[128]; std::snprintf(b, sizeof b, "%d %d %d %d %d %d", (int)c->outcome(), c->turn, c->player.currentHealth,
                                         c->monsters.back()->currentHealth, r.aiRng.counter, r.shuffleRng.counter);
              out[mode] = b;
          }
          CHECK(out[0] == out[1]); same += out[0] == out[1];
      }
      std::printf("combat stepped vs settled: %d/60 fights identical (weak, strong, elite)\n", same); }
}
#endif

#ifdef HAVE_CARD_DEFS
// Rules read from AbstractDungeon.getRewardCards / rollRarity, AbstractRoom.getCardRarity and the reward block of
// AbstractRoom.update. The pool order is CardLibrary's HashMap order (checked against java.util.HashMap when made).
static void rewardTests() {
    using namespace sts;
    CardPools p; buildCardPools(p, CardColor::Red);
    CHECK(p.common.size() == 20 && p.uncommon.size() == 36 && p.rare.size() == 16);   // the Ironclad's 72 non-basic cards
    for (auto* d : p.common) CHECK(d->color == CardColor::Red && d->rarity == CardRarity::Common);
    { int k = 0;                                                     // pools follow kCardLibraryOrder
      for (int i = 0; i < kCardLibraryOrderCount && k < (int)p.common.size(); i++) {
          const CardDef* d = &kCardDefs[kCardLibraryOrder[i]];
          if (d->color == CardColor::Red && d->rarity == CardRarity::Common) CHECK(p.common[k++] == d);
      } }
    // rarity: random(99) + blizz against 3 / 37 (monster), 10 / 40 (elite); a boss is always rare but still draws
    for (int64_t seed = 1; seed < 40; seed++) for (int blizz : {5, 0, -20, -40}) for (int room = 0; room < 3; room++) {
        StsRandom a(seed), b(seed);
        CardRarity r = rollCardRarity(a, blizz, (RoomKind)room);
        int roll = b.random(99) + blizz, rare = room == 1 ? 10 : 3, unc = room == 1 ? 40 : 37;
        CardRarity want = room == 2 ? CardRarity::Rare : roll < rare ? CardRarity::Rare : roll < rare + unc ? CardRarity::Uncommon : CardRarity::Common;
        CHECK(r == want); CHECK(a.counter == 1);
    }
    // getRewardCards replayed draw by draw: rarity, blizzard, re-picks on a duplicate, then the upgrade draw (non-rares)
    for (int64_t seed = 1; seed <= 300; seed++) for (int room = 0; room < 2; room++) {
        StsRandom a(seed * 7919), b(seed * 7919); int ba = kCardBlizzStart - (int)(seed % 50), bb = ba;
        auto got = getRewardCards(a, ba, p, (RoomKind)room);
        std::vector<const CardDef*> want;
        for (int i = 0; i < 3; i++) {
            CardRarity r = rollCardRarity(b, bb, (RoomKind)room);
            if (r == CardRarity::Common) bb = std::max(kCardBlizzMax, bb - 1); else if (r == CardRarity::Rare) bb = kCardBlizzStart;
            auto& pool = r == CardRarity::Common ? p.common : r == CardRarity::Uncommon ? p.uncommon : p.rare;
            const CardDef* d;
            do d = pool[b.random((int)pool.size() - 1)]; while (std::find(want.begin(), want.end(), d) != want.end());
            want.push_back(d);
        }
        for (auto* d : want) if (d->rarity != CardRarity::Rare) CHECK(!b.randomBoolean(0.0f));
        CHECK(got.size() == 3); CHECK(ba == bb); CHECK(a.counter == b.counter);
        for (int i = 0; i < 3 && i < (int)got.size(); i++) { CHECK(got[i].def == want[i]); CHECK(!got[i].upgraded); }
    }
    // the blizzard: commons lower it to -40 at most, a rare resets it to 5; elites see more rares than monster rooms
    { StsRandom r(99); int blizz = kCardBlizzStart, rareM = 0, rareE = 0, low = 0;
      for (int i = 0; i < 3000; i++) { for (auto& c : getRewardCards(r, blizz, p, RoomKind::Monster)) rareM += c.def->rarity == CardRarity::Rare; CHECK(blizz >= kCardBlizzMax && blizz <= kCardBlizzStart); low = std::min(low, blizz); }
      for (int i = 0; i < 3000; i++) for (auto& c : getRewardCards(r, blizz, p, RoomKind::Elite)) rareE += c.def->rarity == CardRarity::Rare;
      CHECK(rareE > rareM && rareM > 0); CHECK(low < -10);
      std::printf("card rewards: rares %d / 9000 (monster), %d / 9000 (elite), blizzard reached %d\n", rareM, rareE, low); }
    { StsRandom r(5); int blizz = kCardBlizzStart; auto v = getRewardCards(r, blizz, p, RoomKind::Boss);
      CHECK(v.size() == 3); for (auto& c : v) CHECK(c.def->rarity == CardRarity::Rare); CHECK(blizz == kCardBlizzStart); }
    // gold: treasureRng 10-20 / 25-35, none (and no draw) when a monster escaped; the boss's from miscRng
    { StsRandom t(3), m(4); bool lo = false, hi = false;
      for (int i = 0; i < 2000; i++) { int g = rollCombatGold(t, m, RoomKind::Monster, false); CHECK(g >= 10 && g <= 20); lo |= g == 10; hi |= g == 20; }
      CHECK(lo && hi); int n = t.counter; CHECK(rollCombatGold(t, m, RoomKind::Monster, true) == 0 && t.counter == n);
      for (int i = 0; i < 500; i++) { int g = rollCombatGold(t, m, RoomKind::Elite, false); CHECK(g >= 25 && g <= 35); }
      CHECK(m.counter == 0);
      int g = rollCombatGold(t, m, RoomKind::Boss, false); CHECK(g >= 95 && g <= 105 && m.counter == 1);
      StsRandom m3(4); CHECK(rollCombatGold(t, m3, RoomKind::Boss, false, 13) == (int)std::floor((100 + StsRandom(4).random(-5, 5)) * 0.75f + 0.5f)); }
    { // the merchant's stock: types, the second attack / skill never the first's twin, prices in their jitter, one sale
      CardPools pools; buildCardPools(pools, CardColor::Red);
      for (int seed = 1; seed <= 300; seed++) {
          StsRandom card(seed), merch(seed), pot(seed), rr(seed); RelicPools rp; initRelicPools(rp, RelicColor::Red, rr);
          RelicSpawnContext ctx; ctx.floorNum = 5; ctx.inShop = true;
          int n0 = merch.counter;
          ShopStock st = generateShop(card, kCardBlizzStart, pools, merch, rp, ctx, pot);
          CHECK(st.colored.size() == 5 && st.colorless.size() == 2 && st.relics.size() == 3 && st.potions.size() == 3);
          CHECK(merch.counter == n0 + 7 + 1 + 2 + 3 + 3);   // 7 card prices, the sale, 2 tiers, 3 relic + 3 potion prices
          const CardType want[5] = {CardType::Attack, CardType::Attack, CardType::Skill, CardType::Skill, CardType::Power};
          int sales = 0;
          for (int i = 0; i < 5; i++) {
              const ShopCard& c = st.colored[i]; CHECK(c.def && c.def->type == want[i] && c.def->color == CardColor::Red);
              int b = cardBasePrice(c.def->rarity), lo = (int)(b * 0.9f), hi = (int)(b * 1.1f) + 1;
              if (c.sale) { sales++; lo /= 2; hi = hi / 2 + 1; }
              CHECK(c.price >= lo && c.price <= hi);
          }
          CHECK(sales == 1 && st.colored[st.saleIndex].sale);
          CHECK(std::strcmp(st.colored[0].def->id, st.colored[1].def->id) && std::strcmp(st.colored[2].def->id, st.colored[3].def->id));
          CHECK(st.colorless[0].def && st.colorless[0].def->rarity == CardRarity::Uncommon && st.colorless[0].def->color == CardColor::Colorless);
          CHECK(st.colorless[1].def && st.colorless[1].def->rarity == CardRarity::Rare);
          for (auto& c : st.colorless) CHECK(c.price >= (int)(cardBasePrice(c.def->rarity) * 0.9f * 1.2f) && c.price <= (int)(cardBasePrice(c.def->rarity) * 1.1f * 1.2f) + 1);
          CHECK(st.relics[2].def && st.relics[2].def->tier == RelicTier::Shop);
          for (auto& r : st.relics) CHECK(r.def && std::abs(r.price - relicBasePrice(r.def->tier)) <= relicBasePrice(r.def->tier) / 20 + 1);
          for (auto& p : st.potions) CHECK(p.def && std::abs(p.price - potionBasePrice(p.def->rarity)) <= potionBasePrice(p.def->rarity) / 20 + 1);
      }
      { // the first card by hand: cardRng 0-99 + 5 against 9 / 37, then the sorted attacks of that rarity
        StsRandom a(77), b(77); int roll = b.random((int32_t)99) + kCardBlizzStart;
        CardRarity r = roll < 9 ? CardRarity::Rare : roll < 46 ? CardRarity::Uncommon : CardRarity::Common;
        std::vector<const CardDef*> v; for (auto* d : (r == CardRarity::Rare ? pools.rare : r == CardRarity::Uncommon ? pools.uncommon : pools.common)) if (d->type == CardType::Attack) v.push_back(d);
        std::sort(v.begin(), v.end(), [](const CardDef* x, const CardDef* y) { return std::strcmp(x->id, y->id) < 0; });
        const CardDef* want = v[b.random((int32_t)(v.size() - 1))];
        CHECK(cardFromPool(pools, rollShopCardRarity(a, kCardBlizzStart), CardType::Attack, a) == want); }
      CHECK(shopPurgeCost(75, {}) == 75 && shopPurgeCost(100, ShopOwned{false, true, false}) == 50 && shopPurgeCost(125, ShopOwned{false, false, true}) == 50);
      CHECK(shopPurgeCost(75, ShopOwned{true, false, false}) == 60 && shopPurgeCost(75, ShopOwned{true, true, false}) == 38);
      { // The Courier's restocking: kinds, never the four relics left out, the discounts on the new price
        StsRandom cr(5), mr(6), pr(7), mathr(8); StsRandom r2(9); RelicPools rp2; initRelicPools(rp2, RelicColor::Red, r2); RelicSpawnContext x2; x2.floorNum = 5; x2.inShop = true;
        const ShopOwned cou{true, false, false}, both{true, true, false};
        for (int i = 0; i < 300; i++) {
            const CardType ty = i % 3 == 0 ? CardType::Attack : i % 3 == 1 ? CardType::Skill : CardType::Power;
            const ShopCard k = restockCard(ty, cr, kCardBlizzStart, pools, mathr, mr, i & 1 ? both : cou); const float m = i & 1 ? 0.4f : 0.8f;
            CHECK(k.def && k.def->type == ty && k.def->color != CardColor::Colorless && !k.sale);
            CHECK(k.price >= (int)(cardBasePrice(k.def->rarity) * 0.9f * m) - 1 && k.price <= (int)(cardBasePrice(k.def->rarity) * 1.1f * m) + 1);
            const ShopCard l = restockColorless(cr, mr, cou);
            CHECK(l.def && l.def->color == CardColor::Colorless && (l.def->rarity == CardRarity::Uncommon || l.def->rarity == CardRarity::Rare));
            CHECK(l.price >= (int)(cardBasePrice(l.def->rarity) * 0.9f * 0.96f) - 1 && l.price <= (int)(cardBasePrice(l.def->rarity) * 1.1f * 0.96f) + 1);
            const ShopPotion p = restockPotion(pr, mr, cou); CHECK(p.def && std::abs(p.price - potionBasePrice(p.def->rarity) * 0.8f) <= potionBasePrice(p.def->rarity) * 0.05f + 1);
            if (i < 60) {
                const ShopRelic r = restockRelic(mr, rp2, x2, both);
                CHECK(r.def && std::strcmp(r.def->id, "Old Coin") && std::strcmp(r.def->id, "Smiling Mask") && std::strcmp(r.def->id, "MawBank") && std::strcmp(r.def->id, "The Courier"));
                CHECK(std::abs(r.price - relicBasePrice(r.def->tier) * 0.4f) <= relicBasePrice(r.def->tier) * 0.05f + 1);
            }
        } }
      std::printf("shop stock ok\n"); }
    { // AbstractDungeon.generateEvent: conditions hold, a pick leaves its list, the act's 31 keys all come out
      EventLists l; initExordiumEventLists(l, true);
      CHECK(l.events.size() == 11 && l.shrines.size() == 6 && l.special.size() == 14);
      StsRandom rng(1234567LL); std::vector<std::string> seen;
      for (int floor = 1; floor <= 40; floor++) {
          EventPickContext c; c.floorNum = floor; c.gold = floor < 10 ? 20 : 120;
          StsRandom copy(1234567LL, rng.counter);        // EventRoom draws from a copy
          std::string k = generateEvent(l, copy, c); rng.counter++;
          if (k.empty()) break;
          CHECK(std::find(seen.begin(), seen.end(), k) == seen.end());
          if (floor <= 6) CHECK(k != "Dead Adventurer" && k != "Mushrooms");
          if (c.gold < 35) CHECK(k != "The Cleric");
          CHECK(k != "Designer" && k != "Duplicator" && k != "Knowing Skull" && k != "N'loth" && k != "The Joust" && k != "SecretPortal");
          if (c.gold < 50) CHECK(k != "The Woman in Blue");
          CHECK(k != "Fountain of Cleansing");            // never cursed here
          seen.push_back(k);
      }
      CHECK(seen.size() == 11 + 6 + 7);                   // events, shrines, and Exordium's eligible one-time events
      StsRandom r(77); CardPools pools; buildCardPools(pools, CardColor::Red);
      for (int i = 0; i < 200; i++) {
          const CardDef* k = randomCurse(r, "Regret"); CHECK(k && k->color == CardColor::Curse);
          CHECK(std::strcmp(k->id, "Regret") && std::strcmp(k->id, "Pride") && std::strcmp(k->id, "Necronomicurse") && std::strcmp(k->id, "AscendersBane") && std::strcmp(k->id, "CurseOfTheBell"));
          const CardDef* t = transformCardDef(findCardDef("Strike_R"), pools, r); CHECK(t->color == CardColor::Red && t->rarity != CardRarity::Basic);
          const CardDef* u = transformCardDef(findCardDef("Bash"), pools, r); CHECK(std::strcmp(u->id, "Bash"));
      }
      std::printf("event pick ok\n"); }
    { // The City: its 13 events and 6 shrines, the run's one-time list kept; Colosseum only past the map's middle
      EventLists l; initExordiumEventLists(l, true); initCityEventLists(l);
      CHECK(l.events.size() == 13 && l.shrines.size() == 6 && l.special.size() == 14);
      StsRandom rng(424242LL); std::vector<std::string> seen;
      for (int floor = 18; floor <= 60; floor++) {
          EventPickContext c; c.dungeon = "TheCity"; c.floorNum = floor; c.gold = 120; c.relicCount = 3; c.pastHalfMap = floor > 24;
          StsRandom copy(424242LL, rng.counter);
          std::string k = generateEvent(l, copy, c); rng.counter++;
          if (k.empty()) break;
          CHECK(std::find(seen.begin(), seen.end(), k) == seen.end());
          if (!c.pastHalfMap) CHECK(k != "Colosseum");
          CHECK(k != "SecretPortal" && k != "Fountain of Cleansing" && k != "Big Fish" && k != "Golden Idol");
          seen.push_back(k);
      }
      CHECK(seen.size() == 13 + 6 + 12);                  // every one-time event but Fountain (no curse) and SecretPortal (Beyond)
      std::printf("city event pick ok\n"); }
    {   // the character table: every row's deck, relic and class potions are real defs of its colour; the Ironclad's
        // potion list is the one the port drew from before the table (kPotions in order), so its seeds are unchanged
        for (int k = 0; k < kClassCount; k++) {
            const CharacterDef& ch = characterDef((PlayerClass)k);
            CHECK(findCharacter(ch.id) == &ch);
            int n = 0;
            for (const char* id : ch.deck) if (id) { const CardDef* d = findCardDef(id); CHECK(d && d->color == ch.color && d->rarity == CardRarity::Basic); n++; }
            CHECK(n == (k == 1 ? 12 : 10));
            const RelicDef* r = findRelicDef(ch.relic); CHECK(r && r->tier == RelicTier::Starter && r->color == ch.relicColor);
            CHECK(findCardDef(ch.startCardForEvent) && findCardDef(ch.startCardForEvent)->color == ch.color);
        }
        CHECK(characterDef(PlayerClass::Ironclad).playable && characterDef(PlayerClass::Ironclad).maxHp == 80);
        setPotionClass(PlayerClass::Ironclad);
        CHECK(potionListSize() == 33);                                   // getPotions(IRONCLAD): no other class's own
        for (int i = 0; i < 33; i++) CHECK(potionAt(i) == &kPotions[i]);
        setPotionClass(PlayerClass::Silent); CHECK(potionListSize() == 33); setPotionClass(PlayerClass::Ironclad);
        CHECK(&sourceCardPools(CardColor::Red) == &sourceCardPools(CardColor::Red));
        CardPools red; buildCardPools(red, CardColor::Red);
        CHECK(red.common == sourceCardPools(CardColor::Red).common && red.rare == sourceCardPools(CardColor::Red).rare);
        registerGreenCards(); CardPools green; buildCardPools(green, CardColor::Green);
        CHECK(green.common.size() == 19 && green.uncommon.size() == 33 && green.rare.size() == 19);   // all 71
        for (auto* d : green.common) CHECK(findCardUse(d->id) != nullptr);
        std::printf("character table ok\n"); }
}

// ---- Ironclad attacks (cards/red/*.use): each against a Jaw Worm with 300 HP, the card put straight into the hand.
struct RedFight {
    sts::RunRngs r; std::unique_ptr<sts::Combat> c; sts::JawWorm* m = nullptr;
    explicit RedFight(int64_t seed = 11, sts::PlayerClass cls = sts::PlayerClass::Ironclad, bool crackedCore = false) {
        using namespace sts;
        c.reset(newIronclad(r, seed)); c->cls = cls; m = c->addMonster<JawWorm>();
        if (crackedCore) c->addRelic(findRelicDef("Cracked Core"), -1);
        c->start();
        m->maxHealth = m->currentHealth = 300; c->energy = 10;
    }
    sts::Card* give(const char* id, int up = 0) {
        sts::Card* k = c->makeCard(sts::findCardDef(id), up); c->hand.push_back(k); c->handApplyPowers(); return k;
    }
    bool play(const char* id, int up = 0) { give(id, up); return c->play((int)c->hand.size() - 1, m); }
    int lost() const { return 300 - m->currentHealth; }
};
static int countId(const std::vector<sts::Card*>& g, const char* id) {
    int n = 0; for (auto* k : g) if (std::strcmp(k->def->id, id) == 0) n++; return n;
}

// ---- The Defect: the orbs (src/core/orb.cpp) and its starters and commons (cards/blue/*.use), against a Jaw Worm
struct BlueFight : RedFight {
    explicit BlueFight(int64_t seed = 11, bool core = false) : RedFight(seed, sts::PlayerClass::Defect, core) {}
};
// ---- UnlockTracker's achievements the fight itself calls (the UI saves them)
static bool achieved(const sts::Combat& c, const char* k) { for (const char* a : c.achieved) if (!std::strcmp(a, k)) return true; return false; }
// Prismatic Shard: rewards by CardLibrary.getAnyColorCard (a randomLong for the shuffle, then the pick from the ids sorted),
// one orb slot for a class with none, none added for the Defect.
// The Ending: the Shield and the Spear on either side of the player (Surrounded, Back Attack, who is faced), the Heart
// (Invincible, Beat of Death, its moves and buffs), the burning elite's four buffs, the act's lists, map and score.
static void endingTests() {
    using namespace sts;
    struct Fight { RunRngs rngs; Combat c; };
    auto fight = [](const char* key, int64_t seed, int asc, std::initializer_list<const char*> deck, PlayerClass cls = PlayerClass::Ironclad) {
        auto f = std::make_unique<Fight>(); f->rngs = RunRngs{StsRandom(seed), StsRandom(seed), StsRandom(seed), StsRandom(seed), StsRandom(seed)};
        f->c.rng = &f->rngs; f->c.cls = cls; f->c.ascension = asc; f->c.player.maxHealth = f->c.player.currentHealth = 9000;
        for (int i = 0; i < 4; i++) for (const char* d : deck) f->c.masterDeck.push_back(f->c.makeCard(findCardDef(d)));
        CHECK(buildEncounter(f->c, key)); return f; };
    auto playId = [](Combat& c, const char* id, Monster* t) {
        c.energy = 9;
        for (int i = 0; i < (int)c.hand.size(); i++) if (!std::strcmp(c.hand[i]->def->id, id)) return c.play(i, t);
        return false; };
    { // Shield (left, x 440) and Spear (right, 1510) about a player at 960 who faces right at first
        auto f = fight("Shield and Spear", 11, 0, {"Strike_R", "Defend_R"}); Combat& c = f->c;
        Monster *sh = c.monsters[0].get(), *sp = c.monsters[1].get();
        c.start();
        CHECK(sh->maxHealth == 110 && sp->maxHealth == 160 && c.player.hasPower("Surrounded"));
        CHECK(sh->powerAmount("Artifact") == 1 && sp->powerAmount("Artifact") == 1);
        CHECK(sh->hasPower("BackAttack") && !sp->hasPower("BackAttack"));
        CHECK(sh->damageInfos[0].output == 18 && sh->damageInfos[1].output == 51 && sp->damageInfos[1].output == 10);   // 12, 34 half as much again
        CHECK(!canUsePotion(c, *findPotion("SmokeBomb")));
        CHECK(playId(c, "Strike_R", sh));
        CHECK(c.playerFlip && !sh->hasPower("BackAttack") && sp->hasPower("BackAttack"));
        CHECK(sh->damageInfos[0].output == 12 && sp->damageInfos[1].output == 15 && sp->damageInfos[0].output == 7);
        CHECK(playId(c, "Defend_R", nullptr) || true); CHECK(c.playerFlip);                                      // no target: no turn
        CHECK(usePotion(c, *findPotion("Fire Potion"), sp)); c.settle();
        CHECK(!c.playerFlip && sh->hasPower("BackAttack") && !sp->hasPower("BackAttack"));
        // the Spear falls: the player turns to the Shield and nothing is behind them any more
        c.addToBottom(damageAction(sp, DamageInfo(&c.player, 999, DamageType::HpLoss))); c.settle();
        CHECK(sp->isDying && c.playerFlip && !c.player.hasPower("Surrounded") && !sh->hasPower("BackAttack") && sh->damageInfos[1].output == 34);
        CHECK(canUsePotion(c, *findPotion("SmokeBomb")));
    }
    for (int asc : {0, 18}) { // their moves over ten turns: every third the Shield Smashes, the Spear Skewers on the second
        auto f = fight("Shield and Spear", 5 + asc, asc, {"Defend_R"}); Combat& c = f->c; c.start();
        Monster *sh = c.monsters[0].get(), *sp = c.monsters[1].get();
        for (int t = 0; t < 9; t++) {
            CHECK((sh->nextMove == 3) == (t % 3 == 2)); CHECK((sp->nextMove == 3) == (t % 3 == 1));
            if (sp->nextMove == 3) CHECK(sp->intentMulti == (asc ? 4 : 3));
            const int hp = c.player.currentHealth, d = sh->damageInfos[1].output; const bool smash = sh->nextMove == 3;
            c.endTurn(); CHECK(c.player.currentHealth <= hp);
            if (smash) CHECK(sh->currentBlock >= (asc ? 99 : d));
        }
        CHECK(c.player.powerAmount("Strength") < 0);                                       // Bash, on a class with no orbs
        int burns = 0; for (auto& k : c.cardPool) burns += !std::strcmp(k->def->id, "Burn"); CHECK(burns >= 4);
    }
    { // the Heart
        auto f = fight("The Heart", 21, 0, {"Strike_R", "Defend_R"}); Combat& c = f->c; c.start(); Monster* h = c.monsters[0].get();
        CHECK(h->maxHealth == 750 && h->powerAmount("Invincible") == 300 && h->powerAmount("BeatOfDeath") == 1);
        CHECK(h->nextMove == 3 && h->intent == Intent::StrongDebuff);
        const int hp = c.player.currentHealth; CHECK(playId(c, "Strike_R", h)); CHECK(c.player.currentHealth == hp - 1);
        CHECK(h->currentHealth == 744 && h->powerAmount("Invincible") == 294);
        c.addToBottom(damageAction(h, DamageInfo(&c.player, 1000, DamageType::Thorns))); c.settle();
        CHECK(h->currentHealth == 450 && h->powerAmount("Invincible") == 0);
        c.endTurn();
        CHECK(h->powerAmount("Invincible") == 300);
        CHECK(c.player.powerAmount("Vulnerable") == 2 && c.player.powerAmount("Weakened") == 2 && c.player.powerAmount("Frail") == 2);
        for (const char* id : {"Dazed", "Slimed", "Wound", "Burn", "Void"}) { int n = 0; for (auto& k : c.cardPool) n += !std::strcmp(k->def->id, id); CHECK(n == 1); }
        // then two attacks (one of each) and a buff, over and over
        int str[] = {2, 4, 6, 18, 70};
        for (int r = 0; r < 5; r++) {
            const int a = h->nextMove; c.player.currentHealth = 9000; c.endTurn(); const int b = h->nextMove; c.player.currentHealth = 9000; c.endTurn();
            CHECK(a != b && (a == 1 || a == 2) && (b == 1 || b == 2)); CHECK(h->nextMove == 4);
            c.player.currentHealth = 9000; c.endTurn(); CHECK(h->powerAmount("Strength") == str[r]);
            if (r == 0) CHECK(h->powerAmount("Artifact") == 2);
            if (r == 1) CHECK(h->powerAmount("BeatOfDeath") == 2);
            if (r == 2) CHECK(h->hasPower("Painful Stabs"));
        }
        for (int i = 0; i < 4 && c.outcome() == Combat::Outcome::Ongoing; i++) { c.player.currentHealth = 9000; c.addToBottom(damageAction(h, DamageInfo(&c.player, 999, DamageType::Thorns))); c.settle(); if (h->currentHealth) c.endTurn(); }
        CHECK(c.outcome() == Combat::Outcome::Victory);
    }
    { // the burning elite: act 2's numbers on each of the Slavers (Strength 3, a quarter more HP, Metallicize 6, Regenerate 5)
        const char* ids[] = {"Strength", nullptr, "Metallicize", "Regenerate"}; const int amt[] = {3, 0, 6, 5};
        for (int b = 0; b < 4; b++) {
            auto f = fight("Slavers", 9, 0, {"Defend_R"}); Combat& c = f->c; c.actNum = 2; c.emeraldBuff = b;
            std::vector<int> hp; for (auto& m : c.monsters) hp.push_back(m->maxHealth);
            c.start();
            for (size_t i = 0; i < c.monsters.size(); i++) {
                Monster& m = *c.monsters[i];
                if (ids[b]) { CHECK(m.powerAmount(ids[b]) == amt[b]); CHECK(m.maxHealth == hp[i]); }
                else CHECK(m.maxHealth == hp[i] + (int)std::floor(hp[i] * 0.25f + 0.5f) && m.currentHealth == m.maxHealth);
            }
        }
    }
    { // the act: its lists draw nothing, its map is one column, its map stream seed + 1200, a win there 250 more
        StsRandom r(3); MonsterLists l; generateActMonsters(4, l, r); auto b = initializeActBoss(4, r, [](const char*) { return false; });
        CHECK(r.counter == 0 && l.elites.size() == 3 && l.elites[0] == "Shield and Spear" && b[0] == "The Heart");
        DungeonMap m; generateEndingMap(m); int rooms = 0; for (auto& row : m.rows) for (auto& n : row) rooms += n.room != RoomType::None;
        CHECK(rooms == 3 && m.rows[0][3].room == RoomType::Rest && m.rows[1][3].room == RoomType::Shop && m.rows[2][3].room == RoomType::Elite);
        CHECK(m.rows[2][3].parents.size() == 1 && m.rows[2][3].parents[0] == &m.rows[1][3]);
        CHECK(mapRngSeed(100, 4) == 1300 && mapRngSeed(100, 3) == 700);
        RunTally t; std::vector<RewardCard> d; CHECK(calcScore(t, d, 0, false, 0, true, 9999, true).total == calcScore(t, d, 0, false, 0, true, 9999, false).total + 250);
        CHECK(!calcScore(t, d, 0, false, 0, false, 9999, true).heartbreaker);
    }
    std::printf("the ending ok\n");
}

// The run history: the notes a floor's deck and relics leave, a floor's line, and the file's blocks
static void historyTests() {
    using namespace sts;
    using V = std::vector<std::string>;
    V n; diffDeck({"Strike_R", "Strike_R", "Bash", "Defend_R+"}, {"Strike_R", "Bash+", "Defend_R+", "Anger", "J.A.X.+"}, n);
    CHECK((n == V{"-Strike_R", "+Bash", "aAnger", "aJ.A.X.+"}));
    n.clear(); diffDeck({"Bash+"}, {"Bash"}, n); CHECK((n == V{"-Bash+", "aBash"}));          // no downgrade: one went, one came
    n.clear(); diffDeck({"A", "A", "A"}, {"A+", "A+", "A", "A"}, n); CHECK((n == V{"+A", "aA+"}));   // two plain left of three: one of the two is new
    n.clear(); diffDeck({"A"}, {"A"}, n); CHECK(n.empty());
    n.clear(); diffRelics({"Burning Blood", "Circlet"}, {"Black Blood", "Circlet", "Circlet"}, n); CHECK((n == V{"lBurning Blood", "rBlack Blood", "rCirclet"}));
    FloorRecord f; f.floor = 7; f.node = '?'; f.room = 'M'; f.hp0 = 60; f.maxHp0 = 80; f.gold0 = 99; f.hp = 41; f.maxHp = 80; f.gold = 113;
    f.fight = "3 Louse"; f.damage = 19; f.turns = 4; f.notes = {"aAnger", "sBash", "pFire Potion"};
    FloorRecord g; CHECK(readFloor(writeFloor(f), g) && writeFloor(g) == writeFloor(f) && g.fight == f.fight && g.notes == f.notes && g.hp == 41 && g.room == 'M');
    g = FloorRecord(); FloorRecord bare; CHECK(readFloor(writeFloor(bare), g) && g.notes.empty() && g.event.empty());
    CHECK(!readFloor("", g) && !readFloor("1\tM", g));
    const char* p = "build/host/history_test.txt"; std::remove(p);
    CHECK(listRuns(p).empty());
    RunRecord r; r.cls = 2; r.score = 512; r.floor = 16; r.seed = -123456789012345LL; r.time = 1782000000; r.playtime = 1801; r.killedBy = "Slime Boss"; r.deck = {"Strike_R", "Bash+"}; r.relics = {"Burning Blood"}; r.path = {f, f};
    CHECK(appendRun(p, r));
    { FILE* t = std::fopen(p, "ab"); std::fputs("\nrun=1\t0\t1\t9\t9\t9\t0\t0\t0\t0\t0\t0\t\ndeck=Stri", t); std::fclose(t); }   // the power went: passed over
    RunRecord w; w.victory = true; w.cls = 1; w.score = 900; w.seed = 5; w.seedSet = true; for (int i = 0; i < 200; i++) w.deck.push_back("Strike_G+");   // a line past the reader's buffer
    CHECK(appendRun(p, w));
    auto l = listRuns(p); CHECK(l.size() == 2);
    if (l.size() == 2) {
        CHECK(l[0].victory && l[0].cls == 1 && l[0].seedSet && l[1].killedBy == "Slime Boss" && l[1].seed == r.seed && l[1].time == r.time);
        RunRecord a, b; CHECK(loadRun(p, l[1], a) && loadRun(p, l[0], b));
        CHECK(a.path.size() == 2 && a.deck == r.deck && a.relics == r.relics && writeFloor(a.path[1]) == writeFloor(f));
        CHECK(b.deck == w.deck && b.path.empty() && b.relics.empty());
    }
    std::remove(p);
    std::printf("the run history ok\n");
}

// core/mods.h: the Daily's pick against Java's own HashMap and shuffle, then each rule's numbers
static void modTests() {
    using namespace sts;
    if (FILE* f = std::fopen("tests/host/golden_mods.txt", "r")) {
        char l[256]; int n = 0;
        while (std::fgets(l, sizeof l, f)) {
            long long day; int cls; char s[64], g[64], d[64];
            if (std::sscanf(l, "%lld,%d,%63[^,],%63[^,],%63[^\r\n]", &day, &cls, s, g, d) != 5) continue;
            const ModPick p = todaysMods(day, (PlayerClass)cls); n++;
            CHECK(!std::strcmp(modId(p.starter), s) && !std::strcmp(modId(p.generic), g) && !std::strcmp(modId(p.difficulty), d));
        }
        std::fclose(f); CHECK(n == 48);
    } else CHECK(!"tests/host/golden_mods.txt");
    auto with = [](std::initializer_list<int> m) { RunRules r; for (int i : m) r.mods |= modBit(i); setRules(r); };
    for (int i = 0; i < MOD_COUNT; i++) CHECK(findMod(modId(i)) == i);
    for (int i = 0; i < BL_COUNT; i++) CHECK(findBlight(blightId(i)) == i);
    // the pools
    CardPools own, all, two;
    with({}); buildCardPools(own, CardColor::Red);
    with({MOD_GREEN}); buildCardPools(two, CardColor::Red);
    CHECK(two.rare.size() > own.rare.size() && two.rare[0] == own.rare[0] && two.rare.back()->color == CardColor::Green);
    CHECK(sourceCardPools(CardColor::Red).rare.size() == two.rare.size());
    with({MOD_DIVERSE, MOD_COLORLESS}); buildCardPools(all, CardColor::Red);
    CHECK(all.uncommon[0]->color == CardColor::Colorless && all.common.size() > 3 * own.common.size() - 10);
    with({}); CHECK(sourceCardPools(CardColor::Red).rare.size() == own.rare.size());
    // gold and rarity
    { StsRandom t(5), m(5), r(5); RunRules d; d.daily = true; setRules(d);
      CHECK(rollCombatGold(t, m, RoomKind::Monster, false) == 15 && rollCombatGold(t, m, RoomKind::Elite, false) == 30 && rollCombatGold(t, m, RoomKind::Boss, false) == 100 && t.counter == 0 && m.counter == 0);
      CHECK(chestGold(ChestSize::Large, t) == 75);
      with({MOD_ELITE_SWARM}); for (int i = 0; i < 20; i++) CHECK(rollCardRarity(r, 5, RoomKind::Elite) == CardRarity::Rare); }
    // the map: one path, the swarm
    { DungeonMap a, b, s; StsRandom r1(7), r2(7), r3(7); MapParams p; generateMap(a, r1, p); p.onePath = true; generateMap(b, r2, p); p.onePath = false; p.eliteSwarm = true; generateMap(s, r3, p);
      for (auto& row : b.rows) { int n = 0; for (auto& q : row) n += q.hasEdges(); CHECK(n == 1); }
      CHECK(s.eliteCount > 2 * a.eliteCount); }
    // Deadly Events: elites among the ? rooms from floor 6 on
    { with({MOD_DEADLY_EVENTS}); StsRandom r(3); EventChances ch; EventRollContext c; c.floorNum = 3; int e = 0;
      for (int i = 0; i < 5; i++) CHECK(rollEventRoom(ch, r, c) != RoomResult::Elite);
      c.floorNum = 9; for (int i = 0; i < 200; i++) e += rollEventRoom(ch, r, c) == RoomResult::Elite; CHECK(e > 20); }
    // a fight: Lethality, Terminal, Time Dilation, a slot for other classes' orbs
    auto fight = [](auto fn, const char* key = "Cultist") {
        RunRngs g{StsRandom(1), StsRandom(2), StsRandom(3), StsRandom(4), StsRandom(5)};
        Combat c; c.rng = &g; c.cls = PlayerClass::Ironclad; c.player.maxHealth = c.player.currentHealth = 80;
        CHECK(buildEncounter(c, key)); for (int i = 0; i < 10; i++) c.masterDeck.push_back(c.makeCard(findCardDef("Strike_R")));
        c.start(); fn(c);
    };
    with({MOD_LETHALITY, MOD_TERMINAL, MOD_TIME_DILATION, MOD_BLUE});
    fight([](Combat& c) {
        Monster* m = c.monsters[0].get();
        CHECK(c.player.powerAmount("Strength") == 3 && c.player.powerAmount("Plated Armor") == 5 && m->powerAmount("Strength") == 3 && m->hasPower("Slow") && c.maxOrbs == 1);
    });
    with({MOD_CHAOS});
    fight([](Combat& c) { CHECK(c.drawPile.size() == 15); c.endTurn(); CHECK(c.drawPile.size() == 20); });
    // the blights
    int hp0 = 0, dmg0 = 0;
    with({}); fight([&](Combat& c) { hp0 = c.monsters[0]->maxHealth; dmg0 = c.energy; });
    RunRules b; b.endless = true; setRules(b);
    gainBlight(BL_TOUGH); gainBlight(BL_DEADLY); CHECK(toughMod() == 1.5f && deadlyMod() == 2.0f);
    gainBlight(BL_VOID); gainBlight(BL_SCATTER); gainBlight(BL_MAZE); gainBlight(BL_REBIRTH); gainBlight(BL_SHADOWS); gainBlight(BL_TWISTING); gainBlight(BL_FULL_BELLY);
    fight([&](Combat& c) {
        Monster* m = c.monsters[0].get();
        CHECK(m->maxHealth == (int)(hp0 * 1.5f) && c.energy == dmg0 - 1 && c.hand.size() == 4 && blightN(BL_MAZE) == 0);
        CHECK(m->powerAmount("Artifact") == 1 && m->powerAmount("Plated Armor") == 10 && m->powerAmount("Regenerate") == 10 && m->hasPower("IntangiblePlayer"));
        CHECK(c.play(0, m) && blightN(BL_MAZE) == 1);
        blight(BL_MAZE)->counter = kMazeCards; CHECK(!c.hand[0]->canUse(c, m));
        c.player.currentHealth = 40; c.player.heal(c, 11); CHECK(c.player.currentHealth == 45); c.player.heal(c, 1); CHECK(c.player.currentHealth == 46);
        c.endTurn(); CHECK(blightN(BL_MAZE) == 0 && c.hand.size() == 4);
        int bad = 0; for (auto* p : {&c.hand, &c.drawPile, &c.discardPile, &c.exhaustPile}) for (Card* k : *p) bad += k->type == CardType::Status; CHECK(bad == 1);
    });
    gainBlight(BL_TOUGH); gainBlight(BL_DEADLY); CHECK(toughMod() == 2.0f && deadlyMod() == 2.75f && blightN(BL_DEADLY) == 2);
    gainBlight(BL_ACCURSED); CHECK(blightN(BL_ACCURSED) == 2); gainBlight(BL_ACCURSED); CHECK(blightN(BL_ACCURSED) == 4);
    { StsRandom r(9); for (int i = 0; i < 200; i++) { auto p = rollChestBlights(r, 20); CHECK(p.first != p.second && p.first != BL_DURIAN); } }
    CHECK(mapRngSeed(100, 4) == 104 && mapRngSeed(100, 5) == 600 && mapRngSeed(100, 6) == 1300);
    with({}); CHECK(mapRngSeed(100, 4) == 1300);
    // a history record keeps its ascension, mode and modifiers
    { RunRecord r; r.asc = 7; r.mode = 2; r.mods = "Draft,Midas"; r.time = 5; std::remove("build/host/hist_test.txt"); appendRun("build/host/hist_test.txt", r);
      auto v = listRuns("build/host/hist_test.txt"); CHECK(v.size() == 1 && v[0].asc == 7 && v[0].mode == 2 && v[0].mods == "Draft,Midas"); std::remove("build/host/hist_test.txt"); }
}
static void prismaticTests() {
    using namespace sts;
    CardPools p; buildCardPools(p, CardColor::Red);
    std::set<CardColor> colors; int curses = 0;
    for (int seed = 1; seed <= 400; seed++) {
        StsRandom a(seed), b(seed); int ba = kCardBlizzStart, bb = kCardBlizzStart; const RoomKind room = (RoomKind)(seed % 3);
        auto got = getRewardCards(a, ba, p, room, 0.25f, 3, 1, true);
        std::vector<const CardDef*> want;
        for (int i = 0; i < 3; i++) {
            const CardRarity r = rollCardRarity(b, bb, room);
            if (r == CardRarity::Common) bb = std::max(bb - kCardBlizzGrowth, kCardBlizzMax); else if (r == CardRarity::Rare) bb = kCardBlizzStart;
            std::vector<std::string> ids;
            for (int k = 0; k < kCardLibraryOrderCount; k++) {
                const CardDef& d = kCardDefs[kCardLibraryOrder[k]];
                if (d.rarity == r && d.type != CardType::Curse && d.type != CardType::Status) ids.push_back(d.id);
            }
            std::sort(ids.begin(), ids.end());
            const CardDef* d;
            do { b.randomLong(); d = findCardDef(ids[b.random((int32_t)ids.size() - 1)].c_str()); } while (std::find(want.begin(), want.end(), d) != want.end());
            want.push_back(d);
        }
        for (auto* d : want) if (d->rarity != CardRarity::Rare) b.randomBoolean(0.25f);
        CHECK(got.size() == 3);
        for (size_t i = 0; i < got.size() && i < 3; i++) { CHECK(got[i].def == want[i]); colors.insert(got[i].def->color); curses += got[i].def->type == CardType::Curse; }
        CHECK(a.counter == b.counter && ba == bb);
    }
    CHECK(colors.size() == 5 && curses == 0);                        // the four classes' and the colorless
    for (int i = 0; i < kRelicDefCount; i++) CHECK(relicPorted(&kRelicDefs[i]));   // the Shard was the last one
    for (PlayerClass cls : {PlayerClass::Ironclad, PlayerClass::Silent, PlayerClass::Watcher, PlayerClass::Defect}) {
        RunRngs r; std::unique_ptr<Combat> c(newIronclad(r, 5)); c->cls = cls; c->addMonster<JawWorm>(); c->addRelic(findRelicDef("PrismaticShard"), -1); c->start();
        CHECK(c->maxOrbs == (cls == PlayerClass::Defect ? 3 : 1));
        c->channelOrb(makeOrb(OrbType::Frost)); c->settle(); CHECK(c->hasOrb() && c->orbs[0].type == OrbType::Frost);
    }
    std::printf("prismatic shard ok\n");
}
static void achievementTests() {
    using namespace sts;
    registerRedCards(); registerColorlessCards(); registerGreenCards(); registerBlueCards(); registerPurpleCards();
    // Jaxxed: Strength stacked to 50 on the player (StrengthPower.stackPower), not on a fresh 50 or a monster's
    { RedFight f; f.c->addToBottom(applyPowerAction(*f.c, &f.c->player, &f.c->player, makeStrength(&f.c->player, 30), 30)); f.c->settle();
      CHECK(!achieved(*f.c, "JAXXED"));
      f.c->addToBottom(applyPowerAction(*f.c, &f.c->player, &f.c->player, makeStrength(&f.c->player, 20), 20)); f.c->settle();
      CHECK(achieved(*f.c, "JAXXED")); }
    // Impervious: 99 block; Adrenaline: 9 energy (the fixture's 10)
    { RedFight f; f.c->settle(); CHECK(achieved(*f.c, "ADRENALINE")); CHECK(!achieved(*f.c, "IMPERVIOUS"));
      f.c->player.addBlock(*f.c, 99); f.c->addToBottom(lambdaAction([](Combat&) {})); f.c->settle(); CHECK(achieved(*f.c, "IMPERVIOUS")); }
    // Infinity: the 25th card played in one turn; Ninja: the 10th Shiv
    { RedFight f;
      for (int i = 0; i < 25; i++) { f.give("Shiv"); f.c->energy = 10; CHECK(f.c->play((int)f.c->hand.size() - 1, f.m)); f.c->settle(); }
      CHECK(achieved(*f.c, "NINJA")); CHECK(achieved(*f.c, "INFINITY")); }
    // Focused: Focus stacked to 25; Neon: the 9th Plasma channeled in a turn
    { BlueFight f; f.c->addToBottom(applyPowerAction(*f.c, &f.c->player, &f.c->player, makeFocus(&f.c->player, 20), 20)); f.c->settle();
      f.c->addToBottom(applyPowerAction(*f.c, &f.c->player, &f.c->player, makeFocus(&f.c->player, 5), 5)); f.c->settle();
      CHECK(achieved(*f.c, "FOCUSED"));
      for (int i = 0; i < 9; i++) f.c->addToBottom(channelAction(OrbType::Plasma)); f.c->settle();
      CHECK(achieved(*f.c, "NEON")); }
    // Catalyst: a Silent's poison past 98 on a monster
    { RedFight f(11, PlayerClass::Silent);
      f.c->addToBottom(applyPowerAction(*f.c, f.m, &f.c->player, makePoison(f.m, &f.c->player, 50), 50)); f.c->settle();
      f.c->addToBottom(applyPowerAction(*f.c, f.m, &f.c->player, makePoison(f.m, &f.c->player, 49), 49)); f.c->settle();
      CHECK(achieved(*f.c, "CATALYST")); }
    std::printf("achievements ok\n");
}
// ---- The Watcher: the stances, Scry and Mantra (src/core/stance.cpp) and her starters and commons (cards/purple/*.use)
struct PurpleFight : RedFight {
    explicit PurpleFight(int64_t seed = 11, bool water = false) : RedFight(seed, sts::PlayerClass::Watcher, false) {
        if (water) { c.reset(); r = sts::RunRngs(); c.reset(newIronclad(r, seed)); c->cls = sts::PlayerClass::Watcher;
                     m = c->addMonster<sts::JawWorm>(); c->addRelic(sts::findRelicDef("PureWater"), -1); c->start();
                     m->maxHealth = m->currentHealth = 300; c->energy = 10; }
    }
};
static void purpleCardTests() {
    using namespace sts;
    registerRedCards(); registerColorlessCards(); registerGreenCards(); registerBlueCards(); registerPurpleCards();
    auto pick = [](RedFight& f, std::vector<Card*> k) { CHECK(f.c->choice.open); f.c->choice.picked = k; f.c->choice.answered = true; f.c->settle(); };
    auto nextTurn = [](RedFight& f) {
        f.c->player.maxHealth = f.c->player.currentHealth = 999; f.m->currentBlock = 0; f.c->endTurn(); f.c->settle(); };
    const int chomp = 11;   // the Jaw Worm's first move
    { PurpleFight f; CHECK(f.c->stance == Stance::Neutral); CHECK(f.play("Strike_P")); CHECK(f.lost() == 6); }
    { PurpleFight f; CHECK(f.play("Defend_P")); CHECK(f.c->player.currentBlock == 5); }
    // Eruption: its own hit before the stance; Wrath doubles the next card and the worm's intent
    { PurpleFight f; CHECK(f.m->intentDmg == chomp); CHECK(f.play("Eruption")); CHECK(f.lost() == 9 && f.c->stance == Stance::Wrath);
      CHECK(f.m->intentDmg == 2 * chomp); CHECK(f.play("Strike_P")); CHECK(f.lost() == 9 + 12);
      CHECK(f.c->uniqueStances[(int)Stance::Wrath] == 1); }
    // Vigilance: Calm; leaving Calm gives 2 energy
    { PurpleFight f; CHECK(f.play("Vigilance")); CHECK(f.c->player.currentBlock == 8 && f.c->stance == Stance::Calm && f.c->energy == 8);
      CHECK(f.play("Eruption")); CHECK(f.c->stance == Stance::Wrath && f.c->energy == 8 - 2 + 2); }
    // the same stance again: nothing (no Calm energy, no count)
    { PurpleFight f; CHECK(f.play("Vigilance")); CHECK(f.play("ClearTheMind")); CHECK(f.c->energy == 10 - 2 - 1);
      CHECK(f.c->uniqueStances[(int)Stance::Calm] == 1); CHECK(countId(f.c->exhaustPile, "ClearTheMind") == 1); }
    // Mantra: 10 enters Divinity (+3 energy, x3 damage), the rest stays; Divinity leaves at the start of the next turn
    { PurpleFight f; CHECK(f.play("Prostrate")); CHECK(f.c->player.getPower("Mantra") && f.c->player.getPower("Mantra")->amount == 2);
      CHECK(f.c->player.currentBlock == 4);
      for (int i = 0; i < 4; i++) CHECK(f.play("Prostrate"));
      CHECK(f.c->stance == Stance::Divinity && !f.c->player.getPower("Mantra") && f.c->energy == 13 && f.c->mantraGained == 10);
      CHECK(f.play("Strike_P")); CHECK(f.lost() == 18);
      nextTurn(f); CHECK(f.c->stance == Stance::Neutral); }
    { PurpleFight f; for (int i = 0; i < 5; i++) CHECK(f.play("Prostrate", 1)); CHECK(f.c->player.getPower("Mantra")->amount == 5); }
    // Halt: 3 block, 12 in Wrath
    { PurpleFight f; CHECK(f.play("Halt")); CHECK(f.c->player.currentBlock == 3); }
    { PurpleFight f; CHECK(f.play("Crescendo")); CHECK(f.c->stance == Stance::Wrath); CHECK(f.play("Halt")); CHECK(f.c->player.currentBlock == 12); }
    // Empty Fist leaves the stance
    { PurpleFight f; CHECK(f.play("Crescendo")); CHECK(f.play("EmptyFist")); CHECK(f.lost() == 18 && f.c->stance == Stance::Neutral); }
    // the after-a-card cards: Crush Joints after a Skill, Follow Up and Sash Whip after an Attack
    { PurpleFight f; CHECK(f.play("CrushJoints")); CHECK(!f.m->getPower("Vulnerable"));
      CHECK(f.play("Defend_P")); CHECK(f.play("CrushJoints")); CHECK(f.m->getPower("Vulnerable")); }
    { PurpleFight f; CHECK(f.play("FollowUp")); CHECK(f.c->energy == 9); CHECK(f.play("FollowUp")); CHECK(f.c->energy == 9); }
    { PurpleFight f; CHECK(f.play("Strike_P")); CHECK(f.play("SashWhip")); CHECK(f.m->getPower("Weakened")); }
    // Scry: the top cards in a pick, the picks to the discard pile
    { PurpleFight f; f.c->drawPile.clear(); Card* a = f.c->makeCard(findCardDef("Strike_P")); Card* b = f.c->makeCard(findCardDef("Defend_P"));
      f.c->drawPile = {a, b}; f.give("ThirdEye"); CHECK(f.c->play((int)f.c->hand.size() - 1, f.m));
      CHECK(f.c->choice.open && f.c->choice.from.size() == 2 && f.c->choice.from[0] == b && f.c->choice.anyNumber);
      pick(f, {b}); CHECK(f.c->drawPile.size() == 1 && f.c->drawPile[0] == a && countId(f.c->discardPile, "Defend_P") == 1);
      CHECK(f.c->player.currentBlock == 7); }
    // Flurry of Blows comes back from the discard pile on a stance change
    { PurpleFight f; CHECK(f.play("FlurryOfBlows")); CHECK(countId(f.c->discardPile, "FlurryOfBlows") == 1);
      CHECK(f.play("Crescendo")); CHECK(countId(f.c->hand, "FlurryOfBlows") == 1 && countId(f.c->discardPile, "FlurryOfBlows") == 0); }
    // Pressure Points: Mark, then every Mark's HP loss
    { PurpleFight f; CHECK(f.play("PathToVictory")); CHECK(f.lost() == 8); CHECK(f.play("PathToVictory")); CHECK(f.lost() == 8 + 16); }
    // Evaluate: Insight into the draw pile; Insight draws 2
    { PurpleFight f; CHECK(f.play("Evaluate")); CHECK(countId(f.c->drawPile, "Insight") == 1 && f.c->player.currentBlock == 6); }
    { PurpleFight f; size_t h = f.c->hand.size(); CHECK(f.play("Insight")); CHECK(f.c->hand.size() == h + 2); }
    // Bowling Bash: one hit per living enemy
    { PurpleFight f; CHECK(f.play("BowlingBash")); CHECK(f.lost() == 7); }
    { PurpleFight f; CHECK(f.play("FlyingSleeves")); CHECK(f.lost() == 8); }
    // Pure Water: a Miracle in the opening hand; Miracle gives 1 energy and exhausts
    { PurpleFight f(11, true); CHECK(countId(f.c->hand, "Miracle") == 1);
      int i = 0; while (std::strcmp(f.c->hand[i]->def->id, "Miracle")) i++;
      CHECK(f.c->play(i, f.m)); f.c->settle(); CHECK(f.c->energy == 11 && countId(f.c->exhaustPile, "Miracle") == 1); }
    // Wrath doubles a monster's hit on the player
    { PurpleFight f; CHECK(f.play("Crescendo")); f.c->player.maxHealth = f.c->player.currentHealth = 999; f.c->endTurn(); f.c->settle();
      CHECK(f.c->player.currentHealth == 999 - 2 * chomp); }
    // ---- batch 2: every card of hers is in, tokens and option cards too
    for (int i = 0; i < kCardLibraryOrderCount; i++) {
        const CardDef& d = kCardDefs[kCardLibraryOrder[i]];
        if (d.color == CardColor::Purple && !findCardUse(d.id)) { std::printf("no use(): %s\n", d.id); CHECK(false); }
    }
    { CardPools p; buildCardPools(p, CardColor::Purple); CHECK(p.common.size() == 19 && p.uncommon.size() == 35 && p.rare.size() == 17); }
    auto held = [](RedFight& f, const char* id) -> Card* { for (Card* k : f.c->hand) if (!std::strcmp(k->def->id, id)) return k; return nullptr; };
    auto playHeld = [&](RedFight& f, const char* id) { for (int i = 0; i < (int)f.c->hand.size(); i++) if (!std::strcmp(f.c->hand[i]->def->id, id)) return f.c->play(i, f.m); return false; };
    auto pow = [](RedFight& f, const char* id) { return f.c->player.powerAmount(id); };
    // Alpha, Beta, Omega: each into the draw pile; Omega's 50 at the end of the turn
    { PurpleFight f; CHECK(f.play("Alpha")); CHECK(countId(f.c->drawPile, "Beta") == 1 && countId(f.c->exhaustPile, "Alpha") == 1);
      CHECK(f.play("Beta")); CHECK(countId(f.c->drawPile, "Omega") == 1); CHECK(f.play("Omega")); nextTurn(f); CHECK(f.lost() == 50); }
    { PurpleFight f; CHECK(f.play("BattleHymn")); nextTurn(f); CHECK(countId(f.c->hand, "Smite") == 1); CHECK(playHeld(f, "Smite")); CHECK(f.lost() == 12); }
    // Blasphemy: Divinity now, dead at the next turn's start
    { PurpleFight f; CHECK(f.play("Blasphemy")); CHECK(f.c->stance == Stance::Divinity && f.c->energy == 12);
      f.c->player.maxHealth = f.c->player.currentHealth = 999; f.c->endTurn(); f.c->settle(); CHECK(f.c->player.isDead); }
    // Brilliance: all the Mantra gained this fight on top of its damage
    { PurpleFight f; CHECK(f.play("Worship")); CHECK(pow(f, "Mantra") == 5); CHECK(f.play("Brilliance")); CHECK(f.lost() == 17);
      CHECK(f.c->discardPile.back()->baseDamage == 12); }
    { PurpleFight f; CHECK(f.play("CarveReality")); CHECK(f.lost() == 6 && countId(f.c->hand, "Smite") == 1); }
    { PurpleFight f; CHECK(f.play("DeceiveReality")); CHECK(f.c->player.currentBlock == 4); CHECK(playHeld(f, "Safety")); CHECK(f.c->player.currentBlock == 16); }
    // Collect: an upgraded Miracle for X turns
    { PurpleFight f; f.c->energy = 2; CHECK(f.play("Collect")); CHECK(f.c->energy == 0 && pow(f, "Collect") == 2);
      nextTurn(f); CHECK(countId(f.c->hand, "Miracle") == 1 && held(f, "Miracle")->upgraded && pow(f, "Collect") == 1);
      nextTurn(f); CHECK(countId(f.c->hand, "Miracle") == 2 && !f.c->player.hasPower("Collect")); }
    // Conclude: its hit, then the turn is over
    { PurpleFight f; f.c->player.maxHealth = f.c->player.currentHealth = 999; const int t = f.c->turn; CHECK(f.play("Conclude"));
      CHECK(f.lost() == 12 && f.c->turn == t + 1 && f.c->player.currentHealth == 999 - chomp); }
    // Conjure Blade: Expunger hits X times, kept through copies
    { PurpleFight f; f.c->energy = 3; CHECK(f.play("ConjureBlade")); CHECK(f.c->energy == 0 && countId(f.c->drawPile, "Expunger") == 1);
      Card* e = nullptr; for (Card* k : f.c->drawPile) if (!std::strcmp(k->def->id, "Expunger")) e = k;
      CHECK(e->magicNumber == 3 && f.c->makeStatEquivalentCopy(*e)->magicNumber == 3);
      f.c->drawPile.erase(std::find(f.c->drawPile.begin(), f.c->drawPile.end(), e)); f.c->hand = {e}; f.c->energy = 3;
      CHECK(f.c->play(0, f.m)); CHECK(f.lost() == 27); }
    // Deus Ex Machina: drawn, it exhausts for 2 Miracles; never playable
    { PurpleFight f; f.c->hand.clear(); f.c->drawPile = {f.c->makeCard(findCardDef("DeusExMachina"))};
      f.c->addToBottom(drawCardAction(*f.c, 1)); f.c->settle();
      CHECK(countId(f.c->hand, "Miracle") == 2 && countId(f.c->exhaustPile, "DeusExMachina") == 1 && f.c->hand.size() == 2); CHECK(!f.play("DeusExMachina")); }
    // Deva Form: 1, then 2, then 3 more energy
    { PurpleFight f; CHECK(f.play("DevaForm")); for (int i = 1; i <= 3; i++) { nextTurn(f); CHECK(f.c->energy == f.c->player.energyMaster + i); } }
    { PurpleFight f; CHECK(f.play("Devotion")); nextTurn(f); CHECK(pow(f, "Mantra") == 2);
      for (int i = 0; i < 4; i++) nextTurn(f);
      CHECK(f.c->stance == Stance::Divinity && !f.c->player.hasPower("Mantra")); }
    { PurpleFight f; f.c->hand.clear(); CHECK(f.play("Crescendo")); CHECK(f.play("EmptyMind")); CHECK(f.c->hand.size() == 2 && f.c->stance == Stance::Neutral); }
    // Establishment: a retained card costs 1 less each turn it stays; Sands of Time takes another off itself
    { PurpleFight f; f.c->hand.clear(); CHECK(f.play("Establishment")); Card* p = f.give("Protect"); Card* s = f.give("SandsOfTime"); nextTurn(f);
      CHECK(p->cost == 1 && p->costForTurn == 1 && s->cost == 2); CHECK(held(f, "Protect") == p); }
    { PurpleFight f; f.c->hand.clear(); Card* p = f.give("Perseverance"); Card* w = f.give("WindmillStrike"); Card* s = f.give("SandsOfTime"); nextTurn(f);
      CHECK(p->baseBlock == 7 && w->baseDamage == 11 && s->cost == 3 && held(f, "Perseverance") == p); }
    { PurpleFight f; CHECK(f.play("Fasting2")); CHECK(pow(f, "Strength") == 3 && pow(f, "Dexterity") == 3); nextTurn(f); CHECK(f.c->energy == f.c->player.energyMaster - 1); }
    { PurpleFight f; CHECK(f.play("FearNoEvil")); CHECK(f.lost() == 8 && f.c->stance == Stance::Calm); }   // the worm means to attack
    // Foreign Influence: three different Attacks of any colour, the pick free when upgraded; may be skipped
    { PurpleFight f; StsRandom cr(5); f.c->cardRng = &cr; const int n0 = cr.counter; CHECK(f.play("ForeignInfluence", 1)); CHECK(f.c->choice.open && f.c->choice.from.size() == 3 && f.c->choice.canCancel);
      CHECK(cr.counter >= n0 + 3); auto v = f.c->choice.from;
      CHECK(v[0]->def != v[1]->def && v[1]->def != v[2]->def && v[0]->def != v[2]->def); for (Card* k : v) CHECK(k->type == CardType::Attack);
      pick(f, {v[1]}); CHECK(countId(f.c->hand, v[1]->def->id) >= 1 && f.c->hand.back()->costForTurn <= 0); }
    // Foresight: Scry 3 at the turn's start; Nirvana: block for it; Weave comes back
    { PurpleFight f; f.c->hand.clear(); CHECK(f.play("Wireheading")); CHECK(f.play("Nirvana")); CHECK(f.play("Weave")); CHECK(f.lost() == 4);
      f.c->player.maxHealth = f.c->player.currentHealth = 999; f.c->endTurn(); f.c->settle(); CHECK(f.c->choice.open && f.c->choice.from.size() == 3);
      pick(f, {}); CHECK(held(f, "Weave") && f.c->player.currentBlock == 3); }
    { PurpleFight f; CHECK(f.play("Indignation")); CHECK(f.c->stance == Stance::Wrath); CHECK(f.play("Indignation")); CHECK(f.m->powerAmount("Vulnerable") == 3); }
    { PurpleFight f; f.c->hand.clear(); CHECK(f.play("InnerPeace")); CHECK(f.c->stance == Stance::Calm && f.c->hand.empty()); CHECK(f.play("InnerPeace")); CHECK(f.c->hand.size() == 3); }
    // Judgment: at 30 HP or less it kills
    { PurpleFight f; f.m->currentHealth = 31; CHECK(f.play("Judgement")); CHECK(!f.m->isDying); f.m->currentHealth = 30; CHECK(f.play("Judgement")); CHECK(f.m->isDying); }
    // Lesson Learned: a kill upgrades a card of the deck, not the one fought with
    { PurpleFight f; f.m->currentHealth = 5; const int n0 = f.r.miscRng.counter; CHECK(f.play("LessonLearned"));
      CHECK(f.c->deckUpgrades.size() == 1 && f.r.miscRng.counter == n0 + 1); const int i = f.c->deckUpgrades[0];
      CHECK(f.c->deckUpgraded[i] && !f.c->masterDeck[i]->upgraded); }
    { PurpleFight f; CHECK(f.play("LikeWater")); CHECK(f.play("ClearTheMind")); f.c->player.maxHealth = f.c->player.currentHealth = 999;
      f.c->endTurn(); f.c->settle(); CHECK(f.c->player.currentHealth == 999 - (chomp - 5)); }
    // Master Reality: made cards come upgraded, a Status does not
    { PurpleFight f; CHECK(f.play("MasterReality")); CHECK(f.play("CarveReality")); CHECK(held(f, "Smite")->upgraded); CHECK(f.play("Pray"));
      for (Card* k : f.c->drawPile) if (!std::strcmp(k->def->id, "Insight")) CHECK(k->upgraded);
      CHECK(countId(f.c->drawPile, "Insight") == 1); f.c->addToBottom(makeTempCardInHandAction(findCardDef("Wound"), 1)); f.c->settle(); CHECK(!held(f, "Wound")->upgraded); }
    // Meditate: a card back, kept through the turn it ends; Calm
    { PurpleFight f; f.c->hand.clear(); f.c->discardPile.clear(); Card* a = f.c->makeCard(findCardDef("Vigilance")); Card* b = f.c->makeCard(findCardDef("Strike_P")); f.c->discardPile = {a, b};
      f.c->player.maxHealth = f.c->player.currentHealth = 999; const int t = f.c->turn; f.play("Meditate"); pick(f, {a});
      CHECK(f.c->turn == t + 1 && f.c->stance == Stance::Calm && held(f, "Vigilance") == a && !a->retain); }
    { PurpleFight f; CHECK(f.play("MentalFortress")); CHECK(f.play("Crescendo")); CHECK(f.c->player.currentBlock == 4); CHECK(f.play("Crescendo")); CHECK(f.c->player.currentBlock == 4); }
    { PurpleFight f; f.c->hand.clear(); CHECK(f.play("Adaptation")); CHECK(f.play("ClearTheMind")); CHECK(f.c->hand.empty()); CHECK(f.play("Crescendo")); CHECK(f.c->hand.size() == 2); }
    // Omniscience: the pick played twice, itself exhausted, its copy gone
    { PurpleFight f; f.c->drawPile = {f.c->makeCard(findCardDef("Defend_P")), f.c->makeCard(findCardDef("Eruption"))}; Card* e = f.c->drawPile[1];
      f.play("Omniscience"); CHECK(f.c->choice.open); pick(f, {e});
      CHECK(f.lost() == 9 + 18 && f.c->stance == Stance::Wrath && f.c->energy == 6 && countId(f.c->exhaustPile, "Eruption") == 1 && f.c->limbo.empty() && f.c->drawPile.size() == 1); }
    { PurpleFight f; CHECK(f.play("Ragnarok")); CHECK(f.lost() == 25); }
    { PurpleFight f; CHECK(f.play("ReachHeaven")); CHECK(f.lost() == 10 && countId(f.c->drawPile, "ThroughViolence") == 1); CHECK(f.play("ThroughViolence")); CHECK(f.lost() == 30); }
    { PurpleFight f; f.c->hand.clear(); CHECK(f.play("Sanctity")); CHECK(f.c->hand.empty()); CHECK(f.play("Sanctity")); CHECK(f.c->hand.size() == 2 && f.c->player.currentBlock == 12); }
    { PurpleFight f; f.c->hand.clear(); while (f.c->drawPile.size() < 12) f.c->drawPile.push_back(f.c->makeCard(findCardDef("Defend_P"))); CHECK(f.play("Scrawl")); CHECK(f.c->hand.size() == 10); }
    { PurpleFight f; f.c->hand.clear(); f.give("Strike_P"); CHECK(!f.play("SignatureMove")); f.c->hand.clear(); f.give("Defend_P"); CHECK(f.play("SignatureMove")); CHECK(f.lost() == 30); }
    { PurpleFight f; CHECK(f.play("Vengeance")); nextTurn(f); CHECK(f.c->stance == Stance::Wrath && f.c->hand.size() == 7 && !f.c->player.hasPower("Draw Card")); }
    { PurpleFight f; f.c->hand.clear(); for (int i = 0; i < 4; i++) f.give("Strike_P"); Card* s = f.give("SpiritShield"); f.c->handApplyPowers(); CHECK(s->block == 12);
      CHECK(f.c->play(4, f.m)); CHECK(f.c->player.currentBlock == 12); }
    { PurpleFight f; CHECK(f.play("Study")); const int n0 = countId(f.c->drawPile, "Insight"); f.c->drawPile.insert(f.c->drawPile.end(), 9, nullptr); f.c->drawPile.resize(f.c->drawPile.size() - 9);
      nextTurn(f); CHECK(n0 == 0 && countId(f.c->drawPile, "Insight") + countId(f.c->hand, "Insight") == 1); }
    // Swivel: the next Attack costs 0, and only that one
    { PurpleFight f; CHECK(f.play("Swivel")); f.c->energy = 2; Card* k = f.give("ReachHeaven"); CHECK(k->freeToPlay(*f.c)); CHECK(f.c->play((int)f.c->hand.size() - 1, f.m));
      CHECK(f.c->energy == 2 && !f.c->player.hasPower("FreeAttackPower")); CHECK(f.play("Strike_P")); CHECK(f.c->energy == 1); }
    { PurpleFight f; CHECK(f.play("TalkToTheHand")); CHECK(f.c->player.currentBlock == 0); CHECK(f.play("Strike_P")); CHECK(f.c->player.currentBlock == 2); }
    { PurpleFight f; CHECK(f.play("Tantrum")); CHECK(f.lost() == 9 && f.c->stance == Stance::Wrath && countId(f.c->drawPile, "Tantrum") == 1 && countId(f.c->discardPile, "Tantrum") == 0); }
    // Vault: another turn straight away, the worm not acting
    { PurpleFight f; const int t = f.c->turn, hp = f.c->player.currentHealth; CHECK(f.play("Vault")); CHECK(f.c->turn == t + 1 && f.c->player.currentHealth == hp && !f.c->skipMonsterTurn); }
    { PurpleFight f; f.m->currentBlock = 4; CHECK(f.play("Wallop")); CHECK(f.c->player.currentBlock == 5); }
    { PurpleFight f; CHECK(f.play("WaveOfTheHand")); CHECK(f.play("Defend_P")); CHECK(f.m->powerAmount("Weakened") == 1); nextTurn(f); CHECK(!f.c->player.hasPower("WaveOfTheHandPower")); }
    { PurpleFight f; f.c->hand.clear(); CHECK(f.play("WheelKick")); CHECK(f.lost() == 15 && f.c->hand.size() == 2); }
    { PurpleFight f; CHECK(f.play("WreathOfFlame")); CHECK(f.play("Strike_P")); CHECK(f.lost() == 11 && !f.c->player.hasPower("Vigor")); }
    // Wish: its three numbers stay as printed whatever the powers
    { PurpleFight f; CHECK(f.play("Fasting2")); Card* w = f.give("Wish"); f.c->handApplyPowers(); CHECK(w->damage == w->baseDamage && w->block == w->baseBlock); }
    // Wish: one of three
    { PurpleFight f; f.play("Wish"); CHECK(f.c->choice.open && f.c->choice.from.size() == 3 && !f.c->choice.canCancel); pick(f, {f.c->choice.from[0]}); CHECK(pow(f, "Strength") == 3); }
    { PurpleFight f; f.play("Wish", 1); const int g = f.c->player.gold; pick(f, {f.c->choice.from[1]}); CHECK(f.c->player.gold == g + 30); }
    { PurpleFight f; f.play("Wish"); pick(f, {f.c->choice.from[2]}); CHECK(pow(f, "Plated Armor") == 6); }
    // her relics
    auto relicFight = [&](PurpleFight& f, const char* id) {
        f.c.reset(); f.r = RunRngs(); f.c.reset(newIronclad(f.r, 11)); f.c->cls = PlayerClass::Watcher; f.m = f.c->addMonster<JawWorm>();
        f.c->addRelic(findRelicDef(id), -1); f.c->start(); f.m->maxHealth = f.m->currentHealth = 300; f.c->energy = 10; };
    { PurpleFight f; relicFight(f, "Damaru"); CHECK(pow(f, "Mantra") == 1); nextTurn(f); CHECK(pow(f, "Mantra") == 2); }
    { PurpleFight f; relicFight(f, "GoldenEye"); f.c->addToBottom(scryAction(1)); f.c->settle(); CHECK(f.c->choice.from.size() == 3); }
    { PurpleFight f; relicFight(f, "HolyWater"); CHECK(countId(f.c->hand, "Miracle") == 3); }
    { PurpleFight f; relicFight(f, "Melange"); f.c->discardPile = f.c->drawPile; f.c->drawPile.clear(); f.c->addToBottom(emptyDeckShuffleAction()); f.c->settle(); CHECK(f.c->choice.open && f.c->choice.from.size() == 3); }
    { PurpleFight f; relicFight(f, "VioletLotus"); CHECK(f.play("ClearTheMind")); f.c->energy = 5; CHECK(f.play("Crescendo")); CHECK(f.c->energy == 5 - 1 + 3); }
    { PurpleFight f; relicFight(f, "TeardropLocket"); CHECK(f.c->stance == Stance::Calm); }
    { PurpleFight f; relicFight(f, "CloakClasp"); f.c->player.maxHealth = f.c->player.currentHealth = 999; const int n = (int)f.c->hand.size(); f.c->endTurn(); f.c->settle();
      CHECK(f.c->player.currentHealth == 999 - (chomp - n)); }
    { PurpleFight f; relicFight(f, "Yang"); CHECK(f.play("Strike_P")); CHECK(pow(f, "Dexterity") == 1); nextTurn(f); CHECK(pow(f, "Dexterity") == 0); }
    // her potions and the Defect's
    { PurpleFight f; CHECK(usePotion(*f.c, *findPotion("BottledMiracle"), nullptr)); CHECK(countId(f.c->hand, "Miracle") == 2); }
    { PurpleFight f; CHECK(usePotion(*f.c, *findPotion("StancePotion"), nullptr)); CHECK(f.c->choice.open && f.c->choice.from.size() == 2); pick(f, {f.c->choice.from[1]}); CHECK(f.c->stance == Stance::Calm); }
    { PurpleFight f; CHECK(usePotion(*f.c, *findPotion("Ambrosia"), nullptr)); CHECK(f.c->stance == Stance::Divinity); }
    { BlueFight f; CHECK(usePotion(*f.c, *findPotion("FocusPotion"), nullptr)); CHECK(pow(f, "Focus") == 2); }
    { BlueFight f; CHECK(usePotion(*f.c, *findPotion("PotionOfCapacity"), nullptr)); CHECK(f.c->maxOrbs == 5); }
    { BlueFight f; CHECK(usePotion(*f.c, *findPotion("EssenceOfDarkness"), nullptr)); CHECK(f.c->filledOrbCount() == 3 && f.c->orbs[2].type == OrbType::Dark); }
    for (int k = 0; k < kClassCount; k++) { setPotionClass((PlayerClass)k); CHECK(potionListSize() == 33); for (const char* id : characterDef((PlayerClass)k).potions) CHECK(findPotion(id)); }
    setPotionClass(PlayerClass::Ironclad);
    // the effects' packing: every one comes back, with its duration
    for (Vfx v : {Vfx::Bite, Vfx::Miracle, Vfx::ThirdEye, Vfx::RainingGold}) CHECK(vfxKind(packVfx(v, 1.5f)) == v && vfxSeconds(packVfx(v, 1.5f)) == 1.5f);
    std::printf("purple cards ok\n");
}
static void blueCardTests() {
    using namespace sts;
    registerRedCards(); registerColorlessCards(); registerGreenCards(); registerBlueCards(); registerPurpleCards();
    for (int i = 0; i < kBlueCardIdCount; i++) CHECK(findCardDef(kBlueCardIds[i]) && findCardUse(kBlueCardIds[i]));
    auto pick = [](RedFight& f, std::vector<Card*> k) { CHECK(f.c->choice.open); f.c->choice.picked = k; f.c->choice.answered = true; f.c->settle(); };
    auto nextTurn = [](RedFight& f) {
        f.c->player.maxHealth = f.c->player.currentHealth = 999; f.m->currentBlock = 0; f.c->endTurn(); f.c->settle(); };
    auto ch = [](RedFight& f, OrbType t) { f.c->addToBottom(channelAction(t)); f.c->settle(); };
    { BlueFight f; CHECK(f.c->maxOrbs == 3 && f.c->orbs.size() == 3 && !f.c->hasOrb()); }
    { RedFight f; CHECK(f.c->maxOrbs == 0); f.c->channelOrb(makeOrb(OrbType::Frost)); CHECK(!f.c->hasOrb()); }   // no slots: a thought
    { BlueFight f(11, true); CHECK(f.c->orbs[0].type == OrbType::Lightning && f.c->filledOrbCount() == 1); }   // Cracked Core
    { BlueFight f; CHECK(f.play("Strike_B")); CHECK(f.lost() == 6); }
    { BlueFight f; CHECK(f.play("Defend_B")); CHECK(f.c->player.currentBlock == 5); }
    { BlueFight f; CHECK(f.play("Zap")); CHECK(f.c->orbs[0].type == OrbType::Lightning && f.c->energy == 9);
      nextTurn(f); CHECK(f.lost() == 3); }                                  // Lightning's passive at the end of the turn
    { BlueFight f; CHECK(f.play("Zap", 1)); CHECK(f.c->energy == 10); }
    { BlueFight f; CHECK(f.play("Zap")); CHECK(f.play("Dualcast")); CHECK(f.lost() == 16 && !f.c->hasOrb()); }
    { BlueFight f; CHECK(f.play("Dualcast")); CHECK(f.lost() == 0); }       // nothing to evoke
    { BlueFight f; for (int i = 0; i < 3; i++) ch(f, OrbType::Frost); ch(f, OrbType::Lightning);   // full: the first is evoked
      CHECK(f.c->player.currentBlock == 5 && f.c->orbs[2].type == OrbType::Lightning && f.c->orbs[0].type == OrbType::Frost); }
    { BlueFight f; ch(f, OrbType::Frost); CHECK(f.play("Dualcast")); CHECK(f.c->player.currentBlock == 10); }
    { BlueFight f; ch(f, OrbType::Dark); CHECK(f.c->orbs[0].evoke == 6); nextTurn(f); CHECK(f.c->orbs[0].evoke == 12);
      f.c->energy = 10; CHECK(f.play("Dualcast")); CHECK(f.lost() == 24); }
    { BlueFight f; ch(f, OrbType::Plasma); nextTurn(f); CHECK(f.c->energy == f.c->player.energyMaster + 1);
      CHECK(f.play("Dualcast")); CHECK(f.c->energy == f.c->player.energyMaster + 1 - 1 + 4); }
    { BlueFight f; f.c->addToBottom(applyPowerAction(*f.c, &f.c->player, &f.c->player, makeFocus(&f.c->player, 2), 2)); f.c->settle();
      ch(f, OrbType::Lightning); ch(f, OrbType::Plasma); CHECK(f.c->orbs[0].passive == 5 && f.c->orbs[1].passive == 1);
      f.c->addToBottom(applyPowerAction(*f.c, &f.c->player, &f.c->player, makeFocus(&f.c->player, -2), -2)); f.c->settle();
      CHECK(!f.c->player.hasPower("Focus") && f.c->orbs[0].passive == 3); }
    { BlueFight f; f.m->powers.push_back(makeMarkerPower(f.m, "Lockon", 1)); ch(f, OrbType::Lightning); CHECK(f.play("Dualcast")); CHECK(f.lost() == 24); }
    { BlueFight f; CHECK(f.play("Ball Lightning")); CHECK(f.lost() == 7 && f.c->orbs[0].type == OrbType::Lightning); }
    { BlueFight f; ch(f, OrbType::Frost); ch(f, OrbType::Dark); CHECK(f.play("Barrage")); CHECK(f.lost() == 8); }
    { BlueFight f; CHECK(f.play("Barrage")); CHECK(f.lost() == 0); }
    { BlueFight f; CHECK(f.play("Beam Cell")); CHECK(f.lost() == 3 && f.m->powerAmount("Vulnerable") == 1); }
    { BlueFight f; Card* g = f.give("Gash"); CHECK(f.c->play((int)f.c->hand.size() - 1, f.m)); CHECK(f.lost() == 3 && g->baseDamage == 5); }
    { BlueFight f; CHECK(f.play("Cold Snap")); CHECK(f.lost() == 6 && f.c->orbs[0].type == OrbType::Frost); }
    { BlueFight f; f.c->hand.clear(); ch(f, OrbType::Frost); ch(f, OrbType::Lightning); ch(f, OrbType::Frost);
      CHECK(f.play("Compile Driver")); CHECK(f.lost() == 7 && f.c->hand.size() == 2); }
    { BlueFight f; CHECK(f.play("Conserve Battery")); CHECK(f.c->player.currentBlock == 7 && f.c->player.powerAmount("EnergizedBlue") == 1);
      nextTurn(f); CHECK(f.c->energy == f.c->player.energyMaster + 1 && !f.c->player.hasPower("EnergizedBlue")); }
    { BlueFight f; f.c->hand.clear(); CHECK(f.play("Coolheaded")); CHECK(f.c->orbs[0].type == OrbType::Frost && f.c->hand.size() == 1); }
    { BlueFight f; CHECK(f.m->move.baseDamage >= 0); CHECK(f.play("Go for the Eyes")); CHECK(f.lost() == 3 && f.m->powerAmount("Weakened") == 1); }
    { BlueFight f; f.c->discardPile.clear(); Card* s = f.c->makeCard(findCardDef("Strike_B")); f.c->discardPile.push_back(s);
      f.c->hand.clear(); CHECK(f.play("Hologram")); CHECK(f.c->player.currentBlock == 3 && f.c->hand.size() == 1 && f.c->hand[0] == s);
      CHECK(countId(f.c->exhaustPile, "Hologram") == 1); }
    { BlueFight f; f.c->discardPile.clear(); Card* s = f.c->makeCard(findCardDef("Strike_B")); f.c->discardPile.push_back(s);
      f.c->discardPile.push_back(f.c->makeCard(findCardDef("Defend_B"))); f.c->hand.clear(); CHECK(f.play("Hologram", 1));
      pick(f, {s}); CHECK(f.c->hand.size() == 1 && f.c->hand[0] == s && countId(f.c->discardPile, "Hologram") == 1); }
    { BlueFight f; CHECK(f.play("Leap")); CHECK(f.c->player.currentBlock == 9); }
    { BlueFight f; CHECK(f.play("Rebound")); CHECK(f.lost() == 9 && countId(f.c->discardPile, "Rebound") == 1);
      Card* s = f.give("Strike_B"); CHECK(f.c->play((int)f.c->hand.size() - 1, f.m)); CHECK(f.c->drawPile.back() == s && !f.c->player.hasPower("Rebound")); }
    { BlueFight f; ch(f, OrbType::Lightning); CHECK(f.play("Redo")); CHECK(f.lost() == 8 && f.c->orbs[0].type == OrbType::Lightning); }
    { BlueFight f; f.c->discardPile.clear(); for (int i = 0; i < 5; i++) f.c->discardPile.push_back(f.c->makeCard(findCardDef("Strike_B")));
      CHECK(f.play("Stack")); CHECK(f.c->player.currentBlock == 5); }
    { BlueFight f; Card* k = f.give("Steam"); CHECK(f.c->play((int)f.c->hand.size() - 1, f.m)); CHECK(f.c->player.currentBlock == 6 && k->baseBlock == 5); }
    { BlueFight f; Card* k = f.give("Streamline"); CHECK(f.c->play((int)f.c->hand.size() - 1, f.m)); CHECK(f.lost() == 15 && k->cost == 1); }
    { BlueFight f; f.c->hand.clear(); CHECK(f.play("Sweeping Beam")); CHECK(f.lost() == 6 && f.c->hand.size() == 1); }
    { BlueFight f; CHECK(f.play("Turbo")); CHECK(f.c->energy == 12 && countId(f.c->discardPile, "Void") == 1); }
    // ---- batch 2: uncommons and rares
    { BlueFight f; ch(f, OrbType::Frost); ch(f, OrbType::Frost); CHECK(f.play("Blizzard")); CHECK(f.lost() == 4); }
    { BlueFight f; ch(f, OrbType::Lightning); ch(f, OrbType::Lightning); CHECK(f.play("Thunder Strike")); CHECK(f.lost() == 14); }
    { BlueFight f; f.m->currentBlock = 20; CHECK(f.play("Melter")); CHECK(f.lost() == 10 && f.m->currentBlock == 0); }
    { BlueFight f; CHECK(f.play("Double Energy")); CHECK(f.c->energy == 18); }
    { BlueFight f; CHECK(f.play("Reinforced Body")); CHECK(f.c->player.currentBlock == 70 && f.c->energy == 0); }
    { BlueFight f; ch(f, OrbType::Lightning); CHECK(f.play("Multi-Cast")); CHECK(f.lost() == 80 && !f.c->hasOrb() && f.c->energy == 0); }
    { BlueFight f; CHECK(f.play("Multi-Cast")); CHECK(f.c->energy == 10); }                       // no orb: nothing spent
    { BlueFight f; ch(f, OrbType::Frost); ch(f, OrbType::Dark); size_t h = f.c->hand.size(); CHECK(f.play("Fission"));
      CHECK(f.c->filledOrbCount() == 0 && f.c->energy == 12 && f.c->hand.size() == h + 2 && f.c->player.currentBlock == 0); }   // removed, not evoked
    { BlueFight f; Card* k = f.give("Genetic Algorithm"); CHECK(f.c->play((int)f.c->hand.size() - 1, f.m));
      CHECK(f.c->player.currentBlock == 1 && k->misc == 3); }
    { BlueFight f; Card* ff = f.give("Force Field"); CHECK(f.play("Defragment")); CHECK(ff->cost == 3); }
    { BlueFight f; f.c->addToBottom(lambdaAction([](Combat& c) { c.cardsPlayedThisCombat.push_back(c.makeCard(findCardDef("Defragment"))); }));
      f.c->settle(); Card* k = f.c->makeCard(findCardDef("Force Field")); CHECK(k->cost == 3); }   // configureCostsOnNewCard
    { BlueFight f; CHECK(f.play("Echo Form")); f.c->cardsPlayedThisTurn.clear();   // the next turn's first card goes twice
      CHECK(f.play("Defend_B")); CHECK(f.c->player.currentBlock == 10); }
    { BlueFight f; CHECK(f.play("Machine Learning")); CHECK(f.c->player.gameHandSize == 6); }
    { BlueFight f; CHECK(f.play("Capacitor")); CHECK(f.c->maxOrbs == 5); }
    { BlueFight f; CHECK(f.play("Consume")); CHECK(f.c->maxOrbs == 2 && f.c->player.getPower("Focus")->amount == 2); }
    { BlueFight f; CHECK(f.play("Hyperbeam")); CHECK(f.lost() == 26 && f.c->player.getPower("Focus")->amount == -3); }
    { BlueFight f; CHECK(f.play("Rainbow")); CHECK(f.c->orbs[0].type == OrbType::Lightning && f.c->orbs[1].type == OrbType::Frost && f.c->orbs[2].type == OrbType::Dark); }
    { BlueFight f; CHECK(f.play("Chill")); CHECK(f.c->orbs[0].type == OrbType::Frost && f.c->filledOrbCount() == 1); }
    { BlueFight f; CHECK(f.play("Glacier")); CHECK(f.c->player.currentBlock == 7 && f.c->filledOrbCount() == 2); }
    { BlueFight f; CHECK(f.play("Tempest")); CHECK(f.c->filledOrbCount() == 3 && f.c->energy == 0); }
    { BlueFight f; CHECK(f.play("Core Surge")); CHECK(f.lost() == 11 && f.c->player.hasPower("Artifact")); }
    { BlueFight f; CHECK(f.play("Lockon")); CHECK(f.lost() == 8 && f.m->getPower("Lockon")->amount == 2);
      ch(f, OrbType::Lightning); f.c->addToBottom(evokeOrbAction(1)); f.c->settle(); CHECK(f.lost() == 20); }   // 8 x 1.5
    { BlueFight f; CHECK(f.play("Storm")); CHECK(f.play("Defragment")); CHECK(f.c->orbs[0].type == OrbType::Lightning); }
    { BlueFight f; CHECK(f.play("Static Discharge")); DamageInfo in(f.m, 5); f.c->player.damage(*f.c, in); f.c->settle();
      CHECK(f.c->orbs[0].type == OrbType::Lightning); }
    { BlueFight f; CHECK(f.play("Undo")); CHECK(f.c->player.currentBlock == 13 && f.c->player.hasPower("Equilibrium")); }
    { BlueFight f; f.c->discardPile.clear(); Card* z = f.c->makeCard(findCardDef("Zap")); Card* s = f.c->makeCard(findCardDef("Strike_B"));
      z->cost = z->costForTurn = 0; f.c->discardPile = {z, s}; CHECK(f.play("All For One"));
      CHECK(std::find(f.c->hand.begin(), f.c->hand.end(), z) != f.c->hand.end() && f.c->discardPile.size() == 2); }   // + All For One itself
    { BlueFight f; f.c->drawPile.clear(); for (int i = 0; i < 8; i++) f.c->drawPile.push_back(f.c->makeCard(findCardDef("Strike_B")));
      CHECK(f.play("Aggregate")); CHECK(f.c->energy == 11); }
    { BlueFight f; f.c->hand.clear(); f.c->drawPile.clear();
      for (const char* id : {"Strike_B", "Zap", "Hologram", "Gash"}) f.c->drawPile.push_back(f.c->makeCard(findCardDef(id)));
      CHECK(f.play("Scrape")); CHECK(f.c->hand.size() == 1 && !std::strcmp(f.c->hand[0]->def->id, "Gash")); }   // only the 0-cost stays
    { BlueFight f; f.c->hand.clear(); f.give("Strike_B"); f.give("Zap"); CHECK(f.play("Reboot"));
      CHECK(f.c->discardPile.empty() && f.c->hand.size() == 4 && countId(f.c->exhaustPile, "Reboot") == 1); }   // the hand and discard reshuffled, 4 drawn
    // ---- the Defect's relics: a Defect fight started with the relic
    auto blueRelic = [](const char* rid, int counter, RunRngs& r) {
        Combat* c = newIronclad(r, 11); c->cls = PlayerClass::Defect;
        CHECK(findRelicDef(rid) && relicPorted(findRelicDef(rid))); c->addRelic(findRelicDef(rid), counter);
        JawWorm* m = c->addMonster<JawWorm>(); c->start(); m->maxHealth = m->currentHealth = 300; c->energy = 10; c->settle();
        c->player.maxHealth = c->player.currentHealth = 999;
        return std::unique_ptr<Combat>(c);
    };
    auto turn = [](Combat& c) { for (auto& mm : c.monsters) mm->currentBlock = 0; c.endTurn(); c.settle(); };
    { RunRngs r; auto c = blueRelic("DataDisk", -1, r); CHECK(c->player.powerAmount("Focus") == 1); }
    { RunRngs r; auto c = blueRelic("Nuclear Battery", -1, r); CHECK(c->orbs[0].type == OrbType::Plasma); }
    { RunRngs r; auto c = blueRelic("Symbiotic Virus", -1, r); CHECK(c->orbs[0].type == OrbType::Dark); }
    { RunRngs r; auto c = blueRelic("Runic Capacitor", -1, r); CHECK(c->maxOrbs == 6); turn(*c); CHECK(c->maxOrbs == 6); }
    { RunRngs r; auto c = blueRelic("Inserter", 0, r); CHECK(c->maxOrbs == 3); turn(*c); CHECK(c->maxOrbs == 4); turn(*c); CHECK(c->maxOrbs == 4); }
    { RunRngs r; auto c = blueRelic("FrozenCore", -1, r); turn(*c); CHECK(c->orbs[0].type == OrbType::Frost); }
    { RunRngs r; auto c = blueRelic("Emotion Chip", -1, r); c->channelOrb(makeOrb(OrbType::Frost)); c->settle();
      CHECK(c->relicState[0] == 0);
      DamageInfo in(c->monsters[0].get(), 5); c->player.damage(*c, in); c->settle(); CHECK(c->relicState[0] == 1);   // pulsing
      relicAtTurnStart(*c, 0); c->settle(); CHECK(c->relicState[0] == 0 && c->player.currentBlock == 2); }
    {   // the Defect's reward pools: every card ported, each with its use
        const CardPools& blue = sourceCardPools(CardColor::Blue);
        CHECK(blue.common.size() == 18 && blue.uncommon.size() == 36 && blue.rare.size() == 17);
        for (auto* v : {&blue.common, &blue.uncommon, &blue.rare}) for (auto* d : *v) CHECK(findCardUse(d->id) != nullptr);
    }
    std::printf("defect cards ok\n");
}

// ---- The Silent's starters and commons (cards/green/*.use), in the same Jaw Worm fight
static void greenCardTests() {
    using namespace sts;
    registerRedCards(); registerColorlessCards(); registerGreenCards(); registerBlueCards(); registerPurpleCards();
    for (int i = 0; i < kGreenCardIdCount; i++) CHECK(findCardDef(kGreenCardIds[i]) && findCardUse(kGreenCardIds[i]));
    auto pick = [](RedFight& f, std::vector<Card*> k) { CHECK(f.c->choice.open); f.c->choice.picked = k; f.c->choice.answered = true; f.c->settle(); };
    auto nextTurn = [](RedFight& f) { f.m->currentBlock = 0; f.c->endTurn(); f.c->settle(); };
    { RedFight f; CHECK(f.play("Strike_G")); CHECK(f.lost() == 6); }
    { RedFight f; CHECK(f.play("Defend_G")); CHECK(f.c->player.currentBlock == 5); }
    { RedFight f; CHECK(f.play("Neutralize")); CHECK(f.lost() == 3 && f.m->powerAmount("Weakened") == 1); }
    { RedFight f; f.c->hand.clear(); Card* s = f.give("Strike_G"); f.give("Defend_G"); CHECK(f.play("Survivor"));
      CHECK(f.c->player.currentBlock == 8); pick(f, {s}); CHECK(countId(f.c->discardPile, "Strike_G") == 1 && f.c->totalDiscardedThisTurn == 1);
      CHECK(f.play("Underhanded Strike")); CHECK(f.lost() == 12 && f.c->energy == 10 - 1 - 2 + 2); }
    { RedFight f; f.c->hand.clear(); CHECK(f.play("Underhanded Strike")); CHECK(f.c->energy == 8); }   // nothing discarded
    { RedFight f; f.c->hand.clear(); f.give("Strike_G"); CHECK(f.play("Survivor")); CHECK(!f.c->choice.open && f.c->hand.empty()); }   // one card: no pick
    { RedFight f; f.c->hand.clear(); f.give("Strike_G"); size_t dp = f.c->drawPile.size(); CHECK(f.play("Acrobatics"));
      pick(f, {f.c->hand[0]}); CHECK(f.c->hand.size() == 3 && f.c->drawPile.size() == dp - 3 && f.c->discardPile.size() == 2); }
    { RedFight f; f.c->hand.clear(); CHECK(f.play("Backflip")); CHECK(f.c->player.currentBlock == 5 && f.c->hand.size() == 2); }
    { RedFight f; CHECK(f.play("Bane")); CHECK(f.lost() == 7); }
    { RedFight f; CHECK(f.play("Deadly Poison")); CHECK(f.m->powerAmount("Poison") == 5); CHECK(f.play("Bane")); CHECK(f.lost() == 14); }
    { RedFight f; f.c->hand.clear(); CHECK(f.play("Blade Dance")); CHECK(countId(f.c->hand, "Shiv") == 3);
      CHECK(f.c->play(0, f.m)); CHECK(f.lost() == 4 && countId(f.c->exhaustPile, "Shiv") == 1); }
    { RedFight f; f.c->hand.clear(); CHECK(f.play("Cloak And Dagger", 1)); CHECK(f.c->player.currentBlock == 6 && countId(f.c->hand, "Shiv") == 2); }
    { RedFight f; CHECK(f.play("Dagger Spray")); CHECK(f.lost() == 8); }
    { RedFight f; f.c->hand.clear(); f.give("Strike_G"); CHECK(f.play("Dagger Throw")); pick(f, {f.c->hand[0]}); CHECK(f.lost() == 9 && f.c->hand.size() == 1); }
    { RedFight f; CHECK(f.play("Deadly Poison")); int hp = f.m->currentHealth; nextTurn(f);
      CHECK(hp - f.m->currentHealth >= 5 && f.m->powerAmount("Poison") == 4); }
    { RedFight f; CHECK(f.play("Deflect")); CHECK(f.c->player.currentBlock == 4 && f.c->energy == 10); }
    { RedFight f; CHECK(f.play("Dodge and Roll")); CHECK(f.c->player.currentBlock == 4 && f.c->player.powerAmount("Next Turn Block") == 4);
      f.c->player.maxHealth = f.c->player.currentHealth = 999; nextTurn(f); CHECK(f.c->player.currentBlock == 4 && !f.c->player.hasPower("Next Turn Block")); }
    { RedFight f; CHECK(f.play("Flying Knee")); CHECK(f.lost() == 8 && f.c->player.powerAmount("Energized") == 1);
      nextTurn(f); CHECK(f.c->energy == f.c->player.energyMaster + 1 && !f.c->player.hasPower("Energized")); }
    { RedFight f; CHECK(f.play("Outmaneuver", 1)); nextTurn(f); CHECK(f.c->energy == f.c->player.energyMaster + 3); }
    { RedFight f; CHECK(f.play("PiercingWail")); CHECK(f.m->powerAmount("Strength") == -6 && countId(f.c->exhaustPile, "PiercingWail") == 1);
      nextTurn(f); CHECK(f.m->powerAmount("Strength") <= 3); }   // the Strength comes back at the monster's turn end (a Bellow may add)
    { RedFight f; f.m->powers.push_back(makeArtifact(f.m, 1)); CHECK(f.play("PiercingWail")); CHECK(!f.m->hasPower("Strength") && !f.m->hasPower("Shackled")); }
    { RedFight f; CHECK(f.play("Poisoned Stab")); CHECK(f.lost() == 6 && f.m->powerAmount("Poison") == 3); }
    { RedFight f; f.c->hand.clear(); f.give("Strike_G"); f.give("Defend_G"); f.give("Neutralize"); CHECK(f.play("Prepared", 1));
      CHECK(f.c->hand.size() == 5); pick(f, {f.c->hand[0], f.c->hand[1]}); CHECK(f.c->hand.size() == 3 && f.c->totalDiscardedThisTurn == 2); }
    { RedFight f; f.c->hand.clear(); CHECK(f.play("Quick Slash")); CHECK(f.lost() == 8 && f.c->hand.size() == 1); }
    { RedFight f; CHECK(f.play("Slice")); CHECK(f.lost() == 6 && f.c->energy == 10); }
    { RedFight f; CHECK(f.play("Sucker Punch", 1)); CHECK(f.lost() == 9 && f.m->powerAmount("Weakened") == 2); }
    { RedFight f; f.c->hand.clear(); f.give("Strike_G"); f.give("Defend_G"); CHECK(f.play("Survivor")); pick(f, {f.c->hand[0]});
      nextTurn(f); CHECK(f.c->totalDiscardedThisTurn == 0); }
    // ---- uncommons
    { RedFight f; f.c->hand.clear(); CHECK(f.play("Accuracy")); CHECK(f.play("Blade Dance")); CHECK(f.c->play(0, f.m)); CHECK(f.lost() == 8); }
    { RedFight f; f.c->hand.clear(); f.give("Strike_G"); CHECK(f.play("All Out Attack")); CHECK(f.lost() == 10 && f.c->hand.empty() && f.c->totalDiscardedThisTurn == 1); }
    { RedFight f; CHECK(f.play("Backstab")); CHECK(f.lost() == 11 && countId(f.c->exhaustPile, "Backstab") == 1); }
    { RedFight f; CHECK(f.play("Blur")); CHECK(f.c->player.currentBlock == 5 && f.c->player.hasPower("Blur"));
      f.c->player.maxHealth = f.c->player.currentHealth = 999; int b = f.c->player.currentBlock; nextTurn(f); CHECK(f.c->player.currentBlock <= b); }
    { RedFight f; CHECK(f.play("Bouncing Flask")); CHECK(f.m->powerAmount("Poison") == 9); }
    { RedFight f; f.c->hand.clear(); f.give("Strike_G"); f.give("Defend_G"); CHECK(f.play("Calculated Gamble"));
      CHECK(f.c->hand.size() == 2 && f.c->totalDiscardedThisTurn == 2 && countId(f.c->exhaustPile, "Calculated Gamble") == 1); }
    { RedFight f; CHECK(f.play("Caltrops")); CHECK(f.c->player.powerAmount("Thorns") == 3); }
    { RedFight f; CHECK(f.play("Deadly Poison")); CHECK(f.play("Catalyst")); CHECK(f.m->powerAmount("Poison") == 10);
      CHECK(f.play("Catalyst", 1)); CHECK(f.m->powerAmount("Poison") == 30); }
    { RedFight f; CHECK(f.play("Choke")); CHECK(f.lost() == 12 && f.m->powerAmount("Choked") == 3); CHECK(f.play("Defend_G")); CHECK(f.lost() == 15); }
    { RedFight f; f.c->hand.clear(); for (int i = 0; i < 4; i++) f.give("Strike_G"); CHECK(f.play("Concentrate"));
      pick(f, {f.c->hand[0], f.c->hand[1], f.c->hand[2]}); CHECK(f.c->hand.size() == 1 && f.c->energy == 12); }
    { RedFight f; CHECK(f.play("Crippling Poison")); CHECK(f.m->powerAmount("Poison") == 4 && f.m->powerAmount("Weakened") == 2); }
    { RedFight f; CHECK(f.play("Dash")); CHECK(f.lost() == 10 && f.c->player.currentBlock == 10); }
    { RedFight f; f.c->hand.clear(); CHECK(f.play("Distraction")); CHECK(f.c->hand.size() == 1 && f.c->hand[0]->type == CardType::Skill && f.c->hand[0]->costForTurn == 0); }
    { RedFight f; f.c->hand.clear(); f.c->drawPile.push_back(f.c->makeCard(findCardDef("Endless Agony"))); f.c->addToBottom(drawCardAction(*f.c, 1)); f.c->settle();
      CHECK(countId(f.c->hand, "Endless Agony") == 2); CHECK(f.c->play(0, f.m)); CHECK(f.lost() == 4); }
    { RedFight f; f.c->hand.clear(); f.c->drawPile.push_back(f.c->makeCard(findCardDef("Defend_G"))); CHECK(f.play("Escape Plan")); CHECK(f.c->player.currentBlock == 3); }
    { RedFight f; f.c->hand.clear(); f.c->drawPile.push_back(f.c->makeCard(findCardDef("Strike_G"))); CHECK(f.play("Escape Plan")); CHECK(f.c->player.currentBlock == 0); }
    { RedFight f; f.c->hand.clear(); Card* e = f.give("Eviscerate"); f.give("Strike_G"); CHECK(e->costForTurn == 3); CHECK(f.play("Survivor"));
      pick(f, {f.c->hand[1]}); CHECK(e->costForTurn == 2); int en = f.c->energy; CHECK(f.c->play(0, f.m)); CHECK(f.lost() == 21 && f.c->energy == en - 2); }
    { RedFight f; f.c->hand.clear(); f.give("Strike_G"); CHECK(f.play("Expertise")); CHECK(f.c->hand.size() == 6); }
    { RedFight f; CHECK(f.play("Strike_G")); CHECK(f.play("Slice")); CHECK(f.play("Finisher")); CHECK(f.lost() == 6 + 6 + 12); }
    { RedFight f; f.c->hand.clear(); f.give("Defend_G"); f.give("Survivor"); f.give("Strike_G"); CHECK(f.play("Flechettes")); CHECK(f.lost() == 8); }
    { RedFight f; CHECK(f.play("Footwork")); CHECK(f.c->player.powerAmount("Dexterity") == 2); }
    { RedFight f; f.c->hand.clear(); CHECK(f.play("Heel Hook")); CHECK(f.lost() == 5 && f.c->hand.empty() && f.c->energy == 9); }
    { RedFight f; f.c->hand.clear(); CHECK(f.play("Neutralize")); CHECK(f.play("Heel Hook")); CHECK(f.lost() == 3 + 5 && f.c->hand.size() == 1 && f.c->energy == 10); }
    { RedFight f; CHECK(f.play("Infinite Blades")); f.c->player.maxHealth = f.c->player.currentHealth = 999; nextTurn(f); CHECK(countId(f.c->hand, "Shiv") == 1); }
    { RedFight f; CHECK(f.play("Leg Sweep")); CHECK(f.m->powerAmount("Weakened") == 2 && f.c->player.currentBlock == 11); }
    { RedFight f; Card* k = f.give("Masterful Stab"); CHECK(k->costForTurn == 0); DamageInfo h(f.m, 3); f.c->player.damage(*f.c, h); f.c->settle();
      CHECK(k->costForTurn == 1); }
    { RedFight f; CHECK(f.play("Noxious Fumes")); f.c->player.maxHealth = f.c->player.currentHealth = 999; nextTurn(f); CHECK(f.m->powerAmount("Poison") == 2); }
    { RedFight f; CHECK(f.play("Predator")); CHECK(f.lost() == 15 && f.c->player.powerAmount("Draw Card") == 2);
      f.c->player.maxHealth = f.c->player.currentHealth = 999; nextTurn(f); CHECK(f.c->hand.size() == 7 && !f.c->player.hasPower("Draw Card")); }
    { RedFight f; f.c->hand.clear(); Card* r = f.give("Reflex"); CHECK(!r->canUse(*f.c, f.m)); f.give("Strike_G"); CHECK(f.play("Survivor"));
      pick(f, {r}); CHECK(f.c->hand.size() == 3); }
    { RedFight f; CHECK(f.play("Riddle With Holes")); CHECK(f.lost() == 15); }
    { RedFight f; f.c->hand.clear(); Card* b = f.give("Backstab"); f.give("Strike_G"); f.give("Bash"); CHECK(f.play("Setup")); pick(f, {f.c->hand[2]});
      CHECK(f.c->drawPile.back()->def->id == std::string("Bash") && f.c->drawPile.back()->freeToPlayOnce); (void)b; }
    { RedFight f; f.c->energy = 3; CHECK(f.play("Skewer")); CHECK(f.lost() == 21 && f.c->energy == 0); }
    { RedFight f; f.c->hand.clear(); Card* t = f.give("Tactician"); CHECK(!t->canUse(*f.c, f.m)); f.give("Strike_G"); CHECK(f.play("Survivor"));
      pick(f, {t}); CHECK(f.c->energy == 10 - 1 + 1); }
    { RedFight f; CHECK(f.play("Terror")); CHECK(f.m->powerAmount("Vulnerable") == 99); }
    { RedFight f; f.c->hand.clear(); CHECK(f.play("Well Laid Plans")); Card* k = f.give("Strike_G"); f.give("Defend_G");
      f.c->player.maxHealth = f.c->player.currentHealth = 999; f.m->currentBlock = 0; f.c->endTurn(); f.c->settle();
      if (f.c->choice.open) pick(f, {k});
      CHECK(std::find(f.c->hand.begin(), f.c->hand.end(), k) != f.c->hand.end() && !k->retain); }
    { RedFight f; f.c->hand.clear(); CHECK(f.play("Well Laid Plans")); Card* k = f.give("Strike_G"); Card* d = f.give("Defend_G"); Card* e = f.give("Slice");   // one card kept, whatever is handed back
      f.c->player.maxHealth = f.c->player.currentHealth = 999; f.c->endTurn(); f.c->settle(); CHECK(f.c->choice.open && f.c->choice.need == 1 && f.c->choice.anyNumber);
      pick(f, {k, d, e}); auto in = [&](Card* x) { return std::find(f.c->hand.begin(), f.c->hand.end(), x) != f.c->hand.end() && std::find(f.c->discardPile.begin(), f.c->discardPile.end(), x) == f.c->discardPile.end(); };
      CHECK(in(k) && f.c->hand.front() == k); }
    { RedFight f; CHECK(f.play("Strike_G")); CHECK(f.play("Slice")); Card* k = f.give("Finisher"); CHECK(k->textCount == 2);
      f.c->play((int)f.c->hand.size() - 1, f.m); f.c->settle(); CHECK(k->textCount == -1); }
    // ---- rares
    { RedFight f; CHECK(f.play("A Thousand Cuts")); CHECK(f.play("Defend_G")); CHECK(f.lost() == 1); }
    { RedFight f; f.c->hand.clear(); f.c->energy = 0; CHECK(f.play("Adrenaline")); CHECK(f.c->energy == 1 && f.c->hand.size() == 2); }
    { RedFight f; CHECK(f.play("After Image")); CHECK(f.play("Slice")); CHECK(f.c->player.currentBlock == 1); }
    { RedFight f; f.c->hand.clear(); Card* b = f.give("Bash"); CHECK(f.play("Bullet Time")); CHECK(b->costForTurn == 0 && f.c->player.hasPower("No Draw")); }
    { RedFight f; CHECK(f.play("Burst")); CHECK(f.play("Defend_G")); CHECK(f.c->player.currentBlock == 10 && !f.c->player.hasPower("Burst")); }
    { RedFight f; RedFight* pf = &f; (void)pf; CHECK(f.play("Corpse Explosion")); CHECK(f.m->powerAmount("Poison") == 6 && f.m->hasPower("CorpseExplosionPower")); }
    { RedFight f; CHECK(f.play("Die Die Die")); CHECK(f.lost() == 13 && countId(f.c->exhaustPile, "Die Die Die") == 1); }
    { RedFight f; f.c->energy = 3; CHECK(f.play("Doppelganger")); CHECK(f.c->energy == 0 && f.c->player.powerAmount("Energized") == 3 && f.c->player.powerAmount("Draw Card") == 3); }
    { RedFight f; CHECK(f.play("Envenom")); CHECK(f.play("Slice")); CHECK(f.m->powerAmount("Poison") == 1); }
    { RedFight f; Card* k = f.give("Glass Knife"); CHECK(f.c->play((int)f.c->hand.size() - 1, f.m)); f.c->settle(); CHECK(f.lost() == 16 && k->baseDamage == 6); }
    { RedFight f; Card* k = f.give("Grand Finale"); CHECK(!k->canUse(*f.c, f.m)); f.c->drawPile.clear(); CHECK(k->canUse(*f.c, f.m));
      CHECK(f.c->play((int)f.c->hand.size() - 1, f.m)); f.c->settle(); CHECK(f.lost() == 50); }
    { RedFight f; f.c->energy = 2; CHECK(f.play("Malaise", 1)); CHECK(f.m->powerAmount("Strength") == -3 && f.m->powerAmount("Weakened") == 3); }
    { RedFight f; f.c->hand.clear(); f.give("Strike_G"); CHECK(f.play("Night Terror")); CHECK(f.c->player.hasPower("Night Terror"));
      f.c->player.maxHealth = f.c->player.currentHealth = 999; nextTurn(f); CHECK(countId(f.c->hand, "Strike_G") >= 3 && !f.c->player.hasPower("Night Terror")); }
    { RedFight f; CHECK(f.play("Phantasmal Killer")); f.c->player.maxHealth = f.c->player.currentHealth = 999; nextTurn(f);
      CHECK(f.c->player.hasPower("Double Damage")); int b = f.lost(); f.c->energy = 5; CHECK(f.play("Slice")); CHECK(f.lost() - b == 12); }
    { RedFight f; f.c->hand.clear(); f.give("Strike_G"); f.give("Defend_G"); CHECK(f.play("Storm of Steel", 1));
      CHECK(countId(f.c->hand, "Shiv") == 2 && f.c->hand.size() == 2 && f.c->hand[0]->upgraded && f.c->totalDiscardedThisTurn == 2); }
    { RedFight f; CHECK(f.play("Tools of the Trade")); f.c->player.maxHealth = f.c->player.currentHealth = 999; nextTurn(f);
      if (f.c->choice.open) pick(f, {f.c->hand[0]}); CHECK(f.c->totalDiscardedThisTurn == 1); }
    { RedFight f; f.c->hand.clear(); f.give("Strike_G"); f.give("Defend_G"); f.give("Survivor"); CHECK(f.play("Unload"));
      CHECK(f.lost() == 14 && f.c->hand.size() == 1 && f.c->totalDiscardedThisTurn == 2); }
    { RedFight f; CHECK(f.play("Wraith Form v2")); CHECK(f.c->player.powerAmount("IntangiblePlayer") == 2);
      f.c->player.maxHealth = f.c->player.currentHealth = 999; nextTurn(f); CHECK(f.c->player.powerAmount("Dexterity") == -1); }
    std::printf("green cards ok\n");
    // ---- the Silent's relics: a fight started with the relic
    auto relicFight = [](std::vector<const char*> rids, RunRngs& r, JawWorm*& m) {
        Combat* c = newIronclad(r, 11);
        for (const char* id : rids) { CHECK(findRelicDef(id) && relicPorted(findRelicDef(id))); c->relics.push_back(findRelicDef(id)); }
        m = c->addMonster<JawWorm>(); c->start(); m->maxHealth = m->currentHealth = 300; c->energy = 10; c->settle();
        return std::unique_ptr<Combat>(c);
    };
    auto giveTo = [](Combat& c, const char* id, int up = 0) { Card* k = c.makeCard(findCardDef(id), up); c.hand.push_back(k); c.handApplyPowers(); return k; };
    { RunRngs r; JawWorm* m; auto c = relicFight({"Ninja Scroll"}, r, m); CHECK(countId(c->hand, "Shiv") == 3); }
    { RunRngs r; JawWorm* m; auto c = relicFight({"TwistedFunnel"}, r, m); CHECK(m->powerAmount("Poison") == 4); }
    { RunRngs r; JawWorm* m; auto c = relicFight({"Snake Skull"}, r, m); giveTo(*c, "Deadly Poison"); c->play((int)c->hand.size() - 1, m); c->settle();
      CHECK(m->powerAmount("Poison") == 6); }
    { RunRngs r; JawWorm* m; auto c = relicFight({"Paper Crane"}, r, m); m->powers.push_back(makeWeak(m, 2, false));
      CHECK(m->powers.back()->atDamageGive(10, DamageType::Normal, nullptr) == 7.5f);       // only set through ApplyPowerAction
      m->powers.clear(); c->addToBottom(applyPowerAction(*c, m, &c->player, makeWeak(m, 2, false), 2)); c->settle();
      CHECK(m->getPower("Weakened") && m->getPower("Weakened")->atDamageGive(10, DamageType::Normal, nullptr) == 6.0f); }
    { RunRngs r; JawWorm* m; auto c = relicFight({"WristBlade"}, r, m); giveTo(*c, "Shiv"); c->play((int)c->hand.size() - 1, m); c->settle();
      CHECK(300 - m->currentHealth == 8); }
    { RunRngs r; JawWorm* m; auto c = relicFight({"Tingsha", "Tough Bandages", "HoveringKite"}, r, m);
      c->hand.clear(); Card* a = giveTo(*c, "Strike_G"); Card* b = giveTo(*c, "Defend_G"); giveTo(*c, "Acrobatics");
      int e = c->energy; c->play((int)c->hand.size() - 1, m); c->settle();
      if (c->choice.open) { c->choice.picked = {a}; c->choice.answered = true; c->settle(); }
      CHECK(300 - m->currentHealth == 3 && c->player.currentBlock == 3 && c->energy == e - 1 + 1);
      giveTo(*c, "Acrobatics"); c->play((int)c->hand.size() - 1, m); c->settle();
      if (c->choice.open) { c->choice.picked = {b}; c->choice.answered = true; c->settle(); }
      CHECK(300 - m->currentHealth == 6 && c->energy == e - 2 + 1); }                           // the kite once a turn
    { RunRngs r; JawWorm* m; auto c = relicFight({"The Specimen"}, r, m); JawWorm* m2 = c->addMonster<JawWorm>(); (void)m2;
      c->addToBottom(applyPowerAction(*c, m, &c->player, makePoison(m, &c->player, 5), 5)); c->settle();
      m->currentHealth = 1; giveTo(*c, "Strike_G"); c->play((int)c->hand.size() - 1, m); c->settle();
      CHECK(m2->powerAmount("Poison") == 5); }
    { CHECK(relicMasterHandSize(findRelicDef("Ring of the Serpent")) == 1);
      RelicSpawnContext none; CHECK(!relicCanSpawn(findRelicDef("Ring of the Serpent"), none));
      none.owned = {"Ring of the Snake"}; CHECK(relicCanSpawn(findRelicDef("Ring of the Serpent"), none)); }
    // ---- her potions
    { RedFight f; CHECK(usePotion(*f.c, *findPotion("Poison Potion"), f.m)); f.c->settle(); CHECK(f.m->powerAmount("Poison") == 6); }
    { RedFight f; f.c->hand.clear(); CHECK(usePotion(*f.c, *findPotion("CunningPotion"), nullptr)); f.c->settle();
      CHECK(countId(f.c->hand, "Shiv") == 3 && f.c->hand[0]->upgraded); }
    { RedFight f; CHECK(usePotion(*f.c, *findPotion("GhostInAJar"), nullptr)); f.c->settle(); CHECK(f.c->player.powerAmount("IntangiblePlayer") == 1); }
    { setPotionClass(PlayerClass::Silent); CHECK(!std::strcmp(potionAt(0)->id, "Poison Potion") && !std::strcmp(potionAt(2)->id, "GhostInAJar"));
      for (int i = 3; i < potionListSize(); i++) CHECK(std::strcmp(potionAt(i)->id, "BloodPotion") != 0);
      setPotionClass(PlayerClass::Ironclad); }
    std::printf("green relics and potions ok\n");
}

static void colorlessCardTests() {
    using namespace sts;
    registerRedCards(); registerColorlessCards(); registerGreenCards(); registerBlueCards(); registerPurpleCards();
    // Every colorless card that can be offered (shop, Discovery, Jack Of All Trades) or that an event gives has a use()
    for (int i = 0; i < kCardDefCount; i++) {
        const CardDef& d = kCardDefs[i];
        if (d.color == CardColor::Colorless && d.type != CardType::Status && d.rarity != CardRarity::Special && !findCardUse(d.id)) { std::printf("no use(): %s\n", d.id); CHECK(false); }
    }
    for (const char* id : {"Bite", "Ghostly", "J.A.X."}) CHECK(findCardUse(id) != nullptr);
    auto pick = [](RedFight& f, std::vector<Card*> k) { CHECK(f.c->choice.open); f.c->choice.picked = k; f.c->choice.answered = true; f.c->settle(); };
    { RedFight f; CHECK(f.play("Swift Strike")); CHECK(f.lost() == 7); }
    { RedFight f; size_t h = f.c->hand.size(); CHECK(f.play("Flash of Steel")); CHECK(f.lost() == 3 && f.c->hand.size() == h + 1); }
    { RedFight f; CHECK(f.play("Dramatic Entrance")); CHECK(f.lost() == 8); }
    { RedFight f; f.c->player.currentHealth = 50; CHECK(f.play("Bandage Up")); CHECK(f.c->player.currentHealth == 54); }
    { RedFight f; CHECK(f.play("Dark Shackles")); CHECK(f.m->powerAmount("Strength") == -9 && f.m->powerAmount("Shackled") == 9);
      f.c->endTurn(); f.c->settle(); CHECK(f.m->powerAmount("Strength") == 0 && !f.m->hasPower("Shackled")); }
    { RedFight f; CHECK(f.play("Blind")); CHECK(f.m->powerAmount("Weakened") == 2); }
    { RedFight f; CHECK(f.play("Trip")); CHECK(f.m->powerAmount("Vulnerable") == 2); }
    { RedFight f; CHECK(f.play("Panacea")); CHECK(f.c->player.powerAmount("Artifact") == 1); }
    { RedFight f; CHECK(f.play("Good Instincts")); CHECK(f.c->player.currentBlock == 6); }
    { RedFight f; CHECK(f.play("PanicButton")); CHECK(f.c->player.currentBlock == 30 && f.c->player.hasPower("NoBlockPower"));
      CHECK(f.play("Defend_R")); CHECK(f.c->player.currentBlock == 30); }
    { RedFight f; size_t h = f.c->hand.size(); CHECK(f.play("Master of Strategy")); CHECK(f.c->hand.size() == h + 3); }
    { RedFight f; f.m->currentHealth = 10; int g = f.c->player.gold; CHECK(f.play("HandOfGreed")); CHECK(f.c->player.gold == g + 20); }
    { RedFight f; int g = f.c->player.gold; CHECK(f.play("HandOfGreed")); CHECK(f.lost() == 20 && f.c->player.gold == g); }
    { RedFight f; int dp = (int)f.c->drawPile.size(); CHECK(f.play("Mind Blast")); CHECK(f.lost() == dp); }
    { RedFight f; int hp = f.c->player.currentHealth; CHECK(f.play("J.A.X.")); CHECK(f.c->player.currentHealth == hp - 3 && f.c->player.powerAmount("Strength") == 2); }
    { RedFight f; f.c->player.currentHealth = 50; CHECK(f.play("Bite")); CHECK(f.lost() == 7 && f.c->player.currentHealth == 52); }
    { RedFight f; CHECK(f.play("Ghostly")); CHECK(f.c->player.hasPower("IntangiblePlayer")); }
    { RedFight f; f.give("Strike_R"); CHECK(f.play("Apotheosis")); for (auto* k : f.c->hand) CHECK(!k->canUpgrade()); for (auto* k : f.c->drawPile) CHECK(!k->canUpgrade()); }
    { RedFight f; int dp = (int)f.c->drawPile.size(); CHECK(f.play("Chrysalis")); CHECK((int)f.c->drawPile.size() == dp + 3);
      int free = 0; for (auto* k : f.c->drawPile) if (k->type == CardType::Skill && k->def->color == CardColor::Red && k->cost == 0) free++; CHECK(free >= 3); }
    { RedFight f; int dp = (int)f.c->drawPile.size(); CHECK(f.play("Metamorphosis")); CHECK((int)f.c->drawPile.size() == dp + 3); }
    { RedFight f; f.c->hand.clear(); Card* b = f.give("Bash"); CHECK(f.play("Enlightenment")); CHECK(b->costForTurn == 1 && b->cost == 2); }
    { RedFight f; f.c->hand.clear(); Card* b = f.give("Bash"); CHECK(f.play("Enlightenment", 1)); CHECK(b->costForTurn == 1 && b->cost == 1); }
    { RedFight f; f.c->hand.clear(); Card* b = f.give("Bash"); CHECK(f.play("Madness")); CHECK(b->cost == 0 && b->costForTurn == 0); }
    { RedFight f; f.c->hand.clear(); Card* b = f.give("Bash"); CHECK(f.play("Forethought")); CHECK(f.c->drawPile.front() == b && b->freeToPlayOnce); }
    { RedFight f; f.c->hand.clear(); Card* s = f.give("Strike_R"); Card* d = f.give("Defend_R"); f.give("Bash"); CHECK(f.play("Purity"));
      pick(f, {s, d}); CHECK(countId(f.c->exhaustPile, "Strike_R") == 1 && countId(f.c->exhaustPile, "Defend_R") == 1); }
    { RedFight f; f.c->hand.clear(); Card* v[5]; for (Card*& k : v) k = f.give("Strike_R"); CHECK(f.play("Purity")); CHECK(f.c->choice.need == 3);   // no more than three
      pick(f, {v[0], v[1], v[2], v[3], v[4]}); CHECK(countId(f.c->exhaustPile, "Strike_R") == 3); }
    { RedFight f; f.c->hand.clear(); f.give("Strike_R"); size_t h = f.c->hand.size(); CHECK(f.play("Impatience")); CHECK(f.c->hand.size() == h); }
    { RedFight f; f.c->hand.clear(); size_t dp = f.c->drawPile.size(); CHECK(f.play("Impatience")); CHECK(f.c->hand.size() == 2 && f.c->drawPile.size() == dp - 2); }
    { RedFight f; f.c->hand.clear(); CHECK(f.play("Jack Of All Trades")); CHECK(f.c->hand.size() == 1 && f.c->hand[0]->def->color == CardColor::Colorless); }
    { RedFight f; f.c->hand.clear(); f.c->energy = 2; CHECK(f.play("Transmutation")); CHECK(f.c->hand.size() == 2 && f.c->energy == 0);
      for (auto* k : f.c->hand) CHECK(k->def->color == CardColor::Colorless && k->costForTurn == 0); }
    { RedFight f; f.c->hand.clear(); int atk = 0; for (auto* k : f.c->drawPile) if (k->type == CardType::Attack) atk++;
      CHECK(f.play("Violence")); CHECK((int)f.c->hand.size() == std::min(3, atk)); for (auto* k : f.c->hand) CHECK(k->type == CardType::Attack); }
    { RedFight f; f.c->hand.clear(); CHECK(f.play("Secret Weapon")); if (f.c->choice.open) pick(f, {f.c->choice.from[0]});
      CHECK(f.c->hand.size() == 1 && f.c->hand[0]->type == CardType::Attack); }
    { RedFight f; for (auto* k : f.c->drawPile) k->type = CardType::Attack; Card* t = f.give("Secret Technique"); CHECK(!t->canUse(*f.c, f.m)); }
    { RedFight f; f.c->hand.clear(); f.give("Strike_R"); CHECK(f.play("Thinking Ahead")); CHECK(f.c->choice.open); pick(f, {f.c->hand[0]}); CHECK(f.c->hand.size() == 2); }
    { RedFight f; CHECK(f.play("Sadistic Nature")); CHECK(f.play("Trip")); CHECK(f.lost() == 5); }
    { RedFight f; CHECK(f.play("Panache")); for (int i = 0; i < 4; i++) CHECK(f.play("Defend_R")); CHECK(f.lost() == 0);
      CHECK(f.play("Defend_R")); CHECK(f.lost() == 10); }   // Panache itself is played before the power exists
    { RedFight f; CHECK(f.play("The Bomb")); for (int t = 0; t < 3; t++) { int before = f.lost(); f.m->currentBlock = 0; f.c->endTurn(); f.c->settle(); if (t < 2) CHECK(f.lost() == before); }
      CHECK(f.lost() == 40); }
    { RedFight f; CHECK(f.play("Magnetism")); f.c->hand.clear(); f.c->endTurn(); f.c->settle(); int cl = 0; for (auto* k : f.c->hand) if (k->def->color == CardColor::Colorless) cl++; CHECK(cl == 1); }
    std::printf("colorless cards ok\n");
}

static void redCardTests() {
    using namespace sts;
    registerRedCards(); registerColorlessCards(); registerGreenCards(); registerBlueCards(); registerPurpleCards();
    // Every red attack has a use(): a card that does nothing when played is the bug this guards.
    for (int i = 0; i < kCardDefCount; i++) {
        const CardDef& d = kCardDefs[i];
        if (d.color == CardColor::Red && d.type == CardType::Attack && !findCardUse(d.id)) { std::printf("no use(): %s\n", d.id); CHECK(false); }
    }
    { RedFight f; CHECK(f.play("Twin Strike")); CHECK(f.lost() == 10); }
    { // the curses autoplayed at the end of the turn: Decay 2, Regret the hand's size (7 with both), Doubt 1 Weak
      RedFight a, b; b.give("Decay"); b.give("Regret");
      a.c->endTurn(); a.c->settle(); b.c->endTurn(); b.c->settle();
      CHECK(a.c->player.currentHealth - b.c->player.currentHealth == 2 + 7);
      RedFight d; d.give("Doubt"); d.c->endTurn(); d.c->settle(); CHECK(d.c->player.powerAmount("Weakened") == 1);
      RedFight p; p.give("Pain"); int hp = p.c->player.currentHealth; CHECK(p.play("Strike_R")); CHECK(p.c->player.currentHealth == hp - 1);
      RedFight n; n.give("Normality"); for (int i = 0; i < 3; i++) CHECK(n.play("Strike_R")); CHECK(!n.play("Strike_R")); }
    { RedFight f; CHECK(f.play("Clothesline")); CHECK(f.lost() == 12 && f.m->powerAmount("Weakened") == 2); }
    { RedFight f; CHECK(f.play("Uppercut")); CHECK(f.lost() == 13 && f.m->powerAmount("Weakened") == 1 && f.m->powerAmount("Vulnerable") == 1); }
    { RedFight f; CHECK(f.play("Thunderclap")); CHECK(f.lost() == 4 && f.m->powerAmount("Vulnerable") == 1); }
    { RedFight f; CHECK(f.play("Anger")); CHECK(f.lost() == 6 && countId(f.c->discardPile, "Anger") == 2); }
    { RedFight f; size_t h = f.c->hand.size(); CHECK(f.play("Pommel Strike")); CHECK(f.lost() == 9 && f.c->hand.size() == h + 1); }   // +Pommel, -Pommel, +1 drawn
    { RedFight f; CHECK(f.play("Iron Wave")); CHECK(f.lost() == 5 && f.c->player.currentBlock == 5); }
    { RedFight f; f.c->player.powers.push_back(makeStrength(&f.c->player, 2)); CHECK(f.play("Heavy Blade"));
      CHECK(f.lost() == 14 + 2 * 3 && f.c->player.powerAmount("Strength") == 2); }
    { RedFight f; int strikes = 1; for (auto* g : {&f.c->hand, &f.c->drawPile, &f.c->discardPile}) strikes += countId(*g, "Strike_R");
      CHECK(f.play("Perfected Strike")); CHECK(f.lost() == 6 + 2 * strikes); }
    { RedFight f; f.c->player.currentBlock = 7; CHECK(f.play("Body Slam")); CHECK(f.lost() == 7); }
    { RedFight f; int hp = f.c->player.currentHealth; CHECK(f.play("Hemokinesis")); CHECK(f.lost() == 15 && f.c->player.currentHealth == hp - 2); }
    { RedFight f; CHECK(f.play("Wild Strike")); CHECK(f.lost() == 12 && countId(f.c->drawPile, "Wound") == 1); }
    { RedFight f; CHECK(f.play("Reckless Charge")); CHECK(f.lost() == 7 && countId(f.c->drawPile, "Dazed") == 1); }
    { RedFight f; CHECK(f.play("Pummel")); CHECK(f.lost() == 2 * 4); }
    { RedFight f; Card* k = f.give("Rampage"); CHECK(f.c->play((int)f.c->hand.size() - 1, f.m)); CHECK(f.lost() == 8 && k->baseDamage == 13);
      f.c->hand.push_back(k); auto it = std::find(f.c->discardPile.begin(), f.c->discardPile.end(), k); if (it != f.c->discardPile.end()) f.c->discardPile.erase(it);
      CHECK(f.c->play((int)f.c->hand.size() - 1, f.m)); CHECK(f.lost() == 8 + 13); }
    { RedFight f; CHECK(f.play("Sword Boomerang")); CHECK(f.lost() == 3 * 3); }
    { RedFight f; f.c->energy = 3; CHECK(f.play("Whirlwind")); CHECK(f.lost() == 5 * 3 && f.c->energy == 0); }
    { RedFight f; f.give("Defend_R"); f.give("Clash"); CHECK(!f.c->hand.back()->canUse(*f.c, f.m)); }
    { RedFight f; f.c->hand.clear(); Card* k = f.give("Clash"); CHECK(k->canUse(*f.c, f.m)); CHECK(f.c->play(0, f.m)); CHECK(f.lost() == 14); }
    { RedFight f; Card* k = f.give("Blood for Blood"); CHECK(k->costForTurn == 4);
      DamageInfo hit(f.m, 3); f.c->player.damage(*f.c, hit); f.c->settle(); CHECK(k->costForTurn == 3 && k->cost == 3); }
    { RedFight f; f.m->powers.push_back(makeVulnerable(*f.c, f.m, 2, false)); size_t h = f.c->hand.size(); f.c->energy = 5;
      CHECK(f.play("Dropkick")); CHECK(f.lost() == 7 && f.c->energy == 5 - 1 + 1 && f.c->hand.size() == h + 1); }
    { RedFight f; f.m->currentHealth = 5; int mx = f.c->player.maxHealth; CHECK(f.play("Feed")); CHECK(f.c->player.maxHealth == mx + 3); }
    { RedFight f; int n = (int)f.c->hand.size(); CHECK(f.play("Fiend Fire")); CHECK(f.lost() == 7 * n && f.c->hand.empty() && (int)f.c->exhaustPile.size() == n + 1); }
    { RedFight f; f.give("Defend_R"); int atk = 0; for (auto* k : f.c->hand) if (k->type == CardType::Attack) atk++;
      CHECK(f.play("Sever Soul")); CHECK(f.lost() == 16 && (int)f.c->hand.size() == atk); }
    { RedFight f; CHECK(f.play("Searing Blow")); CHECK(f.lost() == 12); }
    { RedFight f; CHECK(f.play("Cleave")); CHECK(f.lost() == 8); }
    { RedFight f; CHECK(f.play("Immolate")); CHECK(f.lost() == 21 && countId(f.c->discardPile, "Burn") == 1); }
    { RedFight f; f.c->player.currentHealth = 50; CHECK(f.play("Reaper")); CHECK(f.lost() == 4 && f.c->player.currentHealth == 54); }
    { RedFight f; CHECK(f.play("Carnage")); CHECK(f.lost() == 20); }
    { RedFight f; CHECK(f.play("Bludgeon")); CHECK(f.lost() == 32); }
    std::printf("red attacks ok\n");
    // Every red skill and power has a use() too.
    for (int i = 0; i < kCardDefCount; i++) {
        const CardDef& d = kCardDefs[i];
        if (d.color == CardColor::Red && (d.type == CardType::Skill || d.type == CardType::Power) && !findCardUse(d.id)) { std::printf("no use(): %s\n", d.id); CHECK(false); }
    }
    auto pick = [](RedFight& f, Card* k) { CHECK(f.c->choice.open); f.c->choice.picked = {k}; f.c->choice.answered = true; f.c->settle(); };
    { RedFight f; CHECK(f.play("Shrug It Off")); CHECK(f.c->player.currentBlock == 8); }
    { RedFight f; CHECK(f.play("Flex")); CHECK(f.c->player.powerAmount("Strength") == 2); f.c->endTurn(); f.c->settle(); CHECK(f.c->player.powerAmount("Strength") == 0); }
    { RedFight f; CHECK(f.play("Inflame")); CHECK(f.c->player.powerAmount("Strength") == 2); }
    { RedFight f; CHECK(f.play("Disarm")); CHECK(f.m->powerAmount("Strength") == -2); }
    { RedFight f; int e = f.c->energy; CHECK(f.play("Seeing Red")); CHECK(f.c->energy == e - 1 + 2); }
    { RedFight f; int hp = f.c->player.currentHealth, e = f.c->energy; CHECK(f.play("Bloodletting")); CHECK(f.c->player.currentHealth == hp - 3 && f.c->energy == e + 2); }
    { RedFight f; CHECK(f.play("Power Through")); CHECK(countId(f.c->hand, "Wound") == 2 && f.c->player.currentBlock == 15); }
    { RedFight f; f.c->player.currentBlock = 6; CHECK(f.play("Entrench")); CHECK(f.c->player.currentBlock == 12); }
    { RedFight f; f.give("Defend_R"); int non = 0; for (auto* k : f.c->hand) if (k->type != CardType::Attack) non++;
      CHECK(f.play("Second Wind")); CHECK(f.c->player.currentBlock == 5 * non); }
    { RedFight f; f.c->hand.clear(); f.give("Strike_R"); Card* d = f.give("Defend_R"); CHECK(f.play("Burning Pact"));
      pick(f, d); CHECK(countId(f.c->exhaustPile, "Defend_R") == 1); }
    { RedFight f; f.c->hand.clear(); Card* s = f.give("Strike_R"); f.give("Defend_R"); CHECK(f.play("Armaments")); pick(f, s); CHECK(s->upgraded && f.c->player.currentBlock == 5); }
    { RedFight f; CHECK(f.play("Armaments", 1)); for (auto* k : f.c->hand) CHECK(!k->canUpgrade()); }
    { RedFight f; f.c->hand.clear(); f.give("Strike_R"); Card* b = f.give("Bash"); f.give("Defend_R"); CHECK(f.play("Dual Wield")); pick(f, b); CHECK(countId(f.c->hand, "Bash") == 2); }
    { RedFight f; f.c->hand.clear(); f.give("Strike_R"); Card* d = f.give("Defend_R"); CHECK(f.play("Warcry")); CHECK(f.c->choice.open);
      pick(f, d); CHECK(f.c->drawPile.back() == d); }
    { RedFight f; CHECK(f.play("Feel No Pain")); CHECK(f.play("True Grit")); CHECK(f.c->player.currentBlock == 7 + 3); }
    { RedFight f; CHECK(f.play("Dark Embrace")); f.c->hand.clear(); f.give("Strike_R"); CHECK(f.play("True Grit")); CHECK(f.c->hand.size() == 1); }
    { RedFight f; CHECK(f.play("Sentinel")); f.c->energy = 0; f.c->hand.clear(); f.give("Sentinel"); CHECK(f.c->play(0, f.m) == false);
      f.c->energy = 1; CHECK(f.play("Corruption") == false); f.c->energy = 3; CHECK(f.play("Corruption"));
      f.c->hand.clear(); f.give("Sentinel"); f.give("Strike_R"); f.c->hand[0]->setCostForTurn(-9); CHECK(f.c->play(0, f.m)); CHECK(f.c->energy == 2); }   // Sentinel exhausted by Corruption: +2
    { RedFight f; CHECK(f.play("Double Tap")); CHECK(f.play("Strike_R")); CHECK(f.lost() == 12 && !f.c->player.hasPower("Double Tap")); }
    { RedFight f; CHECK(f.play("Rage")); CHECK(f.play("Strike_R")); CHECK(f.c->player.currentBlock == 3); }
    { RedFight f; CHECK(f.play("Juggernaut")); CHECK(f.play("Defend_R")); CHECK(f.lost() == 5); }
    { RedFight f; CHECK(f.play("Rupture")); CHECK(f.play("Bloodletting")); CHECK(f.c->player.powerAmount("Strength") == 1); }
    { RedFight f; CHECK(f.play("Flame Barrier")); CHECK(f.c->player.currentBlock == 12 && f.c->player.powerAmount("Flame Barrier") == 4); }
    { RedFight f; CHECK(f.play("Inflame")); CHECK(f.play("Limit Break")); CHECK(f.c->player.powerAmount("Strength") == 4); }
    { RedFight f; CHECK(f.play("Spot Weakness")); bool atk = f.m->move.baseDamage >= 0; CHECK(f.c->player.powerAmount("Strength") == (atk ? 3 : 0)); }
    { RedFight f; CHECK(f.play("Shockwave")); CHECK(f.m->powerAmount("Weakened") == 3 && f.m->powerAmount("Vulnerable") == 3); }
    { RedFight f; CHECK(f.play("Intimidate")); CHECK(f.m->powerAmount("Weakened") == 1); }
    { RedFight f; CHECK(f.play("Barricade")); f.c->player.currentBlock = 9; f.c->endTurn(); f.c->settle(); CHECK(f.c->player.currentBlock >= 0 && f.c->player.hasPower("Barricade")); }
    { RedFight f; CHECK(f.play("Metallicize")); f.c->endTurn(); f.c->settle(); CHECK(f.c->player.hasPower("Metallicize")); }
    { RedFight f; CHECK(f.play("Demon Form")); f.c->endTurn(); f.c->settle(); CHECK(f.c->player.powerAmount("Strength") == 2); }
    { RedFight f; CHECK(f.play("Berserk")); CHECK(f.c->player.powerAmount("Vulnerable") == 2); f.c->endTurn(); f.c->settle(); CHECK(f.c->energy == 4); }
    { RedFight f; CHECK(f.play("Battle Trance")); CHECK(f.c->player.hasPower("No Draw")); size_t h = f.c->hand.size(); CHECK(f.play("Shrug It Off")); CHECK(f.c->hand.size() == h); }
    { RedFight f; CHECK(f.play("Combust")); int hp = f.c->player.currentHealth; f.c->endTurn(); f.c->settle(); CHECK(f.lost() >= 5 && f.c->player.currentHealth <= hp - 1); }
    { RedFight f; CHECK(f.play("Infernal Blade")); CHECK(f.c->hand.back()->type == CardType::Attack && f.c->hand.back()->costForTurn == 0); }
    { RedFight f; CHECK(f.play("Offering")); CHECK(f.c->player.currentHealth == f.c->player.maxHealth - 6); }
    { RedFight f; f.c->exhaustPile.clear(); Card* a = f.c->makeCard(findCardDef("Bash")); f.c->exhaustPile.push_back(a); CHECK(f.play("Exhume")); CHECK(f.c->hand.back() == a); }
    { RedFight f; size_t d = f.c->drawPile.size(); CHECK(f.play("Havoc")); CHECK(f.c->drawPile.size() == d - 1 && f.c->exhaustPile.size() >= 1); }
    std::printf("red skills and powers ok\n");
}
#endif

// UnlockTracker, GameOverScreen's bar, DeathScreen's character order, the filtered pools and the first bosses
static std::set<std::string> g_seenBosses;
static bool seenBoss(const char* k) { return g_seenBosses.count(k) > 0; }
static void unlockTests() {
    using namespace sts;
    // every item exists, once, in its own class's colour (relics: shared or its own) and in a pool
    std::set<std::string> all;
    for (int c = 0; c < kClassCount; c++) {
        CHECK(!unlockBundle((PlayerClass)c, 5) && !unlockBundle((PlayerClass)c, -1));
        for (int l = 0; l < kUnlockLevels; l++) for (int i = 0; i < kUnlockBundleSize; i++) {
            const UnlockItem& u = unlockBundle((PlayerClass)c, l)[i];
            CHECK(u.relic == unlockBundle((PlayerClass)c, l)[0].relic);
            CHECK(all.insert(u.id).second);
            const CharacterDef& ch = characterDef((PlayerClass)c);
            if (u.relic) { const RelicDef* d = findRelicDef(u.id); CHECK(d); if (d) CHECK(d->color == RelicColor::Shared || d->color == ch.relicColor); }
            else { const CardDef* d = findCardDef(u.id); CHECK(d); if (d) CHECK(d->color == ch.color && d->rarity != CardRarity::Basic); }
        }
    }
    CHECK(all.size() == 60);
    // the ramp and addScore
    { UnlockProgress p; const int want[] = {750, 1000, 1500, 2000, 2500}; for (int w : want) { p.cost = incrementUnlockRamp(p.cost); CHECK(p.cost == w); } }
    { UnlockProgress p; addUnlockScore(p, 299); CHECK(p.level == 0 && p.progress == 299 && p.cost == 300);
      addUnlockScore(p, 1); CHECK(p.level == 1 && p.progress == 0 && p.cost == 750);
      addUnlockScore(p, 5000); CHECK(p.level == 2 && p.cost == 1000 && p.progress == 999); }
    // the bar ends where addScore does, with one level at most and its bundle
    for (int lvl = 0; lvl < 5; lvl++) for (int start : {0, 120, 299}) for (int score : {0, 1, 180, 181, 700, 1000, 4000}) {
        UnlockProgress p; for (int i = 0; i < lvl; i++) { p.level++; p.cost = incrementUnlockRamp(p.cost); }
        p.progress = start; UnlockBar b; b.begin(p, score);
        int ups = 0, whirs = 0; for (int f = 0; f < 60 * 8; f++) { int e = b.tick(1 / 60.0f); ups += (e & UnlockBar::LevelUp) != 0; whirs += (e & UnlockBar::PlayWhir) != 0; CHECK(b.percent >= 0 && b.percent <= 1.0001f); }
        const UnlockProgress before = p; addUnlockScore(p, score);
        CHECK(b.level == p.level && ups == p.level - before.level && (b.bundle >= 0) == (ups == 1) && (ups == 0 || b.bundle == before.level));
        if (p.level < 5) { CHECK(b.cost == p.cost); CHECK(std::fabs(b.progress - p.progress) < 1.01f); } else CHECK(b.percent > 0.999f);
        CHECK(whirs == (score == 0 ? 0 : ups && p.level < 5 ? 2 : 1));
    }
    { UnlockProgress p; p.level = 5; UnlockBar b; b.begin(p, 900); CHECK(b.maxLevel && b.bundle == -1 && b.tick(1) == 0); }
    // characters
    { bool lk[4] = {false, true, true, true};
      CHECK(nextCharacterUnlock(lk, PlayerClass::Ironclad, false, false) == 1);
      lk[1] = false; CHECK(nextCharacterUnlock(lk, PlayerClass::Ironclad, true, false) == -1 && nextCharacterUnlock(lk, PlayerClass::Silent, false, false) == 2);
      lk[2] = false; CHECK(nextCharacterUnlock(lk, PlayerClass::Silent, true, true) == -1 && nextCharacterUnlock(lk, PlayerClass::Silent, false, false) == -1);
      CHECK(nextCharacterUnlock(lk, PlayerClass::Defect, true, false) == 3);
      lk[3] = false; CHECK(nextCharacterUnlock(lk, PlayerClass::Defect, true, false) == -1); }
    // pools: 9 / 9 / 9 / 9 cards fewer at level 0, the relics gone for every class; back again with everything unlocked
    const int none[4] = {0, 0, 0, 0};
    for (auto col : {CardColor::Red, CardColor::Green, CardColor::Blue, CardColor::Purple}) {
        unlockEverything(); CardPools a, b; buildCardPools(a, col); const size_t src = sourceCardPools(col).common.size();
        setUnlockLevels(none); buildCardPools(b, col);
        CHECK(a.common.size() + a.uncommon.size() + a.rare.size() == b.common.size() + b.uncommon.size() + b.rare.size() + 9);
        CHECK(sourceCardPools(col).common.size() == b.common.size() && src == a.common.size());
        for (auto* v : {&b.common, &b.uncommon, &b.rare}) for (auto* d : *v) CHECK(!isCardLocked(d->id));
    }
    for (auto col : {RelicColor::Red, RelicColor::Green, RelicColor::Blue, RelicColor::Purple}) {
        unlockEverything(); RelicPools a, b; StsRandom r1(5LL), r2(5LL); initRelicPools(a, col, r1);
        setUnlockLevels(none); initRelicPools(b, col, r2);
        CHECK(r1.counter == r2.counter);                    // as many draws: seeds keep their other streams
        size_t na = 0, nb = 0; for (auto t : {RelicTier::Common, RelicTier::Uncommon, RelicTier::Rare, RelicTier::Shop, RelicTier::Boss}) {
            na += a.pool(t)->size(); nb += b.pool(t)->size(); CHECK(!b.pool(t)->empty()); for (auto* d : *b.pool(t)) CHECK(!isRelicLocked(d->id)); }
        CHECK(nb < na);
    }
    { const int lv[4] = {1, 0, 0, 0}; setUnlockLevels(lv); CHECK(!isCardLocked("Heavy Blade") && isRelicLocked("Omamori") && isCardLocked("Bane") && !isCardLocked("Strike_R") && !isRelicLocked("Burning Blood")); }
    unlockEverything(); CHECK(!isCardLocked("Bane") && !isRelicLocked("Omamori"));
    // bosses: the first unmet one, no draw; all met: the shuffle
    for (int act = 1; act <= 3; act++) {
        g_seenBosses.clear(); StsRandom r(9LL);
        for (int i = 0; i < 3; i++) { auto l = initializeActBoss(act, r, seenBoss); CHECK(l.size() == 2 && l[0] == actBossKeys(act)[i].boss && l[0] == l[1] && r.counter == 0); CHECK(bossSeenKey(l[0].c_str())); g_seenBosses.insert(bossSeenKey(l[0].c_str())); }
        StsRandom q(9LL); CHECK(initializeActBoss(act, r, seenBoss) == initializeActBoss(act, q) && r.counter == 1);
    }
    CHECK(!bossSeenKey("Cultist"));
}
int main() {
    using namespace sts;
    std::setvbuf(stdout, nullptr, _IONBF, 0);   // a crash still shows the last section that passed
    unlockTests();
    historyTests();
    // Determinism: same seed, same stream.
    { StsRandom a(1234567890123LL), b(1234567890123LL);
      for (int i = 0; i < 1000; i++) CHECK(a.random(99) == b.random(99));
      CHECK(a.counter == 1000); }
    // The counter-replay constructor ends with counter == requested count.
    { StsRandom r(42LL, 17); CHECK(r.counter == 17); }
    // random(range) is inclusive on both ends and stays in bounds.
    { StsRandom r(7LL); bool lo = false, hi = false;
      for (int i = 0; i < 20000; i++) { int v = r.random(5); CHECK(v >= 0 && v <= 5); lo |= v == 0; hi |= v == 5; }
      CHECK(lo && hi); }
    // Seed 0 is remapped like libGDX (Long.MIN_VALUE), so it must not be a dead all-zero state.
    { XS128 z(0); CHECK(z.state0() != 0 || z.state1() != 0); }
    // setCounter burns draws up to the target and never goes backwards.
    { StsRandom r(5LL); r.setCounter(10); CHECK(r.counter == 10); r.setCounter(3); CHECK(r.counter == 10); }

    goldenRandom();
    goldenMap();
#ifdef HAVE_CARD_DEFS
    cardDefTests();
    goldenMonsters();
    goldenCityMonsters();
    relicTests();
    seedTests();
    goldenRelics();
    goldenRooms();
    combatTests();
    redCardTests();
    colorlessCardTests();
    greenCardTests();
    blueCardTests();
    purpleCardTests();
    achievementTests();
    rewardTests();
    prismaticTests();
    endingTests();
    modTests();
    {   // calcScore(victory): Light Speed / Speedster by the clock, Highlander (no non-basic id twice), Pauper (no rare)
        RunTally t; t.floorNum = 51;
        std::vector<RewardCard> deck = {{findCardDef("Strike_R"), false}, {findCardDef("Strike_R"), false}, {findCardDef("Bash"), false},
                                        {findCardDef("Inflame"), false}, {findCardDef("Anger"), false}};
        Score d = calcScore(t, deck, 3, false, 0);
        CHECK(!d.lightSpeed && !d.speedster && !d.highlander && !d.pauper);
        Score v = calcScore(t, deck, 3, false, 0, true, 2000);
        CHECK(v.lightSpeed && !v.speedster && v.highlander && v.pauper && v.total == d.total + 50 + 100 + 50);
        Score w = calcScore(t, deck, 3, false, 0, true, 3000);
        CHECK(!w.lightSpeed && w.speedster);
        deck.push_back({findCardDef("Anger"), false}); deck.push_back({findCardDef("Offering"), false});
        Score x = calcScore(t, deck, 3, false, 0, true, 9000);
        CHECK(!x.speedster && !x.lightSpeed && !x.highlander && !x.pauper && x.total == calcScore(t, deck, 3, false, 0).total);
    }
#else
    std::printf("SKIP card defs (run tools/gen_cards.py ... src/content/cards.gen.cpp)\n");
#endif
    std::printf(fails ? "%d FAILED\n" : "all core tests passed\n", fails);
    return fails ? 1 : 0;
}
