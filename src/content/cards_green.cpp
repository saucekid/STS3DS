// The Silent's cards' use(), following cards/green/* (and tempCards/Shiv). Numbers (damage, block, magic, upgrades)
// come from the card table. VFXActions keep the original's order and durations; the effects are drawn by the UI.
#include "core/lang.h"
#include "content/content.h"
#include "core/rewards.h"
#include "core/potion.h"
#include <algorithm>
#include <cstring>

namespace sts {

namespace {
using AE = AttackEffect;
DamageInfo hit(Combat& c, const Card& card) { return DamageInfo(&c.player, card.damage, card.damageTypeForTurn); }
void dmg(Combat& c, Card& card, Monster* m, AE fx) { c.addToBottom(damageAction(m, hit(c, card), fx)); }
void block(Combat& c, Card& card) { c.addToBottom(gainBlockAction(&c.player, &c.player, card.block)); }
void weak(Combat& c, Monster* m, int n) { c.addToBottom(applyPowerAction(c, m, &c.player, makeWeak(m, n, false), n)); }
void draw(Combat& c, int n) { c.addToBottom(drawCardAction(c, n)); }
// ApplyPowerAction(m, p, new PoisonPower(m, p, n), n[, POISON]): the POISON flash when the action runs
void poison(Combat& c, Monster* m, int n, bool flash) {
    if (!m) return;
    if (flash) c.addToBottom(lambdaAction([m](Combat& cc) { if (m->currentHealth > 0) cc.log(CombatEvent::AttackFx, m, (int)AE::Poison); }));
    c.addToBottom(applyPowerAction(c, m, &c.player, makePoison(m, &c.player, n), n));
}
void shivs(Combat& c, int n) { c.addToBottom(makeTempCardInHandAction(findCardDef("Shiv"), n)); }   // MakeTempCardInHandAction(new Shiv(), n)

// ---- Basic ----
void useStrike(Combat& c, Card& card, Monster* m) { dmg(c, card, m, AE::SlashHorizontal); }
void useDefend(Combat& c, Card& card, Monster*) { block(c, card); }
void useNeutralize(Combat& c, Card& card, Monster* m) { dmg(c, card, m, AE::BluntHeavy); weak(c, m, card.magicNumber); }
void useSurvivor(Combat& c, Card& card, Monster*) { block(c, card); c.addToBottom(discardAction(1)); }

// ---- Commons ----
void useAcrobatics(Combat& c, Card& card, Monster*) { draw(c, card.magicNumber); c.addToBottom(discardAction(1)); }
void useBackflip(Combat& c, Card& card, Monster*) { block(c, card); draw(c, 2); }
void useBane(Combat& c, Card& card, Monster* m) {
    dmg(c, card, m, AE::SlashHorizontal);
    DamageInfo in = hit(c, card);
    c.addToBottom(lambdaAction([m, in](Combat& cc) {          // BaneAction: again if the target is poisoned
        if (m && m->hasPower("Poison") && m->currentHealth > 0) cc.addToTop(damageAction(m, in, AE::SlashHorizontal));
    }));
}
void useBladeDance(Combat& c, Card& card, Monster*) { shivs(c, card.magicNumber); }
void useCloakAndDagger(Combat& c, Card& card, Monster*) { block(c, card); shivs(c, card.magicNumber); }
void useDaggerSpray(Combat& c, Card& card, Monster*) {
    for (int i = 0; i < 2; i++) {
        c.addToBottom(vfxAction(&c.player, Vfx::DaggerSpray, 0));
        c.addToBottom(damageAllEnemiesAction(&c.player, card.multiDamage, card.damageTypeForTurn, AE::None));
    }
}
void useDaggerThrow(Combat& c, Card& card, Monster* m) {
    if (m) c.addToBottom(vfxAction(m, Vfx::ThrowDagger, 0.5f));   // VFXAction(ThrowDaggerEffect): its 0.5 s default
    dmg(c, card, m, AE::None);
    draw(c, 1);
    c.addToBottom(discardAction(1));
}
void useDeadlyPoison(Combat& c, Card& card, Monster* m) { poison(c, m, card.magicNumber, true); }
void useDeflect(Combat& c, Card& card, Monster*) { block(c, card); }
void useDodgeAndRoll(Combat& c, Card& card, Monster*) {
    block(c, card);
    c.addToBottom(applyPowerAction(c, &c.player, &c.player, makeNextTurnBlock(&c.player, card.block), card.block));
}
void useFlyingKnee(Combat& c, Card& card, Monster* m) {
    dmg(c, card, m, AE::BluntHeavy);
    c.addToBottom(applyPowerAction(c, &c.player, &c.player, makeEnergized(&c.player, 1), 1));
}
void useOutmaneuver(Combat& c, Card& card, Monster*) {
    const int n = card.upgraded ? 3 : 2;
    c.addToBottom(applyPowerAction(c, &c.player, &c.player, makeEnergized(&c.player, n), n));
}
void usePiercingWail(Combat& c, Card& card, Monster*) {
    c.addToBottom(sfxAction("ATTACK_PIERCING_WAIL"));
    c.addToBottom(vfxAction(&c.player, Vfx::ShockWaveGreen, 1.5f));   // ShockWaveEffect(GREEN_TEXT_COLOR, CHAOTIC), 1.5 s
    const int n = card.magicNumber;
    for (auto& mo : c.monsters) c.addToBottom(applyPowerAction(c, mo.get(), &c.player, makeStrength(mo.get(), -n), -n));
    for (auto& mo : c.monsters)                                   // GainStrengthPower, unless it has Artifact now
        if (!mo->hasPower("Artifact")) c.addToBottom(applyPowerAction(c, mo.get(), &c.player, makeRedPower("Shackled", mo.get(), n), n));
}
void usePoisonedStab(Combat& c, Card& card, Monster* m) { dmg(c, card, m, AE::SlashVertical); poison(c, m, card.magicNumber, false); }
void usePrepared(Combat& c, Card& card, Monster*) { draw(c, card.magicNumber); c.addToBottom(discardAction(card.magicNumber)); }
void useQuickSlash(Combat& c, Card& card, Monster* m) { dmg(c, card, m, AE::SlashHorizontal); draw(c, 1); }
void useSlice(Combat& c, Card& card, Monster* m) { dmg(c, card, m, AE::SlashDiagonal); }
void useSneakyStrike(Combat& c, Card& card, Monster* m) {
    dmg(c, card, m, AE::SlashDiagonal);
    c.addToBottom(lambdaAction([](Combat& cc) { if (cc.totalDiscardedThisTurn > 0) cc.energy += 2; }, ActionType::Energy));   // GainEnergyIfDiscardAction(2)
}
void useSuckerPunch(Combat& c, Card& card, Monster* m) { dmg(c, card, m, AE::BluntHeavy); weak(c, m, card.magicNumber); }

// ---- Tokens ----
void useShiv(Combat& c, Card& card, Monster* m) { dmg(c, card, m, AE::SlashHorizontal); }
// AccuracyPower sets every Shiv's base damage to 4 (6 upgraded) + its amount, on apply, stack, draw and discard;
// here the Shiv reads it whenever its damage is worked out, which comes to the same numbers
void shivPre(Combat& c, Card& k) { k.baseDamage = (k.upgraded ? 6 : 4) + std::max(0, c.player.powerAmount("Accuracy")); }

// ---- The Silent's powers ----
struct SimplePower : Power {
    SimplePower(const char* pid, Creature* o, int a, PowerType t = PowerType::Buff) { id = pid; owner = o; amount = a; type = t; }
    void flashIt(Combat& c) { c.log(CombatEvent::PowerFlash, owner, 1, id, nullptr, type == PowerType::Debuff ? CombatEvent::Debuff : 0); }
};
struct AccuracyPower : SimplePower { AccuracyPower(Creature* o, int a) : SimplePower("Accuracy", o, a) {} };
// BlurPower: block is kept at the turn start (Combat::startOfPlayerTurn); one less each round
struct BlurPower : SimplePower {
    BlurPower(Creature* o, int a) : SimplePower("Blur", o, a) { isTurnBased = true; }
    void atEndOfRound(Combat& c) override {
        if (amount == 0) c.addToBottom(removeSpecificPowerAction(owner, owner, "Blur"));
        else c.addToBottom(reducePowerAction(owner, owner, "Blur", 1));
    }
};
// ChokePower (on a monster): HP loss each time the player plays a card; gone at the monster's turn start
struct ChokePower : SimplePower {
    ChokePower(Creature* o, int a) : SimplePower("Choked", o, a, PowerType::Debuff) {}
    void atStartOfTurn(Combat& c) override { c.addToBottom(removeSpecificPowerAction(owner, owner, "Choked")); }
    void onUseCard(Combat& c, Card&) override { flashIt(c); c.addToBottom(loseHpAction(owner, nullptr, amount)); }
};
struct InfiniteBladesPower : SimplePower {
    InfiniteBladesPower(Creature* o, int a) : SimplePower("Infinite Blades", o, a) {}
    void atStartOfTurn(Combat& c) override {
        if (c.areMonstersBasicallyDead()) return;
        flashIt(c); c.addToBottom(makeTempCardInHandAction(findCardDef("Shiv"), amount));
    }
};
struct NoxiousFumesPower : SimplePower {
    NoxiousFumesPower(Creature* o, int a) : SimplePower("Noxious Fumes", o, a) {}
    void atStartOfTurnPostDraw(Combat& c) override {
        if (c.areMonstersBasicallyDead()) return;
        flashIt(c);
        for (auto& mo : c.monsters) if (!mo->isDead && !mo->isDying)
            c.addToBottom(applyPowerAction(c, mo.get(), owner, makePoison(mo.get(), owner, amount), amount));
    }
};
struct DrawCardNextTurnPower : SimplePower {
    DrawCardNextTurnPower(Creature* o, int a) : SimplePower("Draw Card", o, a) {}
    void atStartOfTurnPostDraw(Combat& c) override {
        flashIt(c);
        c.addToBottom(drawCardAction(c, amount));
        c.addToBottom(removeSpecificPowerAction(owner, owner, "Draw Card"));
    }
};
// RetainCardsAction: up to n from the hand (HandCardSelectScreen upTo, canPickZero); the picks keep this turn, at the hand's right
struct RetainCardsAction : Action {
    bool opened = false;
    explicit RetainCardsAction(int n) { amount = n; actionType = ActionType::CardManipulation; }
    void update(Combat& c) override {
        if (!opened) {
            opened = true;
            openHandPick(c, c.hand, amount, tr("Retain")); c.choice.anyNumber = true;
            c.addToBottom(vfxAction(nullptr, Vfx::Wait, 0.25f));
            return;
        }
        std::vector<Card*> picks; if (!takePicks(c, picks)) return;
        for (Card* k : picks) { if (!(k->flags & CF_ETHEREAL)) k->retain = true; removeFromHand(c, k); c.hand.push_back(k); }
        isDone = true;
    }
};
struct RetainCardPower : SimplePower {
    RetainCardPower(Creature* o, int a) : SimplePower("Retain Cards", o, a) {}
    void atEndOfTurn(Combat& c, bool isPlayer) override {
        if (isPlayer && !c.hand.empty() && !c.hasRelic("Runic Pyramid") && !c.player.hasPower("Equilibrium"))
            c.addToBottom(std::make_unique<RetainCardsAction>(amount));
    }
};
template <class P> void self(Combat& c, int n) { c.addToBottom(applyPowerAction(c, &c.player, &c.player, std::make_unique<P>(&c.player, n), n)); }
int monsterIndex(Combat& c, const Creature* m) {
    for (int i = 0; i < (int)c.monsters.size(); i++) if (c.monsters[i].get() == m) return i;
    return -1;
}

// ---- Uncommons ----
void useAccuracy(Combat& c, Card& card, Monster*) { self<AccuracyPower>(c, card.magicNumber); }
void useAllOutAttack(Combat& c, Card& card, Monster*) {
    c.addToBottom(damageAllEnemiesAction(&c.player, card.multiDamage, card.damageTypeForTurn, AE::SlashHeavy));
    c.addToBottom(discardAction(1, true));
}
void useBackstab(Combat& c, Card& card, Monster* m) { dmg(c, card, m, AE::SlashHeavy); }
void useBlur(Combat& c, Card& card, Monster*) { block(c, card); self<BlurPower>(c, 1); }
// BouncingFlaskAction: poison (POISON flash) on the target, and while bounces are left one more on a random monster,
// with a PotionBounceEffect from this one to it (the Vfx's extra: 0 from the player, k + 1 from monster k)
struct BouncingFlaskAction : Action {
    int numTimes;
    BouncingFlaskAction(Creature* t, int a, int n) : numTimes(n) { target = t; amount = a; actionType = ActionType::Debuff; }
    void update(Combat& c) override {
        isDone = true;
        if (!target) return;
        if (c.areMonstersBasicallyDead()) { c.clearPostCombatActions(); return; }
        if (numTimes > 1) {
            Monster* r = c.randomMonster(c.rng->cardRandomRng);
            c.addToTop(std::make_unique<BouncingFlaskAction>(r, amount, numTimes - 1));
            if (r) c.addToTop(vfxAction(r, Vfx::PotionBounce, 0.4f, monsterIndex(c, target) + 1));
        }
        if (target->currentHealth > 0) {
            Creature* t = target; const int n = amount;
            c.addToTop(lambdaAction([t, n](Combat& cc) {     // ApplyPowerAction(..., POISON): the flash as it starts
                cc.log(CombatEvent::AttackFx, t, (int)AE::Poison);
                cc.addToTop(applyPowerAction(cc, t, &cc.player, makePoison(t, &cc.player, n), n));
            }, ActionType::Debuff));
            c.addToTop(vfxAction(nullptr, Vfx::Wait, 0.1f));
        }
    }
};
void useBouncingFlask(Combat& c, Card& card, Monster*) {
    Monster* r = c.randomMonster(c.rng->cardRandomRng);
    if (r) c.addToBottom(vfxAction(r, Vfx::PotionBounce, 0.4f, 0));
    c.addToBottom(std::make_unique<BouncingFlaskAction>(r, 3, card.magicNumber));
}
void useCalculatedGamble(Combat& c, Card&, Monster*) {
    c.addToBottom(lambdaAction([](Combat& cc) {            // CalculatedGambleAction(false), whatever the upgrade
        const int n = (int)cc.hand.size();
        if (n == 0) return;
        cc.addToTop(drawCardAction(cc, n));
        cc.addToTop(discardAction(n, true));
    }, ActionType::Wait));
}
void useCaltrops(Combat& c, Card& card, Monster*) {
    c.addToBottom(applyPowerAction(c, &c.player, &c.player, makeRedPower("Thorns", &c.player, card.magicNumber), card.magicNumber));
}
void useCatalyst(Combat& c, Card& card, Monster* m) {
    const int k = card.upgraded ? 2 : 1;                   // DoublePoisonAction / TriplePoisonAction
    c.addToBottom(lambdaAction([m, k](Combat& cc) {
        if (!m || !m->hasPower("Poison")) return;
        const int n = m->powerAmount("Poison") * k;
        cc.addToTop(applyPowerAction(cc, m, &cc.player, makePoison(m, &cc.player, n), n));
    }, ActionType::Debuff));
}
void useChoke(Combat& c, Card& card, Monster* m) {
    dmg(c, card, m, AE::SlashHeavy);
    if (m) c.addToBottom(applyPowerAction(c, m, &c.player, std::make_unique<ChokePower>(m, card.magicNumber), card.magicNumber));
}
void useConcentrate(Combat& c, Card& card, Monster*) { c.addToBottom(discardAction(card.magicNumber)); c.addToBottom(gainEnergyAction(2)); }
void useCripplingPoison(Combat& c, Card& card, Monster*) {
    if (c.areMonstersBasicallyDead()) return;
    for (auto& mo : c.monsters) {
        Monster* m = mo.get();
        if (m->isDead || m->isDying) continue;
        c.addToBottom(applyPowerAction(c, m, &c.player, makePoison(m, &c.player, card.magicNumber), card.magicNumber));
        c.addToBottom(applyPowerAction(c, m, &c.player, makeWeak(m, 2, false), 2));
    }
}
void useDash(Combat& c, Card& card, Monster* m) { block(c, card); dmg(c, card, m, AE::SlashHorizontal); }
void useDistraction(Combat& c, Card&, Monster*) {
    const CardDef* d = trulyRandomCardInCombat(c, CardType::Skill);
    if (!d) return;
    Card* k = c.makeCard(d); k->setCostForTurn(-99);       // setCostForTurn(-99): free this turn
    c.addToBottom(makeTempCopyInHandAction(*k));
}
void useEndlessAgony(Combat& c, Card& card, Monster* m) { dmg(c, card, m, AE::Smash); }
void endlessAgonyDrawn(Combat& c, Card& k) { c.addToTop(makeTempCopyInHandAction(k)); }
void useEscapePlan(Combat& c, Card& card, Monster*) {
    const int b = card.block;                              // DrawCardAction(1, EscapePlanAction(block))
    c.addToBottom(lambdaAction([](Combat& cc) { cc.lastDrawn = nullptr; }, ActionType::Wait));
    c.addToBottom(drawCardAction(c, 1));
    c.addToBottom(lambdaAction([b](Combat& cc) {
        if (cc.lastDrawn && cc.lastDrawn->type == CardType::Skill) cc.addToTop(gainBlockAction(&cc.player, &cc.player, b));
    }, ActionType::Wait));
}
void useEviscerate(Combat& c, Card& card, Monster* m) { for (int i = 0; i < 3; i++) dmg(c, card, m, AE::SlashHeavy); }
void eviscerateDiscard(Combat&, Card& k) { k.setCostForTurn(k.costForTurn - 1); }
void eviscerateDrawn(Combat& c, Card& k) { k.setCostForTurn(k.cost - c.totalDiscardedThisTurn); }
void useExpertise(Combat& c, Card& card, Monster*) {
    const int n = card.magicNumber;
    c.addToBottom(lambdaAction([n](Combat& cc) { int d = n - (int)cc.hand.size(); if (d > 0) cc.addToTop(drawCardAction(cc, d)); }, ActionType::Wait));
}
// Finisher / Flechettes applyPowers: their text gains "(Hits N times.)" while in hand; use() puts the plain text back
void finisherCount(Combat& c, Card& k) { int n = 0; for (const Card* p : c.cardsPlayedThisTurn) if (p->type == CardType::Attack) n++; k.textCount = n; }
void flechettesCount(Combat& c, Card& k) { int n = 0; for (const Card* p : c.hand) if (p->type == CardType::Skill) n++; k.textCount = n; }
bool heelHookGlow(const Combat& c, const Card&) {
    for (auto& m : c.monsters) if (!m->isDeadOrEscaped() && m->hasPower("Weakened")) return true;
    return false;
}
bool sneakyStrikeGlow(const Combat& c, const Card&) { return c.totalDiscardedThisTurn > 0; }
void useFinisher(Combat& c, Card& card, Monster* m) {
    card.textCount = -1;
    DamageInfo in = hit(c, card);                          // DamagePerAttackPlayedAction: one hit per Attack this turn, this one aside
    c.addToBottom(lambdaAction([m, in](Combat& cc) {
        if (!m || m->currentHealth <= 0) return;
        int n = -1; for (const Card* k : cc.cardsPlayedThisTurn) if (k->type == CardType::Attack) n++;
        for (int i = 0; i < n; i++) cc.addToTop(damageAction(m, in, AE::SlashDiagonal));
    }, ActionType::Damage));
}
void useFlechettes(Combat& c, Card& card, Monster* m) {
    card.textCount = -1;
    DamageInfo in = hit(c, card);                          // FlechetteAction: per Skill in hand, a thrown dagger, then the hit
    c.addToBottom(lambdaAction([m, in](Combat& cc) {
        for (const Card* k : cc.hand) if (k->type == CardType::Skill) {
            cc.addToTop(damageAction(m, in, AE::None));
            if (m) cc.addToTop(vfxAction(m, Vfx::ThrowDagger, 0));
        }
    }, ActionType::Block));
}
void useFootwork(Combat& c, Card& card, Monster*) {
    c.addToBottom(applyPowerAction(c, &c.player, &c.player, makeDexterity(&c.player, card.magicNumber), card.magicNumber));
}
void useHeelHook(Combat& c, Card& card, Monster* m) {
    DamageInfo in = hit(c, card);                          // HeelHookAction: the hit, then 1 energy and a draw if Weak
    c.addToBottom(lambdaAction([m, in](Combat& cc) {
        if (m && m->hasPower("Weakened")) { cc.addToTop(drawCardAction(cc, 1)); cc.addToTop(gainEnergyAction(1)); }
        cc.addToTop(damageAction(m, in, AE::BluntHeavy));
    }, ActionType::Block));
}
void useInfiniteBlades(Combat& c, Card&, Monster*) { self<InfiniteBladesPower>(c, 1); }
void useLegSweep(Combat& c, Card& card, Monster* m) { weak(c, m, card.magicNumber); block(c, card); }
void useMasterfulStab(Combat& c, Card& card, Monster* m) { dmg(c, card, m, AE::SlashHeavy); }
void masterfulStabHurt(Combat&, Card& k) { k.updateCost(1); }
void useNoxiousFumes(Combat& c, Card& card, Monster*) { self<NoxiousFumesPower>(c, card.magicNumber); }
void usePredator(Combat& c, Card& card, Monster* m) { dmg(c, card, m, AE::SlashHeavy); self<DrawCardNextTurnPower>(c, 2); }
void useReflex(Combat& c, Card& card, Monster*) { draw(c, card.magicNumber); }
void reflexDiscard(Combat& c, Card& k) { c.addToBottom(drawCardAction(c, k.magicNumber)); }
bool unplayable(Combat&, const Card&) { return false; }
void useRiddleWithHoles(Combat& c, Card& card, Monster* m) { for (int i = 0; i < 5; i++) dmg(c, card, m, AE::SlashHorizontal); }
// SetupAction: one card from the hand to the top of the draw pile, free to play once if it costs anything
struct SetupAction : Action {
    bool opened = false;
    SetupAction() { actionType = ActionType::CardManipulation; }
    static void put(Combat& c, Card* k) {
        if (k->cost > 0) k->freeToPlayOnce = true;
        removeFromHand(c, k); c.drawPile.push_back(k); c.log(CombatEvent::ToDrawPile, &c.player, (int)k->uuid, {}, nullptr, 1);
    }
    void update(Combat& c) override {
        if (opened) { std::vector<Card*> p; if (!takePicks(c, p)) return; for (Card* k : p) put(c, k); isDone = true; return; }
        isDone = true;
        if (c.hand.empty()) return;
        if (c.hand.size() == 1) { put(c, c.hand.back()); return; }
        openHandPick(c, c.hand, 1, tr("put on top of your draw pile")); opened = true; isDone = false;
    }
};
void useSetup(Combat& c, Card&, Monster*) { c.addToBottom(std::make_unique<SetupAction>()); }
void useSkewer(Combat& c, Card& card, Monster* m) {
    const int d = card.damage; DamageType t = card.damageTypeForTurn; bool free = card.freeToPlayOnce; int onUse = card.energyOnUse;
    c.addToBottom(lambdaAction([m, d, t, free, onUse](Combat& cc) {   // SkewerAction: a BLUNT_LIGHT hit per energy
        int effect = onUse != -1 ? onUse : cc.energy;
        if (cc.hasRelic("Chemical X")) effect += 2;
        if (effect <= 0) return;
        for (int i = 0; i < effect; i++) cc.addToBottom(damageAction(m, DamageInfo(&cc.player, d, t), AE::BluntLight));
        if (!free) cc.energy = 0;
    }));
}
void useTactician(Combat&, Card&, Monster*) {}
void tacticianDiscard(Combat& c, Card& k) { c.addToTop(gainEnergyAction(k.magicNumber)); }
void useTerror(Combat& c, Card&, Monster* m) { if (m) c.addToBottom(applyPowerAction(c, m, &c.player, makeVulnerable(c, m, 99, false), 99)); }
void useWellLaidPlans(Combat& c, Card& card, Monster*) { self<RetainCardPower>(c, card.magicNumber); }

// ---- The rares' powers ----
// ThousandCutsPower: after each card, a Cleave and THORNS damage of its amount to every enemy
struct ThousandCutsPower : SimplePower {
    ThousandCutsPower(Creature* o, int a) : SimplePower("Thousand Cuts", o, a) {}
    void onAfterCardPlayed(Combat& c, Card&) override {
        flashIt(c);
        c.addToBottom(sfxAction("ATTACK_HEAVY"));
        c.addToBottom(vfxAction(owner, Vfx::Cleave, 0.2f));
        c.addToBottom(damageAllEnemiesAction(owner, std::vector<int>(c.monsters.size(), amount), DamageType::Thorns, AE::None));
    }
};
struct AfterImagePower : SimplePower {
    AfterImagePower(Creature* o, int a) : SimplePower("After Image", o, a) {}
    void onUseCard(Combat& c, Card&) override { c.addToBottom(gainBlockAction(&c.player, &c.player, amount)); flashIt(c); }
};
// BurstPower: the next skill(s) this turn played again (Double Tap's replay, for skills)
struct BurstPower : SimplePower {
    BurstPower(Creature* o, int a) : SimplePower("Burst", o, a) {}
    void onUseCard(Combat& c, Card& k) override {
        if ((k.flags & CF_PURGE_ON_USE) || k.type != CardType::Skill || amount <= 0) return;
        flashIt(c);
        Monster* m = c.useTarget;
        Card* tmp = c.makeStatEquivalentCopy(k);
        c.limbo.push_back(tmp);
        if (m) tmp->calculateCardDamage(c, m);
        tmp->flags |= CF_PURGE_ON_USE;
        c.addCardQueueItem({tmp, m, k.energyOnUse, true}, true);
        if (--amount == 0) c.addToTop(removeSpecificPowerAction(owner, owner, "Burst"));
    }
    void atEndOfTurn(Combat& c, bool isPlayer) override { if (isPlayer) c.addToBottom(removeSpecificPowerAction(owner, owner, "Burst")); }
};
// CorpseExplosionPower: on death (others still standing), its max HP x amount as THORNS to every enemy (FIRE)
struct CorpseExplosionPower : SimplePower {
    explicit CorpseExplosionPower(Creature* o) : SimplePower("CorpseExplosionPower", o, 1, PowerType::Debuff) {}
    void onDeath(Combat& c) override {
        if (c.areMonstersBasicallyDead() || owner->currentHealth > 0) return;
        c.addToBottom(damageAllEnemiesAction(nullptr, std::vector<int>(c.monsters.size(), owner->maxHealth * amount), DamageType::Thorns, AE::Fire));
    }
};
// EnvenomPower: unblocked NORMAL damage it deals poisons the target
struct EnvenomPower : SimplePower {
    EnvenomPower(Creature* o, int a) : SimplePower("Envenom", o, a) {}
    void onAttack(Combat& c, DamageInfo& in, int dmg, Creature* t) override {
        if (dmg <= 0 || t == owner || in.type != DamageType::Normal) return;
        flashIt(c);
        c.addToTop(applyPowerAction(c, t, owner, makePoison(t, owner, amount), amount));
    }
};
// NightmarePower: copies of the chosen card into the hand at the next turn start
struct NightmarePower : SimplePower {
    Card* card;
    NightmarePower(Combat& c, Creature* o, int a, Card& copyMe) : SimplePower("Night Terror", o, a) {
        card = c.makeStatEquivalentCopy(copyMe); card->resetAttributes();
    }
    void atStartOfTurn(Combat& c) override {
        for (int i = 0; i < amount; i++) c.addToBottom(makeTempCopyInHandAction(*card));
        c.addToBottom(removeSpecificPowerAction(owner, owner, "Night Terror"));
    }
};
}   // namespace
const Card* nightmareCard(const Power& p) { return p.id == "Night Terror" ? static_cast<const NightmarePower&>(p).card : nullptr; }
namespace {
// DoubleDamagePower: NORMAL damage dealt doubled; turn-based, gone at the end of the round it reaches 0
struct DoubleDamagePower : SimplePower {
    bool justApplied;
    DoubleDamagePower(Creature* o, int a, bool fromMonster) : SimplePower("Double Damage", o, a), justApplied(fromMonster) { isTurnBased = true; }
    float atDamageGive(float d, DamageType t, const Card*) override { return t == DamageType::Normal ? d * 2 : d; }
    void atEndOfRound(Combat& c) override {
        if (justApplied) { justApplied = false; return; }
        if (amount == 0) c.addToBottom(removeSpecificPowerAction(owner, owner, "Double Damage"));
        else c.addToBottom(reducePowerAction(owner, owner, "Double Damage", 1));
    }
};
struct PhantasmalPower : SimplePower {
    PhantasmalPower(Creature* o, int a) : SimplePower("Phantasmal", o, a) {}
    void atStartOfTurn(Combat& c) override {
        flashIt(c);
        c.addToBottom(applyPowerAction(c, owner, owner, std::make_unique<DoubleDamagePower>(owner, 1, false), amount));
        c.addToBottom(reducePowerAction(owner, owner, "Phantasmal", 1));
    }
};
struct ToolsOfTheTradePower : SimplePower {
    ToolsOfTheTradePower(Creature* o, int a) : SimplePower("Tools Of The Trade", o, a) {}
    void atStartOfTurnPostDraw(Combat& c) override {
        flashIt(c);
        c.addToBottom(drawCardAction(c, amount));
        c.addToBottom(discardAction(amount));
    }
};
// WraithFormPower: its (negative) amount of Dexterity at each end of turn
struct WraithFormPower : SimplePower {
    WraithFormPower(Creature* o, int a) : SimplePower("Wraith Form v2", o, a, PowerType::Debuff) {}
    void atEndOfTurn(Combat& c, bool) override {
        c.addToBottom(applyPowerAction(c, &c.player, &c.player, makeDexterity(&c.player, amount), amount));
    }
};
// the X-cost cards' energy: energyOnUse (or the current energy), +2 with Chemical X, then all of it spent
int xEffect(Combat& c, bool free, int onUse, int bonus) {
    int effect = onUse != -1 ? onUse : c.energy;
    if (c.hasRelic("Chemical X")) effect += 2;
    effect += bonus;
    if (effect > 0 && !free) c.energy = 0;
    return effect;
}

// ---- Rares ----
void useAThousandCuts(Combat& c, Card& card, Monster*) { self<ThousandCutsPower>(c, card.magicNumber); }
void useAdrenaline(Combat& c, Card& card, Monster*) {
    c.addToBottom(vfxAction(&c.player, Vfx::Adrenaline, 0.15f));
    c.addToBottom(gainEnergyAction(card.upgraded ? 2 : 1));
    draw(c, 2);
}
void useAfterImage(Combat& c, Card&, Monster*) { self<AfterImagePower>(c, 1); }
void useAlchemize(Combat& c, Card&, Monster*) {              // ObtainPotionAction(returnRandomPotion(true))
    const PotionDef* p = c.potionRng ? returnRandomPotion(*c.potionRng, true) : nullptr;
    c.addToBottom(lambdaAction([p](Combat& cc) { if (p) obtainPotion(cc, p); }));
}
void useBulletTime(Combat& c, Card&, Monster*) {
    c.addToBottom(applyPowerAction(c, &c.player, &c.player, makeRedPower("No Draw", &c.player, 1), 1));
    c.addToBottom(lambdaAction([](Combat& cc) { for (Card* k : cc.hand) k->setCostForTurn(-9); }));   // ApplyBulletTimeAction
}
void useBurst(Combat& c, Card& card, Monster*) { self<BurstPower>(c, card.magicNumber); }
void useCorpseExplosion(Combat& c, Card& card, Monster* m) {
    if (!m) return;
    poison(c, m, card.magicNumber, true);
    c.addToBottom(lambdaAction([m](Combat& cc) { if (m->currentHealth > 0) cc.log(CombatEvent::AttackFx, m, (int)AE::Poison); }));
    c.addToBottom(applyPowerAction(c, m, &c.player, std::make_unique<CorpseExplosionPower>(m), 1));
}
void useDieDieDie(Combat& c, Card& card, Monster*) {
    c.addToBottom(vfxAction(nullptr, Vfx::BorderLongGray, 0));
    c.addToBottom(vfxAction(&c.player, Vfx::DieDieDie, 0.7f));
    c.addToBottom(vfxAction(nullptr, Vfx::ShakeMedHigh, 0));
    c.addToBottom(damageAllEnemiesAction(&c.player, card.multiDamage, card.damageTypeForTurn, AE::SlashHorizontal));
}
void useDoppelganger(Combat& c, Card& card, Monster*) {
    const bool up = card.upgraded, free = card.freeToPlayOnce; const int onUse = card.energyOnUse;
    c.addToBottom(lambdaAction([up, free, onUse](Combat& cc) {   // DoppelgangerAction
        const int n = xEffect(cc, free, onUse, up ? 1 : 0);
        if (n <= 0) return;
        cc.addToBottom(applyPowerAction(cc, &cc.player, &cc.player, makeEnergized(&cc.player, n), n));
        cc.addToBottom(applyPowerAction(cc, &cc.player, &cc.player, std::make_unique<DrawCardNextTurnPower>(&cc.player, n), n));
    }));
}
void useEnvenom(Combat& c, Card&, Monster*) { self<EnvenomPower>(c, 1); }
void useGlassKnife(Combat& c, Card& card, Monster* m) {
    dmg(c, card, m, AE::SlashDiagonal);
    dmg(c, card, m, AE::SlashHeavy);
    const uint32_t id = card.uuid;                           // ModifyDamageAction(uuid, -2): every instance in the fight
    c.addToBottom(lambdaAction([id](Combat& cc) {
        for (auto* g : {&cc.hand, &cc.drawPile, &cc.discardPile, &cc.exhaustPile, &cc.limbo})
            for (Card* k : *g) if (k->uuid == id) k->baseDamage = std::max(0, k->baseDamage - 2);
    }, ActionType::CardManipulation));
}
void useGrandFinale(Combat& c, Card& card, Monster*) {
    c.addToBottom(vfxAction(&c.player, Vfx::GrandFinale, 1.0f));
    c.addToBottom(damageAllEnemiesAction(&c.player, card.multiDamage, card.damageTypeForTurn, AE::SlashHeavy));
}
bool grandFinaleCanUse(Combat& c, const Card&) { return c.drawPile.empty(); }
bool grandFinaleGlow(const Combat& c, const Card&) { return c.drawPile.empty(); }
void useMalaise(Combat& c, Card& card, Monster* m) {
    const bool up = card.upgraded, free = card.freeToPlayOnce; const int onUse = card.energyOnUse;
    c.addToBottom(lambdaAction([m, up, free, onUse](Combat& cc) {   // MalaiseAction
        const int n = xEffect(cc, free, onUse, up ? 1 : 0);
        if (n <= 0 || !m) return;
        cc.addToBottom(applyPowerAction(cc, m, &cc.player, makeStrength(m, -n), -n));
        cc.addToBottom(applyPowerAction(cc, m, &cc.player, makeWeak(m, n, false), n));
    }));
}
// NightmareAction: pick one card (it stays in hand); copies of it next turn
struct NightmareAction : Action {
    bool opened = false;
    explicit NightmareAction(int n) { amount = n; actionType = ActionType::CardManipulation; }
    void apply(Combat& c, Card& k) { c.addToTop(applyPowerAction(c, &c.player, &c.player, std::make_unique<NightmarePower>(c, &c.player, amount, k), amount)); }
    void update(Combat& c) override {
        if (opened) { std::vector<Card*> p; if (!takePicks(c, p)) return; if (!p.empty()) { apply(c, *p[0]); removeFromHand(c, p[0]); c.hand.push_back(p[0]); } isDone = true; return; }
        isDone = true;
        if (c.hand.empty()) return;
        if (c.hand.size() == 1) { apply(c, *c.hand.front()); return; }   // the bottom card
        openHandPick(c, c.hand, 1, tr("Copy")); opened = true; isDone = false;
    }
};
void useNightmare(Combat& c, Card& card, Monster*) { c.addToBottom(std::make_unique<NightmareAction>(card.magicNumber)); }
void usePhantasmalKiller(Combat& c, Card&, Monster*) { self<PhantasmalPower>(c, 1); }
void useStormOfSteel(Combat& c, Card& card, Monster*) {
    const bool up = card.upgraded;
    c.addToBottom(lambdaAction([up](Combat& cc) {           // BladeFuryAction: discard the hand, a Shiv for each card
        const int n = (int)cc.hand.size();
        cc.addToTop(lambdaAction([n, up](Combat& c2) {
            const CardDef* d = findCardDef("Shiv");
            for (int i = 0; i < n; i++) {
                Card* k = masterReality(c2, c2.makeCard(d, up ? 1 : 0));
                if ((int)c2.hand.size() < 10) { if (i < 2) c2.log(CombatEvent::Sfx, nullptr, 0, "CARD_OBTAIN"); addCardToHand(c2, k); }
                else { c2.discardPile.push_back(k); c2.log(CombatEvent::CardCreated, &c2.player, (int)k->uuid, d->id, nullptr, 2); }
            }
        }));
        cc.addToTop(discardAction(n));
    }));
}
void useToolsOfTheTrade(Combat& c, Card&, Monster*) { self<ToolsOfTheTradePower>(c, 1); }
void useUnload(Combat& c, Card& card, Monster* m) {
    dmg(c, card, m, AE::SlashDiagonal);
    c.addToBottom(lambdaAction([](Combat& cc) {             // UnloadAction: each non-Attack, DiscardSpecificCardAction on top
        std::vector<Card*> v; for (Card* k : cc.hand) if (k->type != CardType::Attack) v.push_back(k);
        for (Card* k : v) cc.addToTop(lambdaAction([k](Combat& c2) {
            if (std::find(c2.hand.begin(), c2.hand.end(), k) == c2.hand.end()) return;
            c2.moveToDiscardPile(k); incrementDiscard(c2, false);
            if (const CardHooks* h = findCardHooks(k->def->id); h && h->triggerOnManualDiscard) h->triggerOnManualDiscard(c2, *k);
        }, ActionType::Discard));
    }));
}
void useWraithForm(Combat& c, Card& card, Monster*) {
    c.addToBottom(applyPowerAction(c, &c.player, &c.player, makeRedPower("IntangiblePlayer", &c.player, card.magicNumber), card.magicNumber));
    self<WraithFormPower>(c, -1);
}
}

void registerGreenCards() {
    static bool done = false;
    if (done) return;
    done = true;
    static const struct { const char* id; CardUseFn fn; } uses[] = {
        {"Strike_G", useStrike}, {"Defend_G", useDefend}, {"Neutralize", useNeutralize}, {"Survivor", useSurvivor},
        {"Acrobatics", useAcrobatics}, {"Backflip", useBackflip}, {"Bane", useBane}, {"Blade Dance", useBladeDance},
        {"Cloak And Dagger", useCloakAndDagger}, {"Dagger Spray", useDaggerSpray}, {"Dagger Throw", useDaggerThrow},
        {"Deadly Poison", useDeadlyPoison}, {"Deflect", useDeflect}, {"Dodge and Roll", useDodgeAndRoll},
        {"Flying Knee", useFlyingKnee}, {"Outmaneuver", useOutmaneuver}, {"PiercingWail", usePiercingWail},
        {"Poisoned Stab", usePoisonedStab}, {"Prepared", usePrepared}, {"Quick Slash", useQuickSlash}, {"Slice", useSlice},
        {"Underhanded Strike", useSneakyStrike}, {"Sucker Punch", useSuckerPunch},
        {"Shiv", useShiv},
        {"Accuracy", useAccuracy}, {"All Out Attack", useAllOutAttack}, {"Backstab", useBackstab}, {"Blur", useBlur},
        {"Bouncing Flask", useBouncingFlask}, {"Calculated Gamble", useCalculatedGamble}, {"Caltrops", useCaltrops},
        {"Catalyst", useCatalyst}, {"Choke", useChoke}, {"Concentrate", useConcentrate}, {"Crippling Poison", useCripplingPoison},
        {"Dash", useDash}, {"Distraction", useDistraction}, {"Endless Agony", useEndlessAgony}, {"Escape Plan", useEscapePlan},
        {"Eviscerate", useEviscerate}, {"Expertise", useExpertise}, {"Finisher", useFinisher}, {"Flechettes", useFlechettes},
        {"Footwork", useFootwork}, {"Heel Hook", useHeelHook}, {"Infinite Blades", useInfiniteBlades}, {"Leg Sweep", useLegSweep},
        {"Masterful Stab", useMasterfulStab}, {"Noxious Fumes", useNoxiousFumes}, {"Predator", usePredator}, {"Reflex", useReflex},
        {"Riddle With Holes", useRiddleWithHoles}, {"Setup", useSetup}, {"Skewer", useSkewer}, {"Tactician", useTactician},
        {"Terror", useTerror}, {"Well Laid Plans", useWellLaidPlans},
        {"A Thousand Cuts", useAThousandCuts}, {"Adrenaline", useAdrenaline}, {"After Image", useAfterImage},
        {"Venomology", useAlchemize}, {"Bullet Time", useBulletTime}, {"Burst", useBurst}, {"Corpse Explosion", useCorpseExplosion},
        {"Die Die Die", useDieDieDie}, {"Doppelganger", useDoppelganger}, {"Envenom", useEnvenom}, {"Glass Knife", useGlassKnife},
        {"Grand Finale", useGrandFinale}, {"Malaise", useMalaise}, {"Night Terror", useNightmare},
        {"Phantasmal Killer", usePhantasmalKiller}, {"Storm of Steel", useStormOfSteel}, {"Tools of the Trade", useToolsOfTheTrade},
        {"Unload", useUnload}, {"Wraith Form v2", useWraithForm},
    };
    for (auto& u : uses) if (findCardDef(u.id)) registerCardUse(u.id, u.fn);
    CardHooks sh; sh.preCalc = shivPre; registerCardHooks("Shiv", sh);
    CardHooks ea; ea.triggerWhenDrawn = endlessAgonyDrawn; registerCardHooks("Endless Agony", ea);
    CardHooks ev; ev.triggerWhenDrawn = eviscerateDrawn; ev.didDiscard = eviscerateDiscard; registerCardHooks("Eviscerate", ev);
    CardHooks ms; ms.tookDamage = masterfulStabHurt; registerCardHooks("Masterful Stab", ms);
    CardHooks rf; rf.canUse = unplayable; rf.triggerOnManualDiscard = reflexDiscard; registerCardHooks("Reflex", rf);
    CardHooks fi; fi.postCalc = finisherCount; registerCardHooks("Finisher", fi);
    CardHooks fl; fl.postCalc = flechettesCount; registerCardHooks("Flechettes", fl);
    CardHooks hh; hh.goldGlow = heelHookGlow; registerCardHooks("Heel Hook", hh);
    CardHooks ss; ss.goldGlow = sneakyStrikeGlow; registerCardHooks("Underhanded Strike", ss);
    CardHooks gf; gf.canUse = grandFinaleCanUse; gf.goldGlow = grandFinaleGlow; registerCardHooks("Grand Finale", gf);
    CardHooks tc; tc.canUse = unplayable; tc.triggerOnManualDiscard = tacticianDiscard; registerCardHooks("Tactician", tc);
}
const char* const kGreenCardIds[] = {"Strike_G", "Defend_G", "Neutralize", "Survivor", "Acrobatics", "Backflip", "Bane",
    "Blade Dance", "Cloak And Dagger", "Dagger Spray", "Dagger Throw", "Deadly Poison", "Deflect", "Dodge and Roll",
    "Flying Knee", "Outmaneuver", "PiercingWail", "Poisoned Stab", "Prepared", "Quick Slash", "Slice", "Underhanded Strike",
    "Sucker Punch", "Shiv", "Accuracy", "All Out Attack", "Backstab", "Blur", "Bouncing Flask", "Calculated Gamble",
    "Caltrops", "Catalyst", "Choke", "Concentrate", "Crippling Poison", "Dash", "Distraction", "Endless Agony", "Escape Plan",
    "Eviscerate", "Expertise", "Finisher", "Flechettes", "Footwork", "Heel Hook", "Infinite Blades", "Leg Sweep",
    "Masterful Stab", "Noxious Fumes", "Predator", "Reflex", "Riddle With Holes", "Setup", "Skewer", "Tactician", "Terror",
    "Well Laid Plans", "A Thousand Cuts", "Adrenaline", "After Image", "Venomology", "Bullet Time", "Burst", "Corpse Explosion",
    "Die Die Die", "Doppelganger", "Envenom", "Glass Knife", "Grand Finale", "Malaise", "Night Terror", "Phantasmal Killer",
    "Storm of Steel", "Tools of the Trade", "Unload", "Wraith Form v2"};
const int kGreenCardIdCount = sizeof kGreenCardIds / sizeof *kGreenCardIds;

std::unique_ptr<Power> makeDrawCardNextTurn(Creature* o, int a) { return std::make_unique<DrawCardNextTurnPower>(o, a); }

} // namespace sts
