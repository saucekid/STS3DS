// The City's bosses (monsters/city/*): The Champ, Bronze Automaton (with its Bronze Orbs) and The Collector (with its
// Torch Heads). RNG draws as the original; the quotes and sounds that roll on MathUtils are display rolls
// (std::rand), as are the Torch Heads' heights.
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include "content/content.h"

namespace sts {

namespace {
// StasisPower: the card the orb took; when the orb dies a copy comes back to the hand (or the discard pile if full)
struct Stasis : Power {
    Card* card;
    Stasis(Creature* o, Card* k) : card(k) { id = "Stasis"; owner = o; amount = -1; }
    void onDeath(Combat& c) override {
        if (c.hand.size() != 10) c.addToBottom(makeTempCopyInHandAction(*card));
        else c.addToBottom(makeCopyInDiscardAction(*card));
    }
};

// CardGroup.getRandomCard(rng, rarity): the matches sorted by card ID (Collections.sort), then rng.random(n - 1)
Card* randomOfRarity(std::vector<Card*>& pile, StsRandom& rng, CardRarity r) {
    std::vector<Card*> tmp;
    for (Card* k : pile) if (k->def->rarity == r) tmp.push_back(k);
    if (tmp.empty()) return nullptr;
    std::stable_sort(tmp.begin(), tmp.end(), [](const Card* a, const Card* b) { return std::strcmp(a->def->id, b->def->id) < 0; });
    return tmp[(size_t)rng.random((int32_t)tmp.size() - 1)];
}

// ApplyStasisAction: a card out of the draw pile (or the discard pile if the draw pile is empty), the rarest first
struct ApplyStasis : Action {
    explicit ApplyStasis(Monster* o) { source = o; actionType = ActionType::Special; }
    void update(Combat& c) override {
        isDone = true;
        if (c.drawPile.empty() && c.discardPile.empty()) return;
        std::vector<Card*>& pile = c.drawPile.empty() ? c.discardPile : c.drawPile;
        StsRandom& rng = c.rng->cardRandomRng;
        Card* k = randomOfRarity(pile, rng, CardRarity::Rare);
        if (!k) k = randomOfRarity(pile, rng, CardRarity::Uncommon);
        if (!k) k = randomOfRarity(pile, rng, CardRarity::Common);
        if (!k) k = pile[(size_t)rng.random((int32_t)pile.size() - 1)];
        pile.erase(std::find(pile.begin(), pile.end(), k));
        c.limbo.push_back(k);
        c.addToTop(applyPowerAction(c, source, source, std::make_unique<Stasis>(source, k), -1));
    }
};

// RemoveDebuffsAction: each debuff goes by its own RemoveSpecificPowerAction, at the top
ActionPtr removeDebuffsAction(Creature* t) {
    return lambdaAction([t](Combat& c) {
        for (auto& p : t->powers) if (p->type == PowerType::Debuff) c.addToTop(removeSpecificPowerAction(t, t, p->id.c_str()));
    });
}

void hitAnim(Combat& c, Monster* m, const DamageInfo& info) {
    if (info.owner && info.type != DamageType::Thorns && info.output > 0) c.animate(m, "Hit|Idle*");
}
void bossMusic(Combat& c, Monster* m) {
    c.log(CombatEvent::Music, m, (int)MusicOp::Unsilence);
    c.log(CombatEvent::Music, m, (int)MusicOp::TempInstantly, "BOSS_CITY");
}
// Bronze Automaton / The Collector: what is left burns and dies with them (InflameEffect, SuicideAction)
void takeTheRestWith(Combat& c, Monster* boss) {
    for (auto& m : c.monsters) if (m.get() != boss && !m->isDead && !m->isDying) {
        c.addToTop(suicideAction(m.get(), true));
        c.addToTop(vfxAction(m.get(), Vfx::Inflame, 0.2f));
    }
}
} // namespace

const Card* stasisCard(const Power& p) { return p.id == "Stasis" ? static_cast<const Stasis&>(p).card : nullptr; }

// ---- Champ ----------------------------------------------------------------------------------------------------
enum : int8_t { CP_SLASH = 1, CP_STANCE = 2, CP_EXECUTE = 3, CP_SLAP = 4, CP_GLOAT = 5, CP_TAUNT = 6, CP_ANGER = 7 };

Champ::Champ(Combat& c) {
    id = "Champ"; type = EnemyType::Boss; posX = -90.0f; posY = 0.0f;
    const int a = c.ascension;
    setHp(c, a >= 9 ? 440 : 420, a >= 9 ? 440 : 420);
    slashDmg = a >= 4 ? 18 : 16; slapDmg = a >= 4 ? 14 : 12;
    strAmt = a >= 19 ? 4 : a >= 4 ? 3 : 2;
    forgeAmt = a >= 19 ? 7 : a >= 9 ? 6 : 5;
    blockAmt = a >= 19 ? 20 : a >= 9 ? 18 : 15;
    damageInfos.emplace_back(this, slashDmg);
    damageInfos.emplace_back(this, 10);              // execute
    damageInfos.emplace_back(this, slapDmg);
}
void Champ::usePreBattleAction(Combat& c) { bossMusic(c, this); }
void Champ::takeTurn(Combat& c) {
    if (firstTurn) {
        firstTurn = false;
        if (c.relicSlot("Champion Belt") >= 0) c.addToBottom(talkAction(this, 8, 0.5f, 2.0f));
    }
    switch (nextMove) {
    case CP_SLASH:
        c.addToBottom(changeStateAction(this, "ATTACK"));
        c.addToBottom(vfxAction(nullptr, Vfx::Wait, 0.4f));
        c.addToBottom(vfxAction(&c.player, Vfx::GoldenSlash, 0.1f, 0));        // GoldenSlashEffect(px - 60, py, false)
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[0], AttackEffect::None));
        break;
    case CP_STANCE:
        c.addToBottom(gainBlockAction(this, this, blockAmt));
        c.addToBottom(applyPowerAction(c, this, this, makeMetallicize(this, forgeAmt), forgeAmt));
        break;
    case CP_EXECUTE:
        c.addToBottom(animateAction(this, Motion::Jump));
        c.addToBottom(vfxAction(nullptr, Vfx::Wait, 0.5f));
        c.addToBottom(vfxAction(&c.player, Vfx::GoldenSlash, 0.1f, 1));        // (px - 60, py, true)
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[1], AttackEffect::None));
        c.addToBottom(vfxAction(&c.player, Vfx::GoldenSlash, 0.1f, 2));        // (px + 60, py, true)
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[1], AttackEffect::None));
        break;
    case CP_SLAP:
        c.addToBottom(sfxAction("MONSTER_CHAMP_SLAP"));
        c.addToBottom(animateAction(this, Motion::FastAttack));
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[2], AttackEffect::BluntLight));
        c.addToBottom(applyPowerAction(c, &c.player, this, makeFrail(&c.player, 2, true), 2));
        c.addToBottom(applyPowerAction(c, &c.player, this, makeVulnerable(c, &c.player, 2, true), 2));
        break;
    case CP_GLOAT:
        c.addToBottom(applyPowerAction(c, this, this, makeStrength(this, strAmt), strAmt));
        break;
    case CP_TAUNT:
        c.addToBottom(sfxAction("VO_CHAMP_2A"));
        c.addToBottom(talkAction(this, std::rand() % 4, 0.5f, 2.0f));          // getTaunt: MathUtils
        c.addToBottom(applyPowerAction(c, &c.player, this, makeWeak(&c.player, 2, true), 2));
        c.addToBottom(applyPowerAction(c, &c.player, this, makeVulnerable(c, &c.player, 2, true), 2));
        break;
    case CP_ANGER:
        c.addToBottom(sfxAction("MONSTER_CHAMP_CHARGE"));
        c.addToBottom(shoutAction(this, 4 + std::rand() % 2, 2.0f, 3.0f));     // getLimitBreak
        for (int i = 0; i < 3; i++) c.addToBottom(vfxAction(this, Vfx::Inflame, 0.25f));
        c.addToBottom(removeDebuffsAction(this));
        c.addToBottom(removeSpecificPowerAction(this, this, "Shackled"));
        c.addToBottom(applyPowerAction(c, this, this, makeStrength(this, strAmt * 3), strAmt * 3));
        break;
    }
    c.addToBottom(rollMoveAction(this));
}
void Champ::changeState(Combat& c, const char* s) { if (!std::strcmp(s, "ATTACK")) c.animate(this, "Attack|Idle*"); }
void Champ::damage(Combat& c, DamageInfo& info) { Monster::damage(c, info); hitAnim(c, this, info); }
void Champ::getMove(Combat& c, int num) {
    numTurns++;
    auto slap = [&] { setMove(CP_SLAP, Intent::AttackDebuff, damageInfos[2].base); };
    if (currentHealth < maxHealth / 2 && !thresholdReached) {
        thresholdReached = true;
        setMove(CP_ANGER, Intent::Buff);
    } else if (!lastMove(CP_EXECUTE) && !lastMoveBefore(CP_EXECUTE) && thresholdReached) {
        c.addToTop(talkAction(this, 6 + std::rand() % 2, 2.0f, 2.0f));          // getDeathQuote
        setMove(CP_EXECUTE, Intent::Attack, damageInfos[1].base, 2, true);
    } else if (numTurns == 4 && !thresholdReached) {
        setMove(CP_TAUNT, Intent::Debuff);
        numTurns = 0;
    } else {
        if (!lastMove(CP_STANCE) && forgeTimes < forgeThreshold && num <= (c.ascension >= 19 ? 30 : 15)) {
            forgeTimes++;
            setMove(CP_STANCE, Intent::DefendBuff);
            return;
        }
        if (!lastMove(CP_GLOAT) && !lastMove(CP_STANCE) && num <= 30) setMove(CP_GLOAT, Intent::Buff);
        else if (!lastMove(CP_SLAP) && num <= 55) slap();
        else if (!lastMove(CP_SLASH)) setMove(CP_SLASH, Intent::Attack, damageInfos[0].base);
        else slap();
    }
}
void Champ::die(Combat& c, bool triggerRelics) {
    const bool was = isDying;
    Monster::die(c, triggerRelics);
    if (!was) c.addToTop(sfxAction(std::rand() & 1 ? "VO_CHAMP_3A" : "VO_CHAMP_3B"));
}

// ---- BronzeAutomaton ------------------------------------------------------------------------------------------
enum : int8_t { BA_FLAIL = 1, BA_BEAM = 2, BA_STUNNED = 3, BA_SPAWN = 4, BA_BOOST = 5 };

BronzeAutomaton::BronzeAutomaton(Combat& c) {
    id = "BronzeAutomaton"; type = EnemyType::Boss; posX = -50.0f; posY = 20.0f;
    const int a = c.ascension;
    setHp(c, a >= 9 ? 320 : 300, a >= 9 ? 320 : 300);
    blockAmt = a >= 9 ? 12 : 9;
    strAmt = a >= 4 ? 4 : 3;
    damageInfos.emplace_back(this, a >= 4 ? 8 : 7);      // flail
    damageInfos.emplace_back(this, a >= 4 ? 50 : 45);    // hyper beam
}
void BronzeAutomaton::usePreBattleAction(Combat& c) {
    bossMusic(c, this);
    c.addToBottom(applyPowerAction(c, this, this, makeArtifact(this, 3), 3));
}
void BronzeAutomaton::takeTurn(Combat& c) {
    switch (nextMove) {
    case BA_FLAIL:
        c.addToBottom(animateAction(this, Motion::FastAttack));
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[0], AttackEffect::SlashDiagonal));
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[0], AttackEffect::SlashDiagonal));
        break;
    case BA_BEAM:
        c.addToBottom(vfxAction(this, Vfx::LaserBeam, 1.5f));                // LaserBeamEffect(hb.cX, hb.cY + 60)
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[1], AttackEffect::None));
        break;
    case BA_STUNNED:
        c.addToBottom(textAboveAction(this, 3, true));
        break;
    case BA_SPAWN:
        for (int i = 0; i < 2; i++) {
            c.addToBottom(sfxAction(std::rand() & 1 ? "AUTOMATON_ORB_SPAWN" : "MONSTER_AUTOMATON_SUMMON", 0.1f));
            c.addToBottom(spawnMonsterAction(std::make_unique<BronzeOrb>(c, i ? 200.0f : -300.0f, i ? 130.0f : 200.0f, i), true));
        }
        break;
    case BA_BOOST:
        c.addToBottom(gainBlockAction(this, this, blockAmt));
        c.addToBottom(applyPowerAction(c, this, this, makeStrength(this, strAmt), strAmt));
        break;
    }
    c.addToBottom(rollMoveAction(this));
}
void BronzeAutomaton::getMove(Combat& c, int) {
    if (firstTurn) { setMove(BA_SPAWN, Intent::Unknown); firstTurn = false; }
    else if (numTurns == 4) { setMove(BA_BEAM, Intent::Attack, damageInfos[1].base); numTurns = 0; }
    else if (lastMove(BA_BEAM)) {
        if (c.ascension >= 19) setMove(BA_BOOST, Intent::DefendBuff); else setMove(BA_STUNNED, Intent::Stun);
    } else {
        if (!lastMove(BA_STUNNED) && !lastMove(BA_BOOST) && !lastMove(BA_SPAWN)) setMove(BA_BOOST, Intent::DefendBuff);
        else setMove(BA_FLAIL, Intent::Attack, damageInfos[0].base, 2, true);
        numTurns++;
    }
}
void BronzeAutomaton::die(Combat& c, bool triggerRelics) {
    if (isDying) return;
    Monster::die(c, triggerRelics);
    takeTheRestWith(c, this);
}

// ---- BronzeOrb ------------------------------------------------------------------------------------------------
enum : int8_t { BO_BEAM = 1, BO_SUPPORT = 2, BO_STASIS = 3 };

BronzeOrb::BronzeOrb(Combat& c, float x, float y, int n) : count(n) {
    id = "BronzeOrb"; posX = x; posY = y;
    c.rng->monsterHpRng.random(52, 58);              // super(.., monsterHpRng.random(52, 58), ..), then setHp
    if (c.ascension >= 9) setHp(c, 54, 60); else setHp(c, 52, 58);
    damageInfos.emplace_back(this, 8);
}
void BronzeOrb::takeTurn(Combat& c) {
    switch (nextMove) {
    case BO_BEAM:
        c.addToBottom(sfxAction("ATTACK_MAGIC_BEAM_SHORT", 0.5f));
        c.addToBottom(vfxAction(this, Vfx::BorderFlashSky, 0));
        c.addToBottom(vfxAction(this, Vfx::SmallLaser, 0.3f));
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[0], AttackEffect::None));
        break;
    case BO_SUPPORT: {
        Monster* boss = nullptr;
        for (auto& m : c.monsters) if (m->id == "BronzeAutomaton") { boss = m.get(); break; }
        if (boss) c.addToBottom(gainBlockAction(boss, this, 12));
        break; }
    case BO_STASIS:
        c.addToBottom(std::make_unique<ApplyStasis>(this));
        break;
    }
    c.addToBottom(rollMoveAction(this));
}
void BronzeOrb::getMove(Combat&, int num) {
    if (!usedStasis && num >= 25) { setMove(BO_STASIS, Intent::StrongDebuff); usedStasis = true; }
    else if (num >= 70 && !lastTwoMoves(BO_SUPPORT)) setMove(BO_SUPPORT, Intent::Defend);
    else if (!lastTwoMoves(BO_BEAM)) setMove(BO_BEAM, Intent::Attack, 8);
    else setMove(BO_SUPPORT, Intent::Defend);
}

// ---- TheCollector ---------------------------------------------------------------------------------------------
enum : int8_t { CO_SPAWN = 1, CO_FIREBALL = 2, CO_BUFF = 3, CO_MEGA_DEBUFF = 4, CO_REVIVE = 5 };

TheCollector::TheCollector(Combat& c) {
    id = "TheCollector"; type = EnemyType::Boss; posX = 60.0f; posY = 135.0f;
    const int a = c.ascension;
    setHp(c, a >= 9 ? 300 : 282, a >= 9 ? 300 : 282);
    blockAmt = a >= 9 ? 18 : 15;
    strAmt = a >= 19 ? 5 : a >= 4 ? 4 : 3;
    megaDebuffAmt = a >= 19 ? 5 : 3;
    damageInfos.emplace_back(this, a >= 4 ? 21 : 18);
}
void TheCollector::usePreBattleAction(Combat& c) { bossMusic(c, this); }
static float torchY() { return -5.0f + (float)(std::rand() % 3001) / 100.0f; }   // MathUtils.random(-5, 25)
void TheCollector::takeTurn(Combat& c) {
    switch (nextMove) {
    case CO_SPAWN:
        for (int i = 1; i < 3; i++) {
            auto m = std::make_unique<TorchHead>(c, spawnX - 185.0f * (float)i, torchY());
            slots[i - 1] = m.get();
            c.addToBottom(sfxAction("MONSTER_COLLECTOR_SUMMON"));
            c.addToBottom(spawnMonsterAction(std::move(m), true));
        }
        initialSpawn = false;
        break;
    case CO_FIREBALL:
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[0], AttackEffect::Fire));
        break;
    case CO_BUFF:
        c.addToBottom(gainBlockAction(this, this, c.ascension >= 19 ? blockAmt + 5 : blockAmt));
        for (auto& m : c.monsters) if (!m->isDead && !m->isDying && !m->isEscaping)
            c.addToBottom(applyPowerAction(c, m.get(), this, makeStrength(m.get(), strAmt), strAmt));
        break;
    case CO_MEGA_DEBUFF:
        c.addToBottom(talkAction(this, 0, 0.5f, 2.0f));
        c.addToBottom(sfxAction("MONSTER_COLLECTOR_DEBUFF"));
        c.addToBottom(vfxAction(&c.player, Vfx::CollectorCurse, 2.0f));
        c.addToBottom(applyPowerAction(c, &c.player, this, makeWeak(&c.player, megaDebuffAmt, true), megaDebuffAmt));
        c.addToBottom(applyPowerAction(c, &c.player, this, makeVulnerable(c, &c.player, megaDebuffAmt, true), megaDebuffAmt));
        c.addToBottom(applyPowerAction(c, &c.player, this, makeFrail(&c.player, megaDebuffAmt, true), megaDebuffAmt));
        ultUsed = true;
        break;
    case CO_REVIVE:
        for (int i = 0; i < 2; i++) if (slots[i] && slots[i]->isDying) {    // enemySlots, keys 1 then 2
            auto m = std::make_unique<TorchHead>(c, spawnX - 185.0f * (float)(i + 1), torchY());
            slots[i] = m.get();
            c.addToBottom(spawnMonsterAction(std::move(m), true));
        }
        break;
    }
    turnsTaken++;
    c.addToBottom(rollMoveAction(this));
}
bool TheCollector::isMinionDead() const {
    for (Monster* m : slots) if (m && m->isDying) return true;
    return false;
}
void TheCollector::getMove(Combat&, int num) {
    if (initialSpawn) setMove(CO_SPAWN, Intent::Unknown);
    else if (turnsTaken >= 3 && !ultUsed) setMove(CO_MEGA_DEBUFF, Intent::StrongDebuff);
    else if (num <= 25 && isMinionDead() && !lastMove(CO_REVIVE)) setMove(CO_REVIVE, Intent::Unknown);
    else if (num <= 70 && !lastTwoMoves(CO_FIREBALL)) setMove(CO_FIREBALL, Intent::Attack, damageInfos[0].base);
    else if (!lastMove(CO_BUFF)) setMove(CO_BUFF, Intent::DefendBuff);
    else setMove(CO_FIREBALL, Intent::Attack, damageInfos[0].base);
}
void TheCollector::die(Combat& c, bool triggerRelics) {
    if (isDying) return;
    Monster::die(c, triggerRelics);
    takeTheRestWith(c, this);
}

// ---- TorchHead ------------------------------------------------------------------------------------------------
TorchHead::TorchHead(Combat& c, float x, float y) {
    id = "TorchHead"; posX = x; posY = y;
    c.rng->monsterHpRng.random(38, 40);              // super(.., monsterHpRng.random(38, 40), ..), then setHp
    setMove(1, Intent::Attack, 7);
    damageInfos.emplace_back(this, 7);
    if (c.ascension >= 9) setHp(c, 40, 45); else setHp(c, 38, 40);
}
void TorchHead::takeTurn(Combat& c) {
    if (nextMove == 1) {
        c.addToBottom(animateAction(this, Motion::SlowAttack));
        c.addToBottom(monsterDamageAction(&c.player, damageInfos[0], AttackEffect::BluntLight));
        c.addToBottom(setMoveAction(this, 1, Intent::Attack, 7));
    }
}
void TorchHead::getMove(Combat&, int) { setMove(1, Intent::Attack, 7); }

} // namespace sts
