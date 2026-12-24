// The rolls behind the non-combat rooms, ported draw for draw:
//  - AbstractDungeon.getRandomChest and AbstractChest.randomizeReward / open's gold (treasureRng),
//  - EventHelper.roll: what a `?` room turns out to be (eventRng, with chances that ramp per roll; Java floats).
// No 3DS or rendering headers: src/core builds on the PC for tests.
#pragma once
#include <cstdint>
#include "core/jrandom.h"
#include "core/relic.h"

namespace sts {

enum class ChestSize : uint8_t { Small, Medium, Large };
// getRandomChest: treasureRng 0-99 against the dungeon's chances (Exordium small 50, medium 33, else large).
ChestSize getRandomChest(StsRandom& treasureRng, int smallChance = 50, int mediumChance = 33);

struct ChestRoll { ChestSize size; bool gold = false; RelicTier tier = RelicTier::Common; };
// The chest's constructor (randomizeReward): one treasureRng 0-99 roll decides gold and the relic tier.
ChestRoll randomizeChestReward(ChestSize size, StsRandom& treasureRng);
// open(): the gold, Math.round(treasureRng.random(GOLD_AMT * 0.9, GOLD_AMT * 1.1)) (25 / 50 / 75).
int chestGold(ChestSize size, StsRandom& treasureRng);

enum class RoomResult : uint8_t { Event, Elite, Treasure, Shop, Monster };
struct EventChances {                    // EventHelper's statics, reset each act (resetProbabilities)
    float elite = 0.0f, monster = 0.1f, shop = 0.03f, treasure = 0.02f;
};
struct EventRollContext {
    bool inShop = false;                 // getCurrRoom() when rolling is the room being left
    int floorNum = 99;                   // DeadlyEvents: no elites before floor 6
    int* tinyChestCounter = nullptr;     // Tiny Chest's counter if owned: every 4th `?` is a chest
    bool juzu = false;                   // Juzu Bracelet: a monster result becomes an event
    bool* juzuUsed = nullptr;            // set when it did (its flash)
};
// EventHelper.roll, with DeadlyEvents and Mimic Infestation (core/mods.h).
RoomResult rollEventRoom(EventChances& ch, StsRandom& eventRng, const EventRollContext& ctx);

} // namespace sts
