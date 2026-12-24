// The act's fight order: MonsterInfo (normalizeWeights, roll) and AbstractDungeon.populateMonsterList /
// populateFirstStrongEnemy, drawing from monsterRng exactly as the original does. Each dungeon's weighted lists and
// exclusions are content (src/content/encounters.cpp: generateExordiumMonsters).
// No 3DS or rendering headers: src/core builds on the PC for tests.
#pragma once
#include "core/jrandom.h"
#include <string>
#include <vector>

namespace sts {

struct MonsterInfo { const char* name; float weight; };

// Collections.sort by weight (stable, ascending), then each weight divided by their float sum.
void normalizeWeights(std::vector<MonsterInfo>& list);
// The first whose running float sum of weights passes roll ("ERROR" if none, as the original).
const char* rollMonster(const std::vector<MonsterInfo>& list, float roll);

struct MonsterLists {
    std::vector<std::string> monsters;   // AbstractDungeon.monsterList: weak ones, then strong ones
    std::vector<std::string> elites;     // eliteMonsterList
};

// Rolls until a name not in exclusions comes up, appended to monsters.
void populateFirstStrongEnemy(MonsterLists& out, const std::vector<MonsterInfo>& list, const std::vector<std::string>& exclusions, StsRandom& rng);
// Appends count rolls: elites never repeat the last one; monsters never repeat either of the last two.
void populateMonsterList(MonsterLists& out, const std::vector<MonsterInfo>& list, int count, bool elites, StsRandom& rng);

} // namespace sts
