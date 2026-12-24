// The Ending's monsters (monsters/ending/*): the Spire Shield and Spire Spear, who stand on either side of the player,
// and the Corrupt Heart, with their powers (Surrounded, Back Attack, Beat of Death, Invincible). RNG draws as the
// original. The facing rule is AbstractMonster.applyBackAttack: while the player is Surrounded, a monster behind them
// deals half as much again; playing a card or a potion on a monster turns the player to it (Combat::play, usePotion).
#include <cstring>
#include "content/content.h"

namespace sts {

namespace {
struct EndingPower : Power {
    EndingPower(const char* pid, Creature* o, int a) { id = pid; owner = o; amount = a; }
};
// BeatOfDeathPower: damage to the player (thorns-type) after every card
struct BeatOfDeath : EndingPower {
    BeatOfDeath(Creature* o, int a) : EndingPower("BeatOfDeath", o, a) {}
    void onAfterUseCard(Combat& c, Card&) override {
        powerFlash(c, *this);
        c.addToBottom(damageAction(&c.player, DamageInfo(owner, amount, DamageType::Thorns), AttackEffect::BluntLight));
    }
};
// InvinciblePower: no more than so much HP lost a turn; back to full at the start of its owner's turn
struct Invincible : EndingPower {
    int maxAmt;
    Invincible(Creature* o, int a) : EndingPower("Invincible", o, a), maxAmt(a) { priority = 99; }
    int onAttackedToChangeDamage(Combat&, DamageInfo&, int dmg) override {
        if (dmg > amount) dmg = amount;
        amount -= dmg;
        if (amount < 0) amount = 0;
        return dmg;
    }
    void atStartOfTurn(Combat&) override { amount = maxAmt; }
};

void hitAnim(Combat& c, Monster* m, const DamageInfo& info) {
    if (info.owner && info.type != DamageType::Thorns && info.output > 0) c.animate(m, "Hit|Idle*");
}
// SpireShield.die / SpireSpear.die: the one left standing is faced, and nobody is surrounded any more
void partnerDied(Combat& c) {
    for (auto& m : c.monsters) if (!m->isDead && !m->isDying) {
        if (c.player.hasPower("Surrounded")) {
            c.facePlayer(m.get());
            c.addToBottom(removeSpecificPowerAction(&c.player, &c.player, "Surrounded"));
        }
        if (m->hasPower("BackAttack")) c.addToBottom(removeSpecificPowerAction(m.get(), m.get(), "BackAttack"));
    }
}
} // namespace

// ---- Spire Shield ---------------------------------------------------------------------------------------------
enum : int8_t { SH_BASH = 1, SH_FORTIFY = 2, SH_SMASH = 3 };

SpireShield::SpireShield(Combat& c) {
    id = "SpireShield"; type = EnemyType::Elite; posX = -1000.0f; posY = 15.0f;
    if (c.ascension >= 8) setHp(c, 125, 125); else setHp(c, 110, 110);
    damageInfos.emplace_back(this, c.ascension >= 3 ? 14 : 12);
    damageInfos.emplace_back(this, c.ascension >= 3 ? 38 : 34);
}
void SpireShield::usePreBattleAction(Combat& c) {
    c.addToBottom(applyPowerAction(c, &c.player, this, makeMarkerPower(&c.player, "Surrounded", -1), -1));
    const int n = c.ascension >= 18 ? 2 : 1;
    c.addToBottom(applyPowerAction(c, this, this, makeArtifact(this, n), n));
}
void SpireShield::takeTurn(Combat& c) {
    switch (nextMove) {
    case SH_BASH:
        c.addToBottom(changeStateAction(this, "ATTACK"));
        c.addToBottom(vfxAction(nullptr, Vfx::Wait, 0.35f));
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[0], AttackEffect::BluntHeavy));
        if (!c.orbs.empty() && c.rng->aiRng.randomBoolean()) c.addToBottom(applyPowerAction(c, &c.player, this, makeFocus(&c.player, -1), -1));
        else c.addToBottom(applyPowerAction(c, &c.player, this, makeStrength(&c.player, -1), -1));
        break;
    case SH_FORTIFY:
        for (auto& m : c.monsters) c.addToBottom(gainBlockAction(m.get(), this, 30));
        break;
    case SH_SMASH:
        c.addToBottom(changeStateAction(this, "OLD_ATTACK"));
        c.addToBottom(vfxAction(nullptr, Vfx::Wait, 0.5f));
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[1], AttackEffect::BluntHeavy));
        c.addToBottom(gainBlockAction(this, this, c.ascension >= 18 ? 99 : damageInfos[1].output));
        break;
    }
    c.addToBottom(rollMoveAction(this));
}
void SpireShield::getMove(Combat& c, int) {
    auto bash = [&] { setMove(SH_BASH, Intent::AttackDebuff, damageInfos[0].base); };
    auto fortify = [&] { setMove(SH_FORTIFY, Intent::Defend); };
    switch (moveCount % 3) {
    case 0: if (c.rng->aiRng.randomBoolean()) fortify(); else bash(); break;
    case 1: if (!lastMove(SH_BASH)) bash(); else fortify(); break;
    default: setMove(SH_SMASH, Intent::AttackDefend, damageInfos[1].base);
    }
    moveCount++;
}
void SpireShield::changeState(Combat& c, const char* s) {
    if (!std::strcmp(s, "OLD_ATTACK")) c.animate(this, "old_attack|Idle*");
    else if (!std::strcmp(s, "ATTACK")) c.animate(this, "Attack|Idle*");
}
void SpireShield::damage(Combat& c, DamageInfo& info) { Monster::damage(c, info); hitAnim(c, this, info); }
void SpireShield::die(Combat& c, bool triggerRelics) { Monster::die(c, triggerRelics); partnerDied(c); }

// ---- Spire Spear ----------------------------------------------------------------------------------------------
enum : int8_t { SP_BURN_STRIKE = 1, SP_PIERCER = 2, SP_SKEWER = 3 };

SpireSpear::SpireSpear(Combat& c) {
    id = "SpireSpear"; type = EnemyType::Elite; posX = 70.0f; posY = 10.0f;
    if (c.ascension >= 8) setHp(c, 180, 180); else setHp(c, 160, 160);
    skewerCount = c.ascension >= 3 ? 4 : 3;
    damageInfos.emplace_back(this, c.ascension >= 3 ? 6 : 5);
    damageInfos.emplace_back(this, 10);
}
void SpireSpear::usePreBattleAction(Combat& c) {
    const int n = c.ascension >= 18 ? 2 : 1;
    c.addToBottom(applyPowerAction(c, this, this, makeArtifact(this, n), n));
}
void SpireSpear::takeTurn(Combat& c) {
    switch (nextMove) {
    case SP_BURN_STRIKE:
        for (int i = 0; i < 2; i++) {
            c.addToBottom(changeStateAction(this, "ATTACK"));
            c.addToBottom(vfxAction(nullptr, Vfx::Wait, 0.15f));
            c.addToBottom(monsterDamageAction(&c.player, damageInfos[0], AttackEffect::Fire));
        }
        if (c.ascension >= 18) c.addToBottom(makeTempCardInDrawPileAction(findCardDef("Burn"), 2, false));
        else c.addToBottom(makeTempCardInDiscardAction(findCardDef("Burn"), 2));
        break;
    case SP_PIERCER:
        for (auto& m : c.monsters) c.addToBottom(applyPowerAction(c, m.get(), this, makeStrength(m.get(), 2), 2));
        break;
    case SP_SKEWER:
        for (int i = 0; i < skewerCount; i++) {
            c.addToBottom(changeStateAction(this, "ATTACK"));
            c.addToBottom(vfxAction(nullptr, Vfx::Wait, 0.05f));
            c.addToBottom(monsterDamageAction(&c.player, damageInfos[1], AttackEffect::SlashDiagonal));
        }
        break;
    }
    c.addToBottom(rollMoveAction(this));
}
void SpireSpear::getMove(Combat& c, int) {
    auto burn = [&] { setMove(SP_BURN_STRIKE, Intent::AttackDebuff, damageInfos[0].base, 2, true); };
    auto piercer = [&] { setMove(SP_PIERCER, Intent::Buff); };
    switch (moveCount % 3) {
    case 0: if (!lastMove(SP_BURN_STRIKE)) burn(); else piercer(); break;
    case 1: setMove(SP_SKEWER, Intent::Attack, damageInfos[1].base, skewerCount, true); break;
    default: if (c.rng->aiRng.randomBoolean()) piercer(); else burn();
    }
    moveCount++;
}
void SpireSpear::changeState(Combat& c, const char* s) {
    if (!std::strcmp(s, "SLOW_ATTACK")) c.animate(this, "Attack_1|Idle*");
    else if (!std::strcmp(s, "ATTACK")) c.animate(this, "Attack_2|Idle*");
}
void SpireSpear::damage(Combat& c, DamageInfo& info) { Monster::damage(c, info); hitAnim(c, this, info); }
void SpireSpear::die(Combat& c, bool triggerRelics) { Monster::die(c, triggerRelics); partnerDied(c); }

// ---- Corrupt Heart --------------------------------------------------------------------------------------------
enum : int8_t { CH_BLOOD_SHOTS = 1, CH_ECHO = 2, CH_DEBILITATE = 3, CH_BUFF = 4 };

CorruptHeart::CorruptHeart(Combat& c) {
    id = "CorruptHeart"; type = EnemyType::Boss; posX = -50.0f; posY = 30.0f;
    if (c.ascension >= 9) setHp(c, 800, 800); else setHp(c, 750, 750);
    damageInfos.emplace_back(this, c.ascension >= 4 ? 45 : 40);
    damageInfos.emplace_back(this, 2);
    bloodHitCount = c.ascension >= 4 ? 15 : 12;
}
void CorruptHeart::usePreBattleAction(Combat& c) {
    c.log(CombatEvent::Music, this, (int)MusicOp::Unsilence);
    c.log(CombatEvent::Music, this, (int)MusicOp::TempInstantly, "BOSS_ENDING");
    const int inv = c.ascension >= 19 ? 200 : 300, beat = c.ascension >= 19 ? 2 : 1;
    c.addToBottom(applyPowerAction(c, this, this, std::make_unique<Invincible>(this, inv), inv));
    c.addToBottom(applyPowerAction(c, this, this, std::make_unique<BeatOfDeath>(this, beat), beat));
}
void CorruptHeart::takeTurn(Combat& c) {
    Player* p = &c.player;
    switch (nextMove) {
    case CH_BLOOD_SHOTS:
        c.addToBottom(vfxAction(this, Vfx::BloodShot, 0.6f, bloodHitCount));
        for (int i = 0; i < bloodHitCount; i++) c.addToBottom(monsterDamageAction(p, damageInfos[1], AttackEffect::BluntHeavy));
        break;
    case CH_ECHO:
        c.addToBottom(vfxAction(p, Vfx::ViceCrush, 0.5f));
        c.addToBottom(monsterDamageAction(p, damageInfos[0], AttackEffect::BluntHeavy));
        break;
    case CH_DEBILITATE:
        c.addToBottom(vfxAction(this, Vfx::HeartMegaDebuff, 0));
        c.addToBottom(applyPowerAction(c, p, this, makeVulnerable(c, p, 2, true), 2));
        c.addToBottom(applyPowerAction(c, p, this, makeWeak(p, 2, true), 2));
        c.addToBottom(applyPowerAction(c, p, this, makeFrail(p, 2, true), 2));
        for (const char* k : {"Dazed", "Slimed", "Wound", "Burn", "Void"}) c.addToBottom(makeTempCardInDrawPileAction(findCardDef(k), 1, true));
        break;
    case CH_BUFF: {
        const int extra = powerAmount("Strength") < 0 ? -powerAmount("Strength") : 0;   // back up from below zero first
        c.addToBottom(vfxAction(this, Vfx::BorderFlash, 0, 0xCC80FF));
        c.addToBottom(vfxAction(this, Vfx::HeartBuff, 0));
        c.addToBottom(applyPowerAction(c, this, this, makeStrength(this, extra + 2), extra + 2));
        switch (buffCount) {
        case 0: c.addToBottom(applyPowerAction(c, this, this, makeArtifact(this, 2), 2)); break;
        case 1: c.addToBottom(applyPowerAction(c, this, this, std::make_unique<BeatOfDeath>(this, 1), 1)); break;
        case 2: c.addToBottom(applyPowerAction(c, this, this, makePainfulStabs(this), -1)); break;
        case 3: c.addToBottom(applyPowerAction(c, this, this, makeStrength(this, 10), 10)); break;
        default: c.addToBottom(applyPowerAction(c, this, this, makeStrength(this, 50), 50));
        }
        buffCount++;
        break; }
    }
    c.addToBottom(rollMoveAction(this));
}
void CorruptHeart::getMove(Combat& c, int) {
    if (isFirstMove) { setMove(CH_DEBILITATE, Intent::StrongDebuff); isFirstMove = false; return; }
    auto blood = [&] { setMove(CH_BLOOD_SHOTS, Intent::Attack, damageInfos[1].base, bloodHitCount, true); };
    auto echo = [&] { setMove(CH_ECHO, Intent::Attack, damageInfos[0].base); };
    switch (moveCount % 3) {
    case 0: if (c.rng->aiRng.randomBoolean()) blood(); else echo(); break;
    case 1: if (!lastMove(CH_ECHO)) echo(); else blood(); break;
    default: setMove(CH_BUFF, Intent::Buff);
    }
    moveCount++;
}
void CorruptHeart::die(Combat& c, bool triggerRelics) { if (!c.cannotLose) Monster::die(c, triggerRelics); }

} // namespace sts
