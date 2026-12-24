// Act 1 strong-pool monsters, following monsters/exordium/*. Animation, sound and dialogue are the UI's job, but every
// RNG draw the original makes for them (even Looter's dialogue roll on aiRng) is kept.
#include <cstring>
#include "content/content.h"
#include <algorithm>

namespace sts {

namespace {
// The original's `AbstractDungeon.actionManager.addToBottom(new SetMoveAction(this, 99, ESCAPE))` + EscapeAction pair.
void escapeTurn(Combat& c, Monster* m) {
    c.addToBottom(escapeAction(m));
    c.addToBottom(setMoveAction(m, 99, Intent::Escape));
}
} // namespace

// Voice lines: MathUtils.random picks them (the unseeded generator), so std::rand here
template <size_t N> static const char* vo(const char* const (&k)[N]) { return k[std::rand() % N]; }

// ---- SlaverBlue -----------------------------------------------------------------------------------------------
enum : int8_t { SB_STAB = 1, SB_RAKE = 4 };

SlaverBlue::SlaverBlue(Combat& c, float x, float y) {
    id = "SlaverBlue"; posX = x; posY = y;
    if (c.ascension >= 7) setHp(c, 48, 52); else setHp(c, 46, 50);
    damageInfos.emplace_back(this, c.ascension >= 2 ? 13 : 12);
    damageInfos.emplace_back(this, c.ascension >= 2 ? 8 : 7);
}
void SlaverBlue::takeTurn(Combat& c) {
    switch (nextMove) {
    case SB_STAB: { static const char* const k[] = {"VO_SLAVERBLUE_1A", "VO_SLAVERBLUE_1B"}; c.addToBottom(sfxAction(vo(k)));
        c.addToBottom(animateAction(this, Motion::SlowAttack)); c.addToBottom(monsterDamageAction(&c.player, damageInfos[0], AttackEffect::SlashHorizontal)); break; }
    case SB_RAKE: {
        c.addToBottom(animateAction(this, Motion::SlowAttack)); 
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[1], AttackEffect::SlashDiagonal));
        int w = c.ascension >= 17 ? 2 : 1;
        c.addToBottom(applyPowerAction(c, &c.player, this, makeWeak(&c.player, w, true), w));
        break; }
    }
    c.addToBottom(rollMoveAction(this));
}
void SlaverBlue::die(Combat& c, bool triggerRelics) {
    static const char* const k[] = {"VO_SLAVERBLUE_2A", "VO_SLAVERBLUE_2B"};
    Monster::die(c, triggerRelics); c.addToTop(sfxAction(vo(k)));
}
void SlaverBlue::getMove(Combat& c, int num) {
    if (num >= 40 && !lastTwoMoves(SB_STAB)) setMove(SB_STAB, Intent::Attack, damageInfos[0].base);
    else if (c.ascension >= 17 ? !lastMove(SB_RAKE) : !lastTwoMoves(SB_RAKE)) setMove(SB_RAKE, Intent::AttackDebuff, damageInfos[1].base);
    else setMove(SB_STAB, Intent::Attack, damageInfos[0].base);
}

// ---- SlaverRed ------------------------------------------------------------------------------------------------
enum : int8_t { SR_STAB = 1, SR_ENTANGLE = 2, SR_SCRAPE = 3 };

SlaverRed::SlaverRed(Combat& c, float x, float y) {
    id = "SlaverRed"; posX = x; posY = y;
    if (c.ascension >= 7) setHp(c, 48, 52); else setHp(c, 46, 50);
    damageInfos.emplace_back(this, c.ascension >= 2 ? 14 : 13);
    damageInfos.emplace_back(this, c.ascension >= 2 ? 9 : 8);
}
static const char* const kRedVo[] = {"VO_SLAVERRED_1A", "VO_SLAVERRED_1B"};
void SlaverRed::die(Combat& c, bool triggerRelics) {
    static const char* const k[] = {"VO_SLAVERRED_2A", "VO_SLAVERRED_2B"};
    Monster::die(c, triggerRelics); c.addToTop(sfxAction(vo(k)));
}
void SlaverRed::takeTurn(Combat& c) {
    switch (nextMove) {
    case SR_STAB: c.addToBottom(sfxAction(vo(kRedVo))); c.addToBottom(animateAction(this, Motion::SlowAttack)); c.addToBottom(monsterDamageAction(&c.player, damageInfos[0], AttackEffect::SlashHorizontal)); break;
    case SR_ENTANGLE:
        c.addToBottom(sfxAction(vo(kRedVo)));
        c.addToBottom(changeStateAction(this, "Use Net"));
        c.addToBottom(vfxAction(this, Vfx::Entangle, 0.5f));
        c.addToBottom(applyPowerAction(c, &c.player, this, makeEntangle(&c.player), 1));
        usedEntangle = true;
        break;
    case SR_SCRAPE: {
        c.addToBottom(animateAction(this, Motion::SlowAttack)); 
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[1], AttackEffect::SlashDiagonal));
        int v = c.ascension >= 17 ? 2 : 1;
        c.addToBottom(applyPowerAction(c, &c.player, this, makeVulnerable(c, &c.player, v, true), v));
        break; }
    }
    c.addToBottom(rollMoveAction(this));
}
void SlaverRed::changeState(Combat& c, const char*) { c.animate(this, "=idleNoNet*"); }   // keeps the idle's time
void SlaverRed::getMove(Combat& c, int num) {
    if (firstTurn) { firstTurn = false; setMove(SR_STAB, Intent::Attack, damageInfos[0].base); return; }   // the original passes stabDmg: same value
    if (num >= 75 && !usedEntangle) setMove(SR_ENTANGLE, Intent::StrongDebuff);
    else if (num >= 55 && usedEntangle && !lastTwoMoves(SR_STAB)) setMove(SR_STAB, Intent::Attack, damageInfos[0].base);
    else if (c.ascension >= 17 ? !lastMove(SR_SCRAPE) : !lastTwoMoves(SR_SCRAPE)) setMove(SR_SCRAPE, Intent::AttackDebuff, damageInfos[1].base);
    else setMove(SR_STAB, Intent::Attack, damageInfos[0].base);
}

// ---- Looter ---------------------------------------------------------------------------------------------------
// Mug, Mug, then Lunge or Smoke Bomb, then escape. It never queues a RollMoveAction; moves are set in takeTurn.
enum : int8_t { LT_MUG = 1, LT_SMOKE_BOMB = 2, LT_ESCAPE = 3, LT_LUNGE = 4 };

Looter::Looter(Combat& c, float x, float y) {
    id = "Looter"; posX = x; posY = y;
    goldAmt = c.ascension >= 17 ? 20 : 15;
    if (c.ascension >= 7) setHp(c, 46, 50); else setHp(c, 44, 48);
    damageInfos.emplace_back(this, c.ascension >= 2 ? 11 : 10);
    damageInfos.emplace_back(this, c.ascension >= 2 ? 14 : 12);
}
void Looter::usePreBattleAction(Combat& c) {
    c.addToBottom(applyPowerAction(c, this, this, makeMarkerPower(this, "Thievery", goldAmt), goldAmt));
}
static const char* const kLooterVo[] = {"VO_LOOTER_1A", "VO_LOOTER_1B", "VO_LOOTER_1C"};
void Looter::die(Combat& c, bool triggerRelics) {
    static const char* const k[] = {"VO_LOOTER_2A", "VO_LOOTER_2B", "VO_LOOTER_2C"};
    Monster::die(c, triggerRelics); c.addToTop(sfxAction(vo(k)));
}
void Looter::takeTurn(Combat& c) {
    auto steal = [this](Combat& cc) { stolenGold += std::min(goldAmt, cc.player.gold); };
    switch (nextMove) {
    case LT_MUG:
        if (slashCount == 0 && c.rng->aiRng.randomBoolean(0.6f)) c.addToBottom(talkAction(this, 0, 0.3f, 2.0f));   // SLASH_MSG1
        c.addToBottom(sfxAction(vo(kLooterVo)));
        c.addToBottom(animateAction(this, Motion::SlowAttack)); 
        c.addToBottom(lambdaAction(steal));
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[0], goldAmt));
        slashCount++;
        if (slashCount == 2) {
            if (c.rng->aiRng.randomBoolean(0.5f)) setMove(LT_SMOKE_BOMB, Intent::Defend);
            else c.addToBottom(setMoveAction(this, LT_LUNGE, Intent::Attack, damageInfos[1].base));
        } else c.addToBottom(setMoveAction(this, LT_MUG, Intent::Attack, damageInfos[0].base));
        break;
    case LT_SMOKE_BOMB:
        c.addToBottom(talkAction(this, 2, 0.75f, 2.5f));              // SMOKE_BOMB_MSG
        c.addToBottom(gainBlockAction(this, this, 6));
        c.addToBottom(setMoveAction(this, LT_ESCAPE, Intent::Escape));
        break;
    case LT_ESCAPE:        // the room is marked mugged: the rewards slice reads stolenGold / isEscaping
        c.addToBottom(talkAction(this, 3, 0.3f, 2.5f));               // RUN_MSG
        c.addToBottom(vfxAction(this, Vfx::SmokeBomb, 0));
        c.addToBottom(escapeAction(this));
        c.addToBottom(setMoveAction(this, LT_ESCAPE, Intent::Escape));
        break;
    case LT_LUNGE:
        c.addToBottom(sfxAction(vo(kLooterVo)));
        slashCount++;
        c.addToBottom(animateAction(this, Motion::SlowAttack)); 
        c.addToBottom(lambdaAction(steal));
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[1], goldAmt));
        setMove(LT_SMOKE_BOMB, Intent::Defend);
        break;
    }
}
void Looter::getMove(Combat&, int) { setMove(LT_MUG, Intent::Attack, damageInfos[0].base); moveName = -1; }   // setMove((byte)1, ...): unnamed

// ---- FungiBeast -----------------------------------------------------------------------------------------------
enum : int8_t { FB_BITE = 1, FB_GROW = 2 };

FungiBeast::FungiBeast(Combat& c, float x, float y) {
    id = "FungiBeast"; posX = x; posY = y;
    if (c.ascension >= 7) setHp(c, 24, 28); else setHp(c, 22, 28);
    strAmt = c.ascension >= 2 ? 4 : 3;
    damageInfos.emplace_back(this, 6);
}
void FungiBeast::usePreBattleAction(Combat& c) {
    c.addToBottom(applyPowerAction(c, this, this, makeSporeCloud(this, 2), 2));
}
void FungiBeast::takeTurn(Combat& c) {
    switch (nextMove) {
    case FB_BITE: c.addToBottom(changeStateAction(this, "ATTACK")); c.addToBottom(vfxAction(this, Vfx::Wait, 0.5f)); c.addToBottom(monsterDamageAction(&c.player, damageInfos[0], AttackEffect::BluntLight)); break;
    case FB_GROW: { int s = c.ascension >= 17 ? strAmt + 1 : strAmt; c.addToBottom(applyPowerAction(c, this, this, makeStrength(this, s), s)); break; }
    }
    c.addToBottom(rollMoveAction(this));
}
void FungiBeast::changeState(Combat& c, const char* state) { if (!std::strcmp(state, "ATTACK")) c.animate(this, "Attack|Idle*"); }
void FungiBeast::damage(Combat& c, DamageInfo& info) {
    Monster::damage(c, info);
    if (info.owner && info.type != DamageType::Thorns && info.output > 0) c.animate(this, "Hit|Idle*");
}
void FungiBeast::getMove(Combat&, int num) {
    if (num < 60) { if (lastTwoMoves(FB_BITE)) setMove(FB_GROW, Intent::Buff); else setMove(FB_BITE, Intent::Attack, damageInfos[0].base); }
    else if (lastMove(FB_GROW)) setMove(FB_BITE, Intent::Attack, damageInfos[0].base);
    else setMove(FB_GROW, Intent::Buff);
}

// ---- Gremlins -------------------------------------------------------------------------------------------------
GremlinWarrior::GremlinWarrior(Combat& c, float x, float y) {
    id = "GremlinWarrior"; posX = x; posY = y;
    if (c.ascension >= 7) setHp(c, 21, 25); else setHp(c, 20, 24);
    damageInfos.emplace_back(this, c.ascension >= 2 ? 5 : 4);
}
void GremlinWarrior::usePreBattleAction(Combat& c) {
    int a = c.ascension >= 17 ? 2 : 1;
    c.addToBottom(applyPowerAction(c, this, this, makeAngry(this, a), a));
}
void GremlinWarrior::die(Combat& c, bool triggerRelics) {
    static const char* const k[] = {"VO_GREMLINANGRY_2A", "VO_GREMLINANGRY_2B"};
    Monster::die(c, triggerRelics); c.addToTop(sfxAction(vo(k)));
}
static const char* const kGremlinWarriorVo[] = {"VO_GREMLINANGRY_1A", "VO_GREMLINANGRY_1B", "VO_GREMLINANGRY_1C"};
void GremlinWarrior::takeTurn(Combat& c) {
    switch (nextMove) {
    case 1:
        c.addToBottom(animateAction(this, Motion::SlowAttack)); 
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[0], AttackEffect::SlashDiagonal));
        if (escapeNext) c.addToBottom(setMoveAction(this, 99, Intent::Escape));
        else c.addToBottom(setMoveAction(this, 1, Intent::Attack, damageInfos[0].base));
        break;
    case 99: c.addToBottom(sfxAction(vo(kGremlinWarriorVo))); escapeTurn(c, this); break;
    }
}
void GremlinWarrior::getMove(Combat&, int) { setMove(1, Intent::Attack, damageInfos[0].base); }

GremlinThief::GremlinThief(Combat& c, float x, float y) {
    id = "GremlinThief"; posX = x; posY = y;
    if (c.ascension >= 7) setHp(c, 11, 15); else setHp(c, 10, 14);
    damageInfos.emplace_back(this, c.ascension >= 2 ? 10 : 9);
}
void GremlinThief::die(Combat& c, bool triggerRelics) {
    static const char* const k[] = {"VO_GREMLINSPAZZY_2A", "VO_GREMLINSPAZZY_2B", "VO_GREMLINSPAZZY_2C"};
    Monster::die(c, triggerRelics); c.addToTop(sfxAction(vo(k)));
}
static const char* const kGremlinThiefVo[] = {"VO_GREMLINSPAZZY_1A", "VO_GREMLINSPAZZY_1B"};
void GremlinThief::takeTurn(Combat& c) {
    switch (nextMove) {
    case 1:
        c.addToBottom(animateAction(this, Motion::SlowAttack)); 
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[0], AttackEffect::SlashHorizontal));
        if (!escapeNext) c.addToBottom(setMoveAction(this, 1, Intent::Attack, damageInfos[0].base));
        else c.addToBottom(setMoveAction(this, 99, Intent::Escape));
        break;
    case 99: c.addToBottom(sfxAction(vo(kGremlinThiefVo))); escapeTurn(c, this); break;
    }
}
void GremlinThief::getMove(Combat&, int) { setMove(1, Intent::Attack, damageInfos[0].base); }

GremlinFat::GremlinFat(Combat& c, float x, float y) {
    id = "GremlinFat"; posX = x; posY = y;
    if (c.ascension >= 7) setHp(c, 14, 18); else setHp(c, 13, 17);
    damageInfos.emplace_back(this, c.ascension >= 2 ? 5 : 4);
}
void GremlinFat::die(Combat& c, bool triggerRelics) {
    static const char* const k[] = {"VO_GREMLINFAT_2A", "VO_GREMLINFAT_2B", "VO_GREMLINFAT_2C"};
    Monster::die(c, triggerRelics); c.addToTop(sfxAction(vo(k)));
}
static const char* const kGremlinFatVo[] = {"VO_GREMLINFAT_1A", "VO_GREMLINFAT_1B", "VO_GREMLINFAT_1C"};
void GremlinFat::takeTurn(Combat& c) {
    switch (nextMove) {
    case 2:
        c.addToBottom(animateAction(this, Motion::SlowAttack)); 
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[0], AttackEffect::BluntLight));
        c.addToBottom(applyPowerAction(c, &c.player, this, makeWeak(&c.player, 1, true), 1));
        if (c.ascension >= 17) c.addToBottom(applyPowerAction(c, &c.player, this, makeFrail(&c.player, 1, true), 1));
        if (escapeNext) c.addToBottom(setMoveAction(this, 99, Intent::Escape));
        else c.addToBottom(rollMoveAction(this));
        break;
    case 99: c.addToBottom(sfxAction(vo(kGremlinFatVo))); escapeTurn(c, this); break;
    }
}
void GremlinFat::getMove(Combat&, int) { setMove(2, Intent::AttackDebuff, damageInfos[0].base); }

GremlinTsundere::GremlinTsundere(Combat& c, float x, float y) {
    id = "GremlinTsundere"; posX = x; posY = y;
    if (c.ascension >= 17) { setHp(c, 13, 17); blockAmt = 11; }
    else if (c.ascension >= 7) { setHp(c, 13, 17); blockAmt = 8; }
    else { setHp(c, 12, 15); blockAmt = 7; }
    damageInfos.emplace_back(this, c.ascension >= 2 ? 8 : 6);
}
void GremlinTsundere::takeTurn(Combat& c) {
    switch (nextMove) {
    case 1: {
        c.addToBottom(gainBlockRandomMonsterAction(this, blockAmt));
        int alive = 0;                   // counted now, before the block lands; includes itself
        for (auto& m : c.monsters) if (!m->isDying && !m->isEscaping) alive++;
        if (escapeNext) c.addToBottom(setMoveAction(this, 99, Intent::Escape));
        else if (alive > 1) setMove(1, Intent::Defend);
        else setMove(2, Intent::Attack, damageInfos[0].base);
        break; }
    case 2:
        c.addToBottom(animateAction(this, Motion::SlowAttack)); 
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[0], AttackEffect::BluntLight));
        if (escapeNext) c.addToBottom(setMoveAction(this, 99, Intent::Escape));
        else c.addToBottom(setMoveAction(this, 2, Intent::Attack, damageInfos[0].base));
        break;
    case 99: escapeTurn(c, this); break;
    }
}
void GremlinTsundere::getMove(Combat&, int) { setMove(1, Intent::Defend); }

GremlinWizard::GremlinWizard(Combat& c, float x, float y) {
    id = "GremlinWizard"; posX = x - 35.0f; posY = y;     // the constructor shifts itself left
    if (c.ascension >= 7) setHp(c, 22, 26); else setHp(c, 21, 25);
    damageInfos.emplace_back(this, c.ascension >= 2 ? 30 : 25);
}
void GremlinWizard::die(Combat& c, bool triggerRelics) {
    static const char* const k[] = {"VO_GREMLINDOPEY_2A", "VO_GREMLINDOPEY_2B", "VO_GREMLINDOPEY_2C"};
    Monster::die(c, triggerRelics); c.addToTop(sfxAction(vo(k)));
}
static const char* const kGremlinWizardVo[] = {"VO_GREMLINDOPEY_1A", "VO_GREMLINDOPEY_1B"};
void GremlinWizard::takeTurn(Combat& c) {
    switch (nextMove) {
    case 1:
        currentCharge = 0;
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[0], AttackEffect::Fire));
        if (escapeNext) c.addToBottom(setMoveAction(this, 99, Intent::Escape));
        else if (c.ascension >= 17) setMove(1, Intent::Attack, damageInfos[0].base);
        else setMove(2, Intent::Unknown);
        break;
    case 2:
        currentCharge++;
        c.addToBottom(textAboveAction(this, 1, false));                  // TextAboveCreatureAction(DIALOG[1]): "Charging up!"
        if (escapeNext) c.addToBottom(setMoveAction(this, 99, Intent::Escape));
        else if (currentCharge == 3) {
            c.addToBottom(sfxAction(vo(kGremlinWizardVo)));
            c.addToBottom(talkAction(this, 2, 1.5f, 3.0f));
            c.addToBottom(setMoveAction(this, 1, Intent::Attack, damageInfos[0].base));
        }
        else setMove(2, Intent::Unknown);
        break;
    case 99: escapeTurn(c, this); break;
    }
}
void GremlinWizard::getMove(Combat&, int) { setMove(2, Intent::Unknown); }

// ---- AcidSlime_L / SpikeSlime_L -------------------------------------------------------------------------------
enum : int8_t { LS_WOUND = 1, LS_TACKLE = 2, LS_SPLIT = 3, LS_DEBUFF = 4 };

std::unique_ptr<Monster> makeSplitSlime(Combat& c, bool acid, float x, float y, int hp) {
    if (acid) return std::make_unique<AcidSlimeM>(c, x, y, hp);
    return std::make_unique<SpikeSlimeM>(c, x, y, hp);
}

LargeSlime::LargeSlime(Combat& c, bool a, float x, float y) : acid(a), saveX(x), saveY(y) {
    id = acid ? "AcidSlime_L" : "SpikeSlime_L"; posX = x; posY = y;
    if (acid) {
        damageInfos.emplace_back(this, c.ascension >= 2 ? 12 : 11);
        damageInfos.emplace_back(this, c.ascension >= 2 ? 18 : 16);
    } else damageInfos.emplace_back(this, c.ascension >= 2 ? 18 : 16);
    powers.push_back(makeMarkerPower(this, "Split", -1));   // added directly in the constructor, not by an action
    if (acid) { if (c.ascension >= 7) setHp(c, 68, 72); else setHp(c, 65, 69); }
    else      { if (c.ascension >= 7) setHp(c, 67, 73); else setHp(c, 64, 70); }
}

LargeSlime::LargeSlime(Combat& c, bool a, float x, float y, int hp) : acid(a), saveX(x), saveY(y) {
    id = acid ? "AcidSlime_L" : "SpikeSlime_L"; posX = x; posY = y;
    if (acid) {
        damageInfos.emplace_back(this, c.ascension >= 2 ? 12 : 11);
        damageInfos.emplace_back(this, c.ascension >= 2 ? 18 : 16);
    } else damageInfos.emplace_back(this, c.ascension >= 2 ? 18 : 16);
    powers.push_back(makeMarkerPower(this, "Split", -1));
    currentHealth = maxHealth = hp;
}

void LargeSlime::damage(Combat& c, DamageInfo& info) {
    Monster::damage(c, info);
    if (!isDying && (float)currentHealth <= (float)maxHealth / 2.0f && nextMove != LS_SPLIT && !splitTriggered) {
        setMove(LS_SPLIT, Intent::Unknown);
        createIntent(c);
        c.addToBottom(setMoveAction(this, LS_SPLIT, Intent::Unknown));
        splitTriggered = true;
    }
}

void LargeSlime::takeTurn(Combat& c) {
    switch (nextMove) {
    case LS_WOUND:
        c.addToBottom(animateAction(this, Motion::SlowAttack)); 
        if (acid) c.addToBottom(sfxAction("MONSTER_SLIME_ATTACK"));
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[0], AttackEffect::BluntHeavy));
        c.addToBottom(makeTempCardInDiscardAction(findCardDef("Slimed"), 2));
        break;
    case LS_TACKLE:
        if (acid) { c.addToBottom(animateAction(this, Motion::SlowAttack)); c.addToBottom(monsterDamageAction(&c.player, damageInfos[1], AttackEffect::BluntHeavy)); }
        break;                           // Spike: case 2 does nothing (it never picks it)
    case LS_SPLIT:
        c.addToBottom(lambdaAction([](Combat& cc) { cc.cannotLose = true; }));                    // CannotLoseAction
        c.addToBottom(animateAction(this, Motion::Shake, 1.0f));
        c.addToBottom(suicideAction(this, false));
        c.addToBottom(vfxAction(this, Vfx::Wait, 1.0f));
        c.addToBottom(sfxAction("SLIME_SPLIT"));
        // The children's y gets MathUtils.random(-4, 4): a visual offset from the unseeded generator, left out.
        c.addToBottom(spawnMonsterAction(makeSplitSlime(c, acid, saveX - 134.0f, saveY, currentHealth)));
        c.addToBottom(spawnMonsterAction(makeSplitSlime(c, acid, saveX + 134.0f, saveY, currentHealth)));
        c.addToBottom(lambdaAction([](Combat& cc) { cc.cannotLose = false; }));                   // CanLoseAction
        setMove(LS_SPLIT, Intent::Unknown);
        if (acid) return;                // AcidSlime_L does not roll after splitting; SpikeSlime_L falls through to it
        break;
    case LS_DEBUFF:
        c.addToBottom(animateAction(this, Motion::SlowAttack)); 
        if (acid) c.addToBottom(applyPowerAction(c, &c.player, this, makeWeak(&c.player, 2, true), 2));
        else { int f = c.ascension >= 17 ? 3 : 2; c.addToBottom(applyPowerAction(c, &c.player, this, makeFrail(&c.player, f, true), f)); }
        break;
    }
    c.addToBottom(rollMoveAction(this));
}

void LargeSlime::getMove(Combat& c, int num) {
    StsRandom& ai = c.rng->aiRng;
    if (!acid) {
        int b = damageInfos[0].base;
        if (num < 30) { if (lastTwoMoves(LS_WOUND)) setMove(LS_DEBUFF, Intent::Debuff); else setMove(LS_WOUND, Intent::AttackDebuff, b); }
        else if (c.ascension >= 17 ? lastMove(LS_DEBUFF) : lastTwoMoves(LS_DEBUFF)) setMove(LS_WOUND, Intent::AttackDebuff, b);
        else setMove(LS_DEBUFF, Intent::Debuff);
        return;
    }
    auto wound = [&] { setMove(LS_WOUND, Intent::AttackDebuff, damageInfos[0].base); };
    auto tackle = [&] { setMove(LS_TACKLE, Intent::Attack, damageInfos[1].base); };
    auto weak = [&] { setMove(LS_DEBUFF, Intent::Debuff); };
    if (c.ascension >= 17) {
        if (num < 40) { if (lastTwoMoves(LS_WOUND)) { if (ai.randomBoolean(0.6f)) tackle(); else weak(); } else wound(); }
        else if (num < 70) { if (lastTwoMoves(LS_TACKLE)) { if (ai.randomBoolean(0.6f)) wound(); else weak(); } else tackle(); }
        else if (lastMove(LS_DEBUFF)) { if (ai.randomBoolean(0.4f)) wound(); else tackle(); }
        else weak();
    } else if (num < 30) { if (lastTwoMoves(LS_WOUND)) { if (ai.randomBoolean()) tackle(); else weak(); } else wound(); }
    else if (num < 70) { if (lastMove(LS_TACKLE)) { if (ai.randomBoolean(0.4f)) wound(); else weak(); } else tackle(); }
    else if (lastTwoMoves(LS_DEBUFF)) { if (ai.randomBoolean(0.4f)) wound(); else tackle(); }
    else weak();
}

} // namespace sts
