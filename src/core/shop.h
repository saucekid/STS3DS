// The merchant's stock (Merchant's constructor + ShopScreen.init / initCards / initRelics / initPotions), ported
// draw for draw on the run's streams: the cards on cardRng (rollRarity with the shop's 9 / 37 chances plus the
// blizzard offset, getCardFromPool / getColorlessCardFromPool: the pool's cards of that type or rarity sorted by id,
// cardRng.random(n - 1)), then on merchantRng the card prices (x 0.9-1.1, colorless x 1.2, truncated) and the sale
// slot (half price), the relics (rollRelicTier 48 / 34 / 18, then returnRandomRelicEnd, the third SHOP, priced
// x 0.95-1.05 rounded) and the potions (returnRandomPotion on potionRng, priced x 0.95-1.05 rounded).
// No 3DS headers: builds on the PC for tests.
#pragma once
#include <vector>
#include "core/card.h"
#include "core/jrandom.h"
#include "core/potion.h"
#include "core/relic.h"
#include "core/rewards.h"

namespace sts {

struct ShopCard { const CardDef* def; int price; bool sale = false; };
struct ShopRelic { const RelicDef* def; int price; };
struct ShopPotion { const PotionDef* def; int price; };
struct ShopStock {
    std::vector<ShopCard> colored, colorless;   // 2 attacks, 2 skills, a power; an uncommon and a rare colorless
    std::vector<ShopRelic> relics;              // two rolled tiers, then a SHOP relic
    std::vector<ShopPotion> potions;
    int saleIndex = -1;                         // which colored card is on sale
};

int cardBasePrice(CardRarity r);                // AbstractCard.getPrice: 50 / 75 / 150
int relicBasePrice(RelicTier t);                // AbstractRelic.getPrice
int potionBasePrice(PotionRarity r);            // AbstractPotion.getPrice: 50 / 75 / 100
RelicTier rollShopRelicTier(StsRandom& merchantRng);   // ShopScreen.rollRelicTier

// The shop's rollRarity: cardRng 0-99 + blizz against ShopRoom's 9 (rare) / 37 (uncommon); the offset is not moved.
CardRarity rollShopCardRarity(StsRandom& cardRng, int blizz);
// getCardFromPool(rarity, type, true) with its fall-throughs (rare -> uncommon -> common; a missing power climbs).
const CardDef* cardFromPool(const CardPools& p, CardRarity r, CardType type, StsRandom& cardRng);
// getColorlessCardFromPool: the colorless pool (no basic / special / status) of that rarity, sorted by id.
const CardDef* colorlessCardFromPool(CardRarity r, StsRandom& cardRng);

struct ShopOwned { bool courier = false, membership = false, smilingMask = false; int ascension = 0; };
ShopStock generateShop(StsRandom& cardRng, int blizz, const CardPools& pools, StsRandom& merchantRng,
                       RelicPools& relicPools, const RelicSpawnContext& ctx, StsRandom& potionRng,
                       const ShopOwned& owned = {});
// The Courier: what takes a bought item's place (ShopScreen.purchaseCard, StoreRelic.purchaseRelic, StorePotion), at its
// own new price (setPrice / getNewPrice: the roll, then x 0.8 The Courier, x 0.5 Membership Card; `owned` as it stands
// after the purchase). A coloured card is of the bought one's type, and its pick is the game's unseeded one (mathRng).
ShopCard restockCard(CardType type, StsRandom& cardRng, int blizz, const CardPools& pools, StsRandom& mathRng, StsRandom& merchantRng, const ShopOwned& owned);
ShopCard restockColorless(StsRandom& cardRng, StsRandom& merchantRng, const ShopOwned& owned);   // uncommon, rare 30%
ShopRelic restockRelic(StsRandom& merchantRng, RelicPools& relicPools, const RelicSpawnContext& ctx, const ShopOwned& owned);   // never Old Coin, Smiling Mask, Maw Bank or The Courier
ShopPotion restockPotion(StsRandom& potionRng, StsRandom& merchantRng, const ShopOwned& owned);
// actualPurgeCost as the shop opens: purgeCost (75, +25 a removal) under the last discount that applied (init's
// applyDiscount calls each start from purgeCost, so with both relics it is the Membership Card's half alone).
int shopPurgeCost(int purgeCost, const ShopOwned& owned);

} // namespace sts
