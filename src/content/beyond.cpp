// The Beyond's weak-pool monsters (monsters/beyond/*): Darkling, Orb Walker, and the Ancient Shapes (Repulsor,
// Spiker, Exploder), with the powers they bring (Life Link, Generic Strength Up, Explosive). Every RNG draw the
// original makes is kept: the Orb Walker's constructor rolls its HP twice (the super call's, then setHp's), the
// Darkling's Nip damage is a monsterHpRng draw. Sounds and animations are logged for the UI.
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include "content/content.h"
#include "core/character.h"
#include "core/mods.h"

namespace sts {

namespace {
struct BeyondPower : Power {
    BeyondPower(const char* pid, Creature* o, int a, PowerType t = PowerType::Buff) { id = pid; owner = o; amount = a; type = t; }
};

// RegrowPower ("Life Link"): no behaviour of its own; the Darkling's damage() does the work
struct LifeLink : BeyondPower {
    explicit LifeLink(Creature* o) : BeyondPower("Life Link", o, -1) {}
};

// GenericStrengthUpPower: Strength at the end of each round
struct GenericStrengthUp : BeyondPower {
    GenericStrengthUp(Creature* o, int a) : BeyondPower("Generic Strength Up Power", o, a) {}
    void atEndOfRound(Combat& c) override {
        powerFlash(c, *this);
        c.addToBottom(applyPowerAction(c, owner, owner, makeStrength(owner, amount), amount));
    }
};

// ExplosivePower: counts down on its owner's turns; at 1 it blows up for 30 (thorns-type) and kills its owner
struct Explosive : BeyondPower {
    Explosive(Creature* o, int a) : BeyondPower("Explosive", o, a) {}
    void duringTurn(Combat& c) override {
        if (amount == 1 && !owner->isDying) {
            c.addToBottom(vfxAction(owner, Vfx::ExplosionSmall, 0.1f));
            c.addToBottom(suicideAction(static_cast<Monster*>(owner), true));
            c.addToBottom(damageAction(&c.player, DamageInfo(owner, 30, DamageType::Thorns), AttackEffect::Fire));
        } else c.addToBottom(reducePowerAction(owner, owner, "Explosive", 1));
    }
};

void hitAnim(Combat& c, Monster* m, const DamageInfo& info, const char* spec) {
    if (info.owner && info.type != DamageType::Thorns && info.output > 0) c.animate(m, spec);
}
} // namespace

// ---- Darkling -------------------------------------------------------------------------------------------------
enum : int8_t { DK_CHOMP = 1, DK_HARDEN = 2, DK_NIP = 3, DK_COUNT = 4, DK_REINCARNATE = 5 };

Darkling::Darkling(Combat& c, float x, float y) {
    id = "Darkling"; posX = x; posY = y + 20.0f;
    if (c.ascension >= 7) setHp(c, 50, 59); else setHp(c, 48, 56);
    int chomp, nip;
    if (c.ascension >= 2) { chomp = 9; nip = c.rng->monsterHpRng.random(9, 13); }
    else { chomp = 8; nip = c.rng->monsterHpRng.random(7, 11); }
    damageInfos.emplace_back(this, chomp);
    damageInfos.emplace_back(this, nip);
}
void Darkling::usePreBattleAction(Combat& c) {
    c.cannotLose = true;
    c.addToBottom(applyPowerAction(c, this, this, std::make_unique<LifeLink>(this), -1));
}
void Darkling::takeTurn(Combat& c) {
    switch (nextMove) {
    case DK_CHOMP:
        c.addToBottom(changeStateAction(this, "ATTACK"));
        c.addToBottom(vfxAction(nullptr, Vfx::Wait, 0.5f));
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[0], AttackEffect::BluntHeavy));
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[0], AttackEffect::BluntHeavy));
        break;
    case DK_HARDEN:
        c.addToBottom(gainBlockAction(this, this, 12));
        if (c.ascension >= 17) c.addToBottom(applyPowerAction(c, this, this, makeStrength(this, 2), 2));
        break;
    case DK_NIP:
        c.addToBottom(animateAction(this, Motion::FastAttack));
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[1], AttackEffect::BluntLight));
        break;
    case DK_COUNT:
        c.addToBottom(textAboveAction(this, 0, false));
        break;
    case DK_REINCARNATE: {
        // MathUtils.randomBoolean / random(-0.1, 0.1): the display generator
        c.addToBottom(sfxAction(std::rand() % 2 ? "DARKLING_REGROW_2" : "DARKLING_REGROW_1", 0.1f));
        Monster* self = this;
        c.addToBottom(lambdaAction([self](Combat& cc) { self->heal(cc, self->maxHealth / 2); }));   // HealAction
        c.addToBottom(changeStateAction(this, "REVIVE"));
        c.addToBottom(applyPowerAction(c, this, this, std::make_unique<LifeLink>(this), 1));
        for (int i = 0; i < (int)c.relics.size(); i++) relicOnSpawnMonster(c, i, *this);
        break;
    }
    }
    c.addToBottom(rollMoveAction(this));
}
void Darkling::getMove(Combat& c, int num) {
    const Intent harden = c.ascension >= 17 ? Intent::DefendBuff : Intent::Defend;
    if (halfDead) { setMove(DK_REINCARNATE, Intent::Buff); return; }
    if (firstMove) {
        if (num < 50) setMove(DK_HARDEN, harden); else setMove(DK_NIP, Intent::Attack, damageInfos[1].base);
        firstMove = false;
        return;
    }
    if (num < 40) {
        int idx = -1;
        for (int i = (int)c.monsters.size() - 1; i >= 0; i--) if (c.monsters[(size_t)i].get() == this) { idx = i; break; }   // lastIndexOf
        if (!lastMove(DK_CHOMP) && idx % 2 == 0) setMove(DK_CHOMP, Intent::Attack, damageInfos[0].base, 2, true);
        else getMove(c, c.rng->aiRng.random(40, 99));
    } else if (num < 70) {
        if (!lastMove(DK_HARDEN)) setMove(DK_HARDEN, harden);
        else setMove(DK_NIP, Intent::Attack, damageInfos[1].base);
    } else if (!lastTwoMoves(DK_NIP)) setMove(DK_NIP, Intent::Attack, damageInfos[1].base);
    else getMove(c, c.rng->aiRng.random(0, 99));
}
void Darkling::changeState(Combat& c, const char* s) {
    if (!std::strcmp(s, "ATTACK")) c.animate(this, "Attack|Idle*");
    else if (!std::strcmp(s, "REVIVE")) halfDead = false;
}
void Darkling::damage(Combat& c, DamageInfo& info) {
    Monster::damage(c, info);
    if (currentHealth <= 0 && !halfDead) {
        halfDead = true;
        for (auto& p : powers) p->onDeath(c);
        for (int i = 0; i < (int)c.relics.size(); i++) relicOnMonsterDeath(c, i, *this);
        powers.clear();
        bool allDead = true;
        for (auto& m : c.monsters) if (m->id == "Darkling" && !m->halfDead) allDead = false;
        if (!allDead) {
            if (nextMove != DK_COUNT) {
                setMove(DK_COUNT, Intent::Unknown);
                createIntent(c);
                c.addToBottom(setMoveAction(this, DK_COUNT, Intent::Unknown));
            }
        } else {
            c.cannotLose = false;
            halfDead = false;
            for (auto& m : c.monsters) m->die(c);
        }
    } else hitAnim(c, this, info, "Hit|Idle*");
}
void Darkling::die(Combat& c, bool triggerRelics) {
    if (!c.cannotLose) Monster::die(c, triggerRelics);
}

// ---- Orb Walker -----------------------------------------------------------------------------------------------
enum : int8_t { OW_LASER = 1, OW_CLAW = 2 };

OrbWalker::OrbWalker(Combat& c, float x, float y) {
    id = "Orb Walker"; posX = x; posY = y;
    currentHealth = maxHealth = c.rng->monsterHpRng.random(90, 96);   // the super call's own draw
    if (c.ascension >= 7) setHp(c, 92, 102); else setHp(c, 90, 96);
    damageInfos.emplace_back(this, c.ascension >= 2 ? 11 : 10);      // laser
    damageInfos.emplace_back(this, c.ascension >= 2 ? 16 : 15);      // claw
}
void OrbWalker::usePreBattleAction(Combat& c) {
    const int n = c.ascension >= 17 ? 5 : 3;
    c.addToBottom(applyPowerAction(c, this, this, std::make_unique<GenericStrengthUp>(this, n), n));
}
void OrbWalker::takeTurn(Combat& c) {
    switch (nextMove) {
    case OW_LASER: {
        c.addToBottom(changeStateAction(this, "ATTACK"));
        c.addToBottom(vfxAction(nullptr, Vfx::Wait, 0.4f));
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[0], AttackEffect::Fire));
        const CardDef* burn = findCardDef("Burn");   // MakeTempCardInDiscardAndDeckAction: one in the draw pile (a random spot), one in the discard
        c.addToBottom(makeTempCardInDrawPileAction(burn, 1, true));
        c.addToBottom(makeTempCardInDiscardAction(burn, 1));
        break;
    }
    case OW_CLAW:
        c.addToBottom(animateAction(this, Motion::SlowAttack));
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[1], AttackEffect::SlashHeavy));
        break;
    }
    c.addToBottom(rollMoveAction(this));
}
void OrbWalker::getMove(Combat&, int num) {
    auto laser = [&] { setMove(OW_LASER, Intent::AttackDebuff, damageInfos[0].base); };
    auto claw = [&] { setMove(OW_CLAW, Intent::Attack, damageInfos[1].base); };
    if (num < 40) { if (!lastTwoMoves(OW_CLAW)) claw(); else laser(); }
    else if (!lastTwoMoves(OW_LASER)) laser();
    else claw();
}
void OrbWalker::damage(Combat& c, DamageInfo& info) { Monster::damage(c, info); hitAnim(c, this, info, "Hit|Idle*"); }
void OrbWalker::changeState(Combat& c, const char* s) { if (!std::strcmp(s, "ATTACK")) c.animate(this, "Attack|Idle*"); }

// ---- Repulsor -------------------------------------------------------------------------------------------------
enum : int8_t { RP_DAZE = 1, RP_ATTACK = 2 };

Repulsor::Repulsor(Combat& c, float x, float y) {
    id = "Repulsor"; posX = x; posY = y + 10.0f;
    if (c.ascension >= 7) setHp(c, 31, 38); else setHp(c, 29, 35);
    damageInfos.emplace_back(this, c.ascension >= 2 ? 13 : 11);
}
void Repulsor::takeTurn(Combat& c) {
    switch (nextMove) {
    case RP_DAZE: c.addToBottom(makeTempCardInDrawPileAction(findCardDef("Dazed"), 2, true)); break;
    case RP_ATTACK:
        c.addToBottom(animateAction(this, Motion::SlowAttack));
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[0], AttackEffect::SlashHorizontal));
        break;
    }
    c.addToBottom(rollMoveAction(this));
}
void Repulsor::getMove(Combat&, int num) {
    if (num < 20 && !lastMove(RP_ATTACK)) setMove(RP_ATTACK, Intent::Attack, damageInfos[0].base);
    else setMove(RP_DAZE, Intent::Debuff);
}

// ---- Spiker ---------------------------------------------------------------------------------------------------
enum : int8_t { SK_ATTACK = 1, SK_BUFF_THORNS = 2 };

Spiker::Spiker(Combat& c, float x, float y) {
    id = "Spiker"; posX = x; posY = y + 10.0f;
    if (c.ascension >= 7) setHp(c, 44, 60); else setHp(c, 42, 56);
    startingThorns = c.ascension >= 2 ? 4 : 3;
    damageInfos.emplace_back(this, c.ascension >= 2 ? 9 : 7);
}
void Spiker::usePreBattleAction(Combat& c) {
    const int n = c.ascension >= 17 ? startingThorns + 3 : startingThorns;
    c.addToBottom(applyPowerAction(c, this, this, makeRedPower("Thorns", this, n), n));
}
void Spiker::takeTurn(Combat& c) {
    switch (nextMove) {
    case SK_ATTACK:
        c.addToBottom(animateAction(this, Motion::SlowAttack));
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[0], AttackEffect::SlashHorizontal));
        break;
    case SK_BUFF_THORNS:
        thornsCount++;
        c.addToBottom(applyPowerAction(c, this, this, makeRedPower("Thorns", this, 2), 2));
        break;
    }
    c.addToBottom(rollMoveAction(this));
}
void Spiker::getMove(Combat&, int num) {
    if (thornsCount > 5) setMove(SK_ATTACK, Intent::Attack, damageInfos[0].base);
    else if (num < 50 && !lastMove(SK_ATTACK)) setMove(SK_ATTACK, Intent::Attack, damageInfos[0].base);
    else setMove(SK_BUFF_THORNS, Intent::Buff);
}

// ---- Exploder -------------------------------------------------------------------------------------------------
enum : int8_t { EX_ATTACK = 1, EX_BLOCK = 2 };

Exploder::Exploder(Combat& c, float x, float y) {
    id = "Exploder"; posX = x; posY = y + 10.0f;
    if (c.ascension >= 7) setHp(c, 30, 35); else setHp(c, 30, 30);
    damageInfos.emplace_back(this, c.ascension >= 2 ? 11 : 9);
}
void Exploder::usePreBattleAction(Combat& c) {
    c.addToBottom(applyPowerAction(c, this, this, std::make_unique<Explosive>(this, 3), 3));
}
void Exploder::takeTurn(Combat& c) {
    turnCount++;
    if (nextMove == EX_ATTACK) {
        c.addToBottom(animateAction(this, Motion::SlowAttack));
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[0], AttackEffect::Fire));
    }
    c.addToBottom(rollMoveAction(this));
}
void Exploder::getMove(Combat&, int) {
    if (turnCount < 2) setMove(EX_ATTACK, Intent::Attack, damageInfos[0].base);
    else setMove(EX_BLOCK, Intent::Unknown);
}

} // namespace sts

// ======== The Beyond, strong pool: Spire Growth, Transient, Maw, Writhing Mass ========
namespace sts {
namespace {
// ConstrictedPower: at the end of its owner's turn, `amount` thorns-type damage from its source
struct Constricted : BeyondPower {
    Creature* source;
    Constricted(Creature* o, Creature* s, int a) : BeyondPower("Constricted", o, a, PowerType::Debuff), source(s) { priority = 105; }
    void atEndOfTurn(Combat& c, bool) override {
        powerFlash(c, *this, false);
        c.addToBottom(sfxAction("POWER_CONSTRICTED", 0.05f));   // playApplyPowerSfx
        c.addToBottom(damageAction(owner, DamageInfo(source, amount, DamageType::Thorns)));
    }
};
// FadingPower: counts down on its owner's turns; at 1 its owner dies
struct Fading : BeyondPower {
    Fading(Creature* o, int a) : BeyondPower("Fading", o, a) {}
    void duringTurn(Combat& c) override {
        if (amount == 1 && !owner->isDying) {
            c.addToBottom(vfxAction(owner, Vfx::ExplosionSmall, 0.1f));
            c.addToBottom(suicideAction(static_cast<Monster*>(owner), true));
        } else c.addToBottom(reducePowerAction(owner, owner, "Fading", 1));
    }
};
// ShiftingPower: HP lost comes off its Strength until the end of the turn (GainStrengthPower gives it back)
struct Shifting : BeyondPower {
    explicit Shifting(Creature* o) : BeyondPower("Shifting", o, -1) {}
    int onAttacked(Combat& c, DamageInfo&, int dmg) override {
        if (dmg > 0) {
            c.addToTop(applyPowerAction(c, owner, owner, makeStrength(owner, -dmg), -dmg));
            if (!owner->hasPower("Artifact")) c.addToTop(applyPowerAction(c, owner, owner, makeRedPower("Shackled", owner, dmg), dmg));
            powerFlash(c, *this);
        }
        return dmg;
    }
};
// ReactivePower ("Compulsive"): an attack it survives rolls a new move
struct Reactive : BeyondPower {
    explicit Reactive(Creature* o) : BeyondPower("Compulsive", o, -1) { priority = 50; }
    int onAttacked(Combat& c, DamageInfo& info, int dmg) override {
        if (info.owner && info.type != DamageType::HpLoss && info.type != DamageType::Thorns && dmg > 0 && dmg < owner->currentHealth) {
            powerFlash(c, *this);
            c.addToBottom(rollMoveAction(static_cast<Monster*>(owner)));
        }
        return dmg;
    }
};
// AddCardToDeckAction: the run's deck is the UI's, so this logs the card for it
ActionPtr addCardToDeckAction(const char* cardId) {
    return lambdaAction([cardId](Combat& c) { c.log(CombatEvent::ToDeck, &c.player, 0, cardId); });
}
} // namespace

// ---- Spire Growth ---------------------------------------------------------------------------------------------
enum : int8_t { SG2_TACKLE = 1, SG2_CONSTRICT = 2, SG2_SMASH = 3 };

SpireGrowth::SpireGrowth(Combat& c) {
    id = "Serpent"; posX = 0; posY = 10;
    if (c.ascension >= 7) setHp(c, 190, 190); else setHp(c, 170, 170);
    damageInfos.emplace_back(this, c.ascension >= 2 ? 18 : 16);
    damageInfos.emplace_back(this, c.ascension >= 2 ? 25 : 22);
}
void SpireGrowth::takeTurn(Combat& c) {
    switch (nextMove) {
    case SG2_TACKLE:
        c.addToBottom(animateAction(this, Motion::FastAttack));
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[0], AttackEffect::BluntHeavy));
        break;
    case SG2_CONSTRICT: {
        c.addToBottom(animateAction(this, Motion::SlowAttack));
        const int n = c.ascension >= 17 ? 12 : 10;
        c.addToBottom(applyPowerAction(c, &c.player, this, std::make_unique<Constricted>(&c.player, this, n), n));
        break;
    }
    case SG2_SMASH:
        c.addToBottom(changeStateAction(this, "ATTACK"));
        c.addToBottom(vfxAction(nullptr, Vfx::Wait, 0.4f));
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[1], AttackEffect::BluntHeavy));
        break;
    }
    c.addToBottom(rollMoveAction(this));
}
void SpireGrowth::getMove(Combat& c, int num) {
    const bool constricted = c.player.hasPower("Constricted");
    auto tackle = [&] { setMove(SG2_TACKLE, Intent::Attack, damageInfos[0].base); };
    if (c.ascension >= 17 && !constricted && !lastMove(SG2_CONSTRICT)) setMove(SG2_CONSTRICT, Intent::StrongDebuff);
    else if (num < 50 && !lastTwoMoves(SG2_TACKLE)) tackle();
    else if (!constricted && !lastMove(SG2_CONSTRICT)) setMove(SG2_CONSTRICT, Intent::StrongDebuff);
    else if (!lastTwoMoves(SG2_SMASH)) setMove(SG2_SMASH, Intent::Attack, damageInfos[1].base);
    else tackle();
}
void SpireGrowth::damage(Combat& c, DamageInfo& info) { Monster::damage(c, info); hitAnim(c, this, info, "Hurt|Idle*"); }
void SpireGrowth::changeState(Combat& c, const char* s) { if (!std::strcmp(s, "ATTACK")) c.animate(this, "Attack|Idle*"); }

// ---- Transient ------------------------------------------------------------------------------------------------
Transient::Transient(Combat& c) {
    id = "Transient"; posX = 0; posY = 20;
    currentHealth = maxHealth = toughHp(999);                 // super(.., 999, ..): no setHp
    startingDeathDmg = c.ascension >= 2 ? 40 : 30;
    for (int i = 0; i <= 6; i++) damageInfos.emplace_back(this, startingDeathDmg + 10 * i);
}
void Transient::usePreBattleAction(Combat& c) {
    const int n = c.ascension >= 17 ? 6 : 5;
    c.addToBottom(applyPowerAction(c, this, this, std::make_unique<Fading>(this, n), n));
    c.addToBottom(applyPowerAction(c, this, this, std::make_unique<Shifting>(this), -1));
}
void Transient::takeTurn(Combat& c) {
    if (nextMove != 1) return;
    c.addToBottom(changeStateAction(this, "ATTACK"));
    c.addToBottom(vfxAction(nullptr, Vfx::Wait, 0.4f));
    c.addToBottom(monsterDamageAction(&c.player, damageInfos[(size_t)std::min(count, 6)], AttackEffect::BluntHeavy));
    count++;
    setMove(1, Intent::Attack, startingDeathDmg + count * 10);   // no RollMoveAction
}
void Transient::getMove(Combat&, int) { setMove(1, Intent::Attack, startingDeathDmg + count * 10); }
void Transient::damage(Combat& c, DamageInfo& info) { Monster::damage(c, info); hitAnim(c, this, info, "Hurt|Idle*"); }
void Transient::changeState(Combat& c, const char* s) { if (!std::strcmp(s, "ATTACK")) c.animate(this, "Attack|Idle*"); }

// ---- Maw ------------------------------------------------------------------------------------------------------
enum : int8_t { MW_ROAR = 2, MW_SLAM = 3, MW_DROOL = 4, MW_NOM = 5 };

Maw::Maw(Combat& c, float x, float y) {
    id = "Maw"; posX = x; posY = y;
    currentHealth = maxHealth = toughHp(300);
    strUp = c.ascension >= 17 ? 5 : 3; terrifyDur = c.ascension >= 17 ? 5 : 3;
    damageInfos.emplace_back(this, c.ascension >= 2 ? 30 : 25);
    damageInfos.emplace_back(this, 5);
}
void Maw::takeTurn(Combat& c) {
    switch (nextMove) {
    case MW_ROAR:
        c.addToBottom(sfxAction("MAW_DEATH", 0.1f));
        c.addToBottom(shoutAction(this, 0, 1.0f, 2.0f));
        c.addToBottom(applyPowerAction(c, &c.player, this, makeWeak(&c.player, terrifyDur, true), terrifyDur));
        c.addToBottom(applyPowerAction(c, &c.player, this, makeFrail(&c.player, terrifyDur, true), terrifyDur));
        roared = true;
        break;
    case MW_SLAM:
        c.addToBottom(animateAction(this, Motion::SlowAttack));
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[0], AttackEffect::BluntHeavy));
        break;
    case MW_DROOL: c.addToBottom(applyPowerAction(c, this, this, makeStrength(this, strUp), strUp)); break;
    case MW_NOM:
        c.addToBottom(animateAction(this, Motion::SlowAttack));
        for (int i = 0; i < turnCount / 2; i++) {
            c.addToBottom(vfxAction(&c.player, Vfx::Bite, 0.0f, 3));   // BiteEffect, Color.SKY, +-50
            c.addToBottom(monsterDamageAction(&c.player, damageInfos[1], AttackEffect::None));
        }
        break;
    }
    c.addToBottom(rollMoveAction(this));
}
void Maw::getMove(Combat&, int num) {
    turnCount++;
    if (!roared) setMove(MW_ROAR, Intent::StrongDebuff);
    else if (num < 50 && !lastMove(MW_NOM)) {
        if (turnCount / 2 <= 1) setMove(MW_NOM, Intent::Attack, damageInfos[1].base);
        else setMove(MW_NOM, Intent::Attack, damageInfos[1].base, turnCount / 2, true);
    } else if (!lastMove(MW_SLAM) && !lastMove(MW_NOM)) setMove(MW_SLAM, Intent::Attack, damageInfos[0].base);
    else setMove(MW_DROOL, Intent::Buff);
}
void Maw::die(Combat& c, bool triggerRelics) { Monster::die(c, triggerRelics); c.addToTop(sfxAction("MAW_DEATH")); }

// ---- Writhing Mass --------------------------------------------------------------------------------------------
enum : int8_t { WM_BIG_HIT = 0, WM_MULTI_HIT = 1, WM_ATTACK_BLOCK = 2, WM_ATTACK_DEBUFF = 3, WM_MEGA_DEBUFF = 4 };

WrithingMass::WrithingMass(Combat& c) {
    id = "WrithingMass"; posX = 0; posY = 15;
    if (c.ascension >= 7) setHp(c, 175, 175); else setHp(c, 160, 160);
    const bool a2 = c.ascension >= 2;
    damageInfos.emplace_back(this, a2 ? 38 : 32);
    damageInfos.emplace_back(this, a2 ? 9 : 7);
    damageInfos.emplace_back(this, a2 ? 16 : 15);
    damageInfos.emplace_back(this, a2 ? 12 : 10);
}
void WrithingMass::usePreBattleAction(Combat& c) {
    c.addToBottom(applyPowerAction(c, this, this, std::make_unique<Reactive>(this), -1));
    c.addToBottom(applyPowerAction(c, this, this, makeMalleable(this, 3), 3));   // MalleablePower(owner): 3
}
void WrithingMass::takeTurn(Combat& c) {
    switch (nextMove) {
    case WM_BIG_HIT:
        c.addToBottom(changeStateAction(this, "ATTACK"));
        c.addToBottom(vfxAction(nullptr, Vfx::Wait, 0.4f));
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[0], AttackEffect::SlashHeavy));
        break;
    case WM_MULTI_HIT:
        c.addToBottom(animateAction(this, Motion::SlowAttack));
        for (int i = 0; i < 3; i++) c.addToBottom(monsterDamageAction(&c.player, damageInfos[1], AttackEffect::BluntLight));
        break;
    case WM_ATTACK_BLOCK:
        c.addToBottom(animateAction(this, Motion::FastAttack));
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[2], AttackEffect::BluntHeavy));
        c.addToBottom(gainBlockAction(this, this, damageInfos[2].base));
        break;
    case WM_ATTACK_DEBUFF:
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[3], AttackEffect::BluntHeavy));
        c.addToBottom(applyPowerAction(c, &c.player, this, makeWeak(&c.player, 2, true), 2));
        c.addToBottom(applyPowerAction(c, &c.player, this, makeVulnerable(c, &c.player, 2, true), 2));
        c.addToBottom(animateAction(this, Motion::FastAttack));
        break;
    case WM_MEGA_DEBUFF:
        usedMegaDebuff = true;
        c.addToBottom(animateAction(this, Motion::Shake, 0.5f));   // FastShakeAction(0.5, 0.2)
        c.addToBottom(addCardToDeckAction("Parasite"));
        break;
    }
    c.addToBottom(rollMoveAction(this));
}
void WrithingMass::getMove(Combat& c, int num) {
    StsRandom& ai = c.rng->aiRng;
    if (firstMove) {
        firstMove = false;
        if (num < 33) setMove(WM_MULTI_HIT, Intent::Attack, damageInfos[1].base, 3, true);
        else if (num < 66) setMove(WM_ATTACK_BLOCK, Intent::AttackDefend, damageInfos[2].base);
        else setMove(WM_ATTACK_DEBUFF, Intent::AttackDebuff, damageInfos[3].base);
        return;
    }
    if (num < 10) {
        if (!lastMove(WM_BIG_HIT)) setMove(WM_BIG_HIT, Intent::Attack, damageInfos[0].base);
        else getMove(c, ai.random(10, 99));
    } else if (num < 20) {
        if (!usedMegaDebuff && !lastMove(WM_MEGA_DEBUFF)) setMove(WM_MEGA_DEBUFF, Intent::StrongDebuff);
        else if (ai.randomBoolean(0.1f)) setMove(WM_BIG_HIT, Intent::Attack, damageInfos[0].base);
        else getMove(c, ai.random(20, 99));
    } else if (num < 40) {
        if (!lastMove(WM_ATTACK_DEBUFF)) setMove(WM_ATTACK_DEBUFF, Intent::AttackDebuff, damageInfos[3].base);
        else if (ai.randomBoolean(0.4f)) getMove(c, ai.random((int32_t)19));
        else getMove(c, ai.random(40, 99));
    } else if (num < 70) {
        if (!lastMove(WM_MULTI_HIT)) setMove(WM_MULTI_HIT, Intent::Attack, damageInfos[1].base, 3, true);
        else if (ai.randomBoolean(0.3f)) setMove(WM_ATTACK_BLOCK, Intent::AttackDefend, damageInfos[2].base);
        else getMove(c, ai.random((int32_t)39));
    } else if (!lastMove(WM_ATTACK_BLOCK)) setMove(WM_ATTACK_BLOCK, Intent::AttackDefend, damageInfos[2].base);
    else getMove(c, ai.random((int32_t)69));
    createIntent(c);
}
void WrithingMass::damage(Combat& c, DamageInfo& info) {
    if (info.owner && info.type != DamageType::Thorns && info.output > 0) c.animate(this, "Hit|Idle*");
    Monster::damage(c, info);
}
void WrithingMass::changeState(Combat& c, const char* s) { if (!std::strcmp(s, "ATTACK")) c.animate(this, "Attack|Idle*"); }

} // namespace sts

// ======== The Beyond's elites: Giant Head, Nemesis, Reptomancer (with its Snake Daggers) ========
namespace sts {
namespace {
// SlowPower: each card played adds 1; attacks hit 10% harder per point; back to 0 at the end of the round
struct Slow : BeyondPower {
    Slow(Creature* o, int a) : BeyondPower("Slow", o, a, PowerType::Debuff) {}
    void atEndOfRound(Combat&) override { amount = 0; }
    void onAfterUseCard(Combat& c, Card&) override { c.addToBottom(applyPowerAction(c, owner, owner, std::make_unique<Slow>(owner, 1), 1)); }
    float atDamageReceive(float d, DamageType t, const Card*) override { return t == DamageType::Normal ? d * (1.0f + amount * 0.1f) : d; }
};
// IntangiblePower (the monsters'): every hit to 1; it skips the end of the turn it was applied in
struct Intangible : BeyondPower {
    bool justApplied = true;
    Intangible(Creature* o, int a) : BeyondPower("Intangible", o, a) { priority = 75; }
    float atDamageFinalReceive(float d, DamageType, const Card*) override { return d > 1 ? 1 : d; }
    void atEndOfTurn(Combat& c, bool) override {
        if (justApplied) { justApplied = false; return; }
        powerFlash(c, *this);
        if (amount == 0) c.addToBottom(removeSpecificPowerAction(owner, owner, "Intangible"));
        else c.addToBottom(reducePowerAction(owner, owner, "Intangible", 1));
    }
};
// ShoutAction with its own text (the Giant Head's countdown, "#r~5...~"): line 127 marks a literal line
ActionPtr shoutTextAction(Monster* m, std::string text, float dur, float bubble) {
    return lambdaAction([m, text, dur, bubble](Combat& c) {
        c.log(CombatEvent::Talk, m, 127 | ((int)(dur * 100 + 0.5f) << 8) | ((int)(bubble * 100 + 0.5f) << 20), text, nullptr, CombatEvent::Shout);
    }, ActionType::Text);
}
const char* pick(const char* const* keys, int n) { return keys[std::rand() % n]; }   // MathUtils.random (not a run RNG)
} // namespace

// ---- Giant Head -----------------------------------------------------------------------------------------------
enum : int8_t { GH_GLARE = 1, GH_IT_IS_TIME = 2, GH_COUNT = 3 };

GiantHead::GiantHead(Combat& c) {
    id = "GiantHead"; type = EnemyType::Elite; posX = -70.0f; posY = 40.0f;
    if (c.ascension >= 8) setHp(c, 520, 520); else setHp(c, 500, 500);
    startingDeathDmg = c.ascension >= 3 ? 40 : 30;
    damageInfos.emplace_back(this, 13);
    for (int i = 0; i < 7; i++) damageInfos.emplace_back(this, startingDeathDmg + 5 * i);
}
void GiantHead::usePreBattleAction(Combat& c) {
    c.addToBottom(applyPowerAction(c, this, this, std::make_unique<Slow>(this, 0), 0));
    if (c.ascension >= 18) count--;
}
void GiantHead::takeTurn(Combat& c) {
    static const char* const kVo[] = {"VO_GIANTHEAD_1A", "VO_GIANTHEAD_1B", "VO_GIANTHEAD_1C"};
    switch (nextMove) {
    case GH_GLARE:
        c.addToBottom(sfxAction(pick(kVo, 3)));
        c.addToBottom(shoutTextAction(this, "#r~" + std::to_string(count) + "...~", 1.7f, 1.7f));
        c.addToBottom(applyPowerAction(c, &c.player, this, makeWeak(&c.player, 1, true), 1));
        break;
    case GH_IT_IS_TIME: {
        c.addToBottom(sfxAction(pick(kVo, 3)));
        c.addToBottom(shoutLineAction(this, "GiantHead", std::rand() % 4, 1.7f, 2.0f));   // getTimeQuote
        int index = 1 - count;
        if (index > 7) index = 7;
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[(size_t)index], AttackEffect::Smash));
        break; }
    case GH_COUNT:
        c.addToBottom(sfxAction(pick(kVo, 3)));
        c.addToBottom(shoutTextAction(this, "#r~" + std::to_string(count) + "...~", 1.7f, 1.7f));
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[0], AttackEffect::Fire));
        break;
    }
    c.addToBottom(rollMoveAction(this));
}
void GiantHead::die(Combat& c, bool triggerRelics) {
    static const char* const kVo[] = {"VO_GIANTHEAD_2A", "VO_GIANTHEAD_2B", "VO_GIANTHEAD_2C"};
    Monster::die(c, triggerRelics);
    c.addToTop(sfxAction(pick(kVo, 3)));
}
void GiantHead::getMove(Combat&, int num) {
    if (count <= 1) {
        if (count > -6) count--;
        setMove(GH_IT_IS_TIME, Intent::Attack, startingDeathDmg - count * 5);
    } else {
        count--;
        if (num < 50) {
            if (!lastTwoMoves(GH_GLARE)) setMove(GH_GLARE, Intent::Debuff);
            else setMove(GH_COUNT, Intent::Attack, 13);
        } else if (!lastTwoMoves(GH_COUNT)) setMove(GH_COUNT, Intent::Attack, 13);
        else setMove(GH_GLARE, Intent::Debuff);
    }
}

// ---- Nemesis --------------------------------------------------------------------------------------------------
enum : int8_t { NE_TRI_ATTACK = 2, NE_SCYTHE = 3, NE_TRI_BURN = 4 };

Nemesis::Nemesis(Combat& c) {
    id = "Nemesis"; type = EnemyType::Elite; posX = 0; posY = 0;
    if (c.ascension >= 8) setHp(c, 200, 200); else setHp(c, 185, 185);
    fireDmg = c.ascension >= 3 ? 7 : 6;
    damageInfos.emplace_back(this, 45);
    damageInfos.emplace_back(this, fireDmg);
}
void Nemesis::takeTurn(Combat& c) {
    switch (nextMove) {
    case NE_TRI_ATTACK:
        for (int i = 0; i < 3; i++) c.addToBottom(monsterDamageAction(&c.player, damageInfos[1], AttackEffect::Fire));
        break;
    case NE_SCYTHE: {
        static const char* const kVo[] = {"VO_NEMESIS_1A", "VO_NEMESIS_1B"};
        c.addToBottom(changeStateAction(this, "ATTACK"));
        c.addToBottom(sfxAction(pick(kVo, 2)));
        c.addToBottom(vfxAction(nullptr, Vfx::Wait, 0.4f));
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[0], AttackEffect::SlashHeavy));
        break; }
    case NE_TRI_BURN:
        c.addToBottom(sfxAction("VO_NEMESIS_1C"));
        c.addToBottom(vfxAction(this, Vfx::ShockWaveGreen, 1.5f));
        c.addToBottom(makeTempCardInDiscardAction(findCardDef("Burn"), c.ascension >= 18 ? 5 : 3));
        break;
    }
    if (!hasPower("Intangible")) c.addToBottom(applyPowerAction(c, this, this, std::make_unique<Intangible>(this, 1), 1));
    c.addToBottom(rollMoveAction(this));
}
void Nemesis::damage(Combat& c, DamageInfo& info) {
    if (info.output > 0 && hasPower("Intangible")) info.output = 1;
    if (info.owner && info.type != DamageType::Thorns && info.output > 0) c.animate(this, "Hit|Idle*", 0.8f);
    Monster::damage(c, info);
}
void Nemesis::changeState(Combat& c, const char* s) { if (!std::strcmp(s, "ATTACK")) c.animate(this, "Attack|Idle*", 0.8f); }
void Nemesis::die(Combat& c, bool triggerRelics) {
    static const char* const kVo[] = {"VO_NEMESIS_2A", "VO_NEMESIS_2B"};
    c.addToTop(sfxAction(pick(kVo, 2)));
    Monster::die(c, triggerRelics);
}
void Nemesis::getMove(Combat& c, int num) {
    StsRandom& ai = c.rng->aiRng;
    scytheCooldown--;
    auto tri = [&] { setMove(NE_TRI_ATTACK, Intent::Attack, fireDmg, 3, true); };
    auto scythe = [&] { setMove(NE_SCYTHE, Intent::Attack, 45); scytheCooldown = 2; };
    auto burn = [&] { setMove(NE_TRI_BURN, Intent::Debuff); };
    if (firstMove) {
        firstMove = false;
        if (num < 50) tri(); else burn();
        return;
    }
    if (num < 30) {
        if (!lastMove(NE_SCYTHE) && scytheCooldown <= 0) scythe();
        else if (ai.randomBoolean()) { if (!lastTwoMoves(NE_TRI_ATTACK)) tri(); else burn(); }
        else if (!lastMove(NE_TRI_BURN)) burn();
        else tri();
    } else if (num < 65) {
        if (!lastTwoMoves(NE_TRI_ATTACK)) tri();
        else if (ai.randomBoolean()) { if (scytheCooldown > 0) burn(); else scythe(); }
        else burn();
    } else if (!lastMove(NE_TRI_BURN)) burn();
    else if (ai.randomBoolean() && scytheCooldown <= 0) scythe();
    else tri();
}

// ---- Reptomancer ----------------------------------------------------------------------------------------------
enum : int8_t { RM_SNAKE_STRIKE = 1, RM_SPAWN_DAGGER = 2, RM_BIG_BITE = 3 };

Reptomancer::Reptomancer(Combat& c) {
    id = "Reptomancer"; type = EnemyType::Elite; posX = -20.0f; posY = 10.0f;
    c.rng->monsterHpRng.random(180, 190);                     // the super call's HP, replaced by setHp
    daggersPerSpawn = c.ascension >= 18 ? 2 : 1;
    if (c.ascension >= 8) setHp(c, 190, 200); else setHp(c, 180, 190);
    damageInfos.emplace_back(this, c.ascension >= 3 ? 16 : 13);
    damageInfos.emplace_back(this, c.ascension >= 3 ? 34 : 30);
}
void Reptomancer::usePreBattleAction(Combat& c) {
    const auto mine = [&](const Monster* m) { for (size_t i = 0; i < c.monsters.size(); i++) if (c.monsters[i].get() == m) return (int)i; return -1; };
    for (auto& mp : c.monsters) {
        Monster* m = mp.get();
        if (m->id != id) c.addToBottom(applyPowerAction(c, m, m, makeMarkerPower(m, "Minion", -1), -1));
        if (m->id == "Dagger") { if (mine(m) > mine(this)) daggers[0] = m; else daggers[1] = m; }
    }
}
void Reptomancer::takeTurn(Combat& c) {
    switch (nextMove) {
    case RM_SNAKE_STRIKE:
        c.addToBottom(changeStateAction(this, "ATTACK"));
        c.addToBottom(vfxAction(nullptr, Vfx::Wait, 0.3f));
        for (int i = 0; i < 2; i++) {
            c.addToBottom(vfxAction(&c.player, Vfx::Bite, 0.1f, 4));   // BiteEffect, Color.ORANGE, +-50
            c.addToBottom(monsterDamageAction(&c.player, damageInfos[0], AttackEffect::None));
        }
        c.addToBottom(applyPowerAction(c, &c.player, this, makeWeak(&c.player, 1, true), 1));
        break;
    case RM_SPAWN_DAGGER: {
        c.addToBottom(changeStateAction(this, "SUMMON"));
        c.addToBottom(vfxAction(nullptr, Vfx::Wait, 0.5f));
        int spawned = 0;
        for (int i = 0; spawned < daggersPerSpawn && i < 4; i++) {
            if (!daggers[i] || daggers[i]->isDeadOrEscaped()) {
                auto d = std::make_unique<SnakeDagger>(c, POSX[i], POSY[i]);
                daggers[i] = d.get();
                c.addToBottom(spawnMonsterAction(std::move(d), true));
                spawned++;
            }
        }
        break; }
    case RM_BIG_BITE:
        c.addToBottom(animateAction(this, Motion::FastAttack));
        c.addToBottom(vfxAction(&c.player, Vfx::Bite, 0.1f, 2));   // BiteEffect, Color.CHARTREUSE, +-50
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[1], AttackEffect::None));
        break;
    }
    c.addToBottom(rollMoveAction(this));
}
bool Reptomancer::canSpawn(const Combat& c) const {
    int alive = 0;
    for (auto& m : c.monsters) if (m.get() != this && !m->isDying) alive++;
    return alive <= 3;
}
void Reptomancer::damage(Combat& c, DamageInfo& info) {
    Monster::damage(c, info);
    if (info.owner && info.type != DamageType::Thorns && info.output > 0) c.animate(this, "Hurt|Idle*");
}
void Reptomancer::die(Combat& c, bool triggerRelics) {
    Monster::die(c, triggerRelics);
    for (auto& m : c.monsters) if (!m->isDead && !m->isDying) c.addToTop(suicideAction(m.get(), true));
}
void Reptomancer::changeState(Combat& c, const char* s) {
    if (!std::strcmp(s, "ATTACK")) c.animate(this, "Attack|Idle*");
    else if (!std::strcmp(s, "SUMMON")) c.animate(this, "Sumon|Idle*");
}
void Reptomancer::getMove(Combat& c, int num) {
    StsRandom& ai = c.rng->aiRng;
    auto strike = [&] { setMove(RM_SNAKE_STRIKE, Intent::AttackDebuff, damageInfos[0].base, 2, true); };
    if (firstMove) { firstMove = false; setMove(RM_SPAWN_DAGGER, Intent::Unknown); return; }
    if (num < 33) {
        if (!lastMove(RM_SNAKE_STRIKE)) strike();
        else getMove(c, ai.random(33, 99));
    } else if (num < 66) {
        if (!lastTwoMoves(RM_SPAWN_DAGGER)) { if (canSpawn(c)) setMove(RM_SPAWN_DAGGER, Intent::Unknown); else strike(); }
        else strike();
    } else if (!lastMove(RM_BIG_BITE)) setMove(RM_BIG_BITE, Intent::Attack, damageInfos[1].base);
    else getMove(c, ai.random((int32_t)65));
}

// ---- Snake Dagger ---------------------------------------------------------------------------------------------
enum : int8_t { SD_WOUND = 1, SD_EXPLODE = 2 };

SnakeDagger::SnakeDagger(Combat& c, float x, float y) {
    id = "Dagger"; posX = x; posY = y;
    currentHealth = maxHealth = toughHp(c.rng->monsterHpRng.random(20, 25));
    damageInfos.emplace_back(this, 9);
    damageInfos.emplace_back(this, 25);
    damageInfos.emplace_back(this, 25, DamageType::HpLoss);
}
void SnakeDagger::takeTurn(Combat& c) {
    switch (nextMove) {
    case SD_WOUND:
        c.addToBottom(changeStateAction(this, "ATTACK"));
        c.addToBottom(vfxAction(nullptr, Vfx::Wait, 0.3f));
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[0], AttackEffect::SlashHorizontal));
        c.addToBottom(makeTempCardInDiscardAction(findCardDef("Wound"), 1));
        break;
    case SD_EXPLODE:
        c.addToBottom(changeStateAction(this, "SUICIDE"));
        c.addToBottom(vfxAction(nullptr, Vfx::Wait, 0.4f));
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[1], AttackEffect::SlashHeavy));
        c.addToBottom(loseHpAction(this, this, currentHealth));
        break;
    }
    c.addToBottom(rollMoveAction(this));
}
void SnakeDagger::damage(Combat& c, DamageInfo& info) {
    Monster::damage(c, info);
    if (info.owner && info.type != DamageType::Thorns && info.output > 0) c.animate(this, "Hurt|Idle*");
}
void SnakeDagger::changeState(Combat& c, const char* s) {
    if (!std::strcmp(s, "ATTACK")) c.animate(this, "Attack|Idle*");
    else if (!std::strcmp(s, "SUICIDE")) c.animate(this, "Attack2|Idle*");
}
void SnakeDagger::getMove(Combat&, int) {
    if (firstMove) { firstMove = false; setMove(SD_WOUND, Intent::AttackDebuff, 9); }
    else setMove(SD_EXPLODE, Intent::Attack, 25);
}

} // namespace sts

// ======== The Beyond's bosses: Time Eater, Donu and Deca, Awakened One ========
namespace sts {
namespace {
// HealAction
ActionPtr healAction(Creature* who, Creature*, int amount) {
    return lambdaAction([who, amount](Combat& c) { int b = who->currentHealth; who->heal(c, amount); c.log(CombatEvent::Heal, who, who->lastHeal); }, ActionType::Heal);
}
// TimeWarpPower: every 12th card played ends the player's turn and gives every monster 2 Strength
struct TimeWarp : BeyondPower {
    explicit TimeWarp(Creature* o) : BeyondPower("Time Warp", o, 0) {}
    void onAfterUseCard(Combat& c, Card&) override {
        powerFlash(c, *this, false);                          // flashWithoutSound
        if (++amount == 12) {
            amount = 0;
            c.endTurnEarly();
            c.log(CombatEvent::Vfx, owner, (int)Vfx::TimeWarp);   // its sound, BorderFlashEffect(GOLD), TimeWarpTurnEndEffect
            for (auto& m : c.monsters) c.addToBottom(applyPowerAction(c, m.get(), m.get(), makeStrength(m.get(), 2), 2));
        }
    }
};
// DrawReductionPower: one card fewer drawn each turn while it lasts (it skips the round it was applied in)
struct DrawReduction : BeyondPower {
    bool justApplied = true;
    DrawReduction(Creature* o, int a) : BeyondPower("Draw Reduction", o, a, PowerType::Debuff) {}
    void onInitialApplication(Combat& c) override { c.player.gameHandSize--; }
    void onRemove(Combat& c) override { c.player.gameHandSize++; }
    void atEndOfRound(Combat& c) override {
        if (justApplied) justApplied = false;
        else c.addToBottom(reducePowerAction(owner, owner, "Draw Reduction", 1));
    }
};
// RegenerateMonsterPower: heals its owner at the end of each of its turns
struct RegenerateMonster : BeyondPower {
    RegenerateMonster(Creature* o, int a) : BeyondPower("Regenerate", o, a) {}
    void atEndOfTurn(Combat& c, bool) override {
        powerFlash(c, *this);
        if (!owner->halfDead && !owner->isDying && !owner->isDead) c.addToBottom(healAction(owner, owner, amount));
    }
};
// CuriosityPower: each Power card the player plays gives its owner Strength
struct Curiosity : BeyondPower {
    Curiosity(Creature* o, int a) : BeyondPower("Curiosity", o, a) {}
    void onUseCard(Combat& c, Card& card) override {
        if (card.type == CardType::Power) {
            powerFlash(c, *this);
            c.addToBottom(applyPowerAction(c, owner, owner, makeStrength(owner, amount), amount));
        }
    }
};
// UnawakenedPower: a marker (the Awakened One's first form)
struct Unawakened : BeyondPower { explicit Unawakened(Creature* o) : BeyondPower("Unawakened", o, -1) {} };

void beyondBossMusic(Combat& c, Monster* m) {
    c.log(CombatEvent::Music, m, (int)MusicOp::Unsilence);
    c.log(CombatEvent::Music, m, (int)MusicOp::TempInstantly, "BOSS_BEYOND");
}
// RemoveDebuffsAction: each debuff removed (RemoveSpecificPowerAction, to the top)
ActionPtr removeDebuffsAction(Creature* who) {
    return lambdaAction([who](Combat& c) {
        for (auto& p : who->powers) if (p->type == PowerType::Debuff) c.addToTop(removeSpecificPowerAction(who, who, p->id.c_str()));
    });
}
} // namespace

// ---- Time Eater -----------------------------------------------------------------------------------------------
enum : int8_t { TE_REVERBERATE = 2, TE_RIPPLE = 3, TE_HEAD_SLAM = 4, TE_HASTE = 5 };

TimeEater::TimeEater(Combat& c) {
    id = "TimeEater"; type = EnemyType::Boss; posX = -50.0f; posY = 30.0f;
    if (c.ascension >= 9) setHp(c, 480, 480); else setHp(c, 456, 456);
    reverbDmg = c.ascension >= 4 ? 8 : 7; headSlamDmg = c.ascension >= 4 ? 32 : 26;
    damageInfos.emplace_back(this, reverbDmg);
    damageInfos.emplace_back(this, headSlamDmg);
}
void TimeEater::usePreBattleAction(Combat& c) {
    beyondBossMusic(c, this);
    c.addToBottom(applyPowerAction(c, this, this, std::make_unique<TimeWarp>(this), 0));
}
void TimeEater::takeTurn(Combat& c) {
    if (firstTurn) { c.addToBottom(talkAction(this, c.cls == PlayerClass::Watcher ? 2 : 0, 0.5f, 2.0f)); firstTurn = false; }   // its own line for the Watcher
    switch (nextMove) {
    case TE_REVERBERATE:
        for (int i = 0; i < 3; i++) {
            c.addToBottom(vfxAction(this, Vfx::ShockWaveBlue, 0.75f));
            c.addToBottom(monsterDamageAction(&c.player, damageInfos[0], AttackEffect::Fire));
        }
        break;
    case TE_RIPPLE:
        c.addToBottom(gainBlockAction(this, this, 20));
        c.addToBottom(applyPowerAction(c, &c.player, this, makeVulnerable(c, &c.player, 1, true), 1));
        c.addToBottom(applyPowerAction(c, &c.player, this, makeWeak(&c.player, 1, true), 1));
        if (c.ascension >= 19) c.addToBottom(applyPowerAction(c, &c.player, this, makeFrail(&c.player, 1, true), 1));
        break;
    case TE_HEAD_SLAM:
        c.addToBottom(changeStateAction(this, "ATTACK"));
        c.addToBottom(vfxAction(nullptr, Vfx::Wait, 0.4f));
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[1], AttackEffect::Poison));
        c.addToBottom(applyPowerAction(c, &c.player, this, std::make_unique<DrawReduction>(&c.player, 1), 1));
        if (c.ascension >= 19) c.addToBottom(makeTempCardInDiscardAction(findCardDef("Slimed"), 2));
        break;
    case TE_HASTE:
        c.addToBottom(shoutAction(this, 1, 0.5f, 2.0f));
        c.addToBottom(removeDebuffsAction(this));
        c.addToBottom(removeSpecificPowerAction(this, this, "Shackled"));
        c.addToBottom(healAction(this, this, maxHealth / 2 - currentHealth));
        if (c.ascension >= 19) c.addToBottom(gainBlockAction(this, this, headSlamDmg));
        break;
    }
    c.addToBottom(rollMoveAction(this));
}
void TimeEater::changeState(Combat& c, const char* s) { if (!std::strcmp(s, "ATTACK")) c.animate(this, "Attack|Idle*"); }
void TimeEater::damage(Combat& c, DamageInfo& info) { Monster::damage(c, info); hitAnim(c, this, info, "Hit|Idle*"); }
void TimeEater::die(Combat& c, bool triggerRelics) { if (!c.cannotLose) Monster::die(c, triggerRelics); }
void TimeEater::getMove(Combat& c, int num) {
    StsRandom& ai = c.rng->aiRng;
    const auto reverb = [&] { setMove(TE_REVERBERATE, Intent::Attack, damageInfos[0].base, 3, true); };
    if (currentHealth < maxHealth / 2 && !usedHaste) { usedHaste = true; setMove(TE_HASTE, Intent::Buff); }
    else if (num < 45) {
        if (!lastTwoMoves(TE_REVERBERATE)) reverb();
        else getMove(c, ai.random(50, 99));
    } else if (num < 80) {
        if (!lastMove(TE_HEAD_SLAM)) setMove(TE_HEAD_SLAM, Intent::AttackDebuff, damageInfos[1].base);
        else if (ai.randomBoolean(0.66f)) reverb();
        else setMove(TE_RIPPLE, Intent::DefendDebuff);
    } else if (!lastMove(TE_RIPPLE)) setMove(TE_RIPPLE, Intent::DefendDebuff);
    else getMove(c, ai.random((int32_t)74));
}

std::unique_ptr<Power> makeRegenerateMonster(Creature* owner, int amount) { return std::make_unique<RegenerateMonster>(owner, amount); }

// ---- Donu and Deca --------------------------------------------------------------------------------------------
enum : int8_t { DD_BEAM = 0, DD_PROTECT = 2 };

Donu::Donu(Combat& c) {
    id = "Donu"; type = EnemyType::Boss; posX = 100.0f; posY = 20.0f;
    if (c.ascension >= 9) setHp(c, 265, 265); else setHp(c, 250, 250);
    damageInfos.emplace_back(this, c.ascension >= 4 ? 12 : 10);
}
void Donu::usePreBattleAction(Combat& c) {
    const int n = c.ascension >= 19 ? 3 : 2;
    c.addToBottom(applyPowerAction(c, this, this, makeArtifact(this, n), n));
}
void Donu::takeTurn(Combat& c) {
    switch (nextMove) {
    case DD_BEAM:
        c.addToBottom(changeStateAction(this, "ATTACK"));
        c.addToBottom(vfxAction(nullptr, Vfx::Wait, 0.5f));
        for (int i = 0; i < 2; i++) c.addToBottom(monsterDamageAction(&c.player, damageInfos[0], AttackEffect::Fire));
        isAttacking = false;
        break;
    case DD_PROTECT:                                          // Circle of Power: 3 Strength to every monster
        for (auto& m : c.monsters) {
            c.addToBottom(sfxAction("MONSTER_DONU_DEFENSE"));
            c.addToBottom(applyPowerAction(c, m.get(), this, makeStrength(m.get(), 3), 3));
        }
        isAttacking = true;
        break;
    }
    c.addToBottom(rollMoveAction(this));
}
void Donu::getMove(Combat&, int) {
    if (isAttacking) setMove(DD_BEAM, Intent::Attack, damageInfos[0].base, 2, true);
    else setMove(DD_PROTECT, Intent::Buff);
}
void Donu::changeState(Combat& c, const char* s) { if (!std::strcmp(s, "ATTACK")) c.animate(this, "Attack_2|Idle*"); }
void Donu::damage(Combat& c, DamageInfo& info) { Monster::damage(c, info); hitAnim(c, this, info, "Hit|Idle*"); }

Deca::Deca(Combat& c) {
    id = "Deca"; type = EnemyType::Boss; posX = -350.0f; posY = 30.0f;
    if (c.ascension >= 9) setHp(c, 265, 265); else setHp(c, 250, 250);
    damageInfos.emplace_back(this, c.ascension >= 4 ? 12 : 10);
}
void Deca::usePreBattleAction(Combat& c) {
    beyondBossMusic(c, this);
    const int n = c.ascension >= 19 ? 3 : 2;
    c.addToBottom(applyPowerAction(c, this, this, makeArtifact(this, n), n));
}
void Deca::takeTurn(Combat& c) {
    switch (nextMove) {
    case DD_BEAM:
        c.addToBottom(changeStateAction(this, "ATTACK"));
        c.addToBottom(vfxAction(nullptr, Vfx::Wait, 0.5f));
        for (int i = 0; i < 2; i++) c.addToBottom(monsterDamageAction(&c.player, damageInfos[0], AttackEffect::Fire));
        c.addToBottom(makeTempCardInDiscardAction(findCardDef("Dazed"), 2));
        isAttacking = false;
        break;
    case DD_PROTECT:                                          // Square of Protection: 16 Block to every monster
        for (auto& m : c.monsters) {
            c.addToBottom(gainBlockAction(m.get(), this, 16));
            if (c.ascension >= 19) c.addToBottom(applyPowerAction(c, m.get(), this, makeRedPower("Plated Armor", m.get(), 3), 3));
        }
        isAttacking = true;
        break;
    }
    c.addToBottom(rollMoveAction(this));
}
void Deca::getMove(Combat& c, int) {
    if (isAttacking) setMove(DD_BEAM, Intent::AttackDebuff, damageInfos[0].base, 2, true);
    else if (c.ascension >= 19) setMove(DD_PROTECT, Intent::DefendBuff);
    else setMove(DD_PROTECT, Intent::Defend);
}
void Deca::changeState(Combat& c, const char* s) { if (!std::strcmp(s, "ATTACK")) c.animate(this, "Attack_2|Idle*"); }
void Deca::damage(Combat& c, DamageInfo& info) { Monster::damage(c, info); hitAnim(c, this, info, "Hit|Idle*"); }

// ---- Awakened One ---------------------------------------------------------------------------------------------
enum : int8_t { AO_SLASH = 1, AO_SOUL_STRIKE = 2, AO_REBIRTH = 3, AO_DARK_ECHO = 5, AO_SLUDGE = 6, AO_TACKLE = 8 };

AwakenedOne::AwakenedOne(Combat& c, float x, float y) {
    id = "AwakenedOne"; type = EnemyType::Boss; posX = x; posY = y;
    if (c.ascension >= 9) setHp(c, 320, 320); else setHp(c, 300, 300);
    for (int d : {20, 6, 40, 18, 10}) damageInfos.emplace_back(this, d);
}
void AwakenedOne::usePreBattleAction(Combat& c) {
    beyondBossMusic(c, this);
    c.cannotLose = true;
    const bool a19 = c.ascension >= 19;
    c.addToBottom(applyPowerAction(c, this, this, std::make_unique<RegenerateMonster>(this, a19 ? 15 : 10), a19 ? 15 : 10));
    c.addToBottom(applyPowerAction(c, this, this, std::make_unique<Curiosity>(this, a19 ? 2 : 1), a19 ? 2 : 1));
    c.addToBottom(applyPowerAction(c, this, this, std::make_unique<Unawakened>(this), -1));
    if (c.ascension >= 4) c.addToBottom(applyPowerAction(c, this, this, makeStrength(this, 2), 2));
}
void AwakenedOne::takeTurn(Combat& c) {
    switch (nextMove) {
    case AO_SLASH:
        c.addToBottom(sfxAction("MONSTER_AWAKENED_POUNCE"));
        c.addToBottom(changeStateAction(this, "ATTACK_1"));
        c.addToBottom(vfxAction(nullptr, Vfx::Wait, 0.3f));
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[0], AttackEffect::SlashDiagonal));
        break;
    case AO_SOUL_STRIKE:
        for (int i = 0; i < 4; i++) c.addToBottom(monsterDamageAction(&c.player, damageInfos[1], AttackEffect::Fire));
        break;
    case AO_REBIRTH:
        c.addToBottom(sfxAction("VO_AWAKENEDONE_1"));
        c.addToBottom(vfxAction(this, Vfx::IntenseZoom, 0.05f, 1));   // IntenseZoomEffect(hb, true)
        c.addToBottom(changeStateAction(this, "REBIRTH"));
        break;
    case AO_DARK_ECHO:
        c.addToBottom(changeStateAction(this, "ATTACK_2"));
        c.addToBottom(vfxAction(nullptr, Vfx::Wait, 0.1f));
        firstTurn = false;
        c.addToBottom(sfxAction("VO_AWAKENEDONE_3"));
        c.addToBottom(vfxAction(this, Vfx::ShockWaveDark, 0.3f));
        c.addToBottom(vfxAction(this, Vfx::ShockWavePurple, 1.0f));
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[2], AttackEffect::Smash));
        break;
    case AO_SLUDGE:
        c.addToBottom(changeStateAction(this, "ATTACK_2"));
        c.addToBottom(vfxAction(nullptr, Vfx::Wait, 0.3f));
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[3], AttackEffect::Poison));
        c.addToBottom(makeTempCardInDrawPileAction(findCardDef("Void"), 1, true));
        break;
    case AO_TACKLE:
        c.addToBottom(sfxAction("MONSTER_AWAKENED_ATTACK"));
        for (int i = 0; i < 3; i++) {
            c.addToBottom(animateAction(this, Motion::FastAttack));
            c.addToBottom(vfxAction(nullptr, Vfx::Wait, 0.06f));
            c.addToBottom(monsterDamageAction(&c.player, damageInfos[4], AttackEffect::Fire));
        }
        break;
    }
    c.addToBottom(rollMoveAction(this));
}
void AwakenedOne::changeState(Combat& c, const char* s) {
    if (!std::strcmp(s, "REBIRTH")) {
        maxHealth = toughHp(c.ascension >= 9 ? 320 : 300);
        c.animate(this, "Idle_2*");
        halfDead = false;
        c.addToBottom(healAction(this, this, maxHealth));
        c.addToBottom(lambdaAction([](Combat& cc) { cc.cannotLose = false; }));   // CanLoseAction
    } else if (!std::strcmp(s, "ATTACK_1")) c.animate(this, "Attack_1|Idle_1*");
    else if (!std::strcmp(s, "ATTACK_2")) c.animate(this, "Attack_2|Idle_2*");
}
void AwakenedOne::getMove(Combat&, int num) {
    if (form1) {
        if (firstTurn) { setMove(AO_SLASH, Intent::Attack, 20); firstTurn = false; return; }
        const auto soul = [&] { setMove(AO_SOUL_STRIKE, Intent::Attack, 6, 4, true); };
        if (num < 25) { if (!lastMove(AO_SOUL_STRIKE)) soul(); else setMove(AO_SLASH, Intent::Attack, 20); }
        else if (!lastTwoMoves(AO_SLASH)) setMove(AO_SLASH, Intent::Attack, 20);
        else soul();
    } else {
        if (firstTurn) { setMove(AO_DARK_ECHO, Intent::Attack, 40); return; }
        const auto tackle = [&] { setMove(AO_TACKLE, Intent::Attack, 10, 3, true); };
        if (num < 50) { if (!lastTwoMoves(AO_SLUDGE)) setMove(AO_SLUDGE, Intent::AttackDebuff, 18); else tackle(); }
        else if (!lastTwoMoves(AO_TACKLE)) tackle();
        else setMove(AO_SLUDGE, Intent::AttackDebuff, 18);
    }
}
void AwakenedOne::damage(Combat& c, DamageInfo& info) {
    Monster::damage(c, info);
    if (info.owner && info.type != DamageType::Thorns && info.output > 0) c.animate(this, form1 ? "Hit|Idle_1*" : "Hit|Idle_2*");
    if (currentHealth <= 0 && !halfDead) {
        if (c.cannotLose) halfDead = true;
        for (auto& p : powers) p->onDeath(c);
        for (int i = 0; i < (int)c.relics.size(); i++) relicOnMonsterDeath(c, i, *this);
        c.addToTop(lambdaAction([](Combat& cc) { cc.cardQueue.clear(); }));   // ClearCardQueueAction (the limbo copies go too)
        powers.erase(std::remove_if(powers.begin(), powers.end(), [](const std::unique_ptr<Power>& p) {
            return p->type == PowerType::Debuff || p->id == "Curiosity" || p->id == "Unawakened" || p->id == "Shackled"; }), powers.end());
        setMove(AO_REBIRTH, Intent::Unknown);
        createIntent(c);
        c.addToBottom(shoutAction(this, 0, 0.5f, 2.0f));
        c.addToBottom(setMoveAction(this, AO_REBIRTH, Intent::Unknown));
        firstTurn = true;
        form1 = false;
        if (c.turn <= 1) c.achieve("YOU_ARE_NOTHING");   // GameActionManager.turn
    }
}
void AwakenedOne::die(Combat& c, bool triggerRelics) {
    if (c.cannotLose) return;
    Monster::die(c, triggerRelics);
    for (auto& m : c.monsters) if (!m->isDying && m->id == "Cultist") c.addToBottom(escapeAction(m.get()));
}

std::unique_ptr<Power> makeSlow(Creature* owner, int amount) { return std::make_unique<Slow>(owner, amount); }

} // namespace sts
