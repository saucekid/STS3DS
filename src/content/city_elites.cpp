// The City's elites (monsters/city/*): Gremlin Leader (summons gremlins mid-fight; its minions flee when it dies),
// Taskmaster (the Slavers' boss) and Book of Stabbing (Painful Stabs). RNG draws as the original.
#include <cstdlib>
#include <cstring>
#include "content/content.h"

namespace sts {

namespace {
struct ElitePower : Power {
    ElitePower(const char* pid, Creature* o, int a) { id = pid; owner = o; amount = a; }
};
// PainfulStabsPower: each time its owner's attack takes HP from the player, a Wound into the discard pile
struct PainfulStabs : ElitePower {
    explicit PainfulStabs(Creature* o) : ElitePower("Painful Stabs", o, -1) {}
    void onInflictDamage(Combat& c, DamageInfo& info, int dmg, Creature*) override {
        if (dmg > 0 && info.type != DamageType::Thorns) c.addToBottom(makeTempCardInDiscardAction(findCardDef("Wound"), 1));
    }
};

void hitAnim(Combat& c, Monster* m, const DamageInfo& info) {
    if (info.owner && info.type != DamageType::Thorns && info.output > 0) c.animate(m, "Hit|Idle*");
}

constexpr float kGremlinX[3] = {-366.0f, -170.0f, -532.0f};   // GremlinLeader.POSX / POSY
constexpr float kGremlinY[3] = {-4.0f, 6.0f, 0.0f};

// SummonGremlinAction: the slot and the gremlin (an aiRng pick, then its HP) are chosen when the action is made;
// when it runs the gremlin rolls its move, joins the group in x order, becomes a Minion and runs its pre-battle.
struct SummonGremlin : Action {
    std::unique_ptr<Monster> m;
    explicit SummonGremlin(Combat& c, GremlinLeader& leader) {
        actionType = ActionType::Special;
        int slot = -1;
        for (int i = 0; i < 3; i++) if (!leader.gremlins[i] || leader.gremlins[i]->isDying) { slot = i; break; }
        if (slot < 0) return;                                                   // "INCORRECTLY ATTEMPTED TO CHANNEL GREMLIN."
        static const char* const pool[] = {"GremlinWarrior", "GremlinWarrior", "GremlinThief", "GremlinThief", "GremlinFat",
                                           "GremlinFat", "GremlinTsundere", "GremlinWizard"};
        m = makeGremlin(c, pool[c.rng->aiRng.random(0, 7)], kGremlinX[slot], kGremlinY[slot]);
        leader.gremlins[slot] = m.get();
        for (int i = 0; i < (int)c.relics.size(); i++) relicOnSpawnMonster(c, i, *m);   // onSpawnMonster, in the constructor
    }
    void update(Combat& c) override {
        isDone = true;
        if (!m) return;
        Monster* raw = m.get();
        raw->init(c);
        size_t pos = 0;                                                         // getSmartPosition
        for (auto& mo : c.monsters) { if (!(raw->posX > mo->posX)) break; pos++; }
        c.monsters.insert(c.monsters.begin() + (std::ptrdiff_t)pos, std::move(m));
        c.log(CombatEvent::Spawn, raw, raw->currentHealth);
        modsOnSpawn(c, raw);
        c.addToBottom(applyPowerAction(c, raw, raw, makeMarkerPower(raw, "Minion", -1), -1));
        raw->usePreBattleAction(c);                                             // when the action finishes
    }
};
} // namespace

std::unique_ptr<Power> makePainfulStabs(Creature* owner) { return std::make_unique<PainfulStabs>(owner); }

// ---- GremlinLeader --------------------------------------------------------------------------------------------
enum : int8_t { GL_RALLY = 2, GL_ENCOURAGE = 3, GL_STAB = 4 };

GremlinLeader::GremlinLeader(Combat& c) {
    id = "GremlinLeader"; type = EnemyType::Elite; posX = 35.0f; posY = 0.0f;
    if (c.ascension >= 8) setHp(c, 145, 155); else setHp(c, 140, 148);
    strAmt = c.ascension >= 18 ? 5 : c.ascension >= 3 ? 4 : 3;
    blockAmt = c.ascension >= 18 ? 10 : 6;
    damageInfos.emplace_back(this, 6);
}
void GremlinLeader::usePreBattleAction(Combat& c) {
    gremlins[0] = c.monsters[0].get(); gremlins[1] = c.monsters[1].get(); gremlins[2] = nullptr;
    for (int i = 0; i < 2; i++) c.addToBottom(applyPowerAction(c, gremlins[i], gremlins[i], makeMarkerPower(gremlins[i], "Minion", -1), -1));
}
int GremlinLeader::numAliveGremlins(const Combat& c) const {
    int n = 0; for (auto& m : c.monsters) if (m.get() != this && !m->isDying) n++; return n;
}
void GremlinLeader::takeTurn(Combat& c) {
    switch (nextMove) {
    case GL_RALLY:
        c.addToBottom(changeStateAction(this, "CALL"));
        c.addToBottom(std::make_unique<SummonGremlin>(c, *this));
        c.addToBottom(std::make_unique<SummonGremlin>(c, *this));
        break;
    case GL_ENCOURAGE: {
        const int line = c.rng->aiRng.random(0, 2);                            // getEncourageQuote
        c.addToBottom(shoutAction(this, line, 0.5f, 3.0f));
        for (auto& m : c.monsters) {
            if (m.get() == this) c.addToBottom(applyPowerAction(c, this, this, makeStrength(this, strAmt), strAmt));
            else if (!m->isDying) {
                c.addToBottom(applyPowerAction(c, m.get(), this, makeStrength(m.get(), strAmt), strAmt));
                c.addToBottom(gainBlockAction(m.get(), this, blockAmt));
            }
        }
        break; }
    case GL_STAB:
        c.addToBottom(changeStateAction(this, "ATTACK"));
        c.addToBottom(vfxAction(nullptr, Vfx::Wait, 0.5f));
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[0], AttackEffect::SlashHorizontal));
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[0], AttackEffect::SlashVertical));
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[0], AttackEffect::SlashHeavy));
        break;
    }
    c.addToBottom(rollMoveAction(this));
}
void GremlinLeader::getMove(Combat& c, int num) {
    auto stab = [&] { setMove(GL_STAB, Intent::Attack, damageInfos[0].base, 3, true); };
    const int alive = numAliveGremlins(c);
    if (alive == 0) {
        if (num < 75) { if (!lastMove(GL_RALLY)) setMove(GL_RALLY, Intent::Unknown); else stab(); }
        else if (!lastMove(GL_STAB)) stab();
        else setMove(GL_RALLY, Intent::Unknown);
    } else if (alive < 2) {
        if (num < 50) { if (!lastMove(GL_RALLY)) setMove(GL_RALLY, Intent::Unknown); else getMove(c, c.rng->aiRng.random(50, 99)); }
        else if (num < 80) { if (!lastMove(GL_ENCOURAGE)) setMove(GL_ENCOURAGE, Intent::DefendBuff); else stab(); }
        else if (!lastMove(GL_STAB)) stab();
        else getMove(c, c.rng->aiRng.random(0, 80));
    } else {
        if (num < 66) { if (!lastMove(GL_ENCOURAGE)) setMove(GL_ENCOURAGE, Intent::DefendBuff); else stab(); }
        else if (!lastMove(GL_STAB)) stab();
        else setMove(GL_ENCOURAGE, Intent::DefendBuff);
    }
}
void GremlinLeader::changeState(Combat& c, const char* s) {
    if (!std::strcmp(s, "ATTACK")) c.animate(this, "Attack|Idle*");
    else if (!std::strcmp(s, "CALL")) c.animate(this, "Call|Idle*");
}
void GremlinLeader::damage(Combat& c, DamageInfo& info) { Monster::damage(c, info); hitAnim(c, this, info); }
void GremlinLeader::die(Combat& c, bool triggerRelics) {     // the rest shout and run
    if (isDying) return;
    Monster::die(c, triggerRelics);
    bool first = true;
    for (auto& m : c.monsters) if (!m->isDying) {
        c.addToBottom(shoutLineAction(m.get(), "GremlinLeader", first ? 3 : 4, 0.5f, 1.2f));   // the leader's DIALOG[3] / [4] over the gremlin
        first = false;
    }
    for (auto& m : c.monsters) if (!m->isDying) c.addToBottom(escapeAction(m.get()));
}

// ---- Taskmaster (SlaverBoss) ----------------------------------------------------------------------------------
enum : int8_t { TM_SCOURING_WHIP = 2 };

Taskmaster::Taskmaster(Combat& c, float x, float y) {
    id = "SlaverBoss"; type = EnemyType::Elite; posX = x; posY = y;
    c.rng->monsterHpRng.random(54, 60);                 // super(.., monsterHpRng.random(54, 60), ..): drawn, then replaced
    if (c.ascension >= 8) setHp(c, 57, 64); else setHp(c, 54, 60);
    woundCount = c.ascension >= 18 ? 3 : c.ascension >= 3 ? 2 : 1;
    damageInfos.emplace_back(this, 4);
    damageInfos.emplace_back(this, 7);
}
void Taskmaster::takeTurn(Combat& c) {
    if (nextMove == TM_SCOURING_WHIP) {
        c.addToBottom(sfxAction(std::rand() & 1 ? "VO_SLAVERLEADER_1B" : "VO_SLAVERLEADER_1A"));   // MathUtils.random(1)
        c.addToBottom(animateAction(this, Motion::SlowAttack));
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[1], AttackEffect::SlashHeavy));
        c.addToBottom(makeTempCardInDiscardAction(findCardDef("Wound"), woundCount));
        if (c.ascension >= 18) c.addToBottom(applyPowerAction(c, this, this, makeStrength(this, 1), 1));
    }
    c.addToBottom(rollMoveAction(this));
}
void Taskmaster::getMove(Combat&, int) { setMove(TM_SCOURING_WHIP, Intent::AttackDebuff, 7); }
void Taskmaster::die(Combat& c, bool triggerRelics) {
    const bool was = isDying;
    Monster::die(c, triggerRelics);
    if (!was) c.addToTop(sfxAction(std::rand() & 1 ? "VO_SLAVERLEADER_2B" : "VO_SLAVERLEADER_2A"));
}

// ---- BookOfStabbing -------------------------------------------------------------------------------------------
enum : int8_t { BK_STAB = 1, BK_BIG_STAB = 2 };

BookOfStabbing::BookOfStabbing(Combat& c) {
    id = "BookOfStabbing"; type = EnemyType::Elite; posX = 0.0f; posY = 5.0f;
    if (c.ascension >= 8) setHp(c, 168, 172); else setHp(c, 160, 164);
    damageInfos.emplace_back(this, c.ascension >= 3 ? 7 : 6);
    damageInfos.emplace_back(this, c.ascension >= 3 ? 24 : 21);
}
void BookOfStabbing::usePreBattleAction(Combat& c) {
    c.addToBottom(applyPowerAction(c, this, this, std::make_unique<PainfulStabs>(this), -1));
}
void BookOfStabbing::takeTurn(Combat& c) {
    static const char* const kStab[] = {"MONSTER_BOOK_STAB_0", "MONSTER_BOOK_STAB_1", "MONSTER_BOOK_STAB_2", "MONSTER_BOOK_STAB_3"};
    switch (nextMove) {
    case BK_STAB:
        c.addToBottom(changeStateAction(this, "ATTACK"));
        c.addToBottom(vfxAction(nullptr, Vfx::Wait, 0.5f));
        for (int i = 0; i < stabCount; i++) {
            c.addToBottom(sfxAction(kStab[std::rand() % 4]));                    // MathUtils.random(0, 3)
            c.addToBottom(monsterDamageAction(&c.player, damageInfos[0], AttackEffect::SlashVertical));
        }
        break;
    case BK_BIG_STAB:
        c.addToBottom(changeStateAction(this, "ATTACK_2"));
        c.addToBottom(vfxAction(nullptr, Vfx::Wait, 0.5f));
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[1], AttackEffect::SlashVertical));
        break;
    }
    c.addToBottom(rollMoveAction(this));
}
void BookOfStabbing::getMove(Combat& c, int num) {
    auto big = [&] { setMove(BK_BIG_STAB, Intent::Attack, damageInfos[1].base); if (c.ascension >= 18) stabCount++; };
    auto stabs = [&] { stabCount++; setMove(BK_STAB, Intent::Attack, damageInfos[0].base, stabCount, true); };
    if (num < 15) { if (lastMove(BK_BIG_STAB)) stabs(); else big(); }
    else if (lastTwoMoves(BK_STAB)) big();
    else stabs();
}
void BookOfStabbing::changeState(Combat& c, const char* s) {
    if (!std::strcmp(s, "ATTACK")) c.animate(this, "Attack|Idle*");
    else if (!std::strcmp(s, "ATTACK_2")) c.animate(this, "Attack_2|Idle*");
}
void BookOfStabbing::damage(Combat& c, DamageInfo& info) { Monster::damage(c, info); hitAnim(c, this, info); }
void BookOfStabbing::die(Combat& c, bool triggerRelics) {
    const bool was = isDying;
    Monster::die(c, triggerRelics);
    if (!was) c.addToTop(sfxAction("STAB_BOOK_DEATH"));
}

} // namespace sts
