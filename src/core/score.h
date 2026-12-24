#pragma once
// GameOverScreen.calcScore / checkScoreBonus: a death, or a victory (the Spire Heart's room after The Beyond's boss:
// Speedster, Light Speed, Highlander and Pauper can apply; the Heart's 250 in The Ending: heartbreaker), and Ascension's
// 5% a level of the points before the bonuses.
#include <vector>
#include "core/rewards.h"

// CardCrawlGame's run counters, kept by the run layer.
struct RunTally {
    int floorNum = 0;          // AbstractDungeon.floorNum
    int monstersSlain = 0;     // AbstractRoom.endBattle: a MonsterRoom won with no monster escaped
    int elites1Slain = 0;      // a MonsterRoomElite won in Exordium
    int elites2Slain = 0;      // ... in The City
    int elites3Slain = 0;      // ... in The Beyond
    int bossCount = 0;         // AbstractDungeon.bossCount
    int champion = 0;          // an elite won with no damage taken (other than HP loss), not smoked
    int perfect = 0;           // a boss won with no damage taken (onBossVictoryLogic)
    bool overkill = false;     // 99+ damage in one hit on a monster
    bool combo = false;        // 20+ cards played in a turn
    int goldGained = 0;        // AbstractPlayer.gainGold (not with Ectoplasm)
    int mysteryMachine = 0;    // ? rooms entered from the map
};

struct Score {
    int floorPoints = 0, monsterPoints = 0, elite1Points = 0, elite2Points = 0, elite3Points = 0, bossPoints = 0;
    bool poopy = false, shiny = false, library = false, encyclopedia = false, wellFed = false, stuffed = false;
    bool curses = false, moneyMoney = false, rainingMoney = false, iLikeGold = false, mysteryMachine = false;
    bool speedster = false, lightSpeed = false, highlander = false, pauper = false, heartbreaker = false;   // victory only
    int fullSet = 0;           // CardGroup.fullSetCheck: non-basic ids held 4+ times
    int ascension = 0;         // ascensionPoints
    int total = 0;
};

// deck: the master deck; maxHpGain: maxHealth - startingMaxHP.
// victory: checkScoreBonus(true); playtime: CardCrawlGame.playtime, seconds.
Score calcScore(const RunTally& t, const std::vector<sts::RewardCard>& deck, int relicCount, bool spiritPoop, int maxHpGain,
                bool victory = false, long playtime = 0, bool theEnding = false, int ascension = 0);
