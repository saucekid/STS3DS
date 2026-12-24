// Ported from AbstractDungeon.getRewardCards / rollRarity / getCard, AbstractRoom.getCardRarity and the reward block of
// AbstractRoom.update (sts/ decompile, 2.3.4).
#include "core/rewards.h"
#include "core/combat.h"
#include "core/mods.h"
#include "core/unlocks.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace sts {

void buildCardPools(CardPools& p, CardColor color) {
    p = CardPools{};
    for (CardColor col : poolColors(color)) for (int i = 0; i < kCardLibraryOrderCount; i++) {   // a modifier can bring other colours in
        const CardDef& d = kCardDefs[kCardLibraryOrder[i]];
        if (d.color != col || d.type == CardType::Status || d.rarity == CardRarity::Basic || isCardLocked(d.id)) continue;
        switch (d.rarity) {
        case CardRarity::Common: p.common.push_back(&d); break;
        case CardRarity::Uncommon: p.uncommon.push_back(&d); break;
        case CardRarity::Rare: p.rare.push_back(&d); break;
        default: break;
        }
    }
}

const CardPools& sourceCardPools(CardColor color) {
    static CardPools pools[6]; static bool built[6] = {}; static int epoch = 0, rules = 0;
    if (rules != rulesEpoch()) { rules = rulesEpoch(); for (bool& b : built) b = false; }
    if (epoch != unlockEpoch()) { epoch = unlockEpoch(); for (bool& b : built) b = false; }   // the locks changed
    const int i = (int)color < 6 ? (int)color : 0;
    if (!built[i]) { buildCardPools(pools[i], color); built[i] = true; }
    return pools[i];
}

const CardDef* anyColorCard(StsRandom& shuffleRng, StsRandom& pickRng, CardRarity r, bool attacksOnly) {
    std::vector<const CardDef*> v;
    for (int i = 0; i < kCardLibraryOrderCount; i++) {
        const CardDef& d = kCardDefs[kCardLibraryOrder[i]];
        if (d.rarity != r || d.type == CardType::Curse || d.type == CardType::Status || isCardLocked(d.id)) continue;
        if (attacksOnly && (d.type != CardType::Attack || (d.flags & CF_TAG_HEALING))) continue;
        v.push_back(&d);
    }
    shuffleRng.randomLong();
    if (v.empty()) return nullptr;
    std::sort(v.begin(), v.end(), [](const CardDef* a, const CardDef* b) { return std::strcmp(a->id, b->id) < 0; });
    return v[pickRng.random((int32_t)v.size() - 1)];
}

CardRarity rollCardRarity(StsRandom& cardRng, int blizz, RoomKind room, int rareMul) {
    int roll = (int)cardRng.random((int32_t)99) + blizz;
    if (room == RoomKind::Boss || (room == RoomKind::Elite && modOn(MOD_ELITE_SWARM))) return CardRarity::Rare;   // MonsterRoomBoss / MonsterRoomElite.getCardRarity
    int rare = (room == RoomKind::Elite ? 10 : 3) * rareMul, uncommon = room == RoomKind::Elite ? 40 : 37;   // alterCardRarityProbabilities
    if (roll < rare) return CardRarity::Rare;
    return roll >= rare + uncommon ? CardRarity::Common : CardRarity::Uncommon;
}

static bool canUpgrade(const CardDef* d) { return d->type != CardType::Curse && d->type != CardType::Status; }

std::vector<RewardCard> getRewardCards(StsRandom& cardRng, int& blizz, const CardPools& pools, RoomKind room, float upgradedChance, int numCards, int rareMul, bool anyColor) {
    std::vector<RewardCard> out;
    for (int i = 0; i < numCards; i++) {
        CardRarity r = rollCardRarity(cardRng, blizz, room, rareMul);
        if (r == CardRarity::Common) { blizz -= kCardBlizzGrowth; if (blizz <= kCardBlizzMax) blizz = kCardBlizzMax; }
        else if (r == CardRarity::Rare) blizz = kCardBlizzStart;
        const auto& pool = r == CardRarity::Common ? pools.common : r == CardRarity::Uncommon ? pools.uncommon : pools.rare;
        if (pool.empty() && !anyColor) continue;
        const CardDef* card;
        bool dupe;
        do {                                                         // CardGroup.getRandomCard(true)
            card = anyColor ? anyColorCard(cardRng, cardRng, r) : pool[cardRng.random((int32_t)pool.size() - 1)];
            dupe = false;
            for (auto& c : out) if (!std::strcmp(c.def->id, card->id)) { dupe = true; break; }
        } while (dupe);
        out.push_back({card, false});
    }
    for (auto& c : out)                                              // && short-circuits: rares draw nothing
        if (c.def->rarity != CardRarity::Rare && cardRng.randomBoolean(upgradedChance) && canUpgrade(c.def)) c.upgraded = true;
    return out;
}

int rollCombatGold(StsRandom& treasureRng, StsRandom& miscRng, RoomKind room, bool monstersEscaped, int ascension) {
    if (g_rules.daily) return room == RoomKind::Boss ? 100 : room == RoomKind::Elite ? 30 : monstersEscaped ? 0 : 15;   // Settings.isDailyRun: nothing rolled
    switch (room) {
    case RoomKind::Boss: {
        int tmp = 100 + miscRng.random(-5, 5);
        return ascension >= 13 ? (int)std::floor(tmp * 0.75f + 0.5f) : tmp;   // MathUtils.round
    }
    case RoomKind::Elite: return treasureRng.random(25, 35);
    default: return monstersEscaped ? 0 : treasureRng.random(10, 20);
    }
}

} // namespace sts
