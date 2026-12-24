// Act 1 elites, following monsters/exordium/{GremlinNob,Lagavulin,Sentry}. Music, hitbox and animation changes are the
// UI's job; every RNG draw and every queued action is kept.
#include "content/content.h"
#include <cstring>

namespace sts {

// ---- GremlinNob -----------------------------------------------------------------------------------------------
enum : int8_t { GN_RUSH = 1, GN_SKULL_BASH = 2, GN_BELLOW = 3 };

GremlinNob::GremlinNob(Combat& c, float x, float y, bool v) : canVuln(v) {
    id = "GremlinNob"; type = EnemyType::Elite; posX = x; posY = y;
    if (c.ascension >= 8) setHp(c, 85, 90); else setHp(c, 82, 86);
    damageInfos.emplace_back(this, c.ascension >= 3 ? 16 : 14);   // Rush
    damageInfos.emplace_back(this, c.ascension >= 3 ? 8 : 6);     // Skull Bash
}
void GremlinNob::takeTurn(Combat& c) {
    switch (nextMove) {
    case GN_RUSH: c.addToBottom(animateAction(this, Motion::SlowAttack)); c.addToBottom(monsterDamageAction(&c.player, damageInfos[0], AttackEffect::BluntHeavy)); break;
    case GN_SKULL_BASH:
        c.addToBottom(animateAction(this, Motion::SlowAttack)); 
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[1], AttackEffect::BluntHeavy));
        if (canVuln) c.addToBottom(applyPowerAction(c, &c.player, this, makeVulnerable(c, &c.player, 2, true), 2));
        break;
    case GN_BELLOW: { static const char* const k[] = {"VO_GREMLINNOB_1A", "VO_GREMLINNOB_1B", "VO_GREMLINNOB_1C"};
        c.addToBottom(sfxAction(k[std::rand() % 3])); c.addToBottom(talkAction(this, 0, 1.0f, 3.0f)); int a = c.ascension >= 18 ? 3 : 2; c.addToBottom(applyPowerAction(c, this, this, makeAnger(this, a), a)); break; }
    }
    c.addToBottom(rollMoveAction(this));
}
void GremlinNob::getMove(Combat& c, int num) {
    auto bash = [&] { if (canVuln) setMove(GN_SKULL_BASH, Intent::AttackDebuff, damageInfos[1].base); else setMove(GN_SKULL_BASH, Intent::Attack, damageInfos[1].base); };
    if (!usedBellow) { usedBellow = true; setMove(GN_BELLOW, Intent::Buff); return; }
    if (c.ascension >= 18) {
        if (!lastMove(GN_SKULL_BASH) && !lastMoveBefore(GN_SKULL_BASH)) { bash(); return; }
    } else if (num < 33) { bash(); return; }
    if (lastTwoMoves(GN_RUSH)) bash(); else setMove(GN_RUSH, Intent::Attack, damageInfos[0].base);
}

// ---- Lagavulin ------------------------------------------------------------------------------------------------
enum : int8_t { LG_SIPHON = 1, LG_ATTACK = 3, LG_STUNNED = 4, LG_IDLE = 5, LG_OPEN_NATURAL = 6 };

Lagavulin::Lagavulin(Combat& c, bool sleep) : asleep(sleep) {
    id = "Lagavulin"; type = EnemyType::Elite; posX = 0.0f; posY = 20.0f;
    if (c.ascension >= 8) setHp(c, 112, 115); else setHp(c, 109, 111);
    attackDmg = c.ascension >= 3 ? 20 : 18;
    debuff = c.ascension >= 18 ? -2 : -1;
    damageInfos.emplace_back(this, attackDmg);
    if (!asleep) { isOut = true; isOutTriggered = true; }
}
void Lagavulin::usePreBattleAction(Combat& c) {
    if (asleep) {
        c.log(CombatEvent::Music, this, (int)MusicOp::Precache, "ELITE");   // its own elite theme, when it wakes
        c.addToBottom(gainBlockAction(this, this, 8));
        c.addToBottom(applyPowerAction(c, this, this, makeMetallicize(this, 8), 8));
    } else {
        c.log(CombatEvent::Music, this, (int)MusicOp::Unsilence);
        c.log(CombatEvent::Music, this, (int)MusicOp::TempInstantly, "ELITE");
        setMove(LG_SIPHON, Intent::StrongDebuff);
    }
}
void Lagavulin::die(Combat& c, bool triggerRelics) {
    Monster::die(c, triggerRelics);
    c.log(CombatEvent::Music, this, (int)MusicOp::FadeOutTemp);
}
void Lagavulin::takeTurn(Combat& c) {
    switch (nextMove) {
    case LG_SIPHON:
        debuffTurnCount = 0;
        c.addToBottom(changeStateAction(this, "DEBUFF"));
        c.addToBottom(vfxAction(this, Vfx::Wait, 0.3f));
        c.addToBottom(applyPowerAction(c, &c.player, this, makeDexterity(&c.player, debuff), debuff));
        c.addToBottom(applyPowerAction(c, &c.player, this, makeStrength(&c.player, debuff), debuff));
        c.addToBottom(rollMoveAction(this));
        break;
    case LG_ATTACK:
        debuffTurnCount++;
        c.addToBottom(changeStateAction(this, "ATTACK"));
        c.addToBottom(vfxAction(this, Vfx::Wait, 0.3f));
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[0], AttackEffect::BluntHeavy));
        c.addToBottom(rollMoveAction(this));
        break;
    case LG_STUNNED: c.addToBottom(rollMoveAction(this)); break;
    case LG_IDLE:
        idleCount++;
        if (idleCount >= 3) {
            isOutTriggered = true;
            c.addToBottom(changeStateAction(this, "OPEN"));
            c.addToBottom(setMoveAction(this, LG_ATTACK, Intent::Attack, damageInfos[0].base));
        } else setMove(LG_IDLE, Intent::Sleep);
        if (idleCount == 1 || idleCount == 2) {          // still asleep: "..." then the roll sets Idle again
            c.addToBottom(talkAction(this, idleCount, 0.5f, 2.0f));
            c.addToBottom(rollMoveAction(this));
        }
        break;
    case LG_OPEN_NATURAL:
        c.addToBottom(changeStateAction(this, "OPEN"));
        setMove(LG_ATTACK, Intent::Attack, damageInfos[0].base);
        createIntent(c);
        isOutTriggered = true;
        c.addToBottom(rollMoveAction(this));
        break;
    }
}
void Lagavulin::changeState(Combat& c, const char* state) {
    if (!std::strcmp(state, "ATTACK")) c.animate(this, "Attack|Idle_2*");
    else if (!std::strcmp(state, "DEBUFF")) c.animate(this, "Debuff|Idle_2*");
    else if (std::strcmp(state, "OPEN") == 0 && !isDying) {
        isOut = true;
        c.animate(this, "Coming_out|Idle_2*");
        c.log(CombatEvent::Music, this, (int)MusicOp::Unsilence);
        c.log(CombatEvent::Music, this, (int)MusicOp::PlayPrecached);
        c.addToBottom(talkAction(this, 3, 0.5f, 2.0f));
        c.addToBottom(reducePowerAction(this, this, "Metallicize", 8));
    }
}
void Lagavulin::damage(Combat& c, DamageInfo& info) {
    int previous = currentHealth;
    Monster::damage(c, info);
    if (currentHealth != previous && !isOutTriggered) {
        setMove(LG_STUNNED, Intent::Stun);
        createIntent(c);
        isOutTriggered = true;
        c.addToBottom(changeStateAction(this, "OPEN"));
    } else if (isOutTriggered && info.owner && info.type != DamageType::Thorns && info.output > 0) {
        c.animate(this, "Hit|Idle_2*");
    }
}
void Lagavulin::getMove(Combat&, int) {
    if (!isOut) { setMove(LG_IDLE, Intent::Sleep); return; }
    if (debuffTurnCount < 2) {
        if (lastTwoMoves(LG_ATTACK)) setMove(LG_SIPHON, Intent::StrongDebuff);
        else setMove(LG_ATTACK, Intent::Attack, damageInfos[0].base);
    } else setMove(LG_SIPHON, Intent::StrongDebuff);
}

// ---- Sentry ---------------------------------------------------------------------------------------------------
enum : int8_t { SE_BOLT = 3, SE_BEAM = 4 };

Sentry::Sentry(Combat& c, float x, float y) {
    id = "Sentry"; type = EnemyType::Elite; posX = x; posY = y;
    if (c.ascension >= 8) setHp(c, 39, 45); else setHp(c, 38, 42);
    beamDmg = c.ascension >= 3 ? 10 : 9;
    dazedAmt = c.ascension >= 18 ? 3 : 2;
    damageInfos.emplace_back(this, beamDmg);
}
void Sentry::usePreBattleAction(Combat& c) { c.addToBottom(applyPowerAction(c, this, this, makeArtifact(this, 1), 1)); }
void Sentry::takeTurn(Combat& c) {
    switch (nextMove) {
    case SE_BOLT:
        c.addToBottom(sfxAction("THUNDERCLAP"));
        c.addToBottom(vfxAction(this, Vfx::ShockWaveRoyal, 0.5f)); c.addToBottom(animateAction(&c.player, Motion::Shake, 0.6f));   // FastShakeAction(player, 0.6, 0.2)
        c.addToBottom(makeTempCardInDiscardAction(findCardDef("Dazed"), dazedAmt)); break;
    case SE_BEAM:
        c.addToBottom(changeStateAction(this, "ATTACK"));
        c.addToBottom(sfxAction("ATTACK_MAGIC_BEAM_SHORT", 0.5f));
        c.addToBottom(vfxAction(this, Vfx::BorderFlashSky, 0));
        c.addToBottom(vfxAction(this, Vfx::SmallLaser, 0.3f));
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[0], AttackEffect::None));
        break;
    }
    c.addToBottom(rollMoveAction(this));
}
void Sentry::changeState(Combat& c, const char* state) { if (!std::strcmp(state, "ATTACK")) c.animate(this, "attack|idle*"); }
void Sentry::damage(Combat& c, DamageInfo& info) {
    Monster::damage(c, info);
    if (info.owner && info.type != DamageType::Thorns && info.output > 0) c.animate(this, "hit|idle*");
}
void Sentry::getMove(Combat& c, int) {
    if (firstMove) {
        // monsters.lastIndexOf(this) % 2: the slot in the group decides the opening
        if (c.monsterIndex(this) % 2 == 0) setMove(SE_BOLT, Intent::Debuff);
        else setMove(SE_BEAM, Intent::Attack, damageInfos[0].base);
        firstMove = false;
    } else if (lastMove(SE_BEAM)) setMove(SE_BOLT, Intent::Debuff);
    else setMove(SE_BEAM, Intent::Attack, damageInfos[0].base);
}

} // namespace sts
