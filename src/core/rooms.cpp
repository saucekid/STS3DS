#include "core/rooms.h"
#include <cmath>
#include "core/mods.h"

namespace sts {

ChestSize getRandomChest(StsRandom& rng, int smallChance, int mediumChance) {
    int roll = rng.random(0, 99);
    if (roll < smallChance) return ChestSize::Small;
    return roll < mediumChance + smallChance ? ChestSize::Medium : ChestSize::Large;
}

namespace {
struct ChestOdds { int common, uncommon, gold, goldAmt; };
ChestOdds odds(ChestSize s) {            // SmallChest / MediumChest / LargeChest constructors
    switch (s) {
    case ChestSize::Small:  return {75, 25, 50, 25};
    case ChestSize::Medium: return {35, 50, 35, 50};
    default:                return {0, 75, 50, 75};
    }
}
} // namespace

ChestRoll randomizeChestReward(ChestSize size, StsRandom& rng) {
    ChestOdds o = odds(size);
    ChestRoll r; r.size = size;
    int roll = rng.random(0, 99);
    r.gold = roll < o.gold;
    r.tier = roll < o.common ? RelicTier::Common : roll < o.uncommon + o.common ? RelicTier::Uncommon : RelicTier::Rare;
    return r;
}

int chestGold(ChestSize size, StsRandom& rng) {
    float amt = (float)odds(size).goldAmt;
    if (g_rules.daily) return (int)amt;                 // a Daily Climb: the exact amount
    float v = rng.randomF(amt * 0.9f, amt * 1.1f);
    return (int)std::floor(v + 0.5f);   // Math.round(float)
}

RoomResult rollEventRoom(EventChances& ch, StsRandom& eventRng, const EventRollContext& ctx) {
    float roll = eventRng.random();
    bool forceChest = false;
    if (ctx.tinyChestCounter && ++*ctx.tinyChestCounter == 4) { *ctx.tinyChestCounter = 0; forceChest = true; }
    // (int)(chance * 100.0F) on Java floats: the ramped chances are float sums, so keep them float
    const bool deadly = modOn(MOD_DEADLY_EVENTS), mimic = blight(BL_MIMIC) != nullptr;
    volatile float e100 = ch.elite * 100.0f;
    const int eliteSize = deadly && ctx.floorNum >= 6 ? (int)e100 : 0;
    volatile float m100 = ch.monster * 100.0f, s100 = ch.shop * 100.0f, t100 = ch.treasure * 100.0f;
    int monsterSize = (int)m100, shopSize = ctx.inShop ? 0 : (int)s100, treasureSize = (int)t100;
    RoomResult results[100];
    for (auto& r : results) r = RoomResult::Event;
    int fill = 0;
    auto fillRange = [&](int n, RoomResult v) {
        int from = fill < 99 ? fill : 99, to = fill + n < 100 ? fill + n : 100;
        for (int i = from; i < to; i++) results[i] = v;
    };
    if (deadly) for (int k = 0; k < 2; k++) { fillRange(eliteSize, RoomResult::Elite); fill += eliteSize; }   // twice, as decompiled
    fillRange(monsterSize, RoomResult::Monster); fill += monsterSize;
    fillRange(shopSize, RoomResult::Shop); fill += shopSize;
    fillRange(treasureSize, RoomResult::Treasure);
    volatile float r100 = roll * 100.0f;
    RoomResult choice = results[(int)r100];
    if (forceChest) choice = RoomResult::Treasure;
    if (choice == RoomResult::Elite) ch.elite = deadly ? 0.1f : 0.0f; else ch.elite += 0.1f;
    if (choice == RoomResult::Monster) { if (ctx.juzu) { choice = RoomResult::Event; if (ctx.juzuUsed) *ctx.juzuUsed = true; } ch.monster = 0.1f; }
    else ch.monster += 0.1f;
    if (choice == RoomResult::Shop) ch.shop = 0.03f; else ch.shop += 0.03f;
    if (mimic) {                                        // Mimic Infestation: a chest is an elite (with Juzu, an event)
        if (choice == RoomResult::Treasure) {
            if (ctx.juzu) { choice = RoomResult::Event; if (ctx.juzuUsed) *ctx.juzuUsed = true; } else choice = RoomResult::Elite;
            ch.treasure = 0.02f; if (deadly) ch.treasure += 0.02f;
        }
    } else if (choice == RoomResult::Treasure) ch.treasure = 0.02f;
    else { ch.treasure += 0.02f; if (deadly) ch.treasure += 0.02f; }
    return choice;
}

} // namespace sts
