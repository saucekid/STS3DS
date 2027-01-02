// UnlockTracker: what each character's runs have unlocked (five levels of three cards or relics, earned by score), the
// characters' own unlocks, and the end screen's progress bar (GameOverScreen). Rules only: the UI keeps the numbers in
// the profile's prefs and draws them. No 3DS headers: builds on the PC for tests.
#pragma once
#include <cstdint>
#include "core/character.h"

namespace sts {

constexpr int kUnlockLevels = 5, kUnlockBundleSize = 3, kStartingUnlockCost = 300;

struct UnlockItem { bool relic; const char* id; };
// getUnlockBundle: the three items a character gets on reaching level + 1; nullptr past the last
const UnlockItem* unlockBundle(PlayerClass c, int level);

// unlockProgress's keys for one character: UnlockLevel, Progress, CurrentCost
struct UnlockProgress { int level = 0, progress = 0, cost = kStartingUnlockCost; };
int incrementUnlockRamp(int cost);
void addUnlockScore(UnlockProgress& p, int score);          // UnlockTracker.addScore

// lockedCards / lockedRelics for the pools and the Compendium. Until setUnlockLevels is called nothing is locked. An
// item's level is its bundle's (retroactiveUnlock keeps the two the same in the original).
void setUnlockLevels(const int levels[kClassCount]);
void unlockEverything();                                    // Settings.treatEverythingAsUnlocked
bool isCardLocked(const char* id);
bool isRelicLocked(const char* id);
void bumpUnlockEpoch();
int unlockEpoch();                                          // changes whenever the locks do (cached pools rebuild)

// DeathScreen's order for a character's unlock at a run's end: the Silent after any run, the Defect after one with the
// Silent, the Watcher once the Defect is there and a Standard run was won (RUBY / EMERALD / SAPPHIRE), but not on the
// run that brought the Defect. locked: by PlayerClass. Returns the class, or -1.
int nextCharacterUnlock(const bool locked[kClassCount], PlayerClass played, bool wonBefore, bool defectThisRun);

// GameOverScreen's bar: calculateUnlockProgress at the start, animateProgressBar each frame.
struct UnlockBar {
    bool maxLevel = true, whir = false;                     // whir: UNLOCK_WHIR has started
    int score = 0, level = 0, cost = kStartingUnlockCost, nextCost = 0;
    float progress = 0, start = 0, target = 0, percent = 0, timer = 2;
    int bundle = -1;                                        // the level whose bundle this run unlocked, or -1
    enum Event { None = 0, PlayWhir = 1, LevelUp = 2, StopWhir = 4 };   // LevelUp: UnlockTextEffect
    void begin(const UnlockProgress& p, int score);
    int tick(float dt);                                     // Event bits
};

// Bosses met (bossSeenPref). An act's boss list before all three have been met is the first unmet one, in this order.
struct BossKey { const char* boss; const char* key; };
const BossKey* actBossKeys(int act);                        // three, in initializeBoss's order
const char* bossSeenKey(const char* boss);                  // the pref key of a boss's fight; nullptr if it is none

} // namespace sts
