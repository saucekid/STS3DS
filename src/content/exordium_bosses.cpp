// Act 1 bosses, from the decompiled monsters/exordium classes. Rules and RNG are the original's; the display-only
// actions (VFX, sounds, screen shake, the health bar hiding) are logged as events or left to the UI.
#include "content/content.h"
#include <cstring>

namespace sts {

// ---- SlimeBoss ----------------------------------------------------------------------------------------------------
// Goop Spray (3 Slimed, 5 at A19) -> Preparing (a shout) -> Slam (35, 38 at A4) -> Goop Spray ..., moves set in
// takeTurn (no RollMoveAction). At half HP or less it splits at its next turn into SpikeSlime_L and AcidSlime_L,
// each with its current HP.
enum : int8_t { SB_SLAM = 1, SB_PREP = 2, SB_SPLIT = 3, SB_STICKY = 4 };

SlimeBoss::SlimeBoss(Combat& c) {
    id = "SlimeBoss"; type = EnemyType::Boss; posX = 0.0f; posY = 28.0f;
    if (c.ascension >= 9) setHp(c, 150, 150); else setHp(c, 140, 140);   // setHp(int): monsterHpRng.random(hp, hp)
    damageInfos.emplace_back(this, c.ascension >= 4 ? 10 : 9);          // tackle (unused)
    damageInfos.emplace_back(this, c.ascension >= 4 ? 38 : 35);          // slam
    powers.push_back(makeMarkerPower(this, "Split", -1));
}

void SlimeBoss::damage(Combat& c, DamageInfo& info) {
    Monster::damage(c, info);
    if (!isDying && (float)currentHealth <= (float)maxHealth / 2.0f && nextMove != SB_SPLIT) {
        setMove(SB_SPLIT, Intent::Unknown);
        createIntent(c);
        c.addToBottom(textAboveAction(this, 4, true));                    // TextAboveCreatureAction(INTERRUPTED)
        c.addToBottom(setMoveAction(this, SB_SPLIT, Intent::Unknown));
    }
}

void SlimeBoss::die(Combat& c, bool triggerRelics) { Monster::die(c, triggerRelics); c.addToTop(sfxAction("VO_SLIMEBOSS_2A")); }   // the split's suicide too

void SlimeBoss::takeTurn(Combat& c) {
    switch (nextMove) {
    case SB_SLAM:
        c.addToBottom(animateAction(this, Motion::Jump));
        c.addToBottom(vfxAction(this, Vfx::WeightyImpactGreen, 0));       // WeightyImpactEffect (0.1, 1, 0.1) on the player
        c.addToBottom(vfxAction(this, Vfx::Wait, 0.8f));
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[1], AttackEffect::Poison));
        setMove(SB_STICKY, Intent::StrongDebuff);
        break;
    case SB_PREP:
        c.addToBottom(sfxAction(std::rand() & 1 ? "VO_SLIMEBOSS_1B" : "VO_SLIMEBOSS_1A"));   // MathUtils.random(1): 1C is never picked
        c.addToBottom(shoutAction(this, 0, 1.0f, 2.0f));                 // ShoutAction(DIALOG[0], 1.0, 2.0)
        c.addToBottom(vfxAction(this, Vfx::ShakeLowLong, 0.3f));          // ShakeScreenAction(0.3, LONG, LOW)
        setMove(SB_SLAM, Intent::Attack, damageInfos[1].base);
        break;
    case SB_SPLIT:
        c.addToBottom(lambdaAction([](Combat& cc) { cc.cannotLose = true; }));   // CannotLoseAction
        c.addToBottom(animateAction(this, Motion::Shake, 1.0f));
        c.addToBottom(suicideAction(this, false));
        c.addToBottom(vfxAction(this, Vfx::Wait, 1.0f));
        c.addToBottom(sfxAction("SLIME_SPLIT"));
        c.addToBottom(spawnMonsterAction(std::make_unique<LargeSlime>(c, false, -385.0f, 20.0f, currentHealth)));
        c.addToBottom(spawnMonsterAction(std::make_unique<LargeSlime>(c, true, 120.0f, -8.0f, currentHealth)));
        c.addToBottom(lambdaAction([](Combat& cc) { cc.cannotLose = false; }));  // CanLoseAction
        setMove(SB_SPLIT, Intent::Unknown);
        break;
    case SB_STICKY:
        c.addToBottom(animateAction(this, Motion::SlowAttack));
        c.addToBottom(sfxAction("MONSTER_SLIME_ATTACK"));
        c.addToBottom(makeTempCardInDiscardAction(findCardDef("Slimed"), c.ascension >= 19 ? 5 : 3));
        setMove(SB_PREP, Intent::Unknown);
        break;
    }
}

void SlimeBoss::getMove(Combat&, int) {
    if (firstTurn) { firstTurn = false; setMove(SB_STICKY, Intent::StrongDebuff); }
}

// ---- TheGuardian ---------------------------------------------------------------------------------------------------
// Offensive Mode: Charge Up (9 Block) -> Fierce Bash 32 -> Vent Steam (Weak 2, Vulnerable 2) -> Whirlwind 5x4 -> Charge
// Up ... Mode Shift counts the HP it loses; at its threshold (30; 35 at A9, 40 at A19) it shifts to Defensive Mode at
// once: 20 Block, the threshold up 10 for next time, then Close Up (Sharp Hide 3, 4 at A19) -> Roll Attack 9 ->
// Twin Slam 8x2 (back to Offensive Mode, Sharp Hide gone, Block lost) -> Whirlwind. No RollMoveAction: getMove is only
// its first move.
enum : int8_t { GD_CLOSE_UP = 1, GD_FIERCE_BASH, GD_ROLL, GD_TWIN_SLAM, GD_WHIRLWIND, GD_CHARGE_UP, GD_VENT_STEAM };

TheGuardian::TheGuardian(Combat& c) {
    id = "TheGuardian"; type = EnemyType::Boss; posX = -50.0f; posY = -100.0f;
    if (c.ascension >= 19) { setHp(c, 250, 250); dmgThreshold = 40; }
    else if (c.ascension >= 9) { setHp(c, 250, 250); dmgThreshold = 35; }
    else { setHp(c, 240, 240); dmgThreshold = 30; }
    damageInfos.emplace_back(this, c.ascension >= 4 ? 36 : 32);    // fierce bash
    damageInfos.emplace_back(this, c.ascension >= 4 ? 10 : 9);     // roll
    damageInfos.emplace_back(this, 5);                              // whirlwind
    damageInfos.emplace_back(this, 8);                              // twin slam
}

// The bosses' music, in a boss room (where the port fights them): the main track back, then BOSS_BOTTOM at once
void SlimeBoss::usePreBattleAction(Combat& c) {
    c.log(CombatEvent::Music, this, (int)MusicOp::Unsilence);
    c.log(CombatEvent::Music, this, (int)MusicOp::TempInstantly, "BOSS_BOTTOM");
}
void Hexaghost::usePreBattleAction(Combat& c) { c.log(CombatEvent::Music, this, (int)MusicOp::Precache, "BOSS_BOTTOM"); }
void TheGuardian::usePreBattleAction(Combat& c) {
    c.log(CombatEvent::Music, this, (int)MusicOp::Unsilence);
    c.log(CombatEvent::Music, this, (int)MusicOp::TempInstantly, "BOSS_BOTTOM");
    c.addToBottom(applyPowerAction(c, this, this, makeMarkerPower(this, "Mode Shift", dmgThreshold), dmgThreshold));
    c.addToBottom(changeStateAction(this, "Reset Threshold"));
}

void TheGuardian::takeTurn(Combat& c) {
    switch (nextMove) {
    case GD_CLOSE_UP: {
        c.addToBottom(textAboveAction(this, 1, false));                  // TextAboveCreatureAction(DIALOG[1]): "Defending..."
        int n = c.ascension >= 19 ? 4 : 3;
        c.addToBottom(applyPowerAction(c, this, this, makeSharpHide(this, n), n));
        setMove(GD_ROLL, Intent::Attack, damageInfos[1].base);
        break; }
    case GD_FIERCE_BASH:
        c.addToBottom(animateAction(this, Motion::SlowAttack));
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[0], AttackEffect::BluntHeavy));
        setMove(GD_VENT_STEAM, Intent::StrongDebuff);
        break;
    case GD_ROLL:
        c.addToBottom(animateAction(this, Motion::SlowAttack));
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[1], AttackEffect::BluntHeavy));
        setMove(GD_TWIN_SLAM, Intent::AttackBuff, 8, 2, true);
        break;
    case GD_TWIN_SLAM:
        c.addToBottom(changeStateAction(this, "Offensive Mode"));
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[3], AttackEffect::SlashHeavy));
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[3], AttackEffect::SlashHeavy));
        c.addToBottom(removeSpecificPowerAction(this, this, "Sharp Hide"));
        setMove(GD_WHIRLWIND, Intent::Attack, 5, 4, true);
        break;
    case GD_WHIRLWIND:
        c.addToBottom(animateAction(this, Motion::SlowAttack));
        c.addToBottom(sfxAction("ATTACK_WHIRLWIND"));
        for (int i = 0; i < 4; i++) {
            c.addToBottom(sfxAction("ATTACK_HEAVY"));
            c.addToBottom(vfxAction(this, Vfx::Cleave, 0.15f));          // CleaveEffect(true), 0.15 s
            c.addToBottom(monsterDamageAction(&c.player, damageInfos[2], AttackEffect::None));
        }
        setMove(GD_CHARGE_UP, Intent::Defend);
        break;
    case GD_CHARGE_UP:
        c.addToBottom(gainBlockAction(this, this, 9));
        c.addToBottom(sfxAction("MONSTER_GUARDIAN_DESTROY"));
        c.addToBottom(talkAction(this, 2, 1.0f, 2.5f));
        setMove(GD_FIERCE_BASH, Intent::Attack, damageInfos[0].base);
        break;
    case GD_VENT_STEAM:
        c.addToBottom(applyPowerAction(c, &c.player, this, makeWeak(&c.player, 2, true), 2));
        c.addToBottom(applyPowerAction(c, &c.player, this, makeVulnerable(c, &c.player, 2, true), 2));
        setMove(GD_WHIRLWIND, Intent::Attack, 5, 4, true);
        break;
    }
}

void TheGuardian::getMove(Combat&, int) {
    if (isOpen) setMove(GD_CHARGE_UP, Intent::Defend);
    else setMove(GD_ROLL, Intent::Attack, damageInfos[1].base);
}

void TheGuardian::changeState(Combat& c, const char* st) {
    if (!std::strcmp(st, "Defensive Mode")) {
        c.addToBottom(removeSpecificPowerAction(this, this, "Mode Shift"));
        c.addToTop(sfxAction("GUARDIAN_ROLL_UP"));            // sound.play: at once
        c.addToBottom(gainBlockAction(this, this, 20));
        c.animate(this, "transition|defensive*", 2.0f);       // state.setTimeScale(2): the roll-up, then curled
        dmgThreshold += 10;
        setMove(GD_CLOSE_UP, Intent::Buff);
        createIntent(c);
        isOpen = false;
    } else if (!std::strcmp(st, "Offensive Mode")) {
        c.addToBottom(applyPowerAction(c, this, this, makeMarkerPower(this, "Mode Shift", dmgThreshold), dmgThreshold));
        c.addToBottom(changeStateAction(this, "Reset Threshold"));
        if (currentBlock != 0) c.addToBottom(loseBlockAction(this, currentBlock));
        c.animate(this, "idle*");
        isOpen = true;
        closeUpTriggered = false;
    } else if (!std::strcmp(st, "Reset Threshold")) dmgTaken = 0;
}

void TheGuardian::damage(Combat& c, DamageInfo& info) {
    int tmp = currentHealth;
    Monster::damage(c, info);
    if (isOpen && !closeUpTriggered && tmp > currentHealth && !isDying) {
        dmgTaken += tmp - currentHealth;
        for (auto& p : powers) if (p->id == "Mode Shift") p->amount -= tmp - currentHealth;
        if (dmgTaken >= dmgThreshold) {
            dmgTaken = 0;
            c.addToBottom(vfxAction(this, Vfx::IntenseZoom, 0.05f));     // IntenseZoomEffect(hb centre, gold), 0.05 s
            c.addToBottom(changeStateAction(this, "Defensive Mode"));
            closeUpTriggered = true;
        }
    }
}

// ---- Hexaghost ----------------------------------------------------------------------------------------------------
// Activate (turn 1: lights all six orbs) -> Divider (player HP / 12 + 1, x6; the orbs go out) -> by lit orbs: 0 Sear,
// 1 Tackle, 2 Sear, 3 Inflame, 4 Tackle, 5 Sear (each lights one more), 6 Inferno (2x6, Burns upgraded, orbs out).
// Moves after Activate are RollMoveActions, but getMove ignores the roll: only the orb count decides.
enum : int8_t { HX_DIVIDER = 1, HX_TACKLE, HX_INFLAME, HX_SEAR, HX_ACTIVATE, HX_INFERNO };

Hexaghost::Hexaghost(Combat& c) {
    id = "Hexaghost"; type = EnemyType::Boss; posX = 0.0f; posY = 0.0f;
    setHp(c, c.ascension >= 9 ? 264 : 250, c.ascension >= 9 ? 264 : 250);
    strAmount = c.ascension >= 19 ? 3 : 2;
    searBurnCount = c.ascension >= 19 ? 2 : 1;
    damageInfos.emplace_back(this, c.ascension >= 4 ? 6 : 5);    // fire tackle
    damageInfos.emplace_back(this, 6);                            // sear
    damageInfos.emplace_back(this, -1);                           // divider, set on Activate
    damageInfos.emplace_back(this, c.ascension >= 4 ? 3 : 2);    // inferno
}

void Hexaghost::takeTurn(Combat& c) {
    switch (nextMove) {
    case HX_DIVIDER:
        for (int i = 0; i < 6; i++) {
            c.addToBottom(vfxAction(this, Vfx::GhostIgnite, 0.05f));
            c.addToBottom(sfxAction(std::rand() & 1 ? "GHOST_ORB_IGNITE_1" : "GHOST_ORB_IGNITE_2", 0.3f));
            c.addToBottom(monsterDamageAction(&c.player, damageInfos[2], AttackEffect::BluntHeavy));
        }
        c.addToBottom(changeStateAction(this, "Deactivate"));
        c.addToBottom(rollMoveAction(this));
        break;
    case HX_TACKLE:
        c.addToBottom(vfxAction(this, Vfx::BorderFlashChartreuse, 0));
        c.addToBottom(animateAction(this, Motion::SlowAttack));
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[0], AttackEffect::Fire));
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[0], AttackEffect::Fire));
        c.addToBottom(changeStateAction(this, "Activate Orb"));
        c.addToBottom(rollMoveAction(this));
        break;
    case HX_INFLAME:
        c.addToBottom(vfxAction(this, Vfx::Inflame, 0.5f));
        c.addToBottom(gainBlockAction(this, this, 12));
        c.addToBottom(applyPowerAction(c, this, this, makeStrength(this, strAmount), strAmount));
        c.addToBottom(changeStateAction(this, "Activate Orb"));
        c.addToBottom(rollMoveAction(this));
        break;
    case HX_SEAR:
        c.addToBottom(vfxAction(this, Vfx::Fireball, 0.5f));
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[1], AttackEffect::Fire));
        c.addToBottom(makeTempCardInDiscardAction(findCardDef("Burn"), searBurnCount, burnUpgraded));
        c.addToBottom(changeStateAction(this, "Activate Orb"));
        c.addToBottom(rollMoveAction(this));
        break;
    case HX_ACTIVATE: {
        c.addToBottom(changeStateAction(this, "Activate"));
        int d = c.player.currentHealth / 12 + 1;
        damageInfos[2].base = d;
        applyPowers(c);
        setMove(HX_DIVIDER, Intent::Attack, d, 6, true);
        break; }
    case HX_INFERNO:
        c.addToBottom(vfxAction(this, Vfx::ScreenOnFire, 1.0f));
        for (int i = 0; i < 6; i++) c.addToBottom(monsterDamageAction(&c.player, damageInfos[3], AttackEffect::Fire));
        c.addToBottom(burnIncreaseAction());
        burnUpgraded = true;
        c.addToBottom(changeStateAction(this, "Deactivate"));
        c.addToBottom(rollMoveAction(this));
        break;
    }
}

void Hexaghost::getMove(Combat&, int) {
    if (!activated) { activated = true; setMove(HX_ACTIVATE, Intent::Unknown); return; }
    switch (orbActiveCount) {
    case 0: case 2: case 5: setMove(HX_SEAR, Intent::AttackDebuff, damageInfos[1].base); break;
    case 1: case 4: setMove(HX_TACKLE, Intent::Attack, damageInfos[0].base, 2, true); break;
    case 3: setMove(HX_INFLAME, Intent::DefendBuff); break;
    case 6: setMove(HX_INFERNO, Intent::AttackDebuff, damageInfos[3].base, 6, true); break;
    }
}

void Hexaghost::changeState(Combat& c, const char* st) {
    if (!std::strcmp(st, "Activate")) {
        c.log(CombatEvent::Music, this, (int)MusicOp::Unsilence);   // in a boss room: the precached BOSS_BOTTOM
        c.log(CombatEvent::Music, this, (int)MusicOp::PlayPrecached);
        for (auto& o : orbs) o = 1;
        orbActiveCount = 6;
    } else if (!std::strcmp(st, "Activate Orb")) {
        for (auto& o : orbs) if (o != 1) { o = 1; break; }
        if (++orbActiveCount == 6) setMove(HX_INFERNO, Intent::AttackDebuff, damageInfos[3].base, 6, true);
    } else if (!std::strcmp(st, "Deactivate")) {
        for (int i = 0; i < 2; i++) c.log(CombatEvent::Sfx, this, 20, "CARD_EXHAUST");   // twice, +-0.2
        for (auto& o : orbs) if (o == 1) o = 2;
        orbActiveCount = 0;
    }
}

} // namespace sts
