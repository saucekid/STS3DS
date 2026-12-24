// Act 1 monsters, following monsters/exordium/*. Animation, sound and dialogue are the UI's job.
#include "content/content.h"

namespace sts {

enum : int8_t { JW_CHOMP = 1, JW_BELLOW = 2, JW_THRASH = 3 };

JawWorm::JawWorm(Combat& c, bool hard) : hardMode(hard) {
    id = "JawWorm";
    if (hardMode) firstMove = false;
    if (c.ascension >= 7) setHp(c, 42, 46); else setHp(c, 40, 44);
    if (c.ascension >= 17) { bellowStr = 5; bellowBlock = 9; chompDmg = 12; }
    else if (c.ascension >= 2) { bellowStr = 4; bellowBlock = 6; chompDmg = 12; }
    else { bellowStr = 3; bellowBlock = 6; chompDmg = 11; }
    thrashDmg = 7; thrashBlock = 5;
    damageInfos.emplace_back(this, chompDmg);
    damageInfos.emplace_back(this, thrashDmg);
}

// Voice lines: MathUtils.random picks them (the unseeded generator), so std::rand here
template <size_t N> static const char* vo(const char* const (&k)[N]) { return k[std::rand() % N]; }

void JawWorm::usePreBattleAction(Combat& c) {
    if (!hardMode) return;
    c.addToBottom(applyPowerAction(c, this, this, makeStrength(this, bellowStr), bellowStr));
    c.addToBottom(gainBlockAction(this, this, bellowBlock));
}

void JawWorm::takeTurn(Combat& c) {
    switch (nextMove) {
    case JW_CHOMP: c.addToBottom(setAnimationAction(this, "chomp|idle*")); c.addToBottom(vfxAction(this, Vfx::Bite, 0.3f)); c.addToBottom(monsterDamageAction(&c.player, damageInfos[0], AttackEffect::None)); break;
    case JW_BELLOW:
        c.animate(this, "tailslam|idle*");   // set straight away in takeTurn, not queued
        c.addToBottom(sfxAction("MONSTER_JAW_WORM_BELLOW"));
        c.addToBottom(vfxAction(this, Vfx::ShakeMedShort, 0));   // ShakeScreenAction(0.2, SHORT, MED)
        c.addToBottom(vfxAction(this, Vfx::Wait, 0.5f));
        c.addToBottom(applyPowerAction(c, this, this, makeStrength(this, bellowStr), bellowStr));
        c.addToBottom(gainBlockAction(this, this, bellowBlock));
        break;
    case JW_THRASH:
        c.addToBottom(animateAction(this, Motion::Hop));
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[1], AttackEffect::BluntLight));
        c.addToBottom(gainBlockAction(this, this, thrashBlock));
        break;
    }
    c.addToBottom(rollMoveAction(this));
}

void JawWorm::getMove(Combat& c, int num) {
    StsRandom& ai = c.rng->aiRng;
    if (firstMove) { firstMove = false; setMove(JW_CHOMP, Intent::Attack, damageInfos[0].base); return; }
    if (num < 25) {
        if (lastMove(JW_CHOMP)) {
            if (ai.randomBoolean(0.5625f)) setMove(JW_BELLOW, Intent::DefendBuff);
            else setMove(JW_THRASH, Intent::AttackDefend, damageInfos[1].base);
        } else setMove(JW_CHOMP, Intent::Attack, damageInfos[0].base);
    } else if (num < 55) {
        if (lastTwoMoves(JW_THRASH)) {
            if (ai.randomBoolean(0.357f)) setMove(JW_CHOMP, Intent::Attack, damageInfos[0].base);
            else setMove(JW_BELLOW, Intent::DefendBuff);
        } else setMove(JW_THRASH, Intent::AttackDefend, damageInfos[1].base);
    } else if (lastMove(JW_BELLOW)) {
        if (ai.randomBoolean(0.416f)) setMove(JW_CHOMP, Intent::Attack, damageInfos[0].base);
        else setMove(JW_THRASH, Intent::AttackDefend, damageInfos[1].base);
    } else setMove(JW_BELLOW, Intent::DefendBuff);
}

enum : int8_t { CU_DARK_STRIKE = 1, CU_INCANTATION = 3 };

Cultist::Cultist(Combat& c) {
    id = "Cultist";
    if (c.ascension >= 7) setHp(c, 50, 56); else setHp(c, 48, 54);
    ritualAmount = c.ascension >= 2 ? 4 : 3;
    damageInfos.emplace_back(this, 6);
}

void JawWorm::die(Combat& c, bool triggerRelics) { Monster::die(c, triggerRelics); c.addToTop(sfxAction("JAW_WORM_DEATH")); }

void Cultist::die(Combat& c, bool triggerRelics) {          // playDeathSfx, then super.die
    static const char* const k[] = {"VO_CULTIST_2A", "VO_CULTIST_2B", "VO_CULTIST_2C"};
    Monster::die(c, triggerRelics); c.addToTop(sfxAction(vo(k)));
}

void Cultist::takeTurn(Combat& c) {
    switch (nextMove) {
    case CU_DARK_STRIKE: c.addToBottom(animateAction(this, Motion::SlowAttack)); c.addToBottom(monsterDamageAction(&c.player, damageInfos[0], AttackEffect::SlashHorizontal)); break;
    case CU_INCANTATION: {          // the line is MathUtils.random(1, 10): visual RNG, rolled by the UI (talkAction -1)
        static const char* const k[] = {"VO_CULTIST_1A", "VO_CULTIST_1B", "VO_CULTIST_1C"};
        if (talky) { c.addToBottom(sfxAction(vo(k))); c.addToBottom(talkAction(this, -1, 1.0f, 2.0f)); }   // playSfx is queued first
        int amt = c.ascension >= 17 ? ritualAmount + 1 : ritualAmount;
        c.addToBottom(applyPowerAction(c, this, this, makeRitual(this, amt, false), amt));
        break; }
    }
    c.addToBottom(rollMoveAction(this));
}

void Cultist::getMove(Combat&, int) {
    if (firstMove) { firstMove = false; setMove(CU_INCANTATION, Intent::Buff); return; }
    setMove(CU_DARK_STRIKE, Intent::Attack, damageInfos[0].base);
}

} // namespace sts

namespace sts {

// ---- LouseNormal / LouseDefensive -----------------------------------------------------------------------------
enum : int8_t { LO_BITE = 3, LO_REAR = 4 };

Louse::Louse(Combat& c, bool def, float x, float y) : defensive(def) {
    id = defensive ? "FuzzyLouseDefensive" : "FuzzyLouseNormal";
    posX = x; posY = y;
    if (defensive) { if (c.ascension >= 7) setHp(c, 12, 18); else setHp(c, 11, 17); }
    else           { if (c.ascension >= 7) setHp(c, 11, 16); else setHp(c, 10, 15); }
    biteDamage = c.ascension >= 2 ? c.rng->monsterHpRng.random(6, 8) : c.rng->monsterHpRng.random(5, 7);
    damageInfos.emplace_back(this, biteDamage);
}

void Louse::usePreBattleAction(Combat& c) {
    StsRandom& hp = c.rng->monsterHpRng;
    int curl = c.ascension >= 17 ? hp.random(9, 12) : c.ascension >= 7 ? hp.random(4, 8) : hp.random(3, 7);
    c.addToBottom(applyPowerAction(c, this, this, makeCurlUp(this, curl), curl));
}

void Louse::takeTurn(Combat& c) {
    switch (nextMove) {
    case LO_BITE:
        if (!isOpen) { c.addToBottom(changeStateAction(this, "OPEN")); c.addToBottom(vfxAction(this, Vfx::Wait, 0.5f)); }
        c.addToBottom(animateAction(this, Motion::SlowAttack)); 
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[0], AttackEffect::BluntLight));
        break;
    case LO_REAR:
        c.addToBottom(changeStateAction(this, isOpen ? "REAR_IDLE" : "REAR"));
        c.addToBottom(vfxAction(this, Vfx::Wait, isOpen ? 0.9f : 1.2f));   // WaitAction(0.9F) / (1.2F)
        if (defensive) {
            c.addToBottom(sfxActionAdjust("ATTACK_MAGIC_FAST_3", 0.88f + (std::rand() / (float)RAND_MAX) * 0.04f));   // MathUtils.random(0.88, 0.92)
            c.addToBottom(vfxAction(this, Vfx::Web, 0));
            c.addToBottom(applyPowerAction(c, &c.player, this, makeWeak(&c.player, 2, true), 2));
        }
        else { int s = c.ascension >= 17 ? 4 : 3; c.addToBottom(applyPowerAction(c, this, this, makeStrength(this, s), s)); }
        break;
    }
    c.addToBottom(rollMoveAction(this));
}

void Louse::changeState(Combat& c, const char* state) {
    std::string s = state;
    isOpen = s != "CLOSED";
    if (s == "CLOSED") c.animate(this, "transitiontoclosed|idle closed*");
    else if (s == "OPEN") c.animate(this, "transitiontoopened|idle*");
    else if (s == "REAR_IDLE") c.animate(this, "rear|idle*");
    else c.animate(this, "transitiontoopened|rear|idle*");
}

void Louse::getMove(Combat& c, int num) {
    Intent rear = defensive ? Intent::Debuff : Intent::Buff;
    if (c.ascension >= 17) {
        if (num < 25) { if (lastMove(LO_REAR)) setMove(LO_BITE, Intent::Attack, damageInfos[0].base); else setMove(LO_REAR, rear); }
        else if (lastTwoMoves(LO_BITE)) setMove(LO_REAR, rear);
        else setMove(LO_BITE, Intent::Attack, damageInfos[0].base);
    } else if (num < 25) {
        if (lastTwoMoves(LO_REAR)) setMove(LO_BITE, Intent::Attack, damageInfos[0].base); else setMove(LO_REAR, rear);
    } else if (lastTwoMoves(LO_BITE)) setMove(LO_REAR, rear);
    else setMove(LO_BITE, Intent::Attack, damageInfos[0].base);
}

// ---- Slimes ---------------------------------------------------------------------------------------------------
// Poison from a parent's split is not possible for these (only the large slimes split), so poisonAmount is always 0.
SpikeSlimeS::SpikeSlimeS(Combat& c, float x, float y) {
    id = "SpikeSlime_S"; posX = x; posY = y;
    if (c.ascension >= 7) setHp(c, 11, 15); else setHp(c, 10, 14);
    damageInfos.emplace_back(this, c.ascension >= 2 ? 6 : 5);
}
void SpikeSlimeS::takeTurn(Combat& c) {
    if (nextMove == 1) {
        c.addToBottom(animateAction(this, Motion::FastAttack));
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[0], AttackEffect::BluntHeavy));
        c.addToBottom(rollMoveAction(this));
    }
}
void SpikeSlimeS::getMove(Combat&, int) { setMove(1, Intent::Attack, damageInfos[0].base); }

AcidSlimeS::AcidSlimeS(Combat& c, float x, float y) {
    id = "AcidSlime_S"; posX = x; posY = y;
    if (c.ascension >= 7) setHp(c, 9, 13); else setHp(c, 8, 12);
    damageInfos.emplace_back(this, c.ascension >= 2 ? 4 : 3);
}
// No RollMoveAction: the next move is set directly and alternates Tackle / Lick.
void AcidSlimeS::takeTurn(Combat& c) {
    switch (nextMove) {
    case 1:
        c.addToBottom(animateAction(this, Motion::SlowAttack)); 
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[0], AttackEffect::BluntHeavy));
        setMove(2, Intent::Debuff);
        break;
    case 2:
        c.addToBottom(animateAction(this, Motion::SlowAttack)); 
        c.addToBottom(applyPowerAction(c, &c.player, this, makeWeak(&c.player, 1, true), 1));
        setMove(1, Intent::Attack, damageInfos[0].base);
        break;
    }
}
void AcidSlimeS::getMove(Combat& c, int) {
    if (c.ascension >= 17) {     // as decompiled: two Tackles in a row lead to a third
        if (lastTwoMoves(1)) setMove(1, Intent::Attack, damageInfos[0].base); else setMove(2, Intent::Debuff);
    } else if (c.rng->aiRng.randomBoolean()) setMove(1, Intent::Attack, damageInfos[0].base);
    else setMove(2, Intent::Debuff);
}

enum : int8_t { SM_FLAME_TACKLE = 1, SM_LICK = 4 };
SpikeSlimeM::SpikeSlimeM(Combat& c, float x, float y, int hp) {
    id = "SpikeSlime_M"; posX = x; posY = y;
    damageInfos.emplace_back(this, c.ascension >= 2 ? 10 : 8);
    if (hp >= 0) currentHealth = maxHealth = hp;
    else if (c.ascension >= 7) setHp(c, 29, 34); else setHp(c, 28, 32);   // the 2-argument constructor sets HP last
}
void SpikeSlimeM::takeTurn(Combat& c) {
    switch (nextMove) {
    case SM_FLAME_TACKLE:
        c.addToBottom(animateAction(this, Motion::SlowAttack)); 
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[0], AttackEffect::BluntHeavy));
        c.addToBottom(makeTempCardInDiscardAction(findCardDef("Slimed"), 1));
        break;
    case SM_LICK:
        c.addToBottom(animateAction(this, Motion::SlowAttack)); 
        c.addToBottom(applyPowerAction(c, &c.player, this, makeFrail(&c.player, 1, true), 1));
        break;
    }
    c.addToBottom(rollMoveAction(this));
}
void SpikeSlimeM::getMove(Combat& c, int num) {
    int b = damageInfos[0].base;
    if (num < 30) {
        if (lastTwoMoves(SM_FLAME_TACKLE)) setMove(SM_LICK, Intent::Debuff); else setMove(SM_FLAME_TACKLE, Intent::AttackDebuff, b);
    } else if (c.ascension >= 17 ? lastMove(SM_LICK) : lastTwoMoves(SM_LICK)) setMove(SM_FLAME_TACKLE, Intent::AttackDebuff, b);
    else setMove(SM_LICK, Intent::Debuff);
}

enum : int8_t { AM_CORROSIVE_SPIT = 1, AM_TACKLE = 2, AM_LICK = 4 };
AcidSlimeM::AcidSlimeM(Combat& c, float x, float y, int hp) {
    id = "AcidSlime_M"; posX = x; posY = y;
    damageInfos.emplace_back(this, c.ascension >= 2 ? 8 : 7);
    damageInfos.emplace_back(this, c.ascension >= 2 ? 12 : 10);
    if (hp >= 0) currentHealth = maxHealth = hp;
    else if (c.ascension >= 7) setHp(c, 29, 34); else setHp(c, 28, 32);
}
void AcidSlimeM::takeTurn(Combat& c) {
    switch (nextMove) {
    case AM_CORROSIVE_SPIT:
        c.addToBottom(animateAction(this, Motion::SlowAttack)); 
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[0], AttackEffect::BluntHeavy));
        c.addToBottom(makeTempCardInDiscardAction(findCardDef("Slimed"), 1));
        c.addToBottom(rollMoveAction(this));
        break;
    case AM_TACKLE:
        c.addToBottom(animateAction(this, Motion::SlowAttack)); 
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[1], AttackEffect::BluntHeavy));
        c.addToBottom(rollMoveAction(this));
        break;
    case AM_LICK:
        c.addToBottom(animateAction(this, Motion::SlowAttack)); 
        c.addToBottom(applyPowerAction(c, &c.player, this, makeWeak(&c.player, 1, true), 1));
        c.addToBottom(rollMoveAction(this));
        break;
    }
}
void AcidSlimeM::getMove(Combat& c, int num) {
    StsRandom& ai = c.rng->aiRng;
    int spit = damageInfos[0].base, tackle = damageInfos[1].base;
    auto setSpit = [&] { setMove(AM_CORROSIVE_SPIT, Intent::AttackDebuff, spit); };
    auto setTackle = [&] { setMove(AM_TACKLE, Intent::Attack, tackle); };
    auto setLick = [&] { setMove(AM_LICK, Intent::Debuff); };
    if (c.ascension >= 17) {
        if (num < 40) { if (lastTwoMoves(AM_CORROSIVE_SPIT)) { if (ai.randomBoolean()) setTackle(); else setLick(); } else setSpit(); }
        else if (num < 80) { if (lastTwoMoves(AM_TACKLE)) { if (ai.randomBoolean(0.5f)) setSpit(); else setLick(); } else setTackle(); }
        else if (lastMove(AM_LICK)) { if (ai.randomBoolean(0.4f)) setSpit(); else setTackle(); }
        else setLick();
    } else if (num < 30) { if (lastTwoMoves(AM_CORROSIVE_SPIT)) { if (ai.randomBoolean()) setTackle(); else setLick(); } else setSpit(); }
    else if (num < 70) { if (lastMove(AM_TACKLE)) { if (ai.randomBoolean(0.4f)) setSpit(); else setLick(); } else setTackle(); }
    else if (lastTwoMoves(AM_LICK)) { if (ai.randomBoolean(0.4f)) setSpit(); else setTackle(); }
    else setLick();
}

} // namespace sts
