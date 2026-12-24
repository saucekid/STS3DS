#include "core/shop.h"
#include "core/mods.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace sts {
// The price jitter: none on a Daily Climb (Settings.isDailyRun), and nothing drawn
static float jitter(StsRandom& rng, float a, float b) { return g_rules.daily ? 1.0f : rng.randomF(a, b); }

static int roundF(float v) { return (int)std::floor(v + 0.5f); }   // MathUtils.round

int cardBasePrice(CardRarity r) {
    switch (r) { case CardRarity::Common: return 50; case CardRarity::Uncommon: return 75; case CardRarity::Rare: return 150;
                 case CardRarity::Basic: case CardRarity::Special: return 9999; default: return 0; }
}
int relicBasePrice(RelicTier t) {
    switch (t) { case RelicTier::Starter: return 300; case RelicTier::Common: return 150; case RelicTier::Uncommon: return 250;
                 case RelicTier::Rare: return 300; case RelicTier::Shop: return 150; case RelicTier::Special: return 400;
                 case RelicTier::Boss: return 999; default: return -1; }
}
int potionBasePrice(PotionRarity r) {
    switch (r) { case PotionRarity::Common: return 50; case PotionRarity::Uncommon: return 75; case PotionRarity::Rare: return 100; default: return 999; }
}
RelicTier rollShopRelicTier(StsRandom& rng) {
    int roll = rng.random((int32_t)99);
    return roll < 48 ? RelicTier::Common : roll < 82 ? RelicTier::Uncommon : RelicTier::Rare;
}
CardRarity rollShopCardRarity(StsRandom& cardRng, int blizz) {
    int roll = (int)cardRng.random((int32_t)99) + blizz;
    return roll < 9 ? CardRarity::Rare : roll < 9 + 37 ? CardRarity::Uncommon : CardRarity::Common;
}

static const CardDef* pick(std::vector<const CardDef*> v, StsRandom& rng) {
    if (v.empty()) return nullptr;
    std::sort(v.begin(), v.end(), [](const CardDef* a, const CardDef* b) { return std::strcmp(a->id, b->id) < 0; });   // Collections.sort: by cardID
    return v[rng.random((int32_t)(v.size() - 1))];
}
static const CardDef* ofType(const std::vector<const CardDef*>& pool, CardType t, StsRandom& rng) {
    std::vector<const CardDef*> v; for (auto* d : pool) if (d->type == t) v.push_back(d);
    return pick(v, rng);
}
const CardDef* cardFromPool(const CardPools& p, CardRarity r, CardType type, StsRandom& rng) {
    switch (r) {
    case CardRarity::Rare:
        if (auto* d = ofType(p.rare, type, rng)) return d;
        [[fallthrough]];
    case CardRarity::Uncommon:
        if (auto* d = ofType(p.uncommon, type, rng)) return d;
        if (type == CardType::Power) return cardFromPool(p, CardRarity::Rare, type, rng);
        [[fallthrough]];
    case CardRarity::Common:
        if (auto* d = ofType(p.common, type, rng)) return d;
        if (type == CardType::Power) return cardFromPool(p, CardRarity::Uncommon, type, rng);
        return nullptr;
    default: return nullptr;
    }
}
const CardDef* colorlessCardFromPool(CardRarity r, StsRandom& rng) {
    std::vector<const CardDef*> v;
    for (int i = 0; i < kCardLibraryOrderCount; i++) {
        const CardDef& d = kCardDefs[kCardLibraryOrder[i]];
        if (d.color == CardColor::Colorless && d.rarity == r && d.type != CardType::Status) v.push_back(&d);
    }
    if (auto* d = pick(v, rng)) return d;
    if (r == CardRarity::Rare) return colorlessCardFromPool(CardRarity::Uncommon, rng);   // falls through to UNCOMMON
    return nullptr;
}

ShopStock generateShop(StsRandom& cardRng, int blizz, const CardPools& pools, StsRandom& merchantRng,
                       RelicPools& relicPools, const RelicSpawnContext& ctx, StsRandom& potionRng, const ShopOwned& owned) {
    ShopStock s;
    // Merchant(): two attacks, two skills (the second never the first's twin), a power; all re-rolled while colorless
    // (never, from a coloured pool)
    const CardType kTypes[5] = {CardType::Attack, CardType::Attack, CardType::Skill, CardType::Skill, CardType::Power};
    for (int i = 0; i < 5; i++) {
        const CardDef* d = cardFromPool(pools, rollShopCardRarity(cardRng, blizz), kTypes[i], cardRng);
        if (i == 1 || i == 3)
            while (d && s.colored.back().def && !std::strcmp(d->id, s.colored.back().def->id))
                d = cardFromPool(pools, rollShopCardRarity(cardRng, blizz), kTypes[i], cardRng);
        s.colored.push_back({d, 0});
    }
    s.colorless.push_back({colorlessCardFromPool(CardRarity::Uncommon, cardRng), 0});
    s.colorless.push_back({colorlessCardFromPool(CardRarity::Rare, cardRng), 0});
    // initCards
    for (auto& c : s.colored) c.price = (int)(cardBasePrice(c.def ? c.def->rarity : CardRarity::Common) * jitter(merchantRng, 0.9f, 1.1f));
    for (auto& c : s.colorless) { float t = cardBasePrice(c.def ? c.def->rarity : CardRarity::Uncommon) * jitter(merchantRng, 0.9f, 1.1f); t *= 1.2f; c.price = (int)t; }
    s.saleIndex = merchantRng.random(0, 4);
    s.colored[s.saleIndex].price /= 2; s.colored[s.saleIndex].sale = true;
    // initRelics
    for (int i = 0; i < 3; i++) {
        RelicTier t = i != 2 ? rollShopRelicTier(merchantRng) : RelicTier::Shop;
        const RelicDef* r = returnEndRandomRelic(relicPools, t, ctx);
        int price = r ? relicBasePrice(r->tier) : 0;
        price = roundF(price * jitter(merchantRng, 0.95f, 1.05f));
        s.relics.push_back({r, price});
    }
    // initPotions
    for (int i = 0; i < 3; i++) {
        const PotionDef* p = returnRandomPotion(potionRng);
        s.potions.push_back({p, roundF(potionBasePrice(p->rarity) * jitter(merchantRng, 0.95f, 1.05f))});
    }
    // init's discounts
    auto discount = [&](float m) {
        for (auto& r : s.relics) r.price = roundF(r.price * m);
        for (auto& p : s.potions) p.price = roundF(p.price * m);
        for (auto& c : s.colored) c.price = roundF(c.price * m);
        for (auto& c : s.colorless) c.price = roundF(c.price * m);
    };
    if (owned.ascension >= 16) discount(1.1f);
    if (owned.courier) discount(0.8f);
    if (owned.membership) discount(0.5f);
    return s;
}

static int restockCardPrice(const CardDef* d, bool colorless, StsRandom& merchantRng, const ShopOwned& o) {   // setPrice: truncated once
    float t = cardBasePrice(d ? d->rarity : CardRarity::Common) * jitter(merchantRng, 0.9f, 1.1f);
    if (colorless) t *= 1.2f;
    if (o.courier) t *= 0.8f;
    if (o.membership) t *= 0.5f;
    return (int)t;
}
static int restockPrice(int base, StsRandom& merchantRng, const ShopOwned& o) {   // getNewPrice: rounded at each step
    int p = roundF(base * jitter(merchantRng, 0.95f, 1.05f));
    if (o.courier) p = roundF(p * 0.8f);
    if (o.membership) p = roundF(p * 0.5f);
    return p;
}
ShopCard restockCard(CardType type, StsRandom& cardRng, int blizz, const CardPools& pools, StsRandom& mathRng, StsRandom& merchantRng, const ShopOwned& o) {
    const CardDef* d = cardFromPool(pools, rollShopCardRarity(cardRng, blizz), type, mathRng);
    for (int guard = 0; d && d->color == CardColor::Colorless && guard < 100; guard++)   // Prismatic Shard's pools
        d = cardFromPool(pools, rollShopCardRarity(cardRng, blizz), type, mathRng);
    return {d, restockCardPrice(d, false, merchantRng, o)};
}
ShopCard restockColorless(StsRandom& cardRng, StsRandom& merchantRng, const ShopOwned& o) {
    const CardRarity r = merchantRng.random() < 0.3f ? CardRarity::Rare : CardRarity::Uncommon;   // colorlessRareChance
    const CardDef* d = colorlessCardFromPool(r, cardRng);
    return {d, restockCardPrice(d, true, merchantRng, o)};
}
ShopRelic restockRelic(StsRandom& merchantRng, RelicPools& relicPools, const RelicSpawnContext& ctx, const ShopOwned& o) {
    const RelicDef* r = nullptr;
    for (int guard = 0; guard < 100; guard++) {
        r = returnEndRandomRelic(relicPools, rollShopRelicTier(merchantRng), ctx);
        if (!r || (std::strcmp(r->id, "Old Coin") && std::strcmp(r->id, "Smiling Mask") && std::strcmp(r->id, "MawBank") && std::strcmp(r->id, "The Courier"))) break;
    }
    return {r, restockPrice(r ? relicBasePrice(r->tier) : 0, merchantRng, o)};
}
ShopPotion restockPotion(StsRandom& potionRng, StsRandom& merchantRng, const ShopOwned& o) {
    const PotionDef* p = returnRandomPotion(potionRng);
    return {p, restockPrice(potionBasePrice(p->rarity), merchantRng, o)};
}

int shopPurgeCost(int purgeCost, const ShopOwned& o) {
    if (o.smilingMask) return 50;
    float c = (float)purgeCost;
    if (o.membership) return roundF(c * 0.5f);
    if (o.courier) return roundF(c * 0.8f);
    return purgeCost;
}

} // namespace sts
