#include "core/relic.h"
#include "modding/modding.h"
#include "core/unlocks.h"
#include <cstdlib>
#include <cstring>

namespace sts {

const RelicDef* findRelicDef(const char* id) {
    for (int i = 0; i < kRelicDefCount; i++) if (!std::strcmp(kRelicDefs[i].id, id)) return &kRelicDefs[i];
    return nullptr;
}

int32_t javaStringHash(const char* s) {
    uint32_t h = 0;
    for (; *s; s++) h = 31 * h + (uint8_t)*s;
    return (int32_t)h;
}

// HashMap.putVal / resize (Java 8+): bucket = (h ^ h >>> 16) & (n - 1); new keys go to the tail of their bucket;
// size > 0.75 n doubles the table, each bucket splitting into lo / hi keeping its order. A bucket that reaches 8
// nodes before a put calls treeifyBin, which only resizes while the table is under 64 and treeifies otherwise.
bool javaHashMapOrder(const std::vector<const char*>& keys, std::vector<int>& order) {
    auto spread = [](int32_t h) { uint32_t u = (uint32_t)h; return u ^ (u >> 16); };
    std::vector<uint32_t> hs; for (auto* k : keys) hs.push_back(spread(javaStringHash(k)));
    size_t n = 16; std::vector<std::vector<int>> tab(n);
    auto resize = [&] {
        size_t m = n * 2; std::vector<std::vector<int>> nt(m);
        for (size_t b = 0; b < n; b++) for (int i : tab[b]) nt[hs[i] & (m - 1)].push_back(i);   // lo / hi, order kept
        tab.swap(nt); n = m;
    };
    size_t size = 0;
    for (int i = 0; i < (int)keys.size(); i++) {
        auto& bin = tab[hs[i] & (n - 1)];
        bin.push_back(i);
        if (bin.size() >= 9) {                     // binCount >= TREEIFY_THRESHOLD - 1
            if (n < 64) resize(); else return false;
        }
        if (++size > n * 3 / 4) resize();
    }
    order.clear();
    for (auto& b : tab) for (int i : b) order.push_back(i);
    return true;
}

std::vector<const RelicDef*>* RelicPools::pool(RelicTier t) {
    switch (t) {
    case RelicTier::Common: return &common; case RelicTier::Uncommon: return &uncommon; case RelicTier::Rare: return &rare;
    case RelicTier::Shop: return &shop; case RelicTier::Boss: return &boss; default: return nullptr;
    }
}

void initRelicPools(RelicPools& out, RelicColor character, StsRandom& relicRng) {
    out = RelicPools{};
    // each RelicLibrary map in its HashMap order
    std::vector<const RelicDef*> shared, own;
    for (RelicColor col : {RelicColor::Shared, character}) {
        std::vector<const char*> keys; std::vector<const RelicDef*> defs;
        for (int i = 0; i < kRelicDefCount; i++) if (kRelicDefs[i].color == col && modding::relicOn(&kRelicDefs[i])) { keys.push_back(kRelicDefs[i].id); defs.push_back(&kRelicDefs[i]); }
        std::vector<int> ord; javaHashMapOrder(keys, ord);
        for (int i : ord) (col == RelicColor::Shared ? shared : own).push_back(defs[i]);
        if (character == RelicColor::Shared) break;
    }
    // populateRelicPool per tier: the shared map's entries, then the character's, without the locked ones (the maps'
    // order is that of all their keys)
    for (RelicTier t : {RelicTier::Common, RelicTier::Uncommon, RelicTier::Rare, RelicTier::Shop, RelicTier::Boss}) {
        auto* p = out.pool(t);
        for (auto* d : shared) if (d->tier == t && !isRelicLocked(d->id)) p->push_back(d);
        for (auto* d : own) if (d->tier == t && !isRelicLocked(d->id)) p->push_back(d);
    }
    for (RelicTier t : {RelicTier::Common, RelicTier::Uncommon, RelicTier::Rare, RelicTier::Shop, RelicTier::Boss}) {
        auto* p = out.pool(t);
        relicRng.shuffleLikeCardGroup(p->data(), (int)p->size());
    }
}

bool RelicSpawnContext::has(const char* id) const {
    for (auto& o : owned) if (o == id) return true;
    return false;
}

bool relicCanSpawn(const RelicDef* r, const RelicSpawnContext& c) {   // by Java class: each class's canSpawn()
    const std::string k = r->cls;
    auto upTo = [&](int f) { return c.endless || c.floorNum <= f; };
    if (k == "AncientTeaSet" || k == "CeramicFish" || k == "DarkstonePeriapt" || k == "DreamCatcher" || k == "FrozenEgg2" ||
        k == "JuzuBracelet" || k == "MealTicket" || k == "MeatOnTheBone" || k == "MoltenEgg2" || k == "Omamori" ||
        k == "PotionBelt" || k == "PrayerWheel" || k == "QuestionCard" || k == "RegalPillow" || k == "SingingBowl" || k == "ToxicEgg2")
        return upTo(48);
    if (k == "Courier" || k == "MawBank" || k == "OldCoin" || k == "SmilingMask") return upTo(48) && !c.inShop;
    if (k == "Matryoshka" || k == "WingBoots") return upTo(40);
    if (k == "TinyChest") return upTo(35);
    if (k == "PreservedInsect") return upTo(52);
    if (k == "Ectoplasm") return c.actNum <= 1;
    if (k == "BlackBlood") return c.has("Burning Blood");
    if (k == "FrozenCore") return c.has("Cracked Core");
    if (k == "HolyWater") return c.has("PureWater");
    if (k == "RingOfTheSerpent") return c.has("Ring of the Snake");
    if (k == "BottledFlame") return c.nonBasicAttack;
    if (k == "BottledLightning") return c.nonBasicSkill;
    if (k == "BottledTornado") return c.hasPower;
    if (k == "Girya" || k == "PeacePipe" || k == "Shovel") {
        if (c.floorNum >= 48 && !c.endless) return false;
        int n = 0; for (const char* id : {"Peace Pipe", "Shovel", "Girya"}) n += c.has(id);
        return n < 2;
    }
    return true;
}

static const RelicDef* fallback(const char* id) { return findRelicDef(id); }

const RelicDef* returnRandomRelic(RelicPools& p, RelicTier tier, const RelicSpawnContext& ctx) {
    const RelicDef* r = nullptr;
    switch (tier) {
    case RelicTier::Common:   if (p.common.empty()) r = returnRandomRelic(p, RelicTier::Uncommon, ctx); else { r = p.common.front(); p.common.erase(p.common.begin()); } break;
    case RelicTier::Uncommon: if (p.uncommon.empty()) r = returnRandomRelic(p, RelicTier::Rare, ctx); else { r = p.uncommon.front(); p.uncommon.erase(p.uncommon.begin()); } break;
    case RelicTier::Rare:     if (p.rare.empty()) r = fallback("Circlet"); else { r = p.rare.front(); p.rare.erase(p.rare.begin()); } break;
    case RelicTier::Shop:     if (p.shop.empty()) r = returnRandomRelic(p, RelicTier::Uncommon, ctx); else { r = p.shop.front(); p.shop.erase(p.shop.begin()); } break;
    case RelicTier::Boss:     if (p.boss.empty()) r = fallback("Red Circlet"); else { r = p.boss.front(); p.boss.erase(p.boss.begin()); } break;
    default: return nullptr;
    }
    return r && !relicCanSpawn(r, ctx) ? returnEndRandomRelic(p, tier, ctx) : r;
}

const RelicDef* returnEndRandomRelic(RelicPools& p, RelicTier tier, const RelicSpawnContext& ctx) {
    const RelicDef* r = nullptr;
    auto back = [](std::vector<const RelicDef*>& v) { auto* d = v.back(); v.pop_back(); return d; };
    switch (tier) {
    case RelicTier::Common:   r = p.common.empty() ? returnRandomRelic(p, RelicTier::Uncommon, ctx) : back(p.common); break;
    case RelicTier::Uncommon: r = p.uncommon.empty() ? returnRandomRelic(p, RelicTier::Rare, ctx) : back(p.uncommon); break;
    case RelicTier::Rare:     r = p.rare.empty() ? fallback("Circlet") : back(p.rare); break;
    case RelicTier::Shop:     r = p.shop.empty() ? returnRandomRelic(p, RelicTier::Uncommon, ctx) : back(p.shop); break;
    case RelicTier::Boss:     if (p.boss.empty()) r = fallback("Red Circlet"); else { r = p.boss.front(); p.boss.erase(p.boss.begin()); } break;
    default: return nullptr;
    }
    return r && !relicCanSpawn(r, ctx) ? returnEndRandomRelic(p, tier, ctx) : r;
}

std::string relicDescription(const RelicDef* r, const char* const* d, int n, const char* period) {
    std::string out;
    for (const char* t = r->desc; *t;) {
        if (*t == '{') {
            const char* e = std::strchr(t, '}'); if (!e) break;
            if (t[1] == '.') out += period;
            else { int i = std::atoi(t + 1); if (i >= 0 && i < n && d[i]) out += d[i]; }
            t = e + 1;
        } else out += *t++;
    }
    return out;
}

RelicTier returnRandomRelicTier(StsRandom& relicRng, int commonChance, int uncommonChance, int bonus) {
    int roll = relicRng.random(0, 99) + bonus;
    if (roll < commonChance) return RelicTier::Common;
    return roll < commonChance + uncommonChance ? RelicTier::Uncommon : RelicTier::Rare;
}

} // namespace sts
