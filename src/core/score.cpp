#include "core/score.h"
#include <cmath>
#include <cstring>
#include <map>
#include <string>
using namespace sts;

Score calcScore(const RunTally& t, const std::vector<sts::RewardCard>& deck, int relicCount, bool spiritPoop, int maxHpGain,
                bool victory, long playtime, bool theEnding, int ascension) {
    Score s;
    s.floorPoints = t.floorNum * 5;
    s.monsterPoints = t.monstersSlain * 2;
    s.elite1Points = t.elites1Slain * 10;
    s.elite2Points = t.elites2Slain * 20;
    s.elite3Points = t.elites3Slain * 30;
    for (int i = 0, mult = 50; i < t.bossCount; i++, mult += 50) s.bossPoints += mult;
    int tmp = s.floorPoints + s.monsterPoints + s.elite1Points + s.elite2Points + s.elite3Points + s.bossPoints;
    tmp += t.champion * 25;
    tmp += t.perfect >= 3 ? 200 : t.perfect * 50;
    if (t.overkill) tmp += 25;
    if (t.combo) tmp += 25;
    if (ascension > 0) { s.ascension = (int)std::floor(tmp * (0.05f * ascension) + 0.5f); tmp += s.ascension; }   // MathUtils.round
    // checkScoreBonus(false)
    int points = 0;
    if (spiritPoop) { s.poopy = true; points--; }
    std::map<std::string, int> counts; int curses = 0;
    for (const sts::RewardCard& c : deck) {
        if (!c.def) continue;
        if (c.def->rarity != CardRarity::Basic) counts[c.def->id]++;
        if (c.def->type == CardType::Curse) curses++;
    }
    for (auto& e : counts) if (e.second >= 4) s.fullSet++;
    points += 25 * s.fullSet;
    if (relicCount >= 25) { s.shiny = true; points += 50; }
    if (deck.size() >= 50) { s.encyclopedia = true; points += 50; }
    else if (deck.size() >= 35) { s.library = true; points += 25; }
    if (maxHpGain >= 30) { s.stuffed = true; points += 50; }
    else if (maxHpGain >= 15) { s.wellFed = true; points += 25; }
    if (curses >= 5) { s.curses = true; points += 100; }
    if (t.goldGained >= 3000) { s.iLikeGold = true; points += 75; }
    else if (t.goldGained >= 2000) { s.rainingMoney = true; points += 50; }
    else if (t.goldGained >= 1000) { s.moneyMoney = true; points += 25; }
    if (t.mysteryMachine >= 15) { s.mysteryMachine = true; points += 25; }
    if (victory) {
        if (playtime <= 2700) { s.lightSpeed = true; points += 50; }
        else if (playtime <= 3600) { s.speedster = true; points += 25; }
        int nonBasic = 0; bool rare = false;                      // highlanderCheck: no non-basic id twice
        for (const sts::RewardCard& c : deck) if (c.def) { if (c.def->rarity != CardRarity::Basic) nonBasic++; if (c.def->rarity == CardRarity::Rare) rare = true; }
        if ((int)counts.size() >= nonBasic) { s.highlander = true; points += 100; }
        if (!rare) { s.pauper = true; points += 50; }             // pauperCheck: no rare card
    }
    if (victory && theEnding) { s.heartbreaker = true; points += 250; }
    s.total = tmp + points;
    return s;
}
