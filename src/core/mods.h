// The rules a Daily Climb, a Custom run or Endless adds: ModHelper's modifiers (daily/mods), the Custom screen's own
// (CustomMod ids) and Endless's blights. The run's set is one global, as ModHelper.enabledMods and Settings.isDailyRun /
// isTrial / isEndless are in the original; the UI sets it as a run starts or continues.
// No 3DS or rendering headers: src/core builds on the PC for tests.
#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include "core/card.h"
#include "core/jrandom.h"

namespace sts {
enum class PlayerClass : uint8_t;

// In the order of tools/pack_proto.py's kRunMods (names, texts and icons)
enum Mod : int {
    MOD_SHINY, MOD_ALLSTAR, MOD_DRAFT, MOD_SEALED, MOD_INSANITY, MOD_HEIRLOOM, MOD_SPECIALIZED, MOD_CHIMERA, MOD_CURSED_RUN,          // starter
    MOD_DIVERSE, MOD_RED, MOD_GREEN, MOD_BLUE, MOD_PURPLE, MOD_COLORLESS, MOD_TIME_DILATION, MOD_VINTAGE, MOD_HOARDER, MOD_FLIGHT,
    MOD_UNCERTAIN, MOD_CHAOS,                                                                                                         // generic
    MOD_ELITE_SWARM, MOD_LETHALITY, MOD_NIGHT_TERRORS, MOD_BINARY, MOD_MIDAS, MOD_TERMINAL, MOD_DEADLY_EVENTS,                        // difficulty
    MOD_ENDLESS, MOD_THE_ENDING, MOD_BLIGHT_CHESTS, MOD_DAILY_MODS, MOD_SNECKO, MOD_INCEPTION, MOD_TRUE_FORM, MOD_ONE_HP, MOD_STARTER_DECK,   // CustomMod's
    MOD_COUNT
};
const char* modId(int m);
int findMod(const std::string& id);                          // -1: none

enum Blight : int { BL_DEADLY, BL_TOUGH, BL_MAZE, BL_MIMIC, BL_FULL_BELLY, BL_TROPHY, BL_TWISTING, BL_ACCURSED, BL_SCATTER, BL_DURIAN, BL_VOID, BL_SHADOWS, BL_REBIRTH, BL_COUNT };
const char* blightId(int b);
int findBlight(const std::string& id);
constexpr int kMazeCards = 15;
struct BlightState { Blight id; int counter = 1, increment = 0; float flash = 0; };

struct RunRules {
    uint64_t mods = 0;                                       // ModHelper.enabledMods and the Custom screen's own, a bit each
    bool daily = false, trial = false, endless = false;      // Settings.isDailyRun / isTrial / isEndless
    bool watcherLocked = false;                              // UnlockTracker.isCharacterLocked("Watcher") (Diverse)
    std::vector<BlightState> blights;                        // AbstractPlayer.blights
};
extern RunRules g_rules;
void setRules(const RunRules& r);                            // and the card pools' cache with it
int rulesEpoch();
inline bool modOn(Mod m) { return g_rules.mods >> m & 1; }
inline uint64_t modBit(int m) { return 1ull << m; }

BlightState* blight(Blight b);                               // nullptr: not held
inline int blightN(Blight b) { const BlightState* s = blight(b); return s ? s->counter : 0; }
float deadlyMod();                                           // Spear.damageMod (1: none)
float toughMod();                                            // Shield.toughMod
inline int toughHp(int hp) { return blight(BL_TOUGH) ? (int)(hp * toughMod()) : hp; }
// AbstractPlayer.obtainBlight / AbstractBlight.stack / incrementUp: the state alone (Durian's HP and the Trophy's Prides are
// the caller's)
BlightState& gainBlight(Blight b);

// ModHelper.setTodaysMods: one of each kind, by the day (since 1970, UTC), without the class's own colour
struct ModPick { Mod starter, generic, difficulty; };
ModPick todaysMods(int64_t day, PlayerClass cls);
// TrialHelper.getTrialForSeed: the words that start a trial when typed as the seed (0: an ordinary seed). The original
// hands Snecko Eye, Unceasing Top and the four Forms to ModHelper, which knows no modifier by those names, so there the
// trial takes the starting relic and gives nothing; here each does what the Custom screen's modifier of its name does
uint64_t trialSeedMods(int64_t seed);
// AbstractDungeon.initializeCardPools: the colours of the run's reward pools, in order, a double as the game doubles it
std::vector<CardColor> poolColors(CardColor own);
// BossChest's pair on relicRng: getRandomBlight (no Durian at 20 max HP or less), then getRandomChestBlight without it
std::pair<Blight, Blight> rollChestBlights(StsRandom& relicRng, int maxHp);
// The relics that a run's modifiers take out of the pools (initializeRelicList)
std::vector<const char*> modRemovedRelics();
} // namespace sts
