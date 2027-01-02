// The Defect's cards' use(), following cards/blue/* (the starters and commons; batch 2: the uncommons and rares). Numbers (damage, block,
// magic, upgrades) come from the card table; the orbs are src/core/orb.cpp. VFXActions keep the original's order and
// durations; the effects are drawn by the UI.
#include "core/lang.h"
#include "content/content.h"
#include "core/character.h"
#include "core/rewards.h"
#include <algorithm>
#include <cstring>

namespace sts {

namespace {
using AE = AttackEffect;
DamageInfo hit(Combat& c, const Card& card) { return DamageInfo(&c.player, card.damage, card.damageTypeForTurn); }
void dmg(Combat& c, Card& card, Monster* m, AE fx) { c.addToBottom(damageAction(m, hit(c, card), fx)); }
void block(Combat& c, Card& card) { c.addToBottom(gainBlockAction(&c.player, &c.player, card.block)); }
void draw(Combat& c, int n) { c.addToBottom(drawCardAction(c, n)); }
void channel(Combat& c, OrbType t, int n) { for (int i = 0; i < n; i++) c.addToBottom(channelAction(t)); }
// GetAllInBattleInstances.get(uuid): the card wherever it is this fight
template <class F> void allInstances(Combat& c, uint32_t id, F fn) {
    for (auto* g : {&c.hand, &c.drawPile, &c.discardPile, &c.exhaustPile, &c.limbo})
        for (Card* k : *g) if (k->uuid == id) fn(*k);
}
// ---- The Defect's powers ----
// EnergizedBluePower: as Energized (its own id and icon)
struct EnergizedBluePower : Power {
    EnergizedBluePower(Creature* o, int a) { id = "EnergizedBlue"; owner = o; amount = std::min(a, 999); }
    void stackPower(Combat&, int n) override { amount = std::min(amount + n, 999); }
    void onEnergyRecharge(Combat& c) override {
        c.log(CombatEvent::PowerFlash, owner, 1, id);
        c.energy += amount;
        c.addToBottom(removeSpecificPowerAction(owner, owner, "EnergizedBlue"));
    }
};
// ReboundPower: the next card played after the one that applied it goes on top of the draw pile (not a power card)
struct ReboundPower : Power {
    bool justEvoked = true;
    ReboundPower(Creature* o) { id = "Rebound"; owner = o; amount = 1; }
    void onAfterUseCard(Combat& c, Card& card) override {
        if (justEvoked) { justEvoked = false; return; }
        if (card.type != CardType::Power) { c.log(CombatEvent::PowerFlash, owner, 1, id); c.reboundCard = true; }
        c.addToBottom(reducePowerAction(owner, owner, "Rebound", 1));
    }
    void atEndOfTurn(Combat& c, bool isPlayer) override {
        if (isPlayer) c.addToBottom(removeSpecificPowerAction(owner, owner, "Rebound"));
    }
};

// BetterDiscardPileToHandAction(1): the only card comes back at once; with more, a pick from the discard pile
struct DiscardPileToHandAction : Action {
    int n; bool opened = false;
    explicit DiscardPileToHandAction(int k) : n(k) { actionType = ActionType::CardManipulation; }
    static void back(Combat& c, Card* k) {
        auto it = std::find(c.discardPile.begin(), c.discardPile.end(), k);
        if (c.hand.size() < 10) {
            if (it != c.discardPile.end()) c.discardPile.erase(it);
            c.hand.push_back(k);
            c.log(CombatEvent::ToHand, &c.player, (int)k->uuid);
        }
        k->applyPowers(c);
    }
    void update(Combat& c) override {
        if (opened) {
            std::vector<Card*> picks; if (!takePicks(c, picks)) return;
            for (Card* k : picks) back(c, k);
            isDone = true; return;
        }
        isDone = true;
        if (c.discardPile.empty() || n <= 0) return;
        if ((int)c.discardPile.size() <= n) {
            std::vector<Card*> all = c.discardPile;
            for (Card* k : all) back(c, k);
            return;
        }
        c.choice = Combat::Choice(); c.choice.open = true; c.choice.from = c.discardPile; c.choice.need = n;
        c.choice.tip = "@BetterToHand0";               // gridSelectScreen.open(discardPile, 1, TEXT[0], false): the UI's text
        opened = true; isDone = false;
    }
};

// ---- Basic ----
void useStrike(Combat& c, Card& card, Monster* m) { dmg(c, card, m, AE::BluntLight); }
void useDefend(Combat& c, Card& card, Monster*) { block(c, card); }
void useZap(Combat& c, Card& card, Monster*) { channel(c, OrbType::Lightning, card.magicNumber); }
void useDualcast(Combat& c, Card&, Monster*) {
    c.addToBottom(animateOrbAction(1));
    c.addToBottom(evokeWithoutRemovingOrbAction(1));
    c.addToBottom(animateOrbAction(1));
    c.addToBottom(evokeOrbAction(1));
}

// ---- Commons ----
void useBallLightning(Combat& c, Card& card, Monster* m) { dmg(c, card, m, AE::SlashHeavy); channel(c, OrbType::Lightning, card.magicNumber); }
void useBarrage(Combat& c, Card& card, Monster* m) {
    DamageInfo info(&c.player, card.damage, DamageType::Normal);
    c.addToBottom(lambdaAction([m, info](Combat& cc) {          // BarrageAction: a hit per filled orb, on top
        for (const Orb& o : cc.orbs) if (o.type != OrbType::Empty) cc.addToTop(damageAction(m, info, AE::BluntLight));
    }, ActionType::Damage));
}
void useBeamCell(Combat& c, Card& card, Monster* m) {
    dmg(c, card, m, AE::BluntHeavy);
    c.addToBottom(applyPowerAction(c, m, &c.player, makeVulnerable(c, m, card.magicNumber, false), card.magicNumber));
}
void useClaw(Combat& c, Card& card, Monster* m) {
    if (m) c.addToBottom(vfxAction(m, Vfx::Claw, 0.1f));
    c.addToBottom(damageAction(m, DamageInfo(&c.player, card.damage, DamageType::Normal), AE::None));
    const int amount = card.magicNumber; Card* self = &card;
    c.addToBottom(lambdaAction([amount, self](Combat& cc) {     // GashAction: this card, then every Claw in the piles
        self->baseDamage += amount; self->applyPowers(cc);
        for (auto* g : {&cc.discardPile, &cc.drawPile, &cc.hand})
            for (Card* k : *g) if (!std::strcmp(k->def->id, "Gash")) { k->baseDamage += amount; k->applyPowers(cc); }
    }, ActionType::CardManipulation));
}
void useColdSnap(Combat& c, Card& card, Monster* m) { dmg(c, card, m, AE::SlashHeavy); channel(c, OrbType::Frost, card.magicNumber); }
void useCompileDriver(Combat& c, Card& card, Monster* m) {
    dmg(c, card, m, AE::BluntLight);
    const int amount = card.magicNumber;
    c.addToBottom(lambdaAction([amount](Combat& cc) {           // CompileDriverAction: a draw per kind of orb held
        std::vector<OrbType> kinds;
        for (const Orb& o : cc.orbs)
            if (o.type != OrbType::Empty && std::find(kinds.begin(), kinds.end(), o.type) == kinds.end()) kinds.push_back(o.type);
        const int toDraw = (int)kinds.size() * amount;
        if (toDraw > 0) cc.addToTop(drawCardAction(cc, toDraw));
    }, ActionType::Draw));
}
void useConserveBattery(Combat& c, Card& card, Monster*) {
    block(c, card);
    c.addToBottom(applyPowerAction(c, &c.player, &c.player, std::make_unique<EnergizedBluePower>(&c.player, 1), 1));
}
void useCoolheaded(Combat& c, Card& card, Monster*) { channel(c, OrbType::Frost, 1); draw(c, card.magicNumber); }
void useGoForTheEyes(Combat& c, Card& card, Monster* m) {
    dmg(c, card, m, AE::SlashDiagonal);
    const int amount = card.magicNumber;
    c.addToBottom(lambdaAction([m, amount](Combat& cc) {        // ForTheEyesAction: Weak if it means to attack
        if (m && m->move.baseDamage >= 0) cc.addToTop(applyPowerAction(cc, m, &cc.player, makeWeak(m, amount, false), amount));
    }, ActionType::Debuff));
}
void useHologram(Combat& c, Card& card, Monster*) { block(c, card); c.addToBottom(std::make_unique<DiscardPileToHandAction>(1)); }
void useLeap(Combat& c, Card& card, Monster*) { block(c, card); }
void useRebound(Combat& c, Card& card, Monster* m) {
    dmg(c, card, m, AE::BluntHeavy);
    c.addToBottom(applyPowerAction(c, &c.player, &c.player, std::make_unique<ReboundPower>(&c.player), 1));
}
void useRedo(Combat& c, Card&, Monster*) {
    c.addToBottom(lambdaAction([](Combat& cc) {                 // RedoAction: evoke the next orb, then channel it again
        if (cc.orbs.empty() || cc.orbs[0].type == OrbType::Empty) return;
        Orb o = cc.orbs[0];
        cc.addToTop(channelOrbAction(o, false));
        cc.addToTop(evokeOrbAction(1));
    }));
}
void useStack(Combat& c, Card& card, Monster*) { block(c, card); }
void useSteam(Combat& c, Card& card, Monster*) {
    block(c, card);
    const uint32_t id = card.uuid;                              // ModifyBlockAction(uuid, -1)
    c.addToBottom(lambdaAction([id](Combat& cc) { allInstances(cc, id, [](Card& k) { k.baseBlock -= 1; }); }, ActionType::CardManipulation));
}
void useStreamline(Combat& c, Card& card, Monster* m) {
    dmg(c, card, m, AE::SlashDiagonal);
    const uint32_t id = card.uuid;                              // ReduceCostAction(uuid, magic): -1 each instance
    c.addToBottom(lambdaAction([id](Combat& cc) { allInstances(cc, id, [](Card& k) { modifyCostForCombat(k, -1); }); }, ActionType::CardManipulation));
}
void useSweepingBeam(Combat& c, Card& card, Monster*) {
    c.addToBottom(sfxAction("ATTACK_DEFECT_BEAM"));
    c.addToBottom(vfxAction(&c.player, Vfx::SweepingBeam, 0.4f));
    c.addToBottom(damageAllEnemiesAction(&c.player, card.multiDamage, card.damageTypeForTurn, AE::Fire));
    draw(c, card.magicNumber);
}
void useTurbo(Combat& c, Card& card, Monster*) {
    c.addToBottom(gainEnergyAction(card.magicNumber));
    c.addToBottom(makeTempCardInDiscardAction(findCardDef("Void"), 1));
}

// ---- batch 2: the uncommons and rares ----
// SimplePower-style base for the Defect's powers
struct BluePower : Power {
    BluePower(const char* pid, Creature* o, int a, PowerType t = PowerType::Buff) { id = pid; owner = o; amount = a; type = t; }
    void flashIt(Combat& c) { c.log(CombatEvent::PowerFlash, owner, 1, id, nullptr, type == PowerType::Debuff ? CombatEvent::Debuff : 0); }
};
// a turn-based debuff/buff that ticks down at the round's end (LockOnPower, EquilibriumPower)
void tickDown(Combat& c, Power& p) {
    if (p.amount == 0) c.addToBottom(removeSpecificPowerAction(p.owner, p.owner, p.id.c_str()));
    else c.addToBottom(reducePowerAction(p.owner, p.owner, p.id.c_str(), 1));
}
struct LockOnPower : BluePower {
    LockOnPower(Creature* o, int a) : BluePower("Lockon", o, a, PowerType::Debuff) { isTurnBased = true; }
    void atEndOfRound(Combat& c) override { tickDown(c, *this); }
};
struct HeatsinkPower : BluePower {
    HeatsinkPower(Creature* o, int a) : BluePower("Heatsink", o, a) {}
    void onUseCard(Combat& c, Card& k) override { if (k.type == CardType::Power) { flashIt(c); c.addToTop(drawCardAction(c, amount)); } }
};
struct HelloPower : BluePower {                                 // a common of the class's pool (getCard(COMMON, cardRandomRng))
    HelloPower(Creature* o, int a) : BluePower("Hello", o, a) {}
    void atStartOfTurn(Combat& c) override {
        if (c.areMonstersBasicallyDead()) return;
        flashIt(c);
        const auto& pool = sourceCardPools(characterDef(c.cls).color).common;
        for (int i = 0; i < amount && !pool.empty(); i++)
            c.addToBottom(makeTempCardInHandAction(pool[c.rng->cardRandomRng.random((int32_t)pool.size() - 1)], 1));
    }
};
struct LoopPower : BluePower {                                  // the next orb's passive, as at the start and end of a turn
    LoopPower(Creature* o, int a) : BluePower("Loop", o, a) {}
    void atStartOfTurn(Combat& c) override {
        if (c.orbs.empty()) return;
        flashIt(c);
        for (int i = 0; i < amount; i++) { c.orbOnStartOfTurn(c.orbs[0]); c.orbOnEndOfTurn(c.orbs[0]); }
    }
};
struct RepairPower : BluePower {
    RepairPower(Creature* o, int a) : BluePower("Repair", o, a) {}
    void onVictory(Combat& c) override { if (c.player.currentHealth > 0) c.player.heal(c, amount); }
};
struct StaticDischargePower : BluePower {
    StaticDischargePower(Creature* o, int a) : BluePower("StaticDischarge", o, a) {}
    int onAttacked(Combat& c, DamageInfo& info, int dmg) override {
        if (info.type != DamageType::Thorns && info.type != DamageType::HpLoss && info.owner && info.owner != owner && dmg > 0) {
            flashIt(c);
            for (int i = 0; i < amount; i++) c.addToTop(channelAction(OrbType::Lightning));
        }
        return dmg;
    }
};
struct StormPower : BluePower {
    StormPower(Creature* o, int a) : BluePower("Storm", o, a) {}
    void onUseCard(Combat& c, Card& k) override {
        if (k.type != CardType::Power || amount <= 0) return;
        flashIt(c);
        for (int i = 0; i < amount; i++) c.addToBottom(channelAction(OrbType::Lightning));
    }
};
struct EquilibriumPower : BluePower {
    EquilibriumPower(Creature* o, int a) : BluePower("Equilibrium", o, a) { isTurnBased = true; }
    void atEndOfTurn(Combat& c, bool isPlayer) override {
        if (isPlayer) for (Card* k : c.hand) if (!(k->flags & CF_ETHEREAL)) k->retain = true;
    }
    void atEndOfRound(Combat& c) override { tickDown(c, *this); }
};
struct BiasPower : BluePower {
    BiasPower(Creature* o, int a) : BluePower("Bias", o, a, PowerType::Debuff) {}
    void atStartOfTurn(Combat& c) override {
        flashIt(c);
        c.addToBottom(applyPowerAction(c, owner, owner, makeFocus(owner, -amount), -amount));
    }
};
struct CreativeAIPower : BluePower {
    CreativeAIPower(Creature* o, int a) : BluePower("Creative AI", o, a) {}
    void atStartOfTurn(Combat& c) override {
        for (int i = 0; i < amount; i++)
            if (const CardDef* d = trulyRandomCardInCombat(c, CardType::Power)) c.addToBottom(makeTempCardInHandAction(d, 1));
    }
};
// EchoPower / AmplifyPower: the card again from the queue's front, a purge-on-use copy in limbo (as Burst)
void replayCard(Combat& c, Card& k) {
    Monster* m = c.useTarget;
    Card* tmp = c.makeStatEquivalentCopy(k);
    c.limbo.push_back(tmp);
    if (m) tmp->calculateCardDamage(c, m);
    tmp->flags |= CF_PURGE_ON_USE;
    c.addCardQueueItem({tmp, m, k.energyOnUse, true}, true);
}
struct EchoPower : BluePower {
    int doubled = 0;                                            // cardsDoubledThisTurn
    EchoPower(Creature* o, int a) : BluePower("Echo Form", o, a) {}
    void atStartOfTurn(Combat&) override { doubled = 0; }
    void onUseCard(Combat& c, Card& k) override {
        if ((k.flags & CF_PURGE_ON_USE) || amount <= 0 || (int)c.cardsPlayedThisTurn.size() - doubled > amount) return;
        doubled++; flashIt(c); replayCard(c, k);
    }
};
} // namespace
int echoDoubled(const Power* p) { return static_cast<const EchoPower*>(p)->doubled; }
namespace {
struct AmplifyPower : BluePower {
    AmplifyPower(Creature* o, int a) : BluePower("Amplify", o, a) {}
    void onUseCard(Combat& c, Card& k) override {
        if ((k.flags & CF_PURGE_ON_USE) || k.type != CardType::Power || amount <= 0) return;
        flashIt(c); replayCard(c, k);
        if (--amount == 0) c.addToBottom(removeSpecificPowerAction(owner, owner, "Amplify"));
    }
    void atEndOfTurn(Combat& c, bool isPlayer) override { if (isPlayer) c.addToBottom(removeSpecificPowerAction(owner, owner, "Amplify")); }
};
struct ElectroPower : BluePower { explicit ElectroPower(Creature* o) : BluePower("Electro", o, -1) {} };   // read by the orbs
// DrawPower: the hand size each turn, by its amount (Machine Learning)
struct DrawPower : BluePower {
    DrawPower(Creature* o, int a) : BluePower("Draw", o, a, a < 0 ? PowerType::Debuff : PowerType::Buff) {}
    void onInitialApplication(Combat& c) override { c.player.gameHandSize += amount; }
    void stackPower(Combat& c, int n) override { amount += n; c.player.gameHandSize += n; }
    void reducePower(Combat& c, int n) override {
        amount -= n; c.player.gameHandSize -= n;
        if (amount == 0) c.addToTop(removeSpecificPowerAction(owner, owner, "Draw"));
        type = amount < 0 ? PowerType::Debuff : PowerType::Buff;
    }
    void onRemove(Combat& c) override { c.player.gameHandSize -= amount; }
};
template <class P> void self(Combat& c, int n) { c.addToBottom(applyPowerAction(c, &c.player, &c.player, std::make_unique<P>(&c.player, n), n)); }

int countChanneled(const Combat& c, OrbType t) { int n = 0; for (OrbType o : c.orbsChanneledThisCombat) n += o == t; return n; }
// the X-cost cards' effect: energyOnUse (or the energy), +2 with Chemical X, then all of it spent unless free
int xEffect(Combat& c, const Card& k) {
    int effect = k.energyOnUse != -1 ? k.energyOnUse : c.energy;
    if (int cx = c.relicSlot("Chemical X"); cx >= 0) { effect += 2; c.log(CombatEvent::RelicFlash, &c.player, cx); }
    return effect;
}
void spendX(Combat& c, const Card& k) { if (!k.freeToPlayOnce) c.energy = 0; }
// AttackDamageRandomEnemyAction(card): a random monster (cardRandomRng), the card's damage against it. The subclass's
// extras go on top around it: `pre` before the hit is queued (so it runs after: the trailing waits), `post` after (so
// it runs first: the effects)
template <class Pre, class Post> ActionPtr randomHitAction(Card* card, AE fx, Pre pre, Post post) {
    return lambdaAction([card, fx, pre, post](Combat& c) {
        pre(c);
        Monster* m = c.randomMonster(c.rng->cardRandomRng);
        if (!m) return;
        card->calculateCardDamage(c, m);
        c.addToTop(damageAction(m, DamageInfo(&c.player, card->damage, card->damageTypeForTurn), fx));
        post(c, m);
    }, ActionType::Damage);
}
// DiscardToHandAction: back from the discard pile while the hand has room
void discardToHand(Combat& c, Card* k) {
    auto it = std::find(c.discardPile.begin(), c.discardPile.end(), k);
    if (it == c.discardPile.end() || c.hand.size() >= 10) return;
    c.discardPile.erase(it);
    addCardToHand(c, k);
}
// GetAllInBattleInstances and the master deck: misc grows by `amt` (IncreaseMiscAction), the block follows it
void increaseMisc(Combat& c, uint32_t id, int amt) {
    for (auto& k : c.cardPool) if (k->uuid == id) { k->misc += amt; k->baseBlock = k->misc; k->applyPowers(c); k->baseBlock = k->misc; }
}

// ---- Uncommons ----
void useAggregate(Combat& c, Card& card, Monster*) {
    const int div = card.magicNumber;
    c.addToBottom(lambdaAction([div](Combat& cc) { cc.energy += (int)cc.drawPile.size() / div; }, ActionType::Energy));
}
void useAutoShields(Combat& c, Card& card, Monster*) { if (c.player.currentBlock == 0) block(c, card); }
void useBlizzard(Combat& c, Card& card, Monster*) {
    const int frost = countChanneled(c, OrbType::Frost);
    card.baseDamage = frost * card.magicNumber;
    card.calculateCardDamage(c, nullptr);
    c.addToBottom(vfxAction(&c.player, Vfx::Blizzard, 1.0f, frost));   // BlizzardEffect(frostCount)
    c.addToBottom(damageAllEnemiesAction(&c.player, card.multiDamage, card.damageTypeForTurn, AE::BluntHeavy));
}
void blizzardPre(Combat& c, Card& k) { int f = countChanneled(c, OrbType::Frost); if (f > 0) k.baseDamage = f * k.magicNumber; }
void useBootSequence(Combat& c, Card& card, Monster*) { block(c, card); }
void useCapacitor(Combat& c, Card& card, Monster*) { c.addToBottom(increaseMaxOrbAction(card.magicNumber)); }
void useChaos(Combat& c, Card& card, Monster*) {               // getRandomOrb(true): Dark, Frost, Lightning, Plasma
    static const OrbType kOrbs[] = {OrbType::Dark, OrbType::Frost, OrbType::Lightning, OrbType::Plasma};
    const int n = card.upgraded ? 2 : 1;
    for (int i = 0; i < n; i++) c.addToBottom(channelAction(kOrbs[c.rng->cardRandomRng.random((int32_t)3)]));
}
void useChill(Combat& c, Card& card, Monster*) {
    int alive = 0; for (auto& m : c.monsters) alive += !m->isDeadOrEscaped();
    channel(c, OrbType::Frost, alive * card.magicNumber);
}
void useConsume(Combat& c, Card& card, Monster*) {
    c.addToBottom(applyPowerAction(c, &c.player, &c.player, makeFocus(&c.player, card.magicNumber), card.magicNumber));
    c.addToBottom(decreaseMaxOrbAction(1));
}
void useDarkness(Combat& c, Card& card, Monster*) {
    channel(c, OrbType::Dark, 1);
    if (card.upgraded) c.addToBottom(lambdaAction([](Combat& cc) {   // DarkImpulseAction: each Dark's turn passives (Cables: the first again)
        for (Orb& o : cc.orbs) if (o.type == OrbType::Dark) { cc.orbOnStartOfTurn(o); cc.orbOnEndOfTurn(o); }
        if (cc.hasRelic("Cables") && !cc.orbs.empty() && cc.orbs[0].type == OrbType::Dark) { cc.orbOnStartOfTurn(cc.orbs[0]); cc.orbOnEndOfTurn(cc.orbs[0]); }
    }));
}
void useDefragment(Combat& c, Card& card, Monster*) {
    c.addToBottom(applyPowerAction(c, &c.player, &c.player, makeFocus(&c.player, card.magicNumber), card.magicNumber));
}
void useDoomAndGloom(Combat& c, Card& card, Monster*) {
    c.addToBottom(sfxAction("ATTACK_HEAVY"));
    c.addToBottom(vfxAction(&c.player, Vfx::Cleave, 0.1f));
    c.addToBottom(damageAllEnemiesAction(&c.player, card.multiDamage, card.damageTypeForTurn, AE::None));
    channel(c, OrbType::Dark, 1);
}
void useDoubleEnergy(Combat& c, Card&, Monster*) {
    c.addToBottom(lambdaAction([](Combat& cc) { cc.energy += cc.energy; }, ActionType::Energy));
}
void useEquilibrium(Combat& c, Card& card, Monster*) { block(c, card); self<EquilibriumPower>(c, card.magicNumber); }
void useForceField(Combat& c, Card& card, Monster*) { block(c, card); }
void forceFieldPlayed(Combat&, Card& self, Card& played) { if (played.type == CardType::Power) self.updateCost(-1); }
void forceFieldMake(Combat& c, Card& k) {                       // configureCostsOnNewCard: one less per Power played this fight
    for (Card* p : c.cardsPlayedThisCombat) if (p->type == CardType::Power) k.updateCost(-1);
}
void useFTL(Combat& c, Card& card, Monster* m) {
    const int need = card.magicNumber; DamageInfo in = hit(c, card);
    c.addToBottom(lambdaAction([m, in, need](Combat& cc) {      // FTLAction
        cc.addToBottom(damageAction(m, in, AE::SlashHorizontal));
        if ((int)cc.cardsPlayedThisTurn.size() - 1 < need) cc.addToTop(drawCardAction(cc, 1));
    }));
}
bool ftlGlow(const Combat& c, const Card& k) { return (int)c.cardsPlayedThisTurn.size() < k.magicNumber; }
void useFusion(Combat& c, Card& card, Monster*) { channel(c, OrbType::Plasma, card.magicNumber); }
void useGeneticAlgorithm(Combat& c, Card& card, Monster*) {
    const uint32_t id = card.uuid; const int amt = card.magicNumber;
    c.addToBottom(lambdaAction([id, amt](Combat& cc) { increaseMisc(cc, id, amt); }));
    block(c, card);
}
void geneticPre(Combat&, Card& k) { k.baseBlock = k.misc; }
void useGlacier(Combat& c, Card& card, Monster*) { block(c, card); channel(c, OrbType::Frost, card.magicNumber); }
void useHeatsinks(Combat& c, Card& card, Monster*) { self<HeatsinkPower>(c, card.magicNumber); }
void useHelloWorld(Combat& c, Card&, Monster*) { self<HelloPower>(c, 1); }
void useLockOn(Combat& c, Card& card, Monster* m) {
    dmg(c, card, m, AE::BluntLight);
    c.addToBottom(applyPowerAction(c, m, &c.player, std::make_unique<LockOnPower>(m, card.magicNumber), card.magicNumber));
}
void useLoop(Combat& c, Card& card, Monster*) { self<LoopPower>(c, card.magicNumber); }
void useMelter(Combat& c, Card& card, Monster* m) {
    c.addToBottom(lambdaAction([m](Combat&) { if (m) m->loseBlock(); }, ActionType::Block));   // RemoveAllBlockAction
    dmg(c, card, m, AE::Fire);
}
void useRecycle(Combat& c, Card&, Monster*) {
    struct RecycleAction : Action {
        bool opened = false;
        static void take(Combat& c, Card* k) {
            if (k->costForTurn == -1) c.addToTop(gainEnergyAction(c.energy));
            else if (k->costForTurn > 0) c.addToTop(gainEnergyAction(k->costForTurn));
            c.moveToExhaustPile(k);
        }
        void update(Combat& c) override {
            if (opened) { std::vector<Card*> p; if (!takePicks(c, p)) return; for (Card* k : p) take(c, k); isDone = true; return; }
            isDone = true;
            if (c.hand.empty()) return;
            if (c.hand.size() == 1) { take(c, c.hand.back()); return; }
            openHandPick(c, c.hand, 1, tr("Exhaust")); opened = true; isDone = false;
        }
    };
    c.addToBottom(std::make_unique<RecycleAction>());
}
void useReinforcedBody(Combat& c, Card& card, Monster*) {
    Card* k = &card; const int b = card.block;
    c.addToBottom(lambdaAction([k, b](Combat& cc) {
        const int n = xEffect(cc, *k);
        for (int i = 0; i < n; i++) cc.addToBottom(gainBlockAction(&cc.player, &cc.player, b));
        spendX(cc, *k);
    }));
}
void useReprogram(Combat& c, Card& card, Monster*) {
    const int n = card.magicNumber;
    c.addToBottom(applyPowerAction(c, &c.player, &c.player, makeFocus(&c.player, -n), -n));
    c.addToBottom(applyPowerAction(c, &c.player, &c.player, makeStrength(&c.player, n), n));
    c.addToBottom(applyPowerAction(c, &c.player, &c.player, makeDexterity(&c.player, n), n));
}
void useRipAndTear(Combat& c, Card& card, Monster*) {
    Card* k = &card;
    for (int i = 0; i < card.magicNumber; i++)
        c.addToBottom(randomHitAction(k, AE::None,                // NewRipAndTearAction
            [](Combat& cc) { cc.addToTop(vfxAction(nullptr, Vfx::Wait, 0.1f)); },
            [](Combat& cc, Monster* m) {
                cc.addToTop(vfxAction(nullptr, Vfx::Wait, 0.2f));
                cc.addToTop(vfxAction(m, Vfx::RipAndTear, 0.0f));
            }));
}
void useScrape(Combat& c, Card& card, Monster* m) {
    if (m) c.addToBottom(vfxAction(m, Vfx::Scrape, 0.1f));
    dmg(c, card, m, AE::SlashHeavy);
    c.addToBottom(drawCardFollowUpAction(c, card.magicNumber, lambdaAction([](Combat& cc) {   // ScrapeFollowUpAction
        cc.addToTop(lambdaAction([](Combat& c2) {
            for (Card* k : c2.drawnCards) {
                if (k->costForTurn == 0 || k->freeToPlayOnce) continue;
                if (std::find(c2.hand.begin(), c2.hand.end(), k) == c2.hand.end()) continue;
                c2.moveToDiscardPile(k);
                if (const CardHooks* h = findCardHooks(k->def->id); h && h->triggerOnManualDiscard) h->triggerOnManualDiscard(c2, *k);
                incrementDiscard(c2, false);
            }
        }, ActionType::Discard));
        cc.addToTop(vfxAction(nullptr, Vfx::Wait, 0.4f));
    })));
}
void useSelfRepair(Combat& c, Card& card, Monster*) { self<RepairPower>(c, card.magicNumber); }
void useSkim(Combat& c, Card& card, Monster*) { draw(c, card.magicNumber); }
void useStaticDischarge(Combat& c, Card& card, Monster*) { self<StaticDischargePower>(c, card.magicNumber); }
void useSteamPower(Combat& c, Card& card, Monster*) {
    draw(c, card.magicNumber);
    c.addToBottom(makeTempCardInDiscardAction(findCardDef("Burn"), 1));
}
void useStorm(Combat& c, Card& card, Monster*) { self<StormPower>(c, card.magicNumber); }
void useSunder(Combat& c, Card& card, Monster* m) {
    if (m) { c.addToBottom(vfxAction(m, Vfx::WeightyImpact, 0.0f)); c.addToBottom(vfxAction(nullptr, Vfx::Wait, 0.8f)); }
    DamageInfo in = hit(c, card);
    c.addToBottom(lambdaAction([m, in](Combat& cc) mutable {     // SunderAction: 3 energy on a kill
        if (!m) return;
        cc.log(CombatEvent::AttackFx, m, (int)AE::BluntHeavy, {}, &cc.player);
        m->damage(cc, in);
        if (m->isDying || m->currentHealth <= 0) cc.addToBottom(gainEnergyAction(3));
        if (cc.areMonstersBasicallyDead()) cc.clearPostCombatActions();
    }, ActionType::Damage));
}
void useTempest(Combat& c, Card& card, Monster*) {
    Card* k = &card;
    c.addToBottom(lambdaAction([k](Combat& cc) {
        const int n = xEffect(cc, *k) + (k->upgraded ? 1 : 0);
        for (int i = 0; i < n; i++) cc.addToBottom(channelAction(OrbType::Lightning));
        spendX(cc, *k);
    }));
}
void useWhiteNoise(Combat& c, Card&, Monster*) {
    const CardDef* d = trulyRandomCardInCombat(c, CardType::Power);
    if (!d) return;
    Card* k = c.makeCard(d); k->setCostForTurn(0);
    c.addToBottom(makeTempCopyInHandAction(*k));
}

// ---- Rares ----
void useAllForOne(Combat& c, Card& card, Monster* m) {
    dmg(c, card, m, AE::BluntHeavy);
    c.addToBottom(lambdaAction([](Combat& cc) {                 // AllCostToHandAction(0)
        for (Card* k : cc.discardPile) if (k->cost == 0 || k->freeToPlayOnce)
            cc.addToBottom(lambdaAction([k](Combat& c2) { discardToHand(c2, k); }, ActionType::CardManipulation));
    }, ActionType::CardManipulation));
}
void useAmplify(Combat& c, Card& card, Monster*) { self<AmplifyPower>(c, card.magicNumber); }
void useBiasedCognition(Combat& c, Card& card, Monster*) {
    c.addToBottom(applyPowerAction(c, &c.player, &c.player, makeFocus(&c.player, card.magicNumber), card.magicNumber));
    self<BiasPower>(c, 1);
}
void useBuffer(Combat& c, Card& card, Monster*) {
    c.addToBottom(applyPowerAction(c, &c.player, &c.player, makeRedPower("Buffer", &c.player, card.magicNumber), card.magicNumber));
}
void useCoreSurge(Combat& c, Card& card, Monster* m) {
    dmg(c, card, m, AE::BluntHeavy);
    c.addToBottom(applyPowerAction(c, &c.player, &c.player, makeArtifact(&c.player, card.magicNumber), card.magicNumber));
}
void useCreativeAI(Combat& c, Card& card, Monster*) { self<CreativeAIPower>(c, card.magicNumber); }
void useEchoForm(Combat& c, Card&, Monster*) { self<EchoPower>(c, 1); }
void useElectrodynamics(Combat& c, Card& card, Monster*) {
    if (!c.player.hasPower("Electro"))
        c.addToBottom(applyPowerAction(c, &c.player, &c.player, std::make_unique<ElectroPower>(&c.player), -1));
    channel(c, OrbType::Lightning, card.magicNumber);
}
void useFission(Combat& c, Card& card, Monster*) {
    const bool up = card.upgraded;
    c.addToBottom(lambdaAction([up](Combat& cc) {               // FissionAction: energy and draw by the orbs held
        const int n = cc.filledOrbCount();
        cc.addToTop(drawCardAction(cc, n));
        cc.addToTop(gainEnergyAction(n));
        if (up) cc.addToTop(lambdaAction([](Combat& c2) {         // EvokeAllOrbsAction
            for (size_t i = 0; i < c2.orbs.size(); i++) c2.addToTop(evokeOrbAction(1));
        }));
        else cc.addToTop(lambdaAction([](Combat& c2) { while (c2.filledOrbCount() > 0) c2.removeNextOrb(); }));   // RemoveAllOrbsAction
    }));
}
void useHyperbeam(Combat& c, Card& card, Monster*) {
    c.addToBottom(sfxAction("ATTACK_HEAVY"));
    c.addToBottom(vfxAction(&c.player, Vfx::MindBlast, 0.1f));
    c.addToBottom(damageAllEnemiesAction(&c.player, card.multiDamage, card.damageTypeForTurn, AE::None));
    c.addToBottom(applyPowerAction(c, &c.player, &c.player, makeFocus(&c.player, -card.magicNumber), -card.magicNumber));
}
void useMachineLearning(Combat& c, Card& card, Monster*) { self<DrawPower>(c, card.magicNumber); }
void useMeteorStrike(Combat& c, Card& card, Monster* m) {
    if (m) { c.addToBottom(vfxAction(m, Vfx::WeightyImpact, 0.0f)); c.addToBottom(vfxAction(nullptr, Vfx::Wait, 0.8f)); }
    dmg(c, card, m, AE::None);
    channel(c, OrbType::Plasma, card.magicNumber);
}
void useMultiCast(Combat& c, Card& card, Monster*) {
    Card* k = &card;
    c.addToBottom(lambdaAction([k](Combat& cc) {                // MulticastAction: nothing (and no energy spent) with no orb
        if (!cc.hasOrb()) return;
        const int n = xEffect(cc, *k) + (k->upgraded ? 1 : 0);
        if (n > 0) {
            for (int i = 0; i < n - 1; i++) cc.addToBottom(evokeWithoutRemovingOrbAction(1));
            cc.addToBottom(animateOrbAction(1));
            cc.addToBottom(evokeOrbAction(1));
        }
        spendX(cc, *k);
    }));
}
void useRainbow(Combat& c, Card&, Monster*) {
    c.addToBottom(vfxAction(&c.player, Vfx::RainbowCard, 0.0f));
    channel(c, OrbType::Lightning, 1); channel(c, OrbType::Frost, 1); channel(c, OrbType::Dark, 1);
}
void useReboot(Combat& c, Card& card, Monster*) {
    c.addToBottom(lambdaAction([](Combat& cc) {                 // ShuffleAllAction: the discard pile in, then the hand on top
        cc.addToTop(lambdaAction([](Combat& c2) {                // PutOnDeckAction(99, random): random hand cards onto the pile
            while (!c2.hand.empty()) {
                Card* k = c2.hand[c2.rng->cardRandomRng.random((int32_t)c2.hand.size() - 1)];
                removeFromHand(c2, k); c2.drawPile.push_back(k);
            }
        }, ActionType::CardManipulation));
        cc.shufflePile(cc.discardPile, cc.rng->shuffleRng);
        for (Card* k : cc.discardPile) cc.drawPile.push_back(k);
        cc.discardPile.clear();
        cc.log(CombatEvent::Shuffle, &cc.player, (int)cc.drawPile.size());
    }, ActionType::Shuffle));
    c.addToBottom(lambdaAction([](Combat& cc) { cc.shufflePile(cc.drawPile, cc.rng->shuffleRng); }, ActionType::Shuffle));   // ShuffleAction(drawPile, false)
    draw(c, card.magicNumber);
}
void useSeek(Combat& c, Card& card, Monster*) {
    struct SeekAction : Action {                                // BetterDrawPileToHandAction(n)
        bool opened = false;
        explicit SeekAction(int n) { amount = n; actionType = ActionType::CardManipulation; }
        static void take(Combat& c, Card* k) {
            auto it = std::find(c.drawPile.begin(), c.drawPile.end(), k); if (it == c.drawPile.end()) return;
            c.drawPile.erase(it);
            if (c.hand.size() >= 10) { c.discardPile.push_back(k); c.log(CombatEvent::Thought, &c.player, 102); return; }
            addCardToHand(c, k);
        }
        void update(Combat& c) override {
            if (opened) { std::vector<Card*> p; if (!takePicks(c, p)) return; for (Card* k : p) take(c, k); isDone = true; return; }
            isDone = true;
            if (c.drawPile.empty() || amount <= 0) return;
            if ((int)c.drawPile.size() <= amount) { std::vector<Card*> all = c.drawPile; for (Card* k : all) take(c, k); return; }
            std::vector<Card*> tmp(c.drawPile.rbegin(), c.drawPile.rend());   // the pile from the top, then sorted
            std::stable_sort(tmp.begin(), tmp.end(), [](const Card* a, const Card* b) { return std::strcmp(a->def->id, b->def->id) < 0; });
            std::stable_sort(tmp.begin(), tmp.end(), [](const Card* a, const Card* b) {
                bool sa = a->type == CardType::Status, sb = b->type == CardType::Status;
                if (sa != sb) return sb;
                return (int)a->def->rarity < (int)b->def->rarity; });
            c.choice = Combat::Choice(); c.choice.open = true; c.choice.from = tmp; c.choice.need = amount;
            c.choice.tip = amount == 1 ? "@BetterToHand0" : "@BetterToHandN";
            opened = true; isDone = false;
        }
    };
    c.addToBottom(std::make_unique<SeekAction>(card.magicNumber));
}
void useThunderStrike(Combat& c, Card& card, Monster*) {
    Card* k = &card;
    const int n = countChanneled(c, OrbType::Lightning);
    for (int i = 0; i < n; i++)
        c.addToBottom(randomHitAction(k, AE::None,                // NewThunderStrikeAction
            [](Combat& cc) { cc.addToTop(vfxAction(nullptr, Vfx::Wait, 0.1f)); },
            [](Combat& cc, Monster* m) {
                cc.addToTop(vfxAction(m, Vfx::Lightning, 0.0f));
                cc.addToTop(sfxAction("ORB_LIGHTNING_EVOKE", 0.1f));
            }));
}
void thunderPre(Combat& c, Card& k) { k.baseMagicNumber = k.magicNumber = countChanneled(c, OrbType::Lightning); }

// Stack.applyPowers: its base block is the discard pile's size (+3 upgraded)
void stackPre(Combat& c, Card& k) { k.baseBlock = (int)c.discardPile.size() + (k.upgraded ? 3 : 0); }
// GoForTheEyes.triggerOnGlowCheck: gold while a monster means to attack
bool goForTheEyesGlow(const Combat& c, const Card&) {
    for (auto& m : c.monsters) if (!m->isDeadOrEscaped() && m->move.baseDamage >= 0) return true;
    return false;
}
}

void registerBlueCards() {
    static const struct { const char* id; CardUseFn fn; } uses[] = {
        {"Strike_B", useStrike}, {"Defend_B", useDefend}, {"Zap", useZap}, {"Dualcast", useDualcast},
        {"Ball Lightning", useBallLightning}, {"Barrage", useBarrage}, {"Beam Cell", useBeamCell}, {"Gash", useClaw},
        {"Cold Snap", useColdSnap}, {"Compile Driver", useCompileDriver}, {"Conserve Battery", useConserveBattery},
        {"Coolheaded", useCoolheaded}, {"Go for the Eyes", useGoForTheEyes}, {"Hologram", useHologram}, {"Leap", useLeap},
        {"Rebound", useRebound}, {"Redo", useRedo}, {"Stack", useStack}, {"Steam", useSteam}, {"Streamline", useStreamline},
        {"Sweeping Beam", useSweepingBeam}, {"Turbo", useTurbo},
        // uncommons
        {"Aggregate", useAggregate}, {"Auto Shields", useAutoShields}, {"Blizzard", useBlizzard}, {"BootSequence", useBootSequence},
        {"Capacitor", useCapacitor}, {"Chaos", useChaos}, {"Chill", useChill}, {"Consume", useConsume}, {"Darkness", useDarkness},
        {"Defragment", useDefragment}, {"Doom and Gloom", useDoomAndGloom}, {"Double Energy", useDoubleEnergy},
        {"Undo", useEquilibrium}, {"Force Field", useForceField}, {"FTL", useFTL}, {"Fusion", useFusion},
        {"Genetic Algorithm", useGeneticAlgorithm}, {"Glacier", useGlacier}, {"Heatsinks", useHeatsinks},
        {"Hello World", useHelloWorld}, {"Lockon", useLockOn}, {"Loop", useLoop}, {"Melter", useMelter}, {"Recycle", useRecycle},
        {"Reinforced Body", useReinforcedBody}, {"Reprogram", useReprogram}, {"Rip and Tear", useRipAndTear}, {"Scrape", useScrape},
        {"Self Repair", useSelfRepair}, {"Skim", useSkim}, {"Static Discharge", useStaticDischarge}, {"Steam Power", useSteamPower},
        {"Storm", useStorm}, {"Sunder", useSunder}, {"Tempest", useTempest}, {"White Noise", useWhiteNoise},
        // rares
        {"All For One", useAllForOne}, {"Amplify", useAmplify}, {"Biased Cognition", useBiasedCognition}, {"Buffer", useBuffer},
        {"Core Surge", useCoreSurge}, {"Creative AI", useCreativeAI}, {"Echo Form", useEchoForm}, {"Electrodynamics", useElectrodynamics},
        {"Fission", useFission}, {"Hyperbeam", useHyperbeam}, {"Machine Learning", useMachineLearning}, {"Meteor Strike", useMeteorStrike},
        {"Multi-Cast", useMultiCast}, {"Rainbow", useRainbow}, {"Reboot", useReboot}, {"Seek", useSeek}, {"Thunder Strike", useThunderStrike},
    };
    for (auto& u : uses) if (findCardDef(u.id)) registerCardUse(u.id, u.fn);
    CardHooks st; st.preCalc = stackPre; registerCardHooks("Stack", st);
    CardHooks ge; ge.goldGlow = goForTheEyesGlow; registerCardHooks("Go for the Eyes", ge);
    CardHooks bz; bz.preCalc = blizzardPre; registerCardHooks("Blizzard", bz);
    CardHooks ts; ts.preCalc = thunderPre; registerCardHooks("Thunder Strike", ts);
    CardHooks ga; ga.preCalc = geneticPre; registerCardHooks("Genetic Algorithm", ga);
    CardHooks ft; ft.goldGlow = ftlGlow; registerCardHooks("FTL", ft);
    CardHooks ff; ff.triggerOnCardPlayed = forceFieldPlayed; ff.onMake = forceFieldMake; registerCardHooks("Force Field", ff);
}
const char* const kBlueCardIds[] = {"Strike_B", "Defend_B", "Zap", "Dualcast", "Ball Lightning", "Barrage", "Beam Cell",
    "Gash", "Cold Snap", "Compile Driver", "Conserve Battery", "Coolheaded", "Go for the Eyes", "Hologram", "Leap", "Rebound",
    "Redo", "Stack", "Steam", "Streamline", "Sweeping Beam", "Turbo",
    "Aggregate", "Auto Shields", "Blizzard", "BootSequence", "Capacitor", "Chaos", "Chill", "Consume", "Darkness", "Defragment",
    "Doom and Gloom", "Double Energy", "Undo", "Force Field", "FTL", "Fusion", "Genetic Algorithm", "Glacier", "Heatsinks",
    "Hello World", "Lockon", "Loop", "Melter", "Recycle", "Reinforced Body", "Reprogram", "Rip and Tear", "Scrape", "Self Repair",
    "Skim", "Static Discharge", "Steam Power", "Storm", "Sunder", "Tempest", "White Noise",
    "All For One", "Amplify", "Biased Cognition", "Buffer", "Core Surge", "Creative AI", "Echo Form", "Electrodynamics", "Fission",
    "Hyperbeam", "Machine Learning", "Meteor Strike", "Multi-Cast", "Rainbow", "Reboot", "Seek", "Thunder Strike"};
const int kBlueCardIdCount = sizeof kBlueCardIds / sizeof *kBlueCardIds;

} // namespace sts
