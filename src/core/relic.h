// Relics: the table (generated from RelicLibrary, src/content/relics.gen.cpp), the run's pools and how relics are
// drawn from them, ported from AbstractDungeon.initializeRelicList / returnRandomRelicKey / returnEndRandomRelicKey /
// returnRandomRelicTier and every relic's canSpawn.
// The pools' order is the original's: RelicLibrary keeps relics in java.util.HashMaps, so a pool is filled in HashMap
// iteration order (emulated here: String.hashCode buckets, Java 8 resizing), then shuffled with
// Collections.shuffle(pool, new java.util.Random(relicRng.randomLong())), one draw per tier.
// Locked relics (core/unlocks.h) are left out. No 3DS or rendering headers: src/core builds on the PC.
#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include "core/jrandom.h"

namespace sts {

enum class RelicTier : uint8_t { Starter, Common, Uncommon, Rare, Shop, Boss, Special, Deprecated };
enum class RelicColor : uint8_t { Shared, Red, Green, Blue, Purple };   // which RelicLibrary map holds it

struct RelicDef {
    const char* id;        // relicId, the localization key (relics.json)
    const char* cls;       // the Java class, for the coverage list
    const char* img;       // images/relics/<img> (and outline/<img>)
    RelicTier tier;
    RelicColor color;
    const char* desc;      // getUpdatedDescription as a template: {i} = DESCRIPTIONS[i], {.} = LocalizedStrings.PERIOD
    const char* landing;   // playLandingSFX's sound (RELIC_DROP_*)
};
extern const RelicDef* kRelicDefs;               // converted mods put a longer table in its place as the game starts (src/modding)
extern int kRelicDefCount;
const RelicDef* findRelicDef(const char* id);

// Java's HashMap iteration order for keys put in this order into a new HashMap<String, V>() (default capacity 16,
// load factor 0.75). Returns false if a bucket would have been treeified (not emulated; never seen for relics).
bool javaHashMapOrder(const std::vector<const char*>& keys, std::vector<int>& order);
int32_t javaStringHash(const char* s);   // String.hashCode for ASCII

struct RelicPools {
    std::vector<const RelicDef*> common, uncommon, rare, shop, boss;
    std::vector<const RelicDef*>* pool(RelicTier t);
};
// initializeRelicList for a character colour (Shared + that colour), shuffled with relicRng.
void initRelicPools(RelicPools& out, RelicColor character, StsRandom& relicRng);

// What canSpawn reads: the floor, the act, whether the current room is a shop, the master deck's card kinds and
// the relics owned.
struct RelicSpawnContext {
    int floorNum = 0, actNum = 1;
    bool inShop = false, endless = false;
    bool nonBasicAttack = false, nonBasicSkill = false, hasPower = false;   // Bottled Flame / Lightning / Tornado
    std::vector<std::string> owned;
    bool has(const char* id) const;
};
bool relicCanSpawn(const RelicDef* r, const RelicSpawnContext& ctx);

// returnRandomRelicKey (from the front) and returnEndRandomRelicKey (from the back; BOSS still from the front):
// an empty pool falls through to the next tier (Common -> Uncommon -> Rare -> Circlet, Shop -> Uncommon, Boss ->
// Red Circlet); a relic that can't spawn is dropped and the draw is redone from the back.
const RelicDef* returnRandomRelic(RelicPools& p, RelicTier tier, const RelicSpawnContext& ctx);
const RelicDef* returnEndRandomRelic(RelicPools& p, RelicTier tier, const RelicSpawnContext& ctx);
// returnRandomRelicTier: relicRng 0-99 against the dungeon's chances (Exordium 50 / 33 / 17).
RelicTier returnRandomRelicTier(StsRandom& relicRng, int commonChance = 50, int uncommonChance = 33, int bonus = 0);   // bonus: Elite Swarm 10

// ---- Effects (src/content/relics.cpp), by the relic's Java class. A relic with no entry there is "not ported": it
// stays in the pools (dropping it would change every later draw), can be owned, and its tip says so.
struct Combat;
bool relicPorted(const RelicDef* r);
void relicAtBattleStartPreDraw(Combat& c, int slot);   // slot: index in Combat::relics
void relicAtBattleStart(Combat& c, int slot);
void relicOnVictory(Combat& c, int slot);              // AbstractRoom.endBattle's onVictory, the fight won
// The fight's other relic hooks (AbstractRelic), called for every owned relic in order. Per-fight state lives in
// Combat::relicState, the run's counter in Combat::relicCounter (copied in and out by the caller).
struct Card; struct DamageInfo;
void relicAtPreBattle(Combat& c, int slot);            // AbstractPlayer.applyPreCombatLogic
void relicAtTurnStart(Combat& c, int slot);            // applyStartOfTurnRelics
void relicOnUseCard(Combat& c, int slot, Card& card);  // UseCardAction's constructor, after the player's powers
void relicOnPlayerEndTurn(Combat& c, int slot);        // AbstractRoom.applyEndOfTurnRelics
void relicWasHPLost(Combat& c, int slot, int dmg);
void relicOnBloodied(Combat& c, int slot);
void relicOnNotBloodied(Combat& c, int slot);
int relicOnAttackToChangeDamage(Combat& c, int slot, DamageInfo& info, int dmg);   // Boot
int relicInitialCounter(const RelicDef* r);
void relicOnUsePotion(Combat& c, int slot);            // Toy Ornithopter
bool relicCanPlay(Combat& c, int slot, const Card& card);   // AbstractRelic.canPlay (Velvet Choker)
void relicOnPlayCard(Combat& c, int slot, Card& card);       // GameActionManager: before the card is used (Velvet Choker)
void relicOnExhaust(Combat& c, int slot, Card& card);        // CardGroup.moveToExhaustPile, before the powers (Charon's Ashes)
void relicOnManualDiscard(Combat& c, int slot);              // GameActionManager.incrementDiscard (Tingsha, Tough Bandages)
int relicOnPlayerHeal(Combat& c, int slot, int amount);      // AbstractCreature.heal on the player (Magic Flower)
void relicOnSpawnMonster(Combat& c, int slot, struct Monster& m);   // SpawnMonsterAction (Philosopher's Stone)
// onEquip's energyMaster++ and masterHandSize += 2 (Busted Crown ... Snecko Eye): the port keeps no Player between
// fights, so Combat::start adds them up from the relics owned.
// More of AbstractRelic's fight hooks, where the original calls them
void relicAtTurnStartPostDraw(Combat& c, int slot);          // applyStartOfTurnPostDrawRelics (Pocketwatch)
int relicOnAttacked(Combat& c, int slot, DamageInfo& info, int dmg);   // AbstractPlayer.damage, after the powers' (Torii)
int relicOnLoseHpLast(Combat& c, int slot, int dmg);         // AbstractPlayer.damage, every relic (Tungsten Rod)
void relicOnMonsterDeath(Combat& c, int slot, struct Monster& m);   // AbstractMonster.die (Gremlin Horn)
void relicOnRefreshHand(Combat& c, int slot);                // CardGroup.refreshHandLayout (Unceasing Top)
float relicAtDamageModify(Combat& c, int slot, float dmg, const Card& card);   // AbstractCard.applyPowers (Strike Dummy)
void relicOnShuffle(Combat& c, int slot);                    // EmptyDeckShuffleAction / ShuffleAction (Sundial, Abacus)
void relicOnBlockBroken(Combat& c, int slot, struct Monster& m);   // a monster's block broken by damage (Hand Drill)
// AbstractRoom.endBattle, before the relics' onVictory: Meat on the Bone's onTrigger
void relicEndBattle(Combat& c);
void relicOnPlayerGainedBlock(Combat& c, int slot);   // onPlayerGainedBlock (Orichalcum's pulse)
bool relicUsedUp(const RelicDef* r, int counter);     // AbstractRelic.usedUp, read off the counter
// AbstractPlayer.damage at 0 HP: Lizard Tail's onTrigger (counter -1: unused). True: the player lives.
bool relicSaveFromDeath(Combat& c);
int relicMasterEnergy(const RelicDef* r);
int relicMasterHandSize(const RelicDef* r);
struct RelicRun { int hp, maxHp, gold; };              // what onEquip changes outside a fight
void relicOnEquip(const RelicDef* r, RelicRun& run);
// The description, as the relic's getUpdatedDescription builds it from its DESCRIPTIONS (RelicDef::desc's template).
std::string relicDescription(const RelicDef* r, const char* const* descriptions, int count, const char* period);

} // namespace sts
