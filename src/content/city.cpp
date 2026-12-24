// The City's weak-pool monsters (monsters/city/*): Spheric Guardian, Chosen, Shelled Parasite, Byrd, Mugger, and the
// powers they bring (Flight, Hex). As in Act 1, every RNG draw the original makes is kept (the Mugger's voice lines
// roll on aiRng, even in die()); sounds and animations are logged for the UI.
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include "content/content.h"
#include "core/mods.h"

namespace sts {

namespace {
struct CityPower : Power {
    CityPower(const char* pid, Creature* o, int a, PowerType t = PowerType::Buff) { id = pid; owner = o; amount = a; type = t; }
};

// FlightPower: damage halved (not HP loss or thorns); each hit it survives takes a stack; back to full at the
// start of its turn; gone, the Byrd is grounded (ChangeStateAction "GROUNDED")
struct Flight : CityPower {
    int stored;
    Flight(Creature* o, int a) : CityPower("Flight", o, a), stored(a) { priority = 50; }
    static float taken(float d, DamageType t) { return t != DamageType::HpLoss && t != DamageType::Thorns ? d / 2.0f : d; }
    void atStartOfTurn(Combat&) override { amount = stored; }
    float atDamageFinalReceive(float d, DamageType t, const Card*) override { return taken(d, t); }
    int onAttacked(Combat& c, DamageInfo& info, int dmg) override {
        const bool willLive = taken((float)dmg, info.type) < owner->currentHealth;
        if (info.owner && info.type != DamageType::HpLoss && info.type != DamageType::Thorns && dmg > 0 && willLive) {
            powerFlash(c, *this);
            c.addToBottom(reducePowerAction(owner, owner, "Flight", 1));
        }
        return dmg;
    }
    void onRemove(Combat& c) override { c.addToBottom(changeStateAction(static_cast<Monster*>(owner), "GROUNDED")); }
};

// HexPower: each non-Attack the player plays shuffles `amount` Dazed into the draw pile
struct Hex : CityPower {
    Hex(Creature* o, int a) : CityPower("Hex", o, a, PowerType::Debuff) {}
    void onUseCard(Combat& c, Card& card) override {
        if (card.type == CardType::Attack) return;
        powerFlash(c, *this);
        c.addToBottom(makeTempCardInDrawPileAction(findCardDef("Dazed"), amount, true));
    }
};

// VampireDamageAction: the hit (no cancel check, as the original), then the source heals what got through
struct VampireDamage : Action {
    DamageInfo* ref; AttackEffect fx;
    VampireDamage(Creature* t, DamageInfo& r, AttackEffect f) : ref(&r), fx(f) { target = t; source = r.owner; actionType = ActionType::Damage; }
    void update(Combat& c) override {
        isDone = true;
        c.log(CombatEvent::AttackFx, target, (int)fx, {}, source);
        target->damage(c, *ref);
        if (target->lastDamageTaken > 0) {
            Creature* s = source; int heal = target->lastDamageTaken;
            c.addToTop(lambdaAction([s, heal](Combat& cc) { s->heal(cc, heal); }));
            c.addToTop(vfxAction(nullptr, Vfx::Wait, 0.1f));
        }
        if (c.areMonstersBasicallyDead()) c.clearPostCombatActions();
    }
};

void hitAnim(Combat& c, Monster* m, const DamageInfo& info) {
    if (info.owner && info.type != DamageType::Thorns && info.output > 0) c.animate(m, "Hit|Idle*");
}
} // namespace

std::unique_ptr<Power> makeFlight(Creature* o, int a) { return std::make_unique<Flight>(o, a); }
std::unique_ptr<Power> makeHex(Creature* o, int a) { return std::make_unique<Hex>(o, a); }

// ---- SphericGuardian -----------------------------------------------------------------------------------------
enum : int8_t { SG_SLAM = 1, SG_ACTIVATE = 2, SG_HARDEN = 3, SG_FRAIL = 4 };

SphericGuardian::SphericGuardian(Combat& c, float x, float y) {
    id = "SphericGuardian"; posX = x; posY = y;
    currentHealth = maxHealth = toughHp(20);                  // super(.., 20, ..): no setHp, no monsterHpRng draw
    damageInfos.emplace_back(this, c.ascension >= 2 ? 11 : 10);
}
void SphericGuardian::usePreBattleAction(Combat& c) {
    c.addToBottom(applyPowerAction(c, this, this, makeRedPower("Barricade", this, -1), -1));
    c.addToBottom(applyPowerAction(c, this, this, makeArtifact(this, 3), 3));
    c.addToBottom(gainBlockAction(this, this, 40));
}
void SphericGuardian::takeTurn(Combat& c) {
    switch (nextMove) {
    case SG_SLAM:
        c.addToBottom(changeStateAction(this, "ATTACK"));
        c.addToBottom(vfxAction(nullptr, Vfx::Wait, 0.4f));
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[0], AttackEffect::BluntHeavy));
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[0], AttackEffect::BluntHeavy));
        break;
    case SG_ACTIVATE:
        c.addToBottom(gainBlockAction(this, this, c.ascension >= 17 ? 35 : 25));
        c.addToBottom(vfxAction(nullptr, Vfx::Wait, 0.2f));
        c.addToBottom(sfxAction(std::rand() & 1 ? "SPHERE_DETECT_VO_1" : "SPHERE_DETECT_VO_2"));   // MathUtils.randomBoolean
        break;
    case SG_HARDEN:
        c.addToBottom(gainBlockAction(this, this, 15));
        c.addToBottom(animateAction(this, Motion::FastAttack));
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[0], AttackEffect::BluntHeavy));
        break;
    case SG_FRAIL:
        c.addToBottom(animateAction(this, Motion::SlowAttack));
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[0], AttackEffect::BluntLight));
        c.addToBottom(applyPowerAction(c, &c.player, this, makeFrail(&c.player, 5, true), 5));
        break;
    }
    c.addToBottom(rollMoveAction(this));
}
void SphericGuardian::changeState(Combat& c, const char* s) { if (!std::strcmp(s, "ATTACK")) c.animate(this, "Attack|Idle*"); }
void SphericGuardian::damage(Combat& c, DamageInfo& info) { Monster::damage(c, info); hitAnim(c, this, info); }
void SphericGuardian::getMove(Combat&, int) {
    if (firstMove) { firstMove = false; setMove(SG_ACTIVATE, Intent::Defend); }
    else if (secondMove) { secondMove = false; setMove(SG_FRAIL, Intent::AttackDebuff, damageInfos[0].base); }
    else if (lastMove(SG_SLAM)) setMove(SG_HARDEN, Intent::AttackDefend, damageInfos[0].base);
    else setMove(SG_SLAM, Intent::Attack, damageInfos[0].base, 2, true);
}
void SphericGuardian::die(Combat& c, bool triggerRelics) {
    Monster::die(c, triggerRelics);
    c.addToBottom(sfxAction(std::rand() & 1 ? "SPHERE_DETECT_VO_1" : "SPHERE_DETECT_VO_2"));
}

// ---- Chosen ---------------------------------------------------------------------------------------------------
enum : int8_t { CH_ZAP = 1, CH_DRAIN = 2, CH_DEBILITATE = 3, CH_HEX = 4, CH_POKE = 5 };

Chosen::Chosen(Combat& c, float x, float y) {
    id = "Chosen"; posX = x; posY = -20.0f + y;
    if (c.ascension >= 7) setHp(c, 98, 103); else setHp(c, 95, 99);
    const bool a2 = c.ascension >= 2;
    damageInfos.emplace_back(this, a2 ? 21 : 18);    // zap
    damageInfos.emplace_back(this, a2 ? 12 : 10);    // debilitate
    damageInfos.emplace_back(this, a2 ? 6 : 5);      // poke
}
void Chosen::takeTurn(Combat& c) {
    switch (nextMove) {
    case CH_ZAP:
        c.addToBottom(animateAction(this, Motion::Shake, 0.3f));      // FastShakeAction(0.3, 0.5)
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[0], AttackEffect::Fire));
        break;
    case CH_DRAIN:
        c.addToBottom(applyPowerAction(c, &c.player, this, makeWeak(&c.player, 3, true), 3));
        c.addToBottom(applyPowerAction(c, this, this, makeStrength(this, 3), 3));
        break;
    case CH_DEBILITATE:
        c.addToBottom(animateAction(this, Motion::SlowAttack));
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[1], AttackEffect::SlashHeavy));
        c.addToBottom(applyPowerAction(c, &c.player, this, makeVulnerable(c, &c.player, 2, true), 2));
        break;
    case CH_HEX:
        c.addToBottom(talkAction(this, 0, 0.5f, 2.0f));
        c.addToBottom(changeStateAction(this, "ATTACK"));
        c.addToBottom(vfxAction(nullptr, Vfx::Wait, 0.2f));
        c.addToBottom(applyPowerAction(c, &c.player, this, makeHex(&c.player, 1), 1));
        break;
    case CH_POKE:
        c.addToBottom(animateAction(this, Motion::SlowAttack));
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[2], AttackEffect::SlashHorizontal));
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[2], AttackEffect::SlashVertical));
        break;
    }
    c.addToBottom(rollMoveAction(this));
}
void Chosen::changeState(Combat& c, const char* s) { if (!std::strcmp(s, "ATTACK")) c.animate(this, "Attack|Idle*"); }
void Chosen::damage(Combat& c, DamageInfo& info) { Monster::damage(c, info); hitAnim(c, this, info); }
void Chosen::getMove(Combat& c, int num) {
    auto rest = [&] {
        if (!lastMove(CH_DEBILITATE) && !lastMove(CH_DRAIN)) {
            if (num < 50) setMove(CH_DEBILITATE, Intent::AttackDebuff, damageInfos[1].base);
            else setMove(CH_DRAIN, Intent::Debuff);
        } else if (num < 40) setMove(CH_ZAP, Intent::Attack, damageInfos[0].base);
        else setMove(CH_POKE, Intent::Attack, damageInfos[2].base, 2, true);
    };
    if (c.ascension >= 17) {
        if (!usedHex) { usedHex = true; setMove(CH_HEX, Intent::StrongDebuff); }
        else rest();
    } else if (firstTurn) { firstTurn = false; setMove(CH_POKE, Intent::Attack, damageInfos[2].base, 2, true); }
    else if (!usedHex) { usedHex = true; setMove(CH_HEX, Intent::StrongDebuff); }
    else rest();
}
void Chosen::die(Combat& c, bool triggerRelics) { Monster::die(c, triggerRelics); c.addToTop(sfxAction("CHOSEN_DEATH")); }

// ---- ShelledParasite ------------------------------------------------------------------------------------------
enum : int8_t { SP_FELL = 1, SP_DOUBLE = 2, SP_SUCK = 3, SP_STUNNED = 4 };

ShelledParasite::ShelledParasite(Combat& c, float x, float y) {
    id = "Shelled Parasite"; posX = x; posY = y;
    if (c.ascension >= 7) setHp(c, 70, 75); else setHp(c, 68, 72);
    const bool a2 = c.ascension >= 2;
    damageInfos.emplace_back(this, a2 ? 7 : 6);      // double strike
    damageInfos.emplace_back(this, a2 ? 21 : 18);    // fell
    damageInfos.emplace_back(this, a2 ? 12 : 10);    // suck
}
void ShelledParasite::usePreBattleAction(Combat& c) {
    c.addToBottom(applyPowerAction(c, this, this, makeRedPower("Plated Armor", this, 14), 14));
    c.addToBottom(gainBlockAction(this, this, 14));
}
void ShelledParasite::takeTurn(Combat& c) {
    switch (nextMove) {
    case SP_FELL:
        c.addToBottom(animateAction(this, Motion::SlowAttack));
        c.addToBottom(vfxAction(nullptr, Vfx::Wait, 0.3f));
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[1], AttackEffect::BluntHeavy));
        c.addToBottom(applyPowerAction(c, &c.player, this, makeFrail(&c.player, 2, true), 2));
        break;
    case SP_DOUBLE:
        for (int i = 0; i < 2; i++) {
            c.addToBottom(animateAction(this, Motion::Hop));
            c.addToBottom(vfxAction(nullptr, Vfx::Wait, 0.2f));
            c.addToBottom(monsterDamageAction(&c.player, damageInfos[0], AttackEffect::BluntLight));
        }
        break;
    case SP_SUCK:
        c.addToBottom(changeStateAction(this, "ATTACK"));
        c.addToBottom(vfxAction(nullptr, Vfx::Wait, 0.4f));
        c.addToBottom(vfxAction(&c.player, Vfx::Bite, 0.0f, 1));       // BiteEffect in Color.GOLD (extra 1)
        c.addToBottom(std::make_unique<VampireDamage>(&c.player, damageInfos[2], AttackEffect::None));
        break;
    case SP_STUNNED:
        setMove(SP_FELL, Intent::AttackDebuff, damageInfos[1].base);
        c.addToBottom(textAboveAction(this, 3, true));                 // TextAboveCreatureAction(STUNNED)
        break;
    }
    c.addToBottom(rollMoveAction(this));
}
void ShelledParasite::changeState(Combat& c, const char* s) {
    if (!std::strcmp(s, "ATTACK")) c.animate(this, "Attack|Idle*");
    else if (!std::strcmp(s, "ARMOR_BREAK")) {                         // Plated Armor gone: three hops, stunned
        c.addToBottom(animateAction(this, Motion::Hop));
        c.addToBottom(vfxAction(nullptr, Vfx::Wait, 0.3f));
        c.addToBottom(animateAction(this, Motion::Hop));
        c.addToBottom(vfxAction(nullptr, Vfx::Wait, 0.3f));
        c.addToBottom(animateAction(this, Motion::Hop));
        setMove(SP_STUNNED, Intent::Stun);
        createIntent(c);
    }
}
void ShelledParasite::damage(Combat& c, DamageInfo& info) { Monster::damage(c, info); hitAnim(c, this, info); }
void ShelledParasite::getMove(Combat& c, int num) {
    if (firstMove) {
        firstMove = false;
        if (c.ascension >= 17) setMove(SP_FELL, Intent::AttackDebuff, damageInfos[1].base);
        else if (c.rng->aiRng.randomBoolean()) setMove(SP_DOUBLE, Intent::Attack, damageInfos[0].base, 2, true);
        else setMove(SP_SUCK, Intent::AttackBuff, damageInfos[2].base);
        return;
    }
    if (num < 20) {
        if (!lastMove(SP_FELL)) setMove(SP_FELL, Intent::AttackDebuff, damageInfos[1].base);
        else getMove(c, c.rng->aiRng.random(20, 99));
    } else if (num < 60) {
        if (!lastTwoMoves(SP_DOUBLE)) setMove(SP_DOUBLE, Intent::Attack, damageInfos[0].base, 2, true);
        else setMove(SP_SUCK, Intent::AttackBuff, damageInfos[2].base);
    } else if (!lastTwoMoves(SP_SUCK)) setMove(SP_SUCK, Intent::AttackBuff, damageInfos[2].base);
    else setMove(SP_DOUBLE, Intent::Attack, damageInfos[0].base, 2, true);
}

// ---- Byrd -----------------------------------------------------------------------------------------------------
enum : int8_t { BY_PECK = 1, BY_FLY = 2, BY_SWOOP = 3, BY_STUNNED = 4, BY_HEADBUTT = 5, BY_CAW = 6 };

Byrd::Byrd(Combat& c, float x, float y) {
    id = "Byrd"; posX = x; posY = y;
    if (c.ascension >= 7) setHp(c, 26, 33); else setHp(c, 25, 31);
    flightAmt = c.ascension >= 17 ? 4 : 3;
    peckCount = c.ascension >= 2 ? 6 : 5;
    damageInfos.emplace_back(this, 1);                             // peck
    damageInfos.emplace_back(this, c.ascension >= 2 ? 14 : 12);    // swoop
    damageInfos.emplace_back(this, 3);                             // headbutt
}
void Byrd::usePreBattleAction(Combat& c) { c.addToBottom(applyPowerAction(c, this, this, makeFlight(this, flightAmt), flightAmt)); }
void Byrd::takeTurn(Combat& c) {
    static const char* const kPeck[] = {"MONSTER_BYRD_ATTACK_0", "MONSTER_BYRD_ATTACK_1", "MONSTER_BYRD_ATTACK_2",
                                        "MONSTER_BYRD_ATTACK_3", "MONSTER_BYRD_ATTACK_4", "MONSTER_BYRD_ATTACK_5"};
    switch (nextMove) {
    case BY_PECK:
        c.addToBottom(animateAction(this, Motion::FastAttack));
        for (int i = 0; i < peckCount; i++) {
            c.addToBottom(sfxAction(kPeck[std::rand() % 6]));         // MathUtils.random(0, 5)
            c.addToBottom(monsterDamageAction(&c.player, damageInfos[0], AttackEffect::BluntLight));
        }
        break;
    case BY_FLY:
        isFlying = true;
        c.addToBottom(changeStateAction(this, "FLYING"));
        c.addToBottom(applyPowerAction(c, this, this, makeFlight(this, flightAmt), flightAmt));
        break;
    case BY_SWOOP:
        c.addToBottom(animateAction(this, Motion::SlowAttack));
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[1], AttackEffect::SlashHeavy));
        break;
    case BY_STUNNED:
        c.addToBottom(setAnimationAction(this, "head_lift|idle*"));
        c.addToBottom(textAboveAction(this, 3, true));
        break;
    case BY_HEADBUTT:
        c.addToBottom(animateAction(this, Motion::SlowAttack));
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[2], AttackEffect::BluntHeavy));
        setMove(BY_FLY, Intent::Unknown);
        return;                                                        // no RollMoveAction
    case BY_CAW:
        c.addToBottom(sfxAction("BYRD_DEATH"));
        c.addToBottom(talkAction(this, 0, 1.2f, 1.2f));
        c.addToBottom(applyPowerAction(c, this, this, makeStrength(this, 1), 1));
        break;
    }
    c.addToBottom(rollMoveAction(this));
}
void Byrd::changeState(Combat& c, const char* s) {
    if (!std::strcmp(s, "FLYING")) c.animate(this, "!idle_flap*");       // loadAnimation(flying): the UI reloads the skeleton
    else if (!std::strcmp(s, "GROUNDED")) {
        setMove(BY_STUNNED, Intent::Stun);
        createIntent(c);
        isFlying = false;
        c.animate(this, "!idle*");
    }
}
void Byrd::getMove(Combat& c, int num) {
    auto peck = [&] { setMove(BY_PECK, Intent::Attack, damageInfos[0].base, peckCount, true); };
    if (firstMove) {
        firstMove = false;
        if (c.rng->aiRng.randomBoolean(0.375f)) setMove(BY_CAW, Intent::Buff); else peck();
        return;
    }
    if (!isFlying) { setMove(BY_HEADBUTT, Intent::Attack, damageInfos[2].base); return; }
    if (num < 50) {
        if (lastTwoMoves(BY_PECK)) {
            if (c.rng->aiRng.randomBoolean(0.4f)) setMove(BY_SWOOP, Intent::Attack, damageInfos[1].base);
            else setMove(BY_CAW, Intent::Buff);
        } else peck();
    } else if (num < 70) {
        if (lastMove(BY_SWOOP)) {
            if (c.rng->aiRng.randomBoolean(0.375f)) setMove(BY_CAW, Intent::Buff); else peck();
        } else setMove(BY_SWOOP, Intent::Attack, damageInfos[1].base);
    } else if (lastMove(BY_CAW)) {
        if (c.rng->aiRng.randomBoolean(0.2857f)) setMove(BY_SWOOP, Intent::Attack, damageInfos[1].base); else peck();
    } else setMove(BY_CAW, Intent::Buff);
}
void Byrd::die(Combat& c, bool triggerRelics) { Monster::die(c, triggerRelics); c.addToTop(sfxAction("BYRD_DEATH")); }

// ---- Mugger ---------------------------------------------------------------------------------------------------
// The Looter's City twin: more HP, a Big Swipe for Lunge, 11 block (17 at A17) before escaping; its voice rolls on aiRng.
enum : int8_t { MG_MUG = 1, MG_SMOKE_BOMB = 2, MG_ESCAPE = 3, MG_BIG_SWIPE = 4 };

Mugger::Mugger(Combat& c, float x, float y) {
    id = "Mugger"; posX = x; posY = y;
    goldAmt = c.ascension >= 17 ? 20 : 15;
    if (c.ascension >= 7) setHp(c, 50, 54); else setHp(c, 48, 52);
    damageInfos.emplace_back(this, c.ascension >= 2 ? 11 : 10);
    damageInfos.emplace_back(this, c.ascension >= 2 ? 18 : 16);
}
void Mugger::usePreBattleAction(Combat& c) {
    c.addToBottom(applyPowerAction(c, this, this, makeMarkerPower(this, "Thievery", goldAmt), goldAmt));
}
void Mugger::playSfx(Combat& c) { c.addToBottom(sfxAction(c.rng->aiRng.random((int32_t)2) == 0 ? "VO_MUGGER_1A" : "VO_MUGGER_1B")); }
void Mugger::takeTurn(Combat& c) {
    auto steal = [this](Combat& cc) { stolenGold += std::min(goldAmt, cc.player.gold); };
    switch (nextMove) {
    case MG_MUG:
        playSfx(c);
        if (slashCount == 1 && c.rng->aiRng.randomBoolean(0.6f)) c.addToBottom(talkAction(this, 0, 0.5f, 2.0f));   // SLASH_MSG1
        c.addToBottom(animateAction(this, Motion::SlowAttack));
        c.addToBottom(lambdaAction(steal));
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[0], goldAmt));
        slashCount++;
        if (slashCount == 2) {
            if (c.rng->aiRng.randomBoolean(0.5f)) setMove(MG_SMOKE_BOMB, Intent::Defend);
            else c.addToBottom(setMoveAction(this, MG_BIG_SWIPE, Intent::Attack, damageInfos[1].base));   // MOVES[0]
        } else c.addToBottom(setMoveAction(this, MG_MUG, Intent::Attack, damageInfos[0].base));            // MOVES[1]
        break;
    case MG_SMOKE_BOMB:
        c.addToBottom(gainBlockAction(this, this, c.ascension >= 17 ? 11 + 6 : 11));
        c.addToBottom(setMoveAction(this, MG_ESCAPE, Intent::Escape));
        break;
    case MG_ESCAPE:
        c.addToBottom(talkAction(this, 1, 0.5f, 2.0f));               // RUN_MSG
        c.addToBottom(vfxAction(this, Vfx::SmokeBomb, 0));
        c.addToBottom(escapeAction(this));
        c.addToBottom(setMoveAction(this, MG_ESCAPE, Intent::Escape));
        break;
    case MG_BIG_SWIPE:
        playSfx(c);
        slashCount++;
        c.addToBottom(animateAction(this, Motion::SlowAttack));
        c.addToBottom(lambdaAction(steal));
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[1], goldAmt));
        setMove(MG_SMOKE_BOMB, Intent::Defend);
        break;
    }
}
void Mugger::getMove(Combat&, int) { setMove(MG_MUG, Intent::Attack, damageInfos[0].base); moveName = -1; }   // unnamed
void Mugger::die(Combat& c, bool triggerRelics) {
    if (isDying) return;
    c.addToTop(sfxAction(c.rng->aiRng.random((int32_t)2) == 0 ? "VO_MUGGER_2A" : "VO_MUGGER_2B"));   // playDeathSfx, before super.die
    Monster::die(c, triggerRelics);
}

} // namespace sts
