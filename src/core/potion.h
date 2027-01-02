// Potions: AbstractPotion and the potions whose effects the combat core can already express. Each use() queues the
// same actions as the original's (addToBot, in order); the UI shows the result from the event log.
// No 3DS or rendering headers: src/core builds on the PC for tests.
#pragma once
#include <cstdint>
#include "core/jrandom.h"

namespace sts {

struct Combat; struct Monster;

enum class PotionRarity : uint8_t { Common, Uncommon, Rare };

struct PotionDef {
    const char* id;                 // the game's potion ID (localization key)
    PotionRarity rarity;
    bool targetRequired, isThrown;
    int potency;                    // getPotency(0)
};

extern const PotionDef* kPotions;   // every ported potion (the Ironclad's three first, then the shared ones)
extern int kPotionCount;             // (converted mods add to it: src/modding/basemod.cpp)
enum class PlayerClass : uint8_t;
// PotionHelper.initialize(class): the list getRandomPotion draws from, the class's own three then the shared ones in
// getPotions' order. Set at a run's start (and on Continue); the Ironclad's until then.
void setPotionClass(PlayerClass c);
extern bool (*potionAllowed)(const PotionDef*, PlayerClass);   // null: all of them; a mod that is off, or of another class: not
int potionListSize();
const PotionDef* potionAt(int i);
const PotionDef* getRandomPotion(StsRandom& rng);   // PotionHelper.getRandomPotion: potions.get(rng.random(size - 1))
const PotionDef* findPotion(const char* id);

constexpr int kPotionSlots = 3;     // AbstractPlayer.potionSlots
constexpr int kMaxPotionSlots = 5;  // with Potion Belt

// Can it be used now (AbstractPotion.canUse in combat: on the player's turn, with control)?
bool canUsePotion(const Combat& c);
bool canUsePotion(const Combat& c, const PotionDef& p);   // with the potion's own canUse (Fairy never, Smoke Bomb not vs bosses)
bool potionSaveFromDeath(Combat& c);                    // Fairy in a Bottle at 0 HP: true, the player lives
// AbstractPotion.use(target) followed by the TopPanel's destroyPotion: queues its actions. False if it can't be used.
bool usePotion(Combat& c, const PotionDef& p, Monster* target);
// Out of combat (the map, rewards, shops, events, rest sites, chests): only Blood Potion, Fruit Juice and Entropic
// Brew override canUse to allow it, and never in We Meet Again. Their use() then acts at once, with no actions:
// AbstractCreature.heal / increaseMaxHp, ObtainPotionEffect per slot (returnRandomPotion(), not limited). Then the
// relics' onUsePotion (Toy Ornithopter: player.heal(5)). c is the room's run-backed combat, with no monsters.
bool canQueuePotion(const Combat& c, const PotionDef& p);  // canUse as the game has it: also while the turn's actions still play out
bool canUsePotionOutside(const PotionDef& p, bool weMeetAgain);
bool usePotionOutside(Combat& c, const PotionDef& p);

// AbstractRoom.addPotionToRewards + AbstractDungeon.returnRandomPotion, on the run's potionRng; `chanceMod` is
// AbstractRoom.blizzardPotionMod and is updated. Returns null when no potion drops.
const PotionDef* rollPotionDrop(StsRandom& potionRng, int& chanceMod, bool monstersEscaped, bool whiteBeast = false);   // White Beast Statue: chance 100
// AbstractDungeon.returnRandomPotion(): the rarity (potionRng 0-99: 65 / 25 / 10), then PotionHelper.getRandomPotion
// (potionRng) until one of that rarity comes up.
const PotionDef* returnRandomPotion(StsRandom& potionRng);
const PotionDef* returnRandomPotion(StsRandom& potionRng, bool limited);   // limited: no Fruit Juice (Entropic Brew)
void obtainPotion(Combat& c, const PotionDef* p);   // ObtainPotionAction: the first empty slot (Sozu refuses)

} // namespace sts
