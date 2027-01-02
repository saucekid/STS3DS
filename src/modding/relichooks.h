// The functions a converted mod's relics answer the port's relic calls with (src/content/relics.cpp's Entry, by the same names).
#pragma once
#include "core/combat.h"

namespace sts::modding {
struct RelicHooks {
    using At = void (*)(Combat&, int); using WithCard = void (*)(Combat&, int, Card&); using WithMonster = void (*)(Combat&, int, Monster&);
    At preDraw, battleStart, victory, preBattle, turnStart, endTurn, bloodied, notBloodied, usePotion, manualDiscard, postDraw, refreshHand, shuffle, gainedBlock;
    WithCard useCard, playCard, exhaust; WithMonster spawn, monsterDeath, blockBroken;
    void (*hpLost)(Combat&, int, int); int (*attackChange)(Combat&, int, DamageInfo&, int); int (*attacked)(Combat&, int, DamageInfo&, int);
    bool (*canPlay)(Combat&, int, const Card&); int (*heal)(Combat&, int, int); int (*loseHpLast)(Combat&, int, int); float (*damageModify)(Combat&, int, float, const Card&);
};
RelicHooks relicHooks();
int relicCounterOf(const RelicDef* d); int relicEnergyOf(const RelicDef* d); int relicHandOf(const RelicDef* d);   // what onEquip gives
} // namespace sts::modding
