#include "core/mods.h"
#include "core/seed.h"
#include <cstring>
#include "core/character.h"
#include "core/relic.h"

namespace sts {

static const char* const kModIds[MOD_COUNT] = {
    "Shiny", "Allstar", "Draft", "SealedDeck", "Insanity", "Heirloom", "Specialized", "Chimera", "Cursed Run",
    "Diverse", "Red Cards", "Green Cards", "Blue Cards", "Purple Cards", "Colorless Cards", "Time Dilation", "Vintage", "Hoarder", "Flight",
    "Uncertain Future", "ControlledChaos",
    "Elite Swarm", "Lethality", "Night Terrors", "Binary", "Midas", "Terminal", "DeadlyEvents",
    "Endless", "The Ending", "Blight Chests", "Daily Mods", "Praise Snecko", "Inception", "My True Form", "One Hit Wonder", "Starter Deck"};
static const char* const kBlightIds[BL_COUNT] = {"DeadlyEnemies", "ToughEnemies", "TimeMaze", "MimicInfestation", "FullBelly", "GrotesqueTrophy",
    "TwistingMind", "Accursed", "Scatterbrain", "BlightedDurian", "VoidEssence", "GraspOfShadows", "MetallicRebirth"};

const char* modId(int m) { return m >= 0 && m < MOD_COUNT ? kModIds[m] : ""; }
int findMod(const std::string& id) { for (int i = 0; i < MOD_COUNT; i++) if (id == kModIds[i]) return i; return -1; }
const char* blightId(int b) { return b >= 0 && b < BL_COUNT ? kBlightIds[b] : ""; }
int findBlight(const std::string& id) { for (int i = 0; i < BL_COUNT; i++) if (id == kBlightIds[i]) return i; return -1; }

RunRules g_rules;
static int g_epoch = 0;
void setRules(const RunRules& r) { g_rules = r; g_epoch++; }
int rulesEpoch() { return g_epoch; }

BlightState* blight(Blight b) { for (auto& s : g_rules.blights) if (s.id == b) return &s; return nullptr; }
float deadlyMod() { const BlightState* s = blight(BL_DEADLY); return s ? 2.0f + 0.75f * s->increment : 1; }
float toughMod() { const BlightState* s = blight(BL_TOUGH); return s ? 1.5f + 0.5f * s->increment : 1; }

BlightState& gainBlight(Blight b) {
    if (BlightState* s = blight(b)) {
        if (b == BL_DEADLY || b == BL_TOUGH) { s->increment++; s->counter++; }       // incrementUp
        else if (b == BL_ACCURSED) s->counter += 2;                                   // stack
        else if (b != BL_MAZE && b != BL_MIMIC && b != BL_FULL_BELLY) s->counter++;
        s->flash = 2; return *s;
    }
    BlightState n{b};
    n.counter = b == BL_MAZE ? kMazeCards : b == BL_ACCURSED ? 2 : b == BL_MIMIC || b == BL_FULL_BELLY ? -1 : 1;
    n.flash = 2; g_rules.blights.push_back(n);
    return g_rules.blights.back();
}

ModPick todaysMods(int64_t day, PlayerClass cls) {
    auto pick = [&](int from, int to) {                      // setTheMods(map, day, class), the map in its HashMap order
        std::vector<const char*> keys; for (int m = from; m <= to; m++) keys.push_back(kModIds[m]);
        std::vector<int> ord, list; javaHashMapOrder(keys, ord);
        for (int i : ord) {
            const int m = from + i;
            const bool own = (m == MOD_RED && cls == PlayerClass::Ironclad) || (m == MOD_GREEN && cls == PlayerClass::Silent) ||
                             (m == MOD_BLUE && cls == PlayerClass::Defect) || (m == MOD_PURPLE && cls == PlayerClass::Watcher);   // classToExclude
            if (!own) list.push_back(m);
        }
        int idx = (int)(day % 5); if (idx < 0) idx += 5;
        JavaRandom r((int32_t)(day / 5));
        for (int i = (int)list.size(); i > 1; i--) std::swap(list[i - 1], list[r.nextInt(i)]);
        return (Mod)list[idx];
    };
    return {pick(MOD_SHINY, MOD_CURSED_RUN), pick(MOD_DIVERSE, MOD_CHAOS), pick(MOD_ELITE_SWARM, MOD_DEADLY_EVENTS)};
}

std::vector<CardColor> poolColors(CardColor own) {
    std::vector<CardColor> v;
    if (modOn(MOD_COLORLESS)) v.push_back(CardColor::Colorless);
    if (modOn(MOD_DIVERSE)) {
        for (CardColor c : {CardColor::Red, CardColor::Green, CardColor::Blue}) v.push_back(c);
        if (!g_rules.watcherLocked) v.push_back(CardColor::Purple);
        return v;
    }
    v.push_back(own);                                        // AbstractPlayer.getCardPool: its own, then the mods' (the Watcher's asks for purple too)
    if (modOn(MOD_RED) && own != CardColor::Red) v.push_back(CardColor::Red);
    if (modOn(MOD_GREEN) && own != CardColor::Green) v.push_back(CardColor::Green);
    if (modOn(MOD_BLUE) && own != CardColor::Blue) v.push_back(CardColor::Blue);
    if (modOn(MOD_PURPLE)) v.push_back(CardColor::Purple);
    return v;
}

std::pair<Blight, Blight> rollChestBlights(StsRandom& rng, int maxHp) {
    static const Blight k[7] = {BL_ACCURSED, BL_SCATTER, BL_TWISTING, BL_DURIAN, BL_VOID, BL_SHADOWS, BL_REBIRTH};   // chestBlights
    Blight a = k[rng.random((int32_t)6)];
    if (maxHp <= 20) while (a == BL_DURIAN) a = k[rng.random((int32_t)6)];
    std::vector<Blight> rest; for (Blight b : k) if (b != a) rest.push_back(b);
    return {a, rest[rng.random((int32_t)rest.size() - 1)]};
}

std::vector<const char*> modRemovedRelics() {
    std::vector<const char*> v;
    if (modOn(MOD_FLIGHT) || modOn(MOD_UNCERTAIN)) v.push_back("WingedGreaves");
    if (modOn(MOD_DIVERSE)) v.push_back("PrismaticShard");
    if (modOn(MOD_DEADLY_EVENTS)) v.push_back("Juzu Bracelet");
    if (modOn(MOD_HOARDER)) v.push_back("Smiling Mask");
    if (modOn(MOD_DRAFT) || modOn(MOD_SEALED) || modOn(MOD_SHINY) || modOn(MOD_INSANITY)) v.push_back("Pandora's Box");
    return v;
}

uint64_t trialSeedMods(int64_t seed) {
    static const struct { const char* word; uint64_t mods; } k[] = {
        {"RandomMods", modBit(MOD_DAILY_MODS)}, {"DailyMods", modBit(MOD_DAILY_MODS)},
        {"StarterDeck", modBit(MOD_STARTER_DECK) | modBit(MOD_BINARY)}, {"Inception", modBit(MOD_INCEPTION)},
        {"FadeAway", modBit(MOD_NIGHT_TERRORS) | modBit(MOD_TERMINAL)}, {"PraiseSnecko", modBit(MOD_SNECKO)},
        {"YoureTooSlow", modBit(MOD_TIME_DILATION)}, {"MyTrueForm", modBit(MOD_TRUE_FORM)}, {"Draft", modBit(MOD_DRAFT)},
        {"MegaDraft", modBit(MOD_DIVERSE) | modBit(MOD_DRAFT)}, {"1HitWonder", modBit(MOD_ONE_HP)},
        {"MoreCards", modBit(MOD_HOARDER)}, {"Cursed", modBit(MOD_CURSED_RUN)}};
    for (auto& t : k) if (seedFromString(t.word) == seed) return t.mods;
    return 0;
}
} // namespace sts
