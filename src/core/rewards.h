// Combat rewards: AbstractRoom's gold at the end of a won fight and AbstractDungeon.getRewardCards, with the run's
// RNG streams and the card "blizzard" offset kept as the game keeps them. No 3DS headers: builds on the PC for tests.
#pragma once
#include <vector>
#include "core/card.h"
#include "core/jrandom.h"

namespace sts {

enum class RoomKind : uint8_t { Monster, Elite, Boss };

// AbstractDungeon.commonCardPool / uncommon / rare: the colour's non-basic cards in CardLibrary's iteration order
// (initializeCardPools, addToTop appends), without the locked ones (core/unlocks.h).
struct CardPools { std::vector<const CardDef*> common, uncommon, rare; };
void buildCardPools(CardPools& p, CardColor color);
// The class's pools as built at the run's start (srcCommonCardPool etc.: what returnTrulyRandomCardInCombat reads),
// built once per colour until the locks change
const CardPools& sourceCardPools(CardColor color);

// AbstractDungeon.cardBlizz*: the pity offset added to the rarity roll, lowered by each common, reset by a rare.
constexpr int kCardBlizzStart = 5, kCardBlizzGrowth = 1, kCardBlizzMax = -40;

struct RewardCard { const CardDef* def; uint8_t upgraded; uint8_t bottle = 0; int16_t misc = 0; };   // upgraded: how many times (Searing Blow: any number); misc: Card::misc (0: the card's own start)   // bottle: 1 Flame, 2 Lightning, 3 Tornado (innate)

// CardLibrary.getAnyColorCard: a card of the rarity from every colour and the colorless ones, no curse, status or locked
// card. The original shuffles the group on `shuffleRng` first (one randomLong), then getRandomCard sorts it by id again and
// picks on `pickRng`. attacksOnly is the type overload Foreign Influence calls: Attacks without the healing tag.
const CardDef* anyColorCard(StsRandom& shuffleRng, StsRandom& pickRng, CardRarity r, bool attacksOnly = false);
// rollRarity: cardRng.random(99) + blizz against the room's chances (monster 3 / 37, elite 10 / 40, boss always rare).
CardRarity rollCardRarity(StsRandom& cardRng, int blizz, RoomKind room, int rareMul = 1);   // rareMul: Nloth's Gift 3
// getRewardCards: numCards (3, after the relics' changeNumberOfCardsInReward: Busted Crown -2), a duplicate id
// re-picks (same rarity, more cardRng draws), then each non-rare card draws cardRng.randomBoolean(upgradedChance)
// (Exordium: 0, but the draw still happens).
std::vector<RewardCard> getRewardCards(StsRandom& cardRng, int& blizz, const CardPools& pools, RoomKind room, float upgradedChance = 0,
                                       int numCards = 3, int rareMul = 1, bool anyColor = false);   // anyColor: Prismatic Shard

// The gold AbstractRoom adds when a fight is won: treasureRng 10-20 (monster, unless one escaped), 25-35 (elite);
// the boss's 100 +- 5 comes from miscRng. Returns 0 when the room gives none.
int rollCombatGold(StsRandom& treasureRng, StsRandom& miscRng, RoomKind room, bool monstersEscaped, int ascension = 0);

} // namespace sts
