// Ported from unlock/UnlockTracker, screens/GameOverScreen and DeathScreen (sts/ decompile, 2.3.4).
#include "core/unlocks.h"
#include <cmath>
#include <cstring>

namespace sts {

static const UnlockItem kBundles[kClassCount][kUnlockLevels][kUnlockBundleSize] = {
    {{{false, "Heavy Blade"}, {false, "Spot Weakness"}, {false, "Limit Break"}},
     {{true, "Omamori"}, {true, "Prayer Wheel"}, {true, "Shovel"}},
     {{false, "Wild Strike"}, {false, "Evolve"}, {false, "Immolate"}},
     {{false, "Havoc"}, {false, "Sentinel"}, {false, "Exhume"}},
     {{true, "Blue Candle"}, {true, "Dead Branch"}, {true, "Singing Bowl"}}},
    {{{false, "Bane"}, {false, "Catalyst"}, {false, "Corpse Explosion"}},
     {{true, "Du-Vu Doll"}, {true, "Smiling Mask"}, {true, "Tiny Chest"}},
     {{false, "Cloak And Dagger"}, {false, "Accuracy"}, {false, "Storm of Steel"}},
     {{true, "Art of War"}, {true, "The Courier"}, {true, "Pandora's Box"}},
     {{false, "Concentrate"}, {false, "Setup"}, {false, "Grand Finale"}}},
    {{{false, "Rebound"}, {false, "Undo"}, {false, "Echo Form"}},
     {{false, "Turbo"}, {false, "Sunder"}, {false, "Meteor Strike"}},
     {{false, "Hyperbeam"}, {false, "Recycle"}, {false, "Core Surge"}},
     {{true, "Cables"}, {true, "Turnip"}, {true, "Runic Capacitor"}},
     {{true, "Emotion Chip"}, {true, "Symbiotic Virus"}, {true, "DataDisk"}}},
    {{{false, "Prostrate"}, {false, "Blasphemy"}, {false, "Devotion"}},
     {{false, "ForeignInfluence"}, {false, "Alpha"}, {false, "MentalFortress"}},
     {{false, "SpiritShield"}, {false, "Wish"}, {false, "Wireheading"}},
     {{true, "Akabeko"}, {true, "Yang"}, {true, "CeramicFish"}},
     {{true, "StrikeDummy"}, {true, "TeardropLocket"}, {true, "CloakClasp"}}}};

const UnlockItem* unlockBundle(PlayerClass c, int level) {
    return level >= 0 && level < kUnlockLevels ? kBundles[(int)c][level] : nullptr;
}

int incrementUnlockRamp(int cost) {
    switch (cost) {
    case 300: return 750;
    case 500: case 750: return 1000;
    case 1000: return 1500;
    case 1500: return 2000;
    case 2000: return 2500;
    case 2500: case 3000: return 3000;
    case 4000: return 4000;
    default: return cost + 250;
    }
}

void addUnlockScore(UnlockProgress& p, int score) {
    int v = p.progress + score;
    if (v < p.cost) { p.progress = v; return; }
    p.level++;                                              // one level a run, however high the score
    p.progress = v - p.cost;
    p.cost = incrementUnlockRamp(p.cost);
    if (p.progress > p.cost) p.progress = p.cost - 1;
}

static int g_levels[kClassCount] = {kUnlockLevels, kUnlockLevels, kUnlockLevels, kUnlockLevels};
static int g_epoch = 0;
void setUnlockLevels(const int levels[kClassCount]) {
    if (!std::memcmp(g_levels, levels, sizeof g_levels)) return;
    std::memcpy(g_levels, levels, sizeof g_levels); g_epoch++;
}
void unlockEverything() { const int all[kClassCount] = {kUnlockLevels, kUnlockLevels, kUnlockLevels, kUnlockLevels}; setUnlockLevels(all); }
void bumpUnlockEpoch() { g_epoch++; }
int unlockEpoch() { return g_epoch; }
static bool locked(bool relic, const char* id) {
    for (int c = 0; c < kClassCount; c++)
        for (int l = g_levels[c] < 0 ? 0 : g_levels[c]; l < kUnlockLevels; l++)
            for (auto& u : kBundles[c][l]) if (u.relic == relic && !std::strcmp(u.id, id)) return true;
    return false;
}
bool isCardLocked(const char* id) { return locked(false, id); }
bool isRelicLocked(const char* id) { return locked(true, id); }

int nextCharacterUnlock(const bool lk[kClassCount], PlayerClass played, bool wonBefore, bool defectThisRun) {
    if (lk[(int)PlayerClass::Silent]) return (int)PlayerClass::Silent;
    if (lk[(int)PlayerClass::Defect]) return played == PlayerClass::Silent ? (int)PlayerClass::Defect : -1;
    return lk[(int)PlayerClass::Watcher] && !defectThisRun && wonBefore ? (int)PlayerClass::Watcher : -1;
}

void UnlockBar::begin(const UnlockProgress& p, int s) {
    *this = UnlockBar{};
    score = s; level = p.level;
    if (level >= kUnlockLevels) return;
    maxLevel = false;
    whir = s == 0;                                          // nothing to add: no whir
    progress = start = (float)p.progress; cost = p.cost; nextCost = incrementUnlockRamp(cost);
    target = progress + s;
    if (target >= cost) {
        bundle = level;
        if (level == kUnlockLevels - 1) target = (float)cost;
        else if (target > cost - progress + nextCost - 1.0f) target = cost - progress + nextCost - 1.0f;
    }
    percent = start / cost;
}

int UnlockBar::tick(float dt) {
    if (maxLevel) return None;
    int ev = None;
    timer -= dt; if (timer < 0) timer = 0;
    if (timer > 2) return None;                             // the second after a level: the bar waits, empty
    if (!whir) { whir = true; ev |= PlayWhir; }
    const float u = timer / 2;
    progress = target + (start - target) * u * u;           // Interpolation.pow2In
    if (progress >= cost && level != kUnlockLevels) {
        ev |= LevelUp;
        if (level == kUnlockLevels - 1) { progress = (float)cost; level++; }
        else {
            ev |= StopWhir;
            target = score - (cost - start);
            timer = 3; whir = false;
            progress = start = 0;
            if (target > nextCost - 1) target = (float)(nextCost - 1);
            cost = nextCost; level++;
        }
    }
    percent = progress / cost;
    return ev;
}

static const BossKey kBosses[3][3] = {
    {{"The Guardian", "GUARDIAN"}, {"Hexaghost", "GHOST"}, {"Slime Boss", "SLIME"}},
    {{"Champ", "CHAMP"}, {"Automaton", "AUTOMATON"}, {"Collector", "COLLECTOR"}},
    {{"Awakened One", "CROW"}, {"Donu and Deca", "DONUT"}, {"Time Eater", "WIZARD"}}};
const BossKey* actBossKeys(int act) { return kBosses[act >= 3 ? 2 : act == 2 ? 1 : 0]; }
const char* bossSeenKey(const char* boss) {
    for (auto& a : kBosses) for (auto& b : a) if (!std::strcmp(b.boss, boss)) return b.key;
    return nullptr;
}

} // namespace sts
