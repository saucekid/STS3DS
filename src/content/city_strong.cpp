// The City's strong pool (monsters/city/*): Snake Plant (Malleable), Snecko, Centurion and Healer. RNG draws as the
// original; the voice lines that roll on MathUtils are display rolls (std::rand).
#include <cstdlib>
#include <cstring>
#include "content/content.h"

namespace sts {

namespace {
// MalleablePower: each unblocked normal hit it survives gives `amount` block (at the bottom of the queue on a
// monster), then one more next time; back to its base at the end of the owner's turn (a monster's) or round (the player's)
struct Malleable : Power {                             // misc: basePower (the tip shows it)
    Malleable(Creature* o, int a) { id = "Malleable"; owner = o; amount = a; misc = a; }
    void atEndOfTurn(Combat&, bool) override { if (!owner->isPlayer) amount = misc; }
    void atEndOfRound(Combat&) override { if (owner->isPlayer) amount = misc; }
    int onAttacked(Combat& c, DamageInfo& info, int dmg) override {
        if (dmg < owner->currentHealth && dmg > 0 && info.owner && info.type == DamageType::Normal) {
            powerFlash(c, *this);
            if (owner->isPlayer) c.addToTop(gainBlockAction(owner, owner, amount));
            else c.addToBottom(gainBlockAction(owner, owner, amount));
            amount++;
        }
        return dmg;
    }
    void stackPower(Combat&, int n) override { amount += n; misc += n; }
};

void hitAnim(Combat& c, Monster* m, const DamageInfo& info) {
    if (info.owner && info.type != DamageType::Thorns && info.output > 0) c.animate(m, "Hit|Idle*");
}
int aliveCount(const Combat& c) {
    int n = 0; for (auto& m : c.monsters) if (!m->isDying && !m->isEscaping) n++; return n;
}
} // namespace

std::unique_ptr<Power> makeMalleable(Creature* o, int a) { return std::make_unique<Malleable>(o, a); }

// ---- SnakePlant -----------------------------------------------------------------------------------------------
enum : int8_t { SN_CHOMP = 1, SN_SPORES = 2 };

SnakePlant::SnakePlant(Combat& c, float x, float y) {
    id = "SnakePlant"; posX = x; posY = y + 50.0f;
    if (c.ascension >= 7) setHp(c, 78, 82); else setHp(c, 75, 79);
    damageInfos.emplace_back(this, c.ascension >= 2 ? 8 : 7);
}
void SnakePlant::usePreBattleAction(Combat& c) { c.addToBottom(applyPowerAction(c, this, this, makeMalleable(this, 3), 3)); }
void SnakePlant::takeTurn(Combat& c) {
    switch (nextMove) {
    case SN_CHOMP:
        c.addToBottom(changeStateAction(this, "ATTACK"));
        c.addToBottom(vfxAction(nullptr, Vfx::Wait, 0.5f));
        for (int i = 0; i < 3; i++) {
            c.addToBottom(vfxAction(this, Vfx::Bite, 0.2f, 2));            // BiteEffect, CHARTREUSE, +-50
            c.addToBottom(monsterDamageAction(&c.player, damageInfos[0], AttackEffect::None));
        }
        break;
    case SN_SPORES:
        c.addToBottom(applyPowerAction(c, &c.player, this, makeFrail(&c.player, 2, true), 2));
        c.addToBottom(applyPowerAction(c, &c.player, this, makeWeak(&c.player, 2, true), 2));
        break;
    }
    c.addToBottom(rollMoveAction(this));
}
void SnakePlant::changeState(Combat& c, const char* s) { if (!std::strcmp(s, "ATTACK")) c.animate(this, "Attack|Idle*"); }
void SnakePlant::damage(Combat& c, DamageInfo& info) { Monster::damage(c, info); hitAnim(c, this, info); }
void SnakePlant::getMove(Combat& c, int num) {
    auto chomp = [&] { setMove(SN_CHOMP, Intent::Attack, damageInfos[0].base, 3, true); };
    if (num < 65) {
        if (lastTwoMoves(SN_CHOMP)) setMove(SN_SPORES, Intent::StrongDebuff); else chomp();
    } else if (c.ascension >= 17) {
        if (!lastMove(SN_SPORES) && !lastMoveBefore(SN_SPORES)) setMove(SN_SPORES, Intent::StrongDebuff); else chomp();
    } else if (lastMove(SN_SPORES)) chomp();
    else setMove(SN_SPORES, Intent::StrongDebuff);
}

// ---- Snecko ---------------------------------------------------------------------------------------------------
enum : int8_t { SK_GLARE = 1, SK_BITE = 2, SK_TAIL = 3 };

Snecko::Snecko(Combat& c, float x, float y) {
    id = "Snecko"; posX = x; posY = y;
    if (c.ascension >= 7) setHp(c, 120, 125); else setHp(c, 114, 120);
    damageInfos.emplace_back(this, c.ascension >= 2 ? 18 : 15);   // bite
    damageInfos.emplace_back(this, c.ascension >= 2 ? 10 : 8);    // tail whip
}
void Snecko::takeTurn(Combat& c) {
    switch (nextMove) {
    case SK_GLARE:
        c.addToBottom(changeStateAction(this, "ATTACK"));
        c.addToBottom(sfxAction("MONSTER_SNECKO_GLARE"));
        c.addToBottom(vfxAction(this, Vfx::Intimidate, 0.5f));
        c.addToBottom(animateAction(&c.player, Motion::Shake, 1.0f));     // FastShakeAction(player, 1, 1)
        c.addToBottom(applyPowerAction(c, &c.player, this, makeConfusion(&c.player), -1));
        break;
    case SK_BITE:
        c.addToBottom(changeStateAction(this, "ATTACK_2"));
        c.addToBottom(vfxAction(nullptr, Vfx::Wait, 0.3f));
        c.addToBottom(vfxAction(this, Vfx::Bite, 0.3f, 2));
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[0], AttackEffect::None));
        break;
    case SK_TAIL:
        c.addToBottom(animateAction(this, Motion::FastAttack));
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[1], AttackEffect::SlashDiagonal));
        if (c.ascension >= 17) c.addToBottom(applyPowerAction(c, &c.player, this, makeWeak(&c.player, 2, true), 2));
        c.addToBottom(applyPowerAction(c, &c.player, this, makeVulnerable(c, &c.player, 2, true), 2));
        break;
    }
    c.addToBottom(rollMoveAction(this));
}
void Snecko::changeState(Combat& c, const char* s) {
    if (!std::strcmp(s, "ATTACK")) c.animate(this, "Attack|Idle*");
    else if (!std::strcmp(s, "ATTACK_2")) c.animate(this, "Attack_2|Idle*");
}
void Snecko::damage(Combat& c, DamageInfo& info) { Monster::damage(c, info); hitAnim(c, this, info); }
void Snecko::getMove(Combat&, int num) {
    if (firstTurn) { firstTurn = false; setMove(SK_GLARE, Intent::StrongDebuff); }
    else if (num < 40 || lastTwoMoves(SK_BITE)) setMove(SK_TAIL, Intent::AttackDebuff, damageInfos[1].base);
    else setMove(SK_BITE, Intent::Attack, damageInfos[0].base);
}
void Snecko::die(Combat& c, bool triggerRelics) { Monster::die(c, triggerRelics); c.addToTop(sfxAction("SNECKO_DEATH")); }

// ---- Centurion ------------------------------------------------------------------------------------------------
enum : int8_t { CE_SLASH = 1, CE_PROTECT = 2, CE_FURY = 3 };

Centurion::Centurion(Combat& c, float x, float y) {
    id = "Centurion"; posX = x; posY = y;
    if (c.ascension >= 7) setHp(c, 78, 83); else setHp(c, 76, 80);
    blockAmount = c.ascension >= 17 ? 20 : 15;
    damageInfos.emplace_back(this, c.ascension >= 2 ? 14 : 12);   // slash
    damageInfos.emplace_back(this, c.ascension >= 2 ? 7 : 6);     // fury, 3 hits
}
static const char* tankVo() { return std::rand() & 1 ? "VO_TANK_1B" : "VO_TANK_1A"; }   // MathUtils.random(1)
void Centurion::takeTurn(Combat& c) {
    switch (nextMove) {
    case CE_SLASH:
        c.addToBottom(sfxAction(tankVo()));
        c.addToBottom(changeStateAction(this, "MACE_HIT"));
        c.addToBottom(vfxAction(nullptr, Vfx::Wait, 0.3f));
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[0], AttackEffect::BluntLight));
        break;
    case CE_PROTECT: {
        c.addToBottom(vfxAction(nullptr, Vfx::Wait, 0.25f));
        c.addToBottom(gainBlockRandomMonsterAction(this, blockAmount));
        break; }
    case CE_FURY:
        for (int i = 0; i < 3; i++) {
            c.addToBottom(sfxAction(tankVo()));
            c.addToBottom(changeStateAction(this, "MACE_HIT"));
            c.addToBottom(vfxAction(nullptr, Vfx::Wait, 0.3f));
            c.addToBottom(monsterDamageAction(&c.player, damageInfos[1], AttackEffect::BluntHeavy));
        }
        break;
    }
    c.addToBottom(rollMoveAction(this));
}
void Centurion::changeState(Combat& c, const char* s) { if (!std::strcmp(s, "MACE_HIT")) c.animate(this, "Attack|Idle*"); }
void Centurion::damage(Combat& c, DamageInfo& info) { Monster::damage(c, info); hitAnim(c, this, info); }
void Centurion::getMove(Combat& c, int num) {
    auto protectOrFury = [&] {
        if (aliveCount(c) > 1) setMove(CE_PROTECT, Intent::Defend);
        else setMove(CE_FURY, Intent::Attack, damageInfos[1].base, 3, true);
    };
    if (num >= 65 && !lastTwoMoves(CE_PROTECT) && !lastTwoMoves(CE_FURY)) protectOrFury();
    else if (!lastTwoMoves(CE_SLASH)) setMove(CE_SLASH, Intent::Attack, damageInfos[0].base);
    else protectOrFury();
}

// ---- Healer (Mystic) ------------------------------------------------------------------------------------------
enum : int8_t { HE_ATTACK = 1, HE_HEAL = 2, HE_BUFF = 3 };

Healer::Healer(Combat& c, float x, float y) {
    id = "Healer"; posX = x; posY = y;
    if (c.ascension >= 7) setHp(c, 50, 58); else setHp(c, 48, 56);
    const int a = c.ascension;
    strAmt = a >= 17 ? 4 : a >= 2 ? 3 : 2;
    healAmt = a >= 17 ? 20 : 16;
    damageInfos.emplace_back(this, a >= 2 ? 9 : 8);
}
static const char* healerVo() { return std::rand() & 1 ? "VO_HEALER_1A" : "VO_HEALER_1B"; }   // MathUtils.randomBoolean
void Healer::takeTurn(Combat& c) {
    switch (nextMove) {
    case HE_ATTACK:
        c.addToBottom(sfxAction(healerVo()));
        c.addToBottom(animateAction(this, Motion::SlowAttack));
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[0], AttackEffect::SlashDiagonal));
        c.addToBottom(applyPowerAction(c, &c.player, this, makeFrail(&c.player, 2, true), 2));
        break;
    case HE_HEAL:
        c.addToBottom(sfxAction(healerVo()));
        c.addToBottom(changeStateAction(this, "STAFF_RAISE"));
        c.addToBottom(vfxAction(nullptr, Vfx::Wait, 0.25f));
        for (auto& m : c.monsters) if (!m->isDying && !m->isEscaping) {
            Monster* t = m.get(); const int h = healAmt;
            c.addToBottom(lambdaAction([t, h](Combat& cc) { t->heal(cc, h); }));   // HealAction
        }
        break;
    case HE_BUFF:
        c.addToBottom(sfxAction(healerVo()));
        c.addToBottom(changeStateAction(this, "STAFF_RAISE"));
        c.addToBottom(vfxAction(nullptr, Vfx::Wait, 0.25f));
        for (auto& m : c.monsters) if (!m->isDying && !m->isEscaping)
            c.addToBottom(applyPowerAction(c, m.get(), this, makeStrength(m.get(), strAmt), strAmt));
        break;
    }
    c.addToBottom(rollMoveAction(this));
}
void Healer::changeState(Combat& c, const char* s) { if (!std::strcmp(s, "STAFF_RAISE")) c.animate(this, "Attack|Idle*"); }
void Healer::damage(Combat& c, DamageInfo& info) { Monster::damage(c, info); hitAnim(c, this, info); }
void Healer::die(Combat& c, bool triggerRelics) {          // playDeathSfx: MathUtils.random(2)
    static const char* const k[] = {"VO_HEALER_2A", "VO_HEALER_2B", "VO_HEALER_2C"};
    if (!isDying) c.addToTop(sfxAction(k[std::rand() % 3]));
    Monster::die(c, triggerRelics);
}
void Healer::getMove(Combat& c, int num) {
    int needToHeal = 0;
    for (auto& m : c.monsters) if (!m->isDying && !m->isEscaping) needToHeal += m->maxHealth - m->currentHealth;
    const bool a17 = c.ascension >= 17;
    if (needToHeal > (a17 ? 20 : 15) && !lastTwoMoves(HE_HEAL)) { setMove(HE_HEAL, Intent::Buff); return; }
    if (num >= 40 && (a17 ? !lastMove(HE_ATTACK) : !lastTwoMoves(HE_ATTACK))) { setMove(HE_ATTACK, Intent::AttackDebuff, damageInfos[0].base); return; }
    if (!lastTwoMoves(HE_BUFF)) setMove(HE_BUFF, Intent::Buff);
    else setMove(HE_ATTACK, Intent::AttackDebuff, damageInfos[0].base);
}

// ---- The Masked Bandits ----------------------------------------------------------------------------------------
enum : int8_t { BB_MAUL = 1, BB_BEAR_HUG = 2, BB_LUNGE = 3, BL_CROSS_SLASH = 1, BL_MOCK = 2, BL_AGONIZING_SLASH = 3, BP_SPECIAL = 1 };

BanditBear::BanditBear(Combat& c, float x, float y) {
    id = "BanditBear"; posX = x; posY = y;
    if (c.ascension >= 7) setHp(c, 40, 44); else setHp(c, 38, 42);
    maulDmg = c.ascension >= 2 ? 20 : 18; lungeDmg = c.ascension >= 2 ? 10 : 9;
    conReduction = c.ascension >= 17 ? -4 : -2;
    damageInfos.emplace_back(this, maulDmg);
    damageInfos.emplace_back(this, lungeDmg);
}
void BanditBear::takeTurn(Combat& c) {
    switch (nextMove) {
    case BB_MAUL:
        c.addToBottom(changeStateAction(this, "MAUL"));
        c.addToBottom(vfxAction(nullptr, Vfx::Wait, 0.3f));
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[0], AttackEffect::BluntHeavy));
        c.addToBottom(setMoveAction(this, BB_LUNGE, Intent::AttackDefend, damageInfos[1].base));
        break;
    case BB_BEAR_HUG:
        c.addToBottom(animateAction(this, Motion::SlowAttack));
        c.addToBottom(applyPowerAction(c, &c.player, this, makeDexterity(&c.player, conReduction), conReduction));
        c.addToBottom(setMoveAction(this, BB_LUNGE, Intent::AttackDefend, damageInfos[1].base));
        break;
    case BB_LUNGE:
        c.addToBottom(animateAction(this, Motion::SlowAttack));
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[1], AttackEffect::SlashDiagonal));
        c.addToBottom(gainBlockAction(this, this, 9));
        c.addToBottom(setMoveAction(this, BB_MAUL, Intent::Attack, damageInfos[0].base));
        break;
    }
}
void BanditBear::changeState(Combat& c, const char* s) { if (!std::strcmp(s, "MAUL")) c.animate(this, "Attack|Idle*"); }
void BanditBear::damage(Combat& c, DamageInfo& info) { Monster::damage(c, info); hitAnim(c, this, info); }
void BanditBear::die(Combat& c, bool triggerRelics) {
    Monster::die(c, triggerRelics);
    for (auto& m : c.monsters) {                    // the others' deathReact: Romeo and Pointy cry out
        if (m.get() == this || m->isDeadOrEscaped()) continue;
        if (m->id == "BanditLeader") c.addToBottom(talkAction(m.get(), 2, 2.0f, 2.0f));
        else if (m->id == "BanditChild") c.addToBottom(talkAction(m.get(), 0, 2.0f, 2.0f));
    }
}
void BanditBear::getMove(Combat&, int) { setMove(BB_BEAR_HUG, Intent::StrongDebuff); }

BanditLeader::BanditLeader(Combat& c, float x, float y) {
    id = "BanditLeader"; posX = x; posY = y;
    weakAmount = c.ascension >= 17 ? 3 : 2;
    if (c.ascension >= 7) setHp(c, 37, 41); else setHp(c, 35, 39);
    damageInfos.emplace_back(this, c.ascension >= 2 ? 17 : 15);   // cross slash
    damageInfos.emplace_back(this, c.ascension >= 2 ? 12 : 10);   // agonizing slash
}
void BanditLeader::takeTurn(Combat& c) {
    switch (nextMove) {
    case BL_CROSS_SLASH:
        c.addToBottom(changeStateAction(this, "STAB"));
        c.addToBottom(vfxAction(nullptr, Vfx::Wait, 0.5f));
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[0], AttackEffect::SlashDiagonal));
        if (c.ascension >= 17 && !lastTwoMoves(BL_CROSS_SLASH)) c.addToBottom(setMoveAction(this, BL_CROSS_SLASH, Intent::Attack, damageInfos[0].base));
        else c.addToBottom(setMoveAction(this, BL_AGONIZING_SLASH, Intent::AttackDebuff, damageInfos[1].base));
        break;
    case BL_MOCK: {
        bool bearLives = true;
        for (auto& m : c.monsters) if (m->id == "BanditBear" && m->isDying) { bearLives = false; break; }
        c.addToBottom(talkAction(this, bearLives ? 0 : 1, 2.0f, 2.0f));
        c.addToBottom(setMoveAction(this, BL_AGONIZING_SLASH, Intent::AttackDebuff, damageInfos[1].base));
        break; }
    case BL_AGONIZING_SLASH:
        c.addToBottom(changeStateAction(this, "STAB"));
        c.addToBottom(vfxAction(nullptr, Vfx::Wait, 0.5f));
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[1], AttackEffect::SlashDiagonal));
        c.addToBottom(applyPowerAction(c, &c.player, this, makeWeak(&c.player, weakAmount, true), weakAmount));
        c.addToBottom(setMoveAction(this, BL_CROSS_SLASH, Intent::Attack, damageInfos[0].base));
        break;
    }
}
void BanditLeader::changeState(Combat& c, const char* s) { if (!std::strcmp(s, "STAB")) c.animate(this, "Attack|Idle*"); }
void BanditLeader::damage(Combat& c, DamageInfo& info) { Monster::damage(c, info); hitAnim(c, this, info); }
void BanditLeader::getMove(Combat&, int) { setMove(BL_MOCK, Intent::Unknown); }

BanditPointy::BanditPointy(Combat& c, float x, float y) {
    id = "BanditChild"; posX = x; posY = y;
    setHp(c, c.ascension >= 7 ? 34 : 30, c.ascension >= 7 ? 34 : 30);
    damageInfos.emplace_back(this, c.ascension >= 2 ? 6 : 5);
}
void BanditPointy::takeTurn(Combat& c) {
    c.addToBottom(changeStateAction(this, "SLASH"));
    c.addToBottom(vfxAction(nullptr, Vfx::Wait, 0.4f));
    c.addToBottom(monsterDamageAction(&c.player, damageInfos[0], AttackEffect::SlashVertical));
    c.addToBottom(monsterDamageAction(&c.player, damageInfos[0], AttackEffect::SlashHorizontal));
    c.addToBottom(setMoveAction(this, BP_SPECIAL, Intent::Attack, damageInfos[0].base, 2, true));
}
void BanditPointy::changeState(Combat& c, const char* s) { if (!std::strcmp(s, "SLASH")) c.animate(this, "Attack|Idle*"); }
void BanditPointy::damage(Combat& c, DamageInfo& info) { Monster::damage(c, info); hitAnim(c, this, info); }
void BanditPointy::getMove(Combat&, int) { setMove(BP_SPECIAL, Intent::Attack, damageInfos[0].base, 2, true); }

} // namespace sts
