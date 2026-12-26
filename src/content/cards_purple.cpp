// The Watcher's cards' use(), following cards/purple/* (batch 1: the starters and the commons; batch 2: the uncommons
// and rares, with their powers), her tokens (cards/tempCards) and the option cards (cards/optionCards). Numbers come from the card table; the stances, Scry and Mantra are
// src/core/stance.cpp. VFXActions keep the original's order and durations; the effects are drawn by the UI.
#include "core/lang.h"
#include "core/unlocks.h"
#include "content/content.h"
#include "core/rewards.h"
#include <algorithm>
#include <cstring>

namespace sts {

namespace {
using AE = AttackEffect;
DamageInfo hit(Combat& c, const Card& card) { return DamageInfo(&c.player, card.damage, card.damageTypeForTurn); }
void dmg(Combat& c, Card& card, Monster* m, AE fx) { c.addToBottom(damageAction(m, hit(c, card), fx)); }
void block(Combat& c, Card& card) { c.addToBottom(gainBlockAction(&c.player, &c.player, card.block)); }
void stance(Combat& c, Stance s) { c.addToBottom(changeStanceAction(s)); }
// the card played before this one (cardsPlayedThisCombat's second-to-last, read when the action runs)
bool previousWas(const Combat& c, CardType t) {
    const size_t n = c.cardsPlayedThisCombat.size();
    return n >= 2 && c.cardsPlayedThisCombat[n - 2]->type == t;
}
// triggerOnGlowCheck: the last card played (the glow is read before this one is played)
bool lastWas(const Combat& c, CardType t) { return !c.cardsPlayedThisCombat.empty() && c.cardsPlayedThisCombat.back()->type == t; }
// NotStanceCheckAction("Neutral", VFXAction(EmptyStanceEffect, 0.1)), then ChangeStanceAction("Neutral")
void leaveStance(Combat& c) {
    c.addToBottom(lambdaAction([](Combat& cc) {
        if (cc.stance != Stance::Neutral) cc.addToBottom(vfxAction(&cc.player, Vfx::EmptyStance, 0.1f));
    }));
    stance(c, Stance::Neutral);
}

void useStrike(Combat& c, Card& card, Monster* m) { dmg(c, card, m, AE::BluntLight); }
void useDefend(Combat& c, Card& card, Monster*) { block(c, card); }
void useEruption(Combat& c, Card& card, Monster* m) { dmg(c, card, m, AE::Fire); stance(c, Stance::Wrath); }
void useVigilance(Combat& c, Card& card, Monster*) { block(c, card); stance(c, Stance::Calm); }

// ---- commons
void useBowlingBash(Combat& c, Card& card, Monster* m) {
    int count = 0;
    for (auto& m2 : c.monsters) if (!m2->isDeadOrEscaped()) { count++; dmg(c, card, m, AE::BluntHeavy); }
    if (count >= 3) c.addToBottom(sfxAction("ATTACK_BOWLING"));
}
void useConsecrate(Combat& c, Card& card, Monster*) {
    c.addToBottom(sfxAction("ATTACK_HEAVY"));
    c.addToBottom(vfxAction(&c.player, Vfx::Cleave, 0.1f));
    c.addToBottom(damageAllEnemiesAction(&c.player, card.multiDamage, card.damageTypeForTurn, AE::None));
}
void useCrescendo(Combat& c, Card&, Monster*) { stance(c, Stance::Wrath); }
void useTranquility(Combat& c, Card&, Monster*) { stance(c, Stance::Calm); }
void useCrushJoints(Combat& c, Card& card, Monster* m) {
    dmg(c, card, m, AE::BluntHeavy);
    const int n = card.magicNumber;
    c.addToBottom(lambdaAction([m, n](Combat& cc) {            // CrushJointsAction
        if (previousWas(cc, CardType::Skill)) cc.addToTop(applyPowerAction(cc, m, &cc.player, makeVulnerable(cc, m, n, false), n));
    }));
}
void useCutThroughFate(Combat& c, Card& card, Monster* m) {
    dmg(c, card, m, AE::SlashDiagonal);
    c.addToBottom(scryAction(card.magicNumber));
    c.addToBottom(drawCardAction(c, 1));
}
void useEmptyBody(Combat& c, Card& card, Monster*) { block(c, card); leaveStance(c); }
void useEmptyFist(Combat& c, Card& card, Monster* m) { dmg(c, card, m, AE::BluntLight); leaveStance(c); }
void useEvaluate(Combat& c, Card& card, Monster*) {
    block(c, card);
    c.addToBottom(makeTempCardInDrawPileAction(findCardDef("Insight"), 1, true));
}
void useFlurryOfBlows(Combat& c, Card& card, Monster* m) { dmg(c, card, m, AE::BluntHeavy); }
void flurryStance(Combat& c, Card& k) { c.addToBottom(discardToHandAction(&k)); }
void useFlyingSleeves(Combat& c, Card& card, Monster* m) {
    for (int i = 0; i < 2; i++) {
        if (m) {
            c.addToBottom(sfxAction(i ? "ATTACK_WHIFF_1" : "ATTACK_WHIFF_2", i ? 0.2f : 0.3f));
            c.addToBottom(sfxAction("ATTACK_FAST", 0.2f));
            c.addToBottom(vfxAction(m, Vfx::SleevesSlash, 0.0f, i));
        }
        dmg(c, card, m, AE::None);
    }
}
void useFollowUp(Combat& c, Card& card, Monster* m) {
    dmg(c, card, m, AE::BluntHeavy);
    c.addToBottom(lambdaAction([](Combat& cc) {                // FollowUpAction
        if (!previousWas(cc, CardType::Attack)) return;
        cc.addToTop(gainEnergyAction(1));
        cc.addToTop(vfxAction(&cc.player, Vfx::Miracle, 0.3f, 1));
    }));
}
// Halt.applyPowers: magicNumber is the block it would have with 6 (10 upgraded) more base
void haltPost(Combat& c, Card& k) {
    const int extra = 6 + k.timesUpgraded * 4;
    k.baseBlock += extra; k.baseMagicNumber = k.baseBlock;
    k.applyPowersToBlock(c);
    k.magicNumber = k.block;
    k.baseBlock -= extra;
    k.applyPowersToBlock(c);
}
void useHalt(Combat& c, Card& card, Monster*) {
    card.applyPowers(c);
    const int b = card.block, more = card.magicNumber;
    c.addToBottom(lambdaAction([b, more](Combat& cc) {         // HaltAction
        cc.addToTop(gainBlockAction(&cc.player, &cc.player, cc.stance == Stance::Wrath ? b + more : b));
    }));
}
void useJustLucky(Combat& c, Card& card, Monster* m) {
    c.addToBottom(scryAction(card.magicNumber));
    c.addToBottom(vfxAction(m, Vfx::FlickCoin, 0.3f));
    block(c, card);
    dmg(c, card, m, AE::None);
}
void usePressurePoints(Combat& c, Card& card, Monster* m) {
    if (m) c.addToBottom(vfxAction(m, Vfx::PressurePoint, 0.0f));
    c.addToBottom(applyPowerAction(c, m, &c.player, makeMark(m, card.magicNumber), card.magicNumber));
    Card* k = &card;
    c.addToBottom(lambdaAction([k](Combat& cc) {               // TriggerMarksAction
        for (auto& mo : cc.monsters) for (size_t i = 0; i < mo->powers.size(); i++) mo->powers[i]->triggerMarks(cc, *k);
    }));
}
void useProstrate(Combat& c, Card& card, Monster*) {
    c.addToBottom(applyPowerAction(c, &c.player, &c.player, makeMantra(c, &c.player, card.magicNumber), card.magicNumber));
    block(c, card);
}
void useProtect(Combat& c, Card& card, Monster*) { block(c, card); }
void useSashWhip(Combat& c, Card& card, Monster* m) {
    dmg(c, card, m, AE::BluntHeavy);
    const int n = card.magicNumber;
    c.addToBottom(lambdaAction([m, n](Combat& cc) {            // HeadStompAction
        if (previousWas(cc, CardType::Attack)) cc.addToTop(applyPowerAction(cc, m, &cc.player, makeWeak(m, n, false), n));
    }));
}
void useThirdEye(Combat& c, Card& card, Monster*) {
    c.addToBottom(vfxAction(&c.player, Vfx::ThirdEye, 0.0f));
    block(c, card);
    c.addToBottom(scryAction(card.magicNumber));
}

// ---- the tokens
void useMiracle(Combat& c, Card& card, Monster*) {
    c.addToBottom(vfxAction(&c.player, Vfx::BorderFlashGoldenrod, 0.0f));
    c.addToBottom(vfxAction(&c.player, Vfx::Miracle, 0.0f));
    c.addToBottom(gainEnergyAction(card.upgraded ? 2 : 1));
}
void useInsight(Combat& c, Card& card, Monster*) {
    c.addToBottom(vfxAction(&c.player, Vfx::LightBulb, 0.2f));
    c.addToBottom(drawCardAction(c, card.magicNumber));
}

// ---- batch 2: her powers (powers/watcher/*) ----
struct PurplePower : Power {
    PurplePower(const char* pid, Creature* o, int a, PowerType t = PowerType::Buff) { id = pid; owner = o; amount = a; type = t; }
    void flashIt(Combat& c) { powerFlash(c, *this); }
};
struct BattleHymnPower : PurplePower {
    BattleHymnPower(Creature* o, int a) : PurplePower("BattleHymn", o, a) {}
    void atStartOfTurn(Combat& c) override {
        if (c.areMonstersBasicallyDead()) return;
        flashIt(c); c.addToBottom(makeTempCardInHandAction(findCardDef("Smite"), amount));
    }
};
struct BlockReturnPower : PurplePower {                         // Talk to the Hand: block for every attack that lands on it
    BlockReturnPower(Creature* o, int a) : PurplePower("BlockReturnPower", o, a, PowerType::Debuff) {}
    int onAttacked(Combat& c, DamageInfo& info, int d) override {
        if (info.type != DamageType::Thorns && info.type != DamageType::HpLoss && info.owner && info.owner != owner) {
            flashIt(c); c.addToTop(gainBlockAction(&c.player, nullptr, amount));
        }
        return d;
    }
};
struct CollectPower : PurplePower {
    CollectPower(Creature* o, int a) : PurplePower("Collect", o, std::min(a, 999)) { isTurnBased = true; }
    void stackPower(Combat&, int n) override { amount = std::min(amount + n, 999); }
    void onEnergyRecharge(Combat& c) override {
        flashIt(c);
        c.addToBottom(makeTempCardInHandAction(findCardDef("Miracle"), 1, true));
        if (amount <= 1) c.addToBottom(removeSpecificPowerAction(owner, owner, "Collect"));
        else c.addToBottom(reducePowerAction(owner, owner, "Collect", 1));
    }
};
struct DevaPower : PurplePower {                                // misc: energyGainAmount, what the next recharge gives
    explicit DevaPower(Creature* o, int = 1) : PurplePower("DevaForm", o, 1) { misc = 1; }
    void stackPower(Combat& c, int n) override { Power::stackPower(c, n); misc++; }
    void onEnergyRecharge(Combat& c) override { flashIt(c); c.energy += misc; misc += amount; }
};
struct DevotionPower : PurplePower {
    DevotionPower(Creature* o, int a) : PurplePower("DevotionPower", o, a) {}
    void atStartOfTurnPostDraw(Combat& c) override {
        flashIt(c);
        if (!c.player.hasPower("Mantra") && amount >= 10) c.addToBottom(changeStanceAction(Stance::Divinity));
        else c.addToBottom(applyPowerAction(c, owner, owner, makeMantra(c, owner, amount), amount));
    }
};
struct EndTurnDeathPower : PurplePower {
    explicit EndTurnDeathPower(Creature* o, int = -1) : PurplePower("EndTurnDeath", o, -1) {}
    void atStartOfTurn(Combat& c) override {
        flashIt(c);
        c.addToBottom(vfxAction(owner, Vfx::Lightning, 0.0f));
        c.addToBottom(loseHpAction(owner, owner, 99999));
        c.addToBottom(removeSpecificPowerAction(owner, owner, "EndTurnDeath"));
    }
};
struct EnergyDownPower : PurplePower {
    EnergyDownPower(Creature* o, int a) : PurplePower("EnergyDownPower", o, a, PowerType::Debuff) {}
    void atStartOfTurn(Combat& c) override {
        const int n = amount;
        c.addToBottom(lambdaAction([n](Combat& cc) { cc.energy = std::max(0, cc.energy - n); }, ActionType::Energy));   // LoseEnergyAction
        flashIt(c);
    }
};
struct EstablishmentPower : PurplePower {
    EstablishmentPower(Creature* o, int a) : PurplePower("EstablishmentPower", o, a) { priority = 25; }
    void atEndOfTurn(Combat& c, bool) override {
        flashIt(c); const int n = amount;
        c.addToBottom(lambdaAction([n](Combat& cc) {            // EstablishmentPowerAction: the cards that will stay
            for (Card* k : cc.hand) if (k->retain || (k->flags & CF_RETAIN)) modifyCostForCombat(*k, -n);
        }));
    }
};
struct ForesightPower : PurplePower {
    ForesightPower(Creature* o, int a) : PurplePower("WireheadingPower", o, a) {}
    void atStartOfTurn(Combat& c) override {
        if (c.drawPile.empty()) c.addToTop(emptyDeckShuffleAction());
        flashIt(c); c.addToBottom(scryAction(amount));
    }
};
struct FreeAttackPower : PurplePower {                          // Card::freeToPlay reads it
    FreeAttackPower(Creature* o, int a) : PurplePower("FreeAttackPower", o, a) {}
    void onUseCard(Combat& c, Card& k) override {
        if (k.type != CardType::Attack || (k.flags & CF_PURGE_ON_USE) || amount <= 0) return;
        flashIt(c);
        if (--amount == 0) c.addToTop(removeSpecificPowerAction(owner, owner, "FreeAttackPower"));
    }
};
struct LikeWaterPower : PurplePower {
    LikeWaterPower(Creature* o, int a) : PurplePower("LikeWaterPower", o, a) {}
    void stackPower(Combat&, int n) override { amount = std::min(amount + n, 999); }
    void atEndOfTurnPreEndTurnCards(Combat& c, bool isPlayer) override {
        if (isPlayer && c.stance == Stance::Calm) { flashIt(c); c.addToBottom(gainBlockAction(owner, owner, amount)); }
    }
};
struct MasterRealityPower : PurplePower {                       // masterReality() reads it
    explicit MasterRealityPower(Creature* o, int = -1) : PurplePower("MasterRealityPower", o, -1) {}
};
struct MentalFortressPower : PurplePower {
    MentalFortressPower(Creature* o, int a) : PurplePower("Controlled", o, a) {}
    void onChangeStance(Combat& c, Stance, Stance) override { flashIt(c); c.addToBottom(gainBlockAction(owner, owner, amount)); }
};
struct NirvanaPower : PurplePower {
    NirvanaPower(Creature* o, int a) : PurplePower("Nirvana", o, a) {}
    void onScry(Combat& c) override { flashIt(c); c.addToBottom(gainBlockAction(owner, nullptr, amount)); }
};
struct OmegaPower : PurplePower {
    OmegaPower(Creature* o, int a) : PurplePower("OmegaPower", o, a) {}
    void atEndOfTurn(Combat& c, bool isPlayer) override {
        if (!isPlayer) return;
        flashIt(c);
        for (auto& m : c.monsters) if (!m->isDeadOrEscaped()) c.addToBottom(vfxAction(m.get(), Vfx::OmegaFlash, 0.2f));
        c.addToBottom(damageAllEnemiesAction(nullptr, std::vector<int>(c.monsters.size(), amount), DamageType::Thorns, AE::Fire));
    }
};
struct RushdownPower : PurplePower {
    RushdownPower(Creature* o, int a) : PurplePower("Adaptation", o, a) {}
    void onChangeStance(Combat& c, Stance, Stance now) override {
        if (now == Stance::Wrath) { flashIt(c); c.addToBottom(drawCardAction(c, amount)); }
    }
};
struct StudyPower : PurplePower {
    StudyPower(Creature* o, int a) : PurplePower("Study", o, a) {}
    void atEndOfTurn(Combat& c, bool) override { c.addToBottom(makeTempCardInDrawPileAction(findCardDef("Insight"), amount, true)); }
};
struct WaveOfTheHandPower : PurplePower {
    WaveOfTheHandPower(Creature* o, int a) : PurplePower("WaveOfTheHandPower", o, a) {}
    void onGainedBlock(Combat& c, float b) override {
        if (b <= 0.0f) return;
        flashIt(c);
        for (auto& m : c.monsters) c.addToBottom(applyPowerAction(c, m.get(), &c.player, makeWeak(m.get(), amount, false), amount));
    }
    void atEndOfRound(Combat& c) override { c.addToBottom(removeSpecificPowerAction(owner, owner, "WaveOfTheHandPower")); }
};
struct WrathNextTurnPower : PurplePower {
    explicit WrathNextTurnPower(Creature* o, int = -1) : PurplePower("WrathNextTurnPower", o, -1) {}
    void atStartOfTurn(Combat& c) override {
        c.addToBottom(changeStanceAction(Stance::Wrath));
        c.addToBottom(removeSpecificPowerAction(owner, owner, "WrathNextTurnPower"));
    }
};
template <class P> void self(Combat& c, int n) { c.addToBottom(applyPowerAction(c, &c.player, &c.player, std::make_unique<P>(&c.player, n), n)); }
void mantra(Combat& c, int n) { c.addToBottom(applyPowerAction(c, &c.player, &c.player, makeMantra(c, &c.player, n), n)); }
void intoDraw(Combat& c, const char* id) { c.addToBottom(makeTempCardInDrawPileAction(findCardDef(id), 1, true)); }
void intoHand(Combat& c, const char* id) { c.addToBottom(makeTempCardInHandAction(findCardDef(id), 1)); }
void endTheTurn(Combat& c) { c.addToBottom(lambdaAction([](Combat& cc) { cc.endTurnEarly(); })); }   // PressEndTurnButtonAction
enum : int { kGold = 0xFFD700, kViolet = 0xEE82EE, kChartreuse = 0x7FFF00, kFirebrick = 0xB22222 };

// ---- uncommons
void useBattleHymn(Combat& c, Card& k, Monster*) { self<BattleHymnPower>(c, k.magicNumber); }
void useCarveReality(Combat& c, Card& k, Monster* m) { dmg(c, k, m, AE::SlashHeavy); intoHand(c, "Smite"); }
int xEffect(Combat& c, int energyOnUse) {
    int effect = energyOnUse != -1 ? energyOnUse : c.energy;
    if (int cx = c.relicSlot("Chemical X"); cx >= 0) { effect += 2; c.log(CombatEvent::RelicFlash, &c.player, cx); }
    return effect;
}
void useCollect(Combat& c, Card& card, Monster*) {
    const bool up = card.upgraded, free = card.freeToPlayOnce; const int onUse = card.energyOnUse;
    c.addToBottom(lambdaAction([up, free, onUse](Combat& cc) {   // CollectAction
        const int n = xEffect(cc, onUse) + (up ? 1 : 0);
        if (n <= 0) return;
        self<CollectPower>(cc, n);
        if (!free) cc.energy = 0;
    }));
}
void useConclude(Combat& c, Card& k, Monster* m) { useConsecrate(c, k, m); endTheTurn(c); }
void useDeceiveReality(Combat& c, Card& k, Monster*) { block(c, k); intoHand(c, "Safety"); }
void useEmptyMind(Combat& c, Card& k, Monster*) { c.addToBottom(drawCardAction(c, k.magicNumber)); leaveStance(c); }
void useFasting(Combat& c, Card& k, Monster*) {
    Player* p = &c.player; const int n = k.magicNumber;
    c.addToBottom(vfxAction(p, Vfx::Fasting, 0.0f));
    c.addToBottom(applyPowerAction(c, p, p, makeStrength(p, n), n));
    c.addToBottom(applyPowerAction(c, p, p, makeDexterity(p, n), n));
    self<EnergyDownPower>(c, 1);
}
void useFearNoEvil(Combat& c, Card& k, Monster* m) {
    const DamageInfo in = hit(c, k);
    c.addToBottom(lambdaAction([m, in](Combat& cc) {            // FearNoEvilAction
        if (m && (m->intent == Intent::Attack || m->intent == Intent::AttackBuff || m->intent == Intent::AttackDebuff || m->intent == Intent::AttackDefend))
            cc.addToTop(changeStanceAction(Stance::Calm));
        cc.addToTop(damageAction(m, in, AE::SlashHeavy));
    }));
}
// ForeignInfluenceAction: three different Attacks of any colour (CardLibrary.getAnyColorCard), one into the hand
struct ForeignInfluenceAction : Action {
    bool up, opened = false; std::vector<Card*> offer;
    explicit ForeignInfluenceAction(bool u) : up(u) { actionType = ActionType::CardManipulation; }
    static const CardDef* anyAttack(Combat& c, CardRarity r) {
        return anyColorCard(c.rng->cardRandomRng, c.cardRng ? *c.cardRng : c.rng->cardRandomRng, r, true);
    }
    void update(Combat& c) override {
        if (!opened) {
            opened = true;
            std::vector<const CardDef*> got;
            while (got.size() != 3) {
                const int roll = c.rng->cardRandomRng.random((int32_t)99);
                const CardDef* d = anyAttack(c, roll < 55 ? CardRarity::Common : roll < 85 ? CardRarity::Uncommon : CardRarity::Rare);
                if (std::find(got.begin(), got.end(), d) == got.end()) got.push_back(d);
            }
            for (const CardDef* d : got) offer.push_back(c.makeCard(d));
            c.choice = Combat::Choice(); c.choice.open = true; c.choice.from = offer; c.choice.need = 1;
            c.choice.tip = tr("Choose a Card"); c.choice.canCancel = true;
            return;
        }
        std::vector<Card*> picks; if (!takePicks(c, picks)) return;
        isDone = true;
        if (picks.empty()) return;
        Card* k = c.makeStatEquivalentCopy(*picks[0]);
        if (up) k->setCostForTurn(0);
        masterReality(c, k);
        if (c.hand.size() < 10) addCardToHand(c, k);
        else { c.discardPile.push_back(k); c.log(CombatEvent::CardCreated, &c.player, (int)k->uuid, k->def->id, nullptr, 2); }
    }
};
void useForeignInfluence(Combat& c, Card& k, Monster*) { c.addToBottom(std::make_unique<ForeignInfluenceAction>(k.upgraded)); }
void useForesight(Combat& c, Card& k, Monster*) {
    c.addToBottom(vfxAction(&c.player, Vfx::BorderFlash, 0.0f, kViolet));
    c.addToBottom(vfxAction(&c.player, Vfx::GiantEye, 0.0f));
    self<ForesightPower>(c, k.magicNumber);
}
void useIndignation(Combat& c, Card& k, Monster*) {
    const int n = k.magicNumber;
    c.addToBottom(lambdaAction([n](Combat& cc) {                // IndignationAction
        if (cc.stance != Stance::Wrath) { stance(cc, Stance::Wrath); return; }
        for (auto& m : cc.monsters) cc.addToBottom(applyPowerAction(cc, m.get(), &cc.player, makeVulnerable(cc, m.get(), n, false), n));
    }));
}
void useInnerPeace(Combat& c, Card& k, Monster*) {
    const int n = k.magicNumber;
    c.addToBottom(lambdaAction([n](Combat& cc) {                // InnerPeaceAction
        if (cc.stance == Stance::Calm) cc.addToTop(drawCardAction(cc, n)); else cc.addToTop(changeStanceAction(Stance::Calm));
    }));
}
void useLikeWater(Combat& c, Card& k, Monster*) { self<LikeWaterPower>(c, k.magicNumber); }
struct MeditateAction : Action {                                // cards back from the discard pile, kept this turn
    bool opened = false;
    explicit MeditateAction(int n) { amount = n; actionType = ActionType::CardManipulation; }
    static void back(Combat& c, Card* k) {
        if (c.hand.size() >= 10) return;
        auto it = std::find(c.discardPile.begin(), c.discardPile.end(), k); if (it == c.discardPile.end()) return;
        c.discardPile.erase(it); c.hand.push_back(k); k->retain = true; k->applyPowers(c);
        c.log(CombatEvent::ToHand, &c.player, (int)k->uuid);
    }
    void update(Combat& c) override {
        if (opened) { std::vector<Card*> p; if (!takePicks(c, p)) return; for (Card* k : p) back(c, k); isDone = true; return; }
        isDone = true;
        if (c.discardPile.empty() || amount <= 0) return;
        if ((int)c.discardPile.size() <= amount) { std::vector<Card*> all = c.discardPile; for (Card* k : all) { k->retain = true; back(c, k); } return; }
        c.choice = Combat::Choice(); c.choice.open = true; c.choice.from = c.discardPile; c.choice.need = amount;
        c.choice.tip = amount == 1 ? "@BetterToHand0" : "@BetterToHandN";
        opened = true; isDone = false;
    }
};
void useMeditate(Combat& c, Card& k, Monster*) {
    c.addToBottom(std::make_unique<MeditateAction>(k.magicNumber)); stance(c, Stance::Calm); endTheTurn(c);
}
void useMentalFortress(Combat& c, Card& k, Monster*) { self<MentalFortressPower>(c, k.magicNumber); }
void useNirvana(Combat& c, Card& k, Monster*) { self<NirvanaPower>(c, k.magicNumber); }
void usePerseverance(Combat& c, Card& k, Monster*) { block(c, k); }
void usePray(Combat& c, Card& k, Monster*) { mantra(c, k.magicNumber); intoDraw(c, "Insight"); }
void useReachHeaven(Combat& c, Card& k, Monster* m) { dmg(c, k, m, AE::SlashHeavy); intoDraw(c, "ThroughViolence"); }
void useRushdown(Combat& c, Card& k, Monster*) { self<RushdownPower>(c, k.magicNumber); }
void useSanctity(Combat& c, Card& k, Monster*) {
    block(c, k); const int n = k.magicNumber;
    c.addToBottom(lambdaAction([n](Combat& cc) {                // SanctityAction
        if (!previousWas(cc, CardType::Skill)) return;
        cc.addToTop(drawCardAction(cc, n));
        cc.addToTop(vfxAction(&cc.player, Vfx::Sanctity, 0.0f));
        cc.addToTop(sfxAction("HEAL_1"));
        cc.addToTop(vfxAction(&cc.player, Vfx::BorderFlash, 0.1f, kGold));
    }));
}
void useSandsOfTime(Combat& c, Card& k, Monster* m) { dmg(c, k, m, AE::Smash); }
void useSignatureMove(Combat& c, Card& k, Monster* m) { if (m) c.addToBottom(vfxAction(m, Vfx::Clash, 0.1f)); dmg(c, k, m, AE::None); }
bool onlyAttack(const Combat& c, const Card& self) {
    for (const Card* k : c.hand) if (k->type == CardType::Attack && k != &self) return false;
    return true;
}
bool signatureCanUse(Combat& c, const Card& k) { return onlyAttack(c, k); }
void useSimmeringFury(Combat& c, Card& k, Monster*) {
    self<WrathNextTurnPower>(c, -1);
    c.addToBottom(applyPowerAction(c, &c.player, &c.player, makeDrawCardNextTurn(&c.player, k.magicNumber), k.magicNumber));
}
void useStudy(Combat& c, Card& k, Monster*) { self<StudyPower>(c, k.magicNumber); }
void useSwivel(Combat& c, Card& k, Monster*) { block(c, k); self<FreeAttackPower>(c, 1); }
void useTalkToTheHand(Combat& c, Card& k, Monster* m) {
    dmg(c, k, m, AE::BluntHeavy);
    c.addToBottom(applyPowerAction(c, m, &c.player, std::make_unique<BlockReturnPower>(m, k.magicNumber), k.magicNumber));
}
void useTantrum(Combat& c, Card& k, Monster* m) {
    for (int i = 0; i < k.magicNumber; i++) dmg(c, k, m, AE::BluntLight);
    stance(c, Stance::Wrath);
}
void useWallop(Combat& c, Card& k, Monster* m) {
    DamageInfo in = hit(c, k);
    c.addToBottom(lambdaAction([m, in](Combat& cc) mutable {    // WallopAction: block for the damage that got through
        if (!m || cc.player.isDying || m->isDeadOrEscaped()) return;
        cc.log(CombatEvent::AttackFx, m, (int)AE::BluntHeavy, {}, &cc.player);
        m->damage(cc, in);
        if (m->lastDamageTaken > 0) {
            cc.addToTop(gainBlockAction(&cc.player, nullptr, m->lastDamageTaken));
            cc.addToTop(vfxAction(m, Vfx::Wallop, 0.0f, m->lastDamageTaken));
        }
        if (cc.areMonstersBasicallyDead()) cc.clearPostCombatActions();
        else cc.addToTop(vfxAction(nullptr, Vfx::Wait, 0.1f));
    }, ActionType::Damage));
}
void useWaveOfTheHand(Combat& c, Card& k, Monster*) { self<WaveOfTheHandPower>(c, k.magicNumber); }
void useWheelKick(Combat& c, Card& k, Monster* m) { dmg(c, k, m, AE::BluntHeavy); c.addToBottom(drawCardAction(c, k.magicNumber)); }
void useWorship(Combat& c, Card& k, Monster*) { mantra(c, k.magicNumber); }
void useWreathOfFlame(Combat& c, Card& k, Monster*) {
    c.addToBottom(vfxAction(&c.player, Vfx::FlameBarrier, 0.5f));
    c.addToBottom(applyPowerAction(c, &c.player, &c.player, makeRedPower("Vigor", &c.player, k.magicNumber), k.magicNumber));
}

// ---- rares
void useAlpha(Combat& c, Card&, Monster*) { intoDraw(c, "Beta"); }
void useBlasphemy(Combat& c, Card&, Monster*) { stance(c, Stance::Divinity); self<EndTurnDeathPower>(c, -1); }
void useBrilliance(Combat& c, Card& k, Monster* m) { k.calculateCardDamage(c, m); dmg(c, k, m, AE::Fire); }
void brilliancePre(Combat& c, Card& k) { k.baseMagicNumber = c.mantraGained; k.baseDamage += k.baseMagicNumber; }   // applyPowers' way round
void brilliancePost(Combat&, Card& k) { k.baseDamage -= k.baseMagicNumber; }
void useConjureBlade(Combat& c, Card& card, Monster*) {
    const bool free = card.freeToPlayOnce; const int onUse = card.energyOnUse + (card.upgraded ? 1 : 0);
    c.addToBottom(lambdaAction([free, onUse](Combat& cc) {      // ConjureBladeAction: Expunger.setX
        Card* k = cc.makeCard(findCardDef("Expunger"));
        k->magicNumber = k->baseMagicNumber = xEffect(cc, onUse);
        cc.addToBottom(makeCopyInDrawPileAction(*k));
        if (!free) cc.energy = 0;
    }));
}
void useNothing(Combat&, Card&, Monster*) {}
bool never(Combat&, const Card&) { return false; }
void deusExMachinaDrawn(Combat& c, Card& k) {
    c.addToTop(makeTempCardInHandAction(findCardDef("Miracle"), k.magicNumber));
    c.addToTop(exhaustSpecificCardAction(&k));
}
void useDevaForm(Combat& c, Card&, Monster*) { self<DevaPower>(c, 1); }
void useDevotion(Combat& c, Card& k, Monster*) {
    c.addToBottom(sfxActionAdjust("HEAL_2", -0.4f));
    c.addToBottom(vfxAction(&c.player, Vfx::Devotion, 0.8f));
    self<DevotionPower>(c, k.magicNumber);
}
void useEstablishment(Combat& c, Card& k, Monster*) { self<EstablishmentPower>(c, k.magicNumber); }
void useJudgement(Combat& c, Card& k, Monster* m) {
    if (m) {
        c.addToBottom(vfxAction(m, Vfx::WeightyImpactGold, 0.0f));
        c.addToBottom(vfxAction(nullptr, Vfx::Wait, 0.8f));
        c.addToBottom(vfxAction(m, Vfx::GiantText, 0.0f));
    }
    const int cutoff = k.magicNumber;
    c.addToBottom(lambdaAction([m, cutoff](Combat& cc) {        // JudgementAction, InstantKillAction
        if (!m || m->currentHealth > cutoff) return;
        cc.addToTop(lambdaAction([m](Combat& c2) {
            m->currentHealth = 0;
            DamageInfo in(nullptr, 0, DamageType::HpLoss); m->damage(c2, in);
        }));
    }));
}
void useLessonLearned(Combat& c, Card& k, Monster* m) {
    DamageInfo in = hit(c, k);
    c.addToBottom(lambdaAction([m, in](Combat& cc) mutable {    // LessonLearnedAction: a kill upgrades a card of the deck
        if (!m) return;
        cc.log(CombatEvent::AttackFx, m, (int)AE::None, {}, &cc.player);
        m->damage(cc, in);
        int got = -1;
        if ((m->isDying || m->currentHealth <= 0) && !m->halfDead && !m->hasPower("Minion")) {
            std::vector<int> can;
            for (int i = 0; i < (int)cc.masterDeck.size(); i++) {
                const CardDef* d = cc.masterDeck[i]->def;
                if (d->type == CardType::Curse || d->type == CardType::Status) continue;
                if (!cc.deckUpgraded[i] || !std::strcmp(d->id, "Searing Blow")) can.push_back(i);
            }
            if (!can.empty()) {
                got = can[cc.rng->miscRng.random(0, (int)can.size() - 1)];
                cc.deckUpgraded[got] = true; cc.deckUpgrades.push_back(got);
                cc.log(CombatEvent::DeckUpgrade, &cc.player, got, cc.masterDeck[got]->def->id);
            }
        }
        if (cc.areMonstersBasicallyDead()) cc.clearPostCombatActions();
        if (got >= 0) cc.addToTop(vfxAction(nullptr, Vfx::Wait, 0.5f));
    }, ActionType::Damage));
}
void useMasterReality(Combat& c, Card&, Monster*) { self<MasterRealityPower>(c, -1); }
struct OmniscienceAction : Action {                             // a card from the draw pile, played amount times, exhausted
    bool opened = false;
    explicit OmniscienceAction(int n) { amount = n; actionType = ActionType::CardManipulation; }
    static void queue(Combat& c, Card* k) {                     // NewQueueCardAction(card, true, false, true)
        c.addToBottom(lambdaAction([k](Combat& cc) {
            for (auto& q : cc.cardQueue) if (q.card == k) return;
            CardQueueItem it{k, nullptr, cc.energy, true}; it.randomTarget = true;
            cc.addCardQueueItem(it, false);
        }));
    }
    void update(Combat& c) override {
        if (opened) {
            std::vector<Card*> picks; if (!takePicks(c, picks)) return;
            isDone = true;
            for (Card* k : picks) {
                k->flags |= CF_EXHAUST;
                auto it = std::find(c.drawPile.begin(), c.drawPile.end(), k); if (it != c.drawPile.end()) c.drawPile.erase(it);
                queue(c, k);
                for (int i = 0; i < amount - 1; i++) {
                    Card* tmp = c.makeStatEquivalentCopy(*k); tmp->flags |= CF_PURGE_ON_USE;
                    queue(c, tmp);
                }
            }
            return;
        }
        isDone = true;
        if (c.drawPile.empty()) return;
        std::vector<Card*> tmp = c.drawPile;                    // sortAlphabetically, then the rarest first, Statuses last
        std::stable_sort(tmp.begin(), tmp.end(), [](const Card* a, const Card* b) { return std::strcmp(a->def->id, b->def->id) < 0; });
        std::stable_sort(tmp.begin(), tmp.end(), [](const Card* a, const Card* b) {
            const bool sa = a->type == CardType::Status, sb = b->type == CardType::Status;
            return sa != sb ? sb : (int)a->def->rarity > (int)b->def->rarity; });
        c.choice = Combat::Choice(); c.choice.open = true; c.choice.from = tmp; c.choice.need = 1; c.choice.tip = "@Omniscience";
        opened = true; isDone = false;
    }
};
void useOmniscience(Combat& c, Card& k, Monster*) { c.addToBottom(std::make_unique<OmniscienceAction>(k.magicNumber)); }
void useRagnarok(Combat& c, Card& card, Monster*) {
    Card* k = &card;
    for (int i = 0; i < card.magicNumber; i++) c.addToBottom(lambdaAction([k](Combat& cc) {   // AttackDamageRandomEnemyAction(LIGHTNING)
        Monster* m = cc.randomMonster(cc.rng->cardRandomRng);
        if (!m) return;
        k->calculateCardDamage(cc, m);
        cc.addToTop(damageAction(m, hit(cc, *k), AE::None));
        cc.addToTop(sfxAction("ORB_LIGHTNING_EVOKE", 0.1f));
        cc.addToTop(vfxAction(m, Vfx::Lightning, 0.0f));
    }));
}
void useScrawl(Combat& c, Card&, Monster*) {
    c.addToBottom(lambdaAction([](Combat& cc) {                 // ExpertiseAction(p, 10)
        const int n = 10 - (int)cc.hand.size(); if (n > 0) cc.addToTop(drawCardAction(cc, n));
    }, ActionType::Wait));
}
void spiritShieldPre(Combat& c, Card& k) {
    int n = 0; for (Card* o : c.hand) n += o != &k;
    k.baseBlock = n * k.magicNumber; k.textCount = n;
}
void useSpiritShield(Combat& c, Card& k, Monster*) { k.applyPowers(c); block(c, k); }
void useVault(Combat& c, Card&, Monster*) {
    c.addToBottom(vfxAction(&c.player, Vfx::Whirlwind, 0.0f, 1));
    c.addToBottom(lambdaAction([](Combat& cc) { cc.skipMonsterTurn = true; }));   // SkipEnemiesTurnAction
    endTheTurn(c);
}
void wishPost(Combat&, Card& k) { k.damage = k.baseDamage; k.block = k.baseBlock; }   // Wish.applyPowers: empty
void useWish(Combat& c, Card& k, Monster*) {
    c.addToBottom(chooseOneAction({"BecomeAlmighty", "FameAndFortune", "LiveForever"}, k.upgraded));
}
void retainBlock(Combat& c, Card& k) { k.baseBlock += k.magicNumber; k.applyPowers(c); }        // Perseverance.onRetained
void retainDamage(Combat& c, Card& k) { k.baseDamage += k.magicNumber; k.applyPowers(c); }      // Windmill Strike's
void retainCost(Combat& c, Card& k) { Card* p = &k; c.addToBottom(lambdaAction([p](Combat&) { modifyCostForCombat(*p, -1); })); }   // Sands of Time's
void weaveScry(Combat& c, Card& k) { c.addToBottom(discardToHandAction(&k)); }

// ---- her other tokens
void useSmite(Combat& c, Card& k, Monster* m) { dmg(c, k, m, AE::BluntHeavy); }
void useThroughViolence(Combat& c, Card& k, Monster* m) {
    if (m) c.addToBottom(vfxAction(m, Vfx::ViolentAttack, 0.4f, 1));
    dmg(c, k, m, AE::SlashHeavy);
}
void useExpunger(Combat& c, Card& k, Monster* m) {
    for (int i = 0; i < k.magicNumber; i++) {
        c.addToBottom(lambdaAction([m](Combat& cc) {            // ExpungeVFXAction
            if (!m || m->isDeadOrEscaped()) return;
            cc.addToTop(vfxAction(m, Vfx::ExpungeSlash, 0.0f));
            cc.addToTop(sfxActionAdjust("ATTACK_MAGIC_BEAM_SHORT", 0.7f));
            cc.addToTop(sfxAction("ATTACK_IRON_3", 0.2f));
        }));
        dmg(c, k, m, AE::None);
    }
}
void useBeta(Combat& c, Card&, Monster*) { intoDraw(c, "Omega"); }
void useOmega(Combat& c, Card& k, Monster*) { self<OmegaPower>(c, k.magicNumber); }

// the option cards' onChoseThisOption (cards/optionCards)
void choseOption(Combat& c, const Card& k) {
    const char* id = k.def->id; Player* p = &c.player; const int n = k.magicNumber;
    if (!std::strcmp(id, "Wrath")) stance(c, Stance::Wrath);
    else if (!std::strcmp(id, "Calm")) stance(c, Stance::Calm);
    else if (!std::strcmp(id, "BecomeAlmighty")) {
        c.addToBottom(vfxAction(p, Vfx::BorderLong, 0.0f, kFirebrick));
        c.addToBottom(vfxAction(p, Vfx::Inflame, 1.0f));
        c.addToBottom(applyPowerAction(c, p, p, makeStrength(p, n), n));
    } else if (!std::strcmp(id, "FameAndFortune")) {
        c.log(CombatEvent::Vfx, p, packVfx(Vfx::RainingGold, 0), {}, nullptr, n * 2);   // RainingGoldEffect, SpotlightPlayerEffect
        c.addToBottom(lambdaAction([n](Combat& cc) { gainGold(cc, n, nullptr); }));
    } else if (!std::strcmp(id, "LiveForever")) {
        c.addToBottom(vfxAction(p, Vfx::BorderFlash, 0.0f, kChartreuse));
        c.addToBottom(vfxAction(p, Vfx::Miracle, 1.0f, 2));
        c.addToBottom(applyPowerAction(c, p, p, makeRedPower("Plated Armor", p, n), n));
    }
}
struct ChooseOneAction : Action {
    std::vector<const char*> ids; bool up, opened = false;
    ChooseOneAction(std::vector<const char*> o, bool u) : ids(std::move(o)), up(u) {}
    void update(Combat& c) override {
        if (!opened) {
            opened = true;
            c.choice = Combat::Choice(); c.choice.open = true; c.choice.need = 1; c.choice.tip = tr("Choose a Card");
            for (const char* id : ids) c.choice.from.push_back(c.makeCard(findCardDef(id), up ? 1 : 0));
            return;
        }
        std::vector<Card*> picks; if (!takePicks(c, picks)) return;
        isDone = true;
        for (Card* k : picks) choseOption(c, *k);
    }
};

bool glowAfterSkill(const Combat& c, const Card&) { return lastWas(c, CardType::Skill); }
bool glowAfterAttack(const Combat& c, const Card&) { return lastWas(c, CardType::Attack); }
}

void registerPurpleCards() {
    static const struct { const char* id; CardUseFn fn; } uses[] = {
        {"Strike_P", useStrike}, {"Defend_P", useDefend}, {"Eruption", useEruption}, {"Vigilance", useVigilance},
        {"BowlingBash", useBowlingBash}, {"Consecrate", useConsecrate}, {"Crescendo", useCrescendo},
        {"CrushJoints", useCrushJoints}, {"CutThroughFate", useCutThroughFate}, {"EmptyBody", useEmptyBody},
        {"EmptyFist", useEmptyFist}, {"Evaluate", useEvaluate}, {"FlurryOfBlows", useFlurryOfBlows},
        {"FlyingSleeves", useFlyingSleeves}, {"FollowUp", useFollowUp}, {"Halt", useHalt}, {"JustLucky", useJustLucky},
        {"PathToVictory", usePressurePoints}, {"Prostrate", useProstrate}, {"Protect", useProtect},
        {"SashWhip", useSashWhip}, {"ThirdEye", useThirdEye}, {"ClearTheMind", useTranquility},
        {"Miracle", useMiracle}, {"Insight", useInsight},
        // the uncommons
        {"BattleHymn", useBattleHymn}, {"CarveReality", useCarveReality}, {"Collect", useCollect}, {"Conclude", useConclude},
        {"DeceiveReality", useDeceiveReality}, {"EmptyMind", useEmptyMind}, {"Fasting2", useFasting},
        {"FearNoEvil", useFearNoEvil}, {"ForeignInfluence", useForeignInfluence}, {"Wireheading", useForesight},
        {"Indignation", useIndignation}, {"InnerPeace", useInnerPeace}, {"LikeWater", useLikeWater},
        {"Meditate", useMeditate}, {"MentalFortress", useMentalFortress}, {"Nirvana", useNirvana},
        {"Perseverance", usePerseverance}, {"Pray", usePray}, {"ReachHeaven", useReachHeaven}, {"Adaptation", useRushdown},
        {"Sanctity", useSanctity}, {"SandsOfTime", useSandsOfTime}, {"SignatureMove", useSignatureMove},
        {"Vengeance", useSimmeringFury}, {"Study", useStudy}, {"Swivel", useSwivel}, {"TalkToTheHand", useTalkToTheHand},
        {"Tantrum", useTantrum}, {"Wallop", useWallop}, {"WaveOfTheHand", useWaveOfTheHand}, {"Weave", useStrike},
        {"WheelKick", useWheelKick}, {"WindmillStrike", useStrike}, {"Worship", useWorship}, {"WreathOfFlame", useWreathOfFlame},
        // the rares
        {"Alpha", useAlpha}, {"Blasphemy", useBlasphemy}, {"Brilliance", useBrilliance}, {"ConjureBlade", useConjureBlade},
        {"DeusExMachina", useNothing}, {"DevaForm", useDevaForm}, {"Devotion", useDevotion},
        {"Establishment", useEstablishment}, {"Judgement", useJudgement}, {"LessonLearned", useLessonLearned},
        {"MasterReality", useMasterReality}, {"Omniscience", useOmniscience}, {"Ragnarok", useRagnarok},
        {"Scrawl", useScrawl}, {"SpiritShield", useSpiritShield}, {"Vault", useVault}, {"Wish", useWish},
        // the tokens they make
        {"Smite", useSmite}, {"Safety", useDefend}, {"ThroughViolence", useThroughViolence}, {"Expunger", useExpunger},
        {"Beta", useBeta}, {"Omega", useOmega},
    };
    for (auto& u : uses) if (findCardDef(u.id)) registerCardUse(u.id, u.fn);
    CardHooks cj; cj.goldGlow = glowAfterSkill; registerCardHooks("CrushJoints", cj);
    CardHooks fu; fu.goldGlow = glowAfterAttack; registerCardHooks("FollowUp", fu);
    CardHooks sw; sw.goldGlow = glowAfterAttack; registerCardHooks("SashWhip", sw);
    CardHooks fl; fl.onStanceChange = flurryStance; registerCardHooks("FlurryOfBlows", fl);
    CardHooks ha; ha.postCalc = haltPost; registerCardHooks("Halt", ha);
    CardHooks sa; sa.goldGlow = glowAfterSkill; registerCardHooks("Sanctity", sa);
    CardHooks sm; sm.canUse = signatureCanUse; sm.goldGlow = onlyAttack; registerCardHooks("SignatureMove", sm);
    CardHooks br; br.preCalc = brilliancePre; br.postCalc = brilliancePost; registerCardHooks("Brilliance", br);
    CardHooks de; de.canUse = never; de.triggerWhenDrawn = deusExMachinaDrawn; registerCardHooks("DeusExMachina", de);
    CardHooks ss; ss.preCalc = spiritShieldPre; registerCardHooks("SpiritShield", ss);
    CardHooks wh; wh.postCalc = wishPost; registerCardHooks("Wish", wh);
    CardHooks we; we.triggerOnScry = weaveScry; registerCardHooks("Weave", we);
    CardHooks pe; pe.onRetained = retainBlock; registerCardHooks("Perseverance", pe);
    CardHooks wi; wi.onRetained = retainDamage; registerCardHooks("WindmillStrike", wi);
    CardHooks st; st.onRetained = retainCost; registerCardHooks("SandsOfTime", st);
}
ActionPtr chooseOneAction(std::vector<const char*> options, bool upgraded) { return std::make_unique<ChooseOneAction>(std::move(options), upgraded); }

} // namespace sts
