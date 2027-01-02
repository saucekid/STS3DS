// Relic effects, by Java class, ported from each relic's hooks. A relic missing here is "not ported" (relicPorted):
// it is still drawn from the pools and can be owned, it just does nothing yet. Add a relic by giving it an entry.
#include "modding/relichooks.h"
#include "modding/vm.h"
#include <algorithm>
#include <cstring>
#include "core/lang.h"
#include "core/combat.h"
#include "core/mods.h"
#include "core/relic.h"
#include "core/card.h"
#include "core/rewards.h"
#include "core/character.h"

namespace sts {
namespace {

void flash(Combat& c, int slot) { c.log(CombatEvent::RelicFlash, &c.player, slot); }   // AbstractRelic.flash
void grayscale(Combat& c, int slot) { c.log(CombatEvent::RelicFlash, &c.player, slot, "gray"); }   // used up this fight
// The pulse (AbstractRelic.pulse, flashTimer): beginLongPulse / beginPulse with pulse = true restarts the glow every
// second until stopPulse; "pulsenew" only when it isn't pulsing yet; "pulseon" sets the flag alone (a flash() runs first)
void pulse(Combat& c, int slot, const char* how = "pulse") { c.log(CombatEvent::RelicFlash, &c.player, slot, how); }
void stopPulse(Combat& c, int slot) { pulse(c, slot, "stop"); }

// ---- atBattleStart
void anchor(Combat& c, int slot) {                 // Anchor: 10 block (grayscale for the rest of the fight)
    flash(c, slot);
    c.addToBottom(relicAboveAction(&c.player, slot));
    c.addToBottom(gainBlockAction(&c.player, &c.player, 10));
    grayscale(c, slot);
}
void vajra(Combat& c, int slot) {                  // Vajra: 1 Strength
    flash(c, slot);
    c.addToTop(applyPowerAction(c, &c.player, &c.player, makeStrength(&c.player, 1), 1));
    c.addToTop(relicAboveAction(&c.player, slot));
}
void mutagenicStrength(Combat& c, int slot) {      // Mutagenic Strength: 3 Strength, lost at the turn's end (LoseStrengthPower)
    flash(c, slot);
    c.addToTop(applyPowerAction(c, &c.player, &c.player, makeStrength(&c.player, 3), 3));
    c.addToTop(applyPowerAction(c, &c.player, &c.player, makeRedPower("Flex", &c.player, 3), 3));
    c.addToTop(relicAboveAction(&c.player, slot));
}
void oddlySmoothStone(Combat& c, int slot) {       // Oddly Smooth Stone: 1 Dexterity
    flash(c, slot);
    c.addToTop(applyPowerAction(c, &c.player, &c.player, makeDexterity(&c.player, 1), 1));
    c.addToTop(relicAboveAction(&c.player, slot));
}

// ---- onVictory
void burningBlood(Combat& c, int slot) {           // Burning Blood: heal 6 (its RelicAboveCreatureAction is queued
    flash(c, slot);                                // after the fight, so it shows straight away here)
    c.log(CombatEvent::RelicAbove, &c.player, slot);
    if (c.player.currentHealth > 0) c.player.heal(c, 6);
}

void above(Combat& c, int slot, bool top = false, Creature* who = nullptr) {
    auto a = relicAboveAction(who ? who : &c.player, slot);
    if (top) c.addToTop(std::move(a)); else c.addToBottom(std::move(a));
}
void energy(Combat& c, int n, bool top = false) { if (top) c.addToTop(gainEnergyAction(n)); else c.addToBottom(gainEnergyAction(n)); }
void playerPower(Combat& c, const char* pid, int n, bool top) {
    auto a = applyPowerAction(c, &c.player, &c.player, makeRedPower(pid, &c.player, n), n);
    if (top) c.addToTop(std::move(a)); else c.addToBottom(std::move(a));
}
int& counter(Combat& c, int s) { return c.relicCounter[s]; }
int& state(Combat& c, int s) { return c.relicState[s]; }

// ---- the common relics (relics/*.java)
void akabeko(Combat& c, int s) { flash(c, s); playerPower(c, "Vigor", 8, true); above(c, s, true); }
void bagOfMarbles(Combat& c, int s) {
    flash(c, s);
    for (auto& mo : c.monsters) {
        Monster* m = mo.get();
        c.addToBottom(relicAboveAction(m, s));
        c.addToBottom(applyPowerAction(c, m, &c.player, makeVulnerable(c, m, 1, false), 1));
    }
}
void redMask(Combat& c, int s) {                     // Red Mask: 1 Weak on every enemy
    flash(c, s);
    for (auto& mo : c.monsters) {
        Monster* m = mo.get();
        c.addToBottom(relicAboveAction(m, s));
        c.addToBottom(applyPowerAction(c, m, &c.player, makeWeak(m, 1, false), 1));
    }
}
void bagOfPreparation(Combat& c, int s) { flash(c, s); above(c, s); c.addToBottom(drawCardAction(c, 2)); }
void crackedCore(Combat& c, int) { c.channelOrb(makeOrb(OrbType::Lightning)); }   // Cracked Core: atPreBattle, no flash
void pureWater(Combat& c, int s) { above(c, s); c.addToBottom(makeTempCardInHandAction(findCardDef("Miracle"), 1)); }   // Pure Water: no flash()
void snakeRing(Combat& c, int s) { above(c, s); c.addToBottom(drawCardAction(c, 2)); }   // Ring of the Snake: no flash()
void bloodVial(Combat& c, int s) {
    flash(c, s); above(c, s, true);
    c.addToTop(lambdaAction([](Combat& cc) {                  // HealAction(player, player, 2)
        int b = cc.player.currentHealth; cc.player.heal(cc, 2); cc.log(CombatEvent::Heal, &cc.player, cc.player.currentHealth - b);
    }, ActionType::Heal));
}
void bronzeScales(Combat& c, int s) { flash(c, s); playerPower(c, "Thorns", 3, true); }
void penNibStart(Combat& c, int s) { if (counter(c, s) == 9) { pulse(c, s); playerPower(c, "Pen Nib", 1, false); } }
void preservedInsect(Combat& c, int s) {
    if (!c.eliteRoom) return;
    flash(c, s);
    for (auto& m : c.monsters) { int cap = (int)(m->maxHealth * (1.0f - 0.25f)); if (m->currentHealth > cap) m->currentHealth = cap; }
    above(c, s, true);
}
void redSkullStart(Combat& c, int s) {
    state(c, s) = 0;                                           // isActive
    c.addToBottom(lambdaAction([s](Combat& cc) {
        if (cc.relicState[s] || !cc.player.isBloodied) return;
        flash(cc, s); pulse(cc, s, "pulseon");
        if (Power* st = cc.player.getPower("Strength")) st->stackPower(cc, 3);   // player.addPower
        else cc.player.powers.push_back(makeStrength(&cc.player, 3));
        cc.log(CombatEvent::PowerApplied, &cc.player, 3, "Strength");
        cc.addToTop(relicAboveAction(&cc.player, s));
        cc.relicState[s] = 1;
        cc.onModifyPower();
    }));
}
void redSkullBloodied(Combat& c, int s) {
    flash(c, s); pulse(c, s, "pulseon");
    if (state(c, s) || !c.inCombat) return;
    c.addToTop(applyPowerAction(c, &c.player, &c.player, makeStrength(&c.player, 3), 3));
    above(c, s, true);
    state(c, s) = 1;
    c.handApplyPowers();
}
void redSkullNotBloodied(Combat& c, int s) {
    if (state(c, s) && c.inCombat) c.addToTop(applyPowerAction(c, &c.player, &c.player, makeStrength(&c.player, -3), -3));
    stopPulse(c, s); state(c, s) = 0;
    c.handApplyPowers();
}
// atPreBattle: the per-fight flags
void firstTurnFlag(Combat& c, int s) { state(c, s) = 1; }                   // Ancient Tea Set, Lantern: firstTurn
void artOfWarPre(Combat& c, int s) { flash(c, s); pulse(c, s, "pulsenew"); state(c, s) = 3; }       // firstTurn | gainEnergyNext << 1
void puzzlePre(Combat& c, int s) { state(c, s) = 0; pulse(c, s); }                       // usedThisCombat
// atTurnStart
void ancientTeaSet(Combat& c, int s) {
    if (!state(c, s)) return;
    if (counter(c, s) == -2) { stopPulse(c, s); counter(c, s) = -1; flash(c, s); energy(c, 2, true); above(c, s, true); }
    state(c, s) = 0;
}
void artOfWar(Combat& c, int s) {
    pulse(c, s);
    if ((state(c, s) & 2) && !(state(c, s) & 1)) { flash(c, s); above(c, s); energy(c, 1); }
    state(c, s) = 2;
}
void happyFlower(Combat& c, int s) {
    int& n = counter(c, s);
    if (n == -1) n += 2; else n++;
    if (n == 3) { n = 0; flash(c, s); above(c, s); energy(c, 1); }
}
void lantern(Combat& c, int s) { if (state(c, s)) { flash(c, s); energy(c, 1, true); above(c, s, true); state(c, s) = 0; } }
// onUseCard
void artOfWarUse(Combat& c, int s, Card& k) { if (k.type == CardType::Attack && (state(c, s) & 2)) { state(c, s) &= ~2; stopPulse(c, s); } }
void nunchaku(Combat& c, int s, Card& k) {
    if (k.type != CardType::Attack) return;
    if (++counter(c, s) % 10 == 0) { counter(c, s) = 0; flash(c, s); above(c, s); energy(c, 1); }
}
void penNib(Combat& c, int s, Card& k) {
    if (k.type != CardType::Attack) return;
    int& n = counter(c, s);
    if (++n == 10) { n = 0; flash(c, s); stopPulse(c, s); }
    else if (n == 9) { pulse(c, s); above(c, s); playerPower(c, "Pen Nib", 1, false); }
}
// onPlayerEndTurn
void orichalcumTurn(Combat& c, int s) { if (c.player.currentBlock == 0) { pulse(c, s); state(c, s) = 1; } }   // state: pulsing
void orichalcumBlock(Combat& c, int s) { if (state(c, s)) { stopPulse(c, s); state(c, s) = 0; } }       // onPlayerGainedBlock, onVictory
void orichalcum(Combat& c, int s) {
    if (c.player.currentBlock != 0) return;
    flash(c, s); orichalcumBlock(c, s); c.addToTop(gainBlockAction(&c.player, &c.player, 6)); above(c, s, true);
}
// wasHPLost
void centennialPuzzle(Combat& c, int s, int dmg) {
    if (dmg <= 0 || !c.inCombat || state(c, s)) return;
    flash(c, s); stopPulse(c, s); c.addToTop(drawCardAction(c, 3)); above(c, s, true);
    state(c, s) = 1; grayscale(c, s);
}
// onAttackToChangeDamage
int boot(Combat& c, int s, DamageInfo& info, int dmg) {
    if (info.owner && info.type != DamageType::HpLoss && info.type != DamageType::Thorns && dmg > 0 && dmg < 5) {
        flash(c, s); above(c, s); return 5;
    }
    return dmg;
}

void toyOrnithopter(Combat& c, int s) {
    flash(c, s); above(c, s);
    c.addToBottom(lambdaAction([](Combat& cc) {
        int b = cc.player.currentHealth; cc.player.heal(cc, 5); cc.log(CombatEvent::Heal, &cc.player, cc.player.currentHealth - b);
    }, ActionType::Heal));
}

// ---- the uncommon and rare combat relics (relics/*.java)
void counterOff(Combat& c, int s) { counter(c, s) = -1; }               // onVictory: the counter hides
void counterPulseOff(Combat& c, int s) { counter(c, s) = -1; stopPulse(c, s); }   // Stone Calendar, Pocketwatch
void counterZero(Combat& c, int s) { counter(c, s) = 0; }
// Kunai, Shuriken, Ornamental Fan, Letter Opener: every third card of a type this turn
template <CardType T, void (*Fire)(Combat&, int)> void everyThird(Combat& c, int s, Card& k) {
    if (k.type != T) return;
    if (++counter(c, s) % 3 == 0) { counter(c, s) = 0; flash(c, s); above(c, s); Fire(c, s); }
}
void kunaiFire(Combat& c, int) { c.addToBottom(applyPowerAction(c, &c.player, &c.player, makeDexterity(&c.player, 1), 1)); }
void shurikenFire(Combat& c, int) { c.addToBottom(applyPowerAction(c, &c.player, &c.player, makeStrength(&c.player, 1), 1)); }
void fanFire(Combat& c, int) { c.addToBottom(gainBlockAction(&c.player, &c.player, 4)); }
std::vector<int> matrix(Combat& c, int n) { return std::vector<int>(c.monsters.size(), n); }
void letterFire(Combat& c, int) { c.addToBottom(damageAllEnemiesAction(nullptr, matrix(c, 5), DamageType::Thorns, AttackEffect::SlashHeavy)); }
void inkBottle(Combat& c, int s, Card&) {                    // every 10th card: draw 1
    if (++counter(c, s) == 10) { counter(c, s) = 0; flash(c, s); stopPulse(c, s); above(c, s); c.addToBottom(drawCardAction(c, 1)); }
    else if (counter(c, s) == 9) pulse(c, s);
}
void inkBottleStart(Combat& c, int s) { if (counter(c, s) == 9) pulse(c, s); }
void mercuryHourglass(Combat& c, int s) {
    flash(c, s); above(c, s);
    c.addToBottom(damageAllEnemiesAction(nullptr, matrix(c, 3), DamageType::Thorns, AttackEffect::BluntLight));
}
// Horn Cleat (turn 2: 14 block), Captain's Wheel (turn 3: 18); state = grayscale (used this fight)
void cleatVictory(Combat& c, int s) { counter(c, s) = -1; c.log(CombatEvent::RelicFlash, &c.player, s, "ungray"); }
void cleatStart(Combat& c, int s) { counter(c, s) = 0; state(c, s) = 0; }
template <int Turn, int Block> void cleatTurn(Combat& c, int s) {
    if (state(c, s)) return;
    if (++counter(c, s) == Turn) {
        flash(c, s); above(c, s); c.addToBottom(gainBlockAction(&c.player, &c.player, Block));
        counter(c, s) = -1; state(c, s) = 1; grayscale(c, s);
    }
}
void stoneCalendarStart(Combat& c, int s) { counter(c, s) = 0; state(c, s) = 0; }
void stoneCalendarTurn(Combat& c, int s) { if (++counter(c, s) == 7) pulse(c, s); }
void stoneCalendarEnd(Combat& c, int s) {
    if (counter(c, s) != 7 || state(c, s)) return;
    flash(c, s); above(c, s);
    c.addToBottom(damageAllEnemiesAction(nullptr, matrix(c, 52), DamageType::Thorns, AttackEffect::BluntHeavy));
    stopPulse(c, s); state(c, s) = 1; grayscale(c, s);
}
void incenseBurner(Combat& c, int s) {                       // every 6th turn: 1 Intangible (the counter spans fights)
    if (counter(c, s) == -1) counter(c, s) += 2; else counter(c, s)++;
    if (counter(c, s) == 6) { counter(c, s) = 0; flash(c, s); above(c, s); playerPower(c, "IntangiblePlayer", 1, false); }
}
void fossilizedHelix(Combat& c, int s) { flash(c, s); above(c, s); playerPower(c, "Buffer", 1, false); grayscale(c, s); }
void threadAndNeedle(Combat& c, int s) { flash(c, s); playerPower(c, "Plated Armor", 4, true); above(c, s, true); }
void duVuDoll(Combat& c, int s) {                            // Strength per curse in the deck
    int n = 0; for (Card* k : c.masterDeck) if (k->type == CardType::Curse) n++;
    counter(c, s) = n;
    if (n > 0) { flash(c, s); c.addToTop(applyPowerAction(c, &c.player, &c.player, makeStrength(&c.player, n), n)); above(c, s, true); }
}
void healTop(Combat& c, int n) {
    c.addToTop(lambdaAction([n](Combat& cc) {
        int b = cc.player.currentHealth; cc.player.heal(cc, n); cc.log(CombatEvent::Heal, &cc.player, cc.player.currentHealth - b);
    }, ActionType::Heal));
}
// GamblingChipAction: HandCardSelectScreen.open(TEXT[0], 99, anyNumber, canPickZero); the picks go to the discard
// pile and that many are drawn (DrawCardAction on top)
struct GamblingChipAction : Action {
    bool opened = false, notChip = false;
    explicit GamblingChipAction(bool notChipIn = false) : notChip(notChipIn) { actionType = ActionType::CardManipulation; }
    void update(Combat& c) override {
        if (!opened) {
            opened = true;
            if (c.hand.empty()) { isDone = true; return; }
            c.choice = Combat::Choice(); c.choice.open = true; c.choice.fromHand = true; c.choice.from = c.hand;
            // HandCardSelectScreen.open(TEXT[notChip ? 1 : 0], 99, true, true): "Choose Any Number of Cards to " + it
            c.choice.need = 99; c.choice.anyNumber = true;
            c.choice.tip = std::string(tr("Choose Any Number of Cards to ")) + (notChip ? tr("Replace") : tr("Replace (Gambling Chip)"));
            return;
        }
        if (!c.choice.answered) return;
        std::vector<Card*> picked = c.choice.picked; c.choice = Combat::Choice();
        if (!picked.empty()) {
            c.addToTop(drawCardAction(c, (int)picked.size()));
            for (Card* k : picked) c.moveToDiscardPile(k);
        }
        isDone = true;
    }
};
void gamblingChipPre(Combat& c, int s) { c.relicState[s] = 1; }   // activated
void gamblingChipPost(Combat& c, int s) {
    if (!c.relicState[s]) return;
    c.relicState[s] = 0; flash(c, s);
    c.addToBottom(relicAboveAction(&c.player, s));
    c.addToBottom(std::make_unique<GamblingChipAction>());
}
// ChooseOneColorless: three different colorless cards (returnTrulyRandomColorlessCardInCombat on cardRandomRng: the
// colorless pool without HEALING cards; colorlessCardPool is built with addToTop, so the library order reversed),
// cardRewardScreen.customCombatOpen; the pick is copied into the hand (the discard pile when the hand is full)
struct ChooseOneColorlessAction : Action {
    bool opened = false; std::vector<Card*> offer;
    ChooseOneColorlessAction() { actionType = ActionType::CardManipulation; }
    void update(Combat& c) override {
        if (!opened) {
            opened = true;
            std::vector<const CardDef*> list;
            for (int i = kCardLibraryOrderCount - 1; i >= 0; i--) {
                const CardDef& d = kCardDefs[kCardLibraryOrder[i]];
                if (d.color == CardColor::Colorless && d.rarity != CardRarity::Basic && d.rarity != CardRarity::Special &&
                    d.type != CardType::Status && !(d.flags & CF_TAG_HEALING)) list.push_back(&d);
            }
            if (list.size() < 3) { isDone = true; return; }
            std::vector<const CardDef*> got;
            while (got.size() != 3) {
                const CardDef* d = list[c.rng->cardRandomRng.random((int32_t)list.size() - 1)];
                if (std::find(got.begin(), got.end(), d) == got.end()) got.push_back(d);
            }
            for (const CardDef* d : got) offer.push_back(c.makeCard(d));
            c.choice = Combat::Choice(); c.choice.open = true; c.choice.from = offer; c.choice.need = 1;
            c.choice.tip = tr("Choose a Card");
            return;
        }
        if (!c.choice.answered) return;
        std::vector<Card*> picked = c.choice.picked; c.choice = Combat::Choice();
        for (Card* k : picked) c.addToTop(makeTempCopyInHandAction(*k));
        isDone = true;
    }
};
void toolboxPre(Combat& c, int s) {
    c.addToBottom(relicAboveAction(&c.player, s));
    c.addToBottom(std::make_unique<ChooseOneColorlessAction>());
}
void pantograph(Combat& c, int s) {                          // a boss fight starts with 25 HP back
    for (auto& m : c.monsters) if (m->type == EnemyType::Boss) { flash(c, s); healTop(c, 25); above(c, s, true); return; }
}
void deadBranch(Combat& c, int s, Card&) {                   // an exhaust adds a random card of the class to the hand
    if (c.areMonstersBasicallyDead()) return;
    const CardPools& pools = sourceCardPools(characterDef(c.cls).color);
    std::vector<const CardDef*> list;                          // returnTrulyRandomCardInCombat: no HEALING cards
    for (auto* v : {&pools.common, &pools.uncommon, &pools.rare})
        for (const CardDef* d : *v) if (!(d->flags & CF_TAG_HEALING)) list.push_back(d);
    if (list.empty()) return;
    flash(c, s); above(c, s);
    Card* k = c.makeCard(list[c.rng->cardRandomRng.random((int32_t)list.size() - 1)]);
    c.addToBottom(makeTempCopyInHandAction(*k));
}
int torii(Combat& c, int s, DamageInfo& info, int dmg) {     // unblocked attack damage of 2..5 becomes 1
    if (info.owner && info.type != DamageType::HpLoss && info.type != DamageType::Thorns && dmg > 1 && dmg <= 5) {
        flash(c, s); above(c, s); return 1;
    }
    return dmg;
}
int tungstenRod(Combat& c, int s, int dmg) { if (dmg > 0) { flash(c, s); return dmg - 1; } return dmg; }
// Pocketwatch: 3 cards or fewer last turn, draw 3 more. state = firstTurn
void pocketwatchStart(Combat& c, int s) { counter(c, s) = 0; state(c, s) = 1; }
void pocketwatchPost(Combat& c, int s) {
    if (counter(c, s) <= 3 && !state(c, s)) c.addToBottom(drawCardAction(c, 3));   // no flash, nothing over the player
    else state(c, s) = 0;
    counter(c, s) = 0; pulse(c, s);
}
void pocketwatchPlay(Combat& c, int s, Card&) { if (++counter(c, s) == 4) stopPulse(c, s); }
// Unceasing Top: an empty hand draws 1. state = canDraw (off until the first turn starts)
void topPre(Combat& c, int s) { state(c, s) = 0; }
void topTurn(Combat& c, int s) { state(c, s) = 1; }
void topRefresh(Combat& c, int s) {
    if (c.actions.empty() && c.hand.empty() && !c.turnHasEnded && state(c, s) && !c.player.hasPower("No Draw")
        && c.inCombat && (!c.discardPile.empty() || !c.drawPile.empty())) {
        flash(c, s); above(c, s, true); c.addToBottom(drawCardAction(c, 1));
    }
}
void gremlinHorn(Combat& c, int s, Monster& m) {
    if (m.currentHealth != 0 || c.areMonstersBasicallyDead()) return;
    flash(c, s); above(c, s, false, &m); energy(c, 1); c.addToBottom(drawCardAction(c, 1));
}
void mummifiedHand(Combat& c, int s, Card& k) {              // a power makes a random card in hand free this turn
    if (k.type != CardType::Power) return;
    flash(c, s); above(c, s, true);
    std::vector<Card*> list;
    for (Card* h : c.hand) if (h->cost > 0 && h->costForTurn > 0 && !h->freeToPlayOnce) list.push_back(h);
    for (auto& q : c.cardQueue) if (q.card) list.erase(std::remove(list.begin(), list.end(), q.card), list.end());
    if (list.empty()) return;
    list[c.rng->cardRandomRng.random(0, (int32_t)list.size() - 1)]->setCostForTurn(0);
}
float strikeDummy(Combat&, int, float d, const Card& k) { return (k.flags & CF_TAG_STRIKE) ? d + 3.0f : d; }

// ---- the Silent's
void ninjaScroll(Combat& c, int s) { above(c, s); c.addToBottom(makeTempCardInHandAction(findCardDef("Shiv"), 3)); }
void tingsha(Combat& c, int s) {                             // 3 THORNS to a random enemy on each manual discard
    flash(c, s); c.log(CombatEvent::Sfx, nullptr, 0, "TINGSHA"); above(c, s);
    c.addToBottom(damageRandomEnemyAction(DamageInfo(&c.player, 3, DamageType::Thorns), AttackEffect::Fire));
}
void toughBandages(Combat& c, int s) { flash(c, s); above(c, s); c.addToBottom(gainBlockAction(&c.player, &c.player, 3)); }
void hoveringKite(Combat& c, int s) {                        // the turn's first manual discard: 1 energy
    if (state(c, s)) return;
    state(c, s) = 1; flash(c, s); above(c, s); energy(c, 1);
}
void theSpecimen(Combat& c, int s, Monster& m) {             // a poisoned enemy's Poison moves to a random other one
    const int n = m.powerAmount("Poison");
    if (!m.hasPower("Poison") || c.areMonstersBasicallyDead()) return;
    flash(c, s); above(c, s, false, &m);
    c.addToBottom(lambdaAction([n](Combat& cc) {             // ApplyPowerToRandomEnemyAction(POISON)
        Monster* t = cc.randomMonster(cc.rng->cardRandomRng);
        if (!t) return;
        cc.addToTop(applyPowerAction(cc, t, &cc.player, makePoison(t, &cc.player, n), n));
        cc.addToTop(lambdaAction([t](Combat& c2) { c2.log(CombatEvent::AttackFx, t, (int)AttackEffect::Poison); }));
    }));
}
void twistedFunnel(Combat& c, int s) {                       // 4 Poison on every enemy
    flash(c, s);
    for (auto& m : c.monsters) if (!m->isDead && !m->isDying) c.addToBottom(applyPowerAction(c, m.get(), &c.player, makePoison(m.get(), &c.player, 4), 4));
}
float wristBlade(Combat&, int, float d, const Card& k) {     // +4 on 0-cost attacks (X-cost played free counts too)
    return k.costForTurn != 0 && (!k.freeToPlayOnce || k.cost == -1) ? d : d + 4.0f;
}

// ---- shop and remaining uncommon combat relics
void birdFacedUrn(Combat& c, int s, Card& k) {               // heal 2 on each power played
    if (k.type != CardType::Power) return;
    flash(c, s); healTop(c, 2); above(c, s, true);
}
void sundial(Combat& c, int s) {                             // every 3rd shuffle: 2 energy (the counter spans fights)
    if (++counter(c, s) == 3) { counter(c, s) = 0; flash(c, s); above(c, s); energy(c, 2); }
}
void abacus(Combat& c, int s) { flash(c, s); above(c, s); c.addToBottom(gainBlockAction(&c.player, &c.player, 6)); }
// Orange Pellets: an attack, a skill and a power in one turn removes the player's debuffs. state bits 1/2/4
void pelletsTurn(Combat& c, int s) { state(c, s) = 0; }
void pelletsUse(Combat& c, int s, Card& k) {
    if (k.type == CardType::Attack) state(c, s) |= 1; else if (k.type == CardType::Skill) state(c, s) |= 2;
    else if (k.type == CardType::Power) state(c, s) |= 4;
    if (state(c, s) != 7) return;
    flash(c, s); above(c, s);
    c.addToBottom(lambdaAction([](Combat& cc) {               // RemoveDebuffsAction: each debuff, removed from the top
        for (auto& p : cc.player.powers) if (p->type == PowerType::Debuff)
            cc.addToTop(removeSpecificPowerAction(&cc.player, &cc.player, p->id.c_str()));
    }));
    state(c, s) = 0;
}
void handDrill(Combat& c, int s, Monster& m) {
    flash(c, s); above(c, s, false, &m);
    c.addToBottom(applyPowerAction(c, &m, &c.player, makeVulnerable(c, &m, 2, false), 2));
}
void sling(Combat& c, int s) {                               // 2 Strength in elite fights
    if (!c.eliteRoom) return;
    flash(c, s);
    c.addToTop(applyPowerAction(c, &c.player, &c.player, makeStrength(&c.player, 2), 2));
    above(c, s, true);
}
void clockworkSouvenir(Combat& c, int s) { flash(c, s); c.addToTop(applyPowerAction(c, &c.player, &c.player, makeArtifact(&c.player, 1), 1)); }
void blueCandle(Combat& c, int s, Card& k) {                 // a played curse costs 1 HP and exhausts
    if (k.type != CardType::Curse) return;
    flash(c, s);
    c.addToBottom(loseHpAction(&c.player, &c.player, 1));
    k.exhaustOnUseOnce = true;
}
void medicalKit(Combat& c, int s, Card& k) { if (k.type == CardType::Status) { flash(c, s); k.exhaustOnUseOnce = true; } }

// ---- the boss relics (relics/*.java)
void blackBlood(Combat& c, int s) {                // Black Blood: heal 12 (Burning Blood's upgrade)
    flash(c, s);
    c.log(CombatEvent::RelicAbove, &c.player, s);
    if (c.player.currentHealth > 0) c.player.heal(c, 12);
}
void runicCube(Combat& c, int s, int dmg) {        // Runic Cube: draw 1 when HP is lost
    if (!c.inCombat || dmg <= 0) return;
    flash(c, s); c.addToTop(drawCardAction(c, 1)); above(c, s, true);
}
void philosopherStone(Combat& c, int s) {          // Philosopher's Stone: every enemy starts with 1 Strength (addPower)
    for (auto& mo : c.monsters) {
        Monster* m = mo.get();
        c.addToTop(relicAboveAction(m, s));
        if (Power* st = m->getPower("Strength")) st->stackPower(c, 1); else m->powers.push_back(makeStrength(m, 1));
        c.log(CombatEvent::PowerApplied, m, 1, "Strength");
    }
    c.onModifyPower();
}
void philosopherSpawn(Combat& c, int, Monster& m) {
    if (Power* st = m.getPower("Strength")) st->stackPower(c, 1); else m.powers.push_back(makeStrength(&m, 1));
    c.onModifyPower();
}
void markOfPain(Combat& c, int s) {                // Mark of Pain: 2 Wounds shuffled into the draw pile
    flash(c, s); above(c, s);
    c.addToBottom(makeTempCardInDrawPileAction(findCardDef("Wound"), 2, true));
}
void sneckoEye(Combat& c, int s) {                 // Snecko Eye.atPreBattle: Confused
    flash(c, s);
    c.addToBottom(applyPowerAction(c, &c.player, &c.player, makeConfusion(&c.player), -1));
}
void slaversCollar(Combat& c, int s) {             // beforeEnergyPrep: 1 more energy in an elite or boss fight
    bool big = c.eliteRoom;
    for (auto& m : c.monsters) if (m->type == EnemyType::Boss) big = true;
    if (!big) return;
    pulse(c, s); flash(c, s); state(c, s) = 1; c.player.energyMaster++;   // onVictory takes it back (the next fight starts afresh)
}
// Velvet Choker: no more than 6 cards a turn (the counter shows the cards played)
void chokerReset(Combat& c, int s) { counter(c, s) = 0; }
void chokerPlay(Combat& c, int s, Card&) { int& n = counter(c, s); if (n < 6 && ++n >= 6) flash(c, s); }
bool chokerCanPlay(Combat& c, int s, const Card&) { return counter(c, s) < 6; }
void chokerVictory(Combat& c, int s) { counter(c, s) = -1; }

// ---- the Ironclad's (relics/*.java)
void brimstone(Combat& c, int s) {                 // Brimstone: 2 Strength each turn, every enemy 1
    flash(c, s); above(c, s);
    c.addToTop(applyPowerAction(c, &c.player, &c.player, makeStrength(&c.player, 2), 2));
    for (auto& m : c.monsters) c.addToTop(applyPowerAction(c, m.get(), m.get(), makeStrength(m.get(), 1), 1));
}
void charonsAshes(Combat& c, int s, Card&) {       // Charon's Ashes: 3 damage to all enemies on each exhaust
    flash(c, s);
    c.addToTop(damageAllEnemiesAction(nullptr, std::vector<int>(c.monsters.size(), 3), DamageType::Thorns, AttackEffect::Fire));
    for (auto& m : c.monsters) if (!m->isDead) c.addToTop(relicAboveAction(m.get(), s));
}
// ---- the event relics
void faceOfCleric(Combat& c, int s) {               // onVictory: increaseMaxHp(1, true)
    flash(c, s);
    if (blight(BL_FULL_BELLY)) return;
    gainMaxHp(c, 1);
}
void gremlinMask(Combat& c, int s) {               // atBattleStart: Weak 1 on the player
    flash(c, s); above(c, s);
    c.addToBottom(applyPowerAction(c, &c.player, &c.player, makeWeak(&c.player, 1, false), 1));
}
void cultistMask(Combat& c, int s) {               // atBattleStart: CAW CAW (the player's TalkAction is not shown)
    flash(c, s); above(c, s);
    c.addToBottom(sfxAction("VO_CULTIST_1A"));
}
void warpedTongs(Combat& c, int s) {               // atTurnStartPostDraw: UpgradeRandomCardAction
    flash(c, s); above(c, s);
    c.addToBottom(lambdaAction([](Combat& cc) {
        std::vector<Card*> up;
        for (Card* k : cc.hand) if (k->canUpgrade() && k->def->type != CardType::Status) up.push_back(k);
        if (up.empty()) return;
        cc.rng->shuffleRng.shuffleLikeCardGroup(up.data(), (int)up.size());   // upgradeable.shuffle(): shuffleRng
        upgradeInCombat(cc, up.front());
    }));
}
int markOfTheBloom(Combat& c, int s, int) { flash(c, s); return 0; }   // onPlayerHeal: no healing at all

int magicFlower(Combat& c, int s, int amount) {    // Magic Flower: heals in combat 50% more (MathUtils.round)
    if (!c.inCombat) return amount;
    flash(c, s);
    return gdxFloor(amount * 1.5f + 0.5f);
}
void selfFormingClay(Combat& c, int s, int dmg) {  // Self Forming Clay: 3 block next turn when HP is lost
    if (!c.inCombat || dmg <= 0) return;
    flash(c, s);
    c.addToTop(applyPowerAction(c, &c.player, &c.player, makeNextTurnBlock(&c.player, 3), 3));
}

// ---- the City's books (Cursed Tome)
// Necronomicon: the first attack each turn that cost 2 or more (or X with 2+ energy) is played again
void necronomiconTurn(Combat& c, int s) { c.relicState[s] = 0; }          // atTurnStart: activated = true
void necronomicon(Combat& c, int s, Card& k) {
    if (k.type != CardType::Attack || c.relicState[s]) return;
    if (!((k.costForTurn >= 2 && !k.freeToPlayOnce) || (k.cost == -1 && k.energyOnUse >= 2))) return;
    c.relicState[s] = 1; flash(c, s);
    Monster* m = c.useTarget;
    c.addToTop(relicAboveAction(&c.player, s));
    Card* tmp = c.makeStatEquivalentCopy(k);                  // makeSameInstanceOf, purgeOnUse
    c.limbo.push_back(tmp);
    tmp->applyPowers(c);
    tmp->flags |= CF_PURGE_ON_USE;
    c.addCardQueueItem({tmp, m, k.energyOnUse, true}, true);
}
// Enchiridion: atPreBattle, a truly random Power into the hand, free this turn
void enchiridion(Combat& c, int s) {
    flash(c, s);
    const CardDef* d = trulyRandomCardInCombat(c, CardType::Power);
    if (!d) return;
    Card* k = c.makeCard(d);
    if (k->cost != -1) k->setCostForTurn(0);
    c.addToBottom(makeTempCopyInHandAction(*k));
}
// Nilry's Codex: CodexAction at the turn's end: three different truly random cards, one (skippable) shuffled into
// the draw pile at a random spot (ShowCardAndAddToDrawPileEffect, cardRandomRng)
struct CodexAction : Action {
    bool opened = false; std::vector<Card*> offer;
    CodexAction() { actionType = ActionType::CardManipulation; }
    void update(Combat& c) override {
        if (!opened) {
            opened = true;
            if (c.areMonstersBasicallyDead()) { isDone = true; return; }
            std::vector<const CardDef*> got;
            for (int guard = 0; got.size() != 3 && guard < 1000; guard++) {
                const CardDef* d = trulyRandomCardInCombat(c, CardType::Attack, true);
                if (!d) break;
                if (std::find(got.begin(), got.end(), d) == got.end()) got.push_back(d);
            }
            if (got.size() != 3) { isDone = true; return; }
            for (const CardDef* d : got) offer.push_back(c.makeCard(d));
            c.choice = Combat::Choice(); c.choice.open = true; c.choice.from = offer; c.choice.need = 1;
            c.choice.tip = tr("Choose a Card"); c.choice.canCancel = true;      // customCombatOpen(.., TEXT[1], skippable)
            return;
        }
        if (!c.choice.answered) return;
        std::vector<Card*> picked = c.choice.picked; c.choice = Combat::Choice();
        isDone = true;
        if (picked.empty()) return;
        Card* k = masterReality(c, c.makeStatEquivalentCopy(*picked[0]));
        if (c.drawPile.empty()) c.drawPile.push_back(k);
        else c.drawPile.insert(c.drawPile.begin() + c.rng->cardRandomRng.random((int32_t)c.drawPile.size() - 1), k);
        c.log(CombatEvent::CardCreated, &c.player, (int)k->uuid, k->def->id, nullptr, 1);
    }
};
void nilrysCodex(Combat& c, int s) {
    c.addToBottom(relicAboveAction(&c.player, s));
    c.addToBottom(std::make_unique<CodexAction>());
}

// ---- onEquip: AbstractCreature.increaseMaxHp(amount, true) raises max HP and heals the same amount
void maxHp(RelicRun& r, int n) { if (blight(BL_FULL_BELLY)) return; raiseMaxHp(r.maxHp, r.hp, modMaxHp(n)); }

struct Entry {
    const char* cls;
    void (*preDraw)(Combat&, int);
    void (*battleStart)(Combat&, int);
    void (*victory)(Combat&, int);
    void (*equip)(RelicRun&);
    void (*preBattle)(Combat&, int) = nullptr;
    void (*turnStart)(Combat&, int) = nullptr;
    void (*useCard)(Combat&, int, Card&) = nullptr;
    void (*endTurn)(Combat&, int) = nullptr;
    void (*hpLost)(Combat&, int, int) = nullptr;
    void (*bloodied)(Combat&, int) = nullptr;
    void (*notBloodied)(Combat&, int) = nullptr;
    int (*attackChange)(Combat&, int, DamageInfo&, int) = nullptr;
    int counter = -1;                                  // the counter a new copy starts with
    void (*usePotion)(Combat&, int) = nullptr;
    bool (*canPlay)(Combat&, int, const Card&) = nullptr;
    void (*playCard)(Combat&, int, Card&) = nullptr;
    void (*exhaust)(Combat&, int, Card&) = nullptr;
    void (*manualDiscard)(Combat&, int) = nullptr;
    int (*heal)(Combat&, int, int) = nullptr;
    void (*spawn)(Combat&, int, Monster&) = nullptr;
    int energy = 0, handSize = 0;                      // onEquip: energyMaster++, masterHandSize += 2
    void (*postDraw)(Combat&, int) = nullptr;          // atTurnStartPostDraw
    int (*attacked)(Combat&, int, DamageInfo&, int) = nullptr;   // onAttacked (the player's)
    int (*loseHpLast)(Combat&, int, int) = nullptr;    // onLoseHpLast
    void (*monsterDeath)(Combat&, int, Monster&) = nullptr;
    void (*refreshHand)(Combat&, int) = nullptr;
    float (*damageModify)(Combat&, int, float, const Card&) = nullptr;   // atDamageModify
    void (*shuffle)(Combat&, int) = nullptr;           // onShuffle
    void (*blockBroken)(Combat&, int, Monster&) = nullptr;   // onBlockBroken
    void (*gainedBlock)(Combat&, int) = nullptr;       // onPlayerGainedBlock, more than 0
};
// ---- the Defect's (relics/*.java). Gold-Plated Cables ("Cables") has no hook: the orb code reads it.
void dataDisk(Combat& c, int s) {                      // atBattleStart: 1 Focus
    flash(c, s);
    c.addToTop(applyPowerAction(c, &c.player, &c.player, makeFocus(&c.player, 1), 1));
    above(c, s, true);
}
void emotionChipHit(Combat& c, int s, int dmg) {   // wasHPLost
    if (dmg <= 0 || !c.inCombat) return;
    flash(c, s); pulse(c, s, "pulsenew"); state(c, s) = 1;
}
void emotionChipTurn(Combat& c, int s) {               // atTurnStart: ImpulseAction, each orb's turn passives (Cables: the first again)
    if (!state(c, s)) return;
    state(c, s) = 0; stopPulse(c, s); flash(c, s);
    c.addToBottom(lambdaAction([](Combat& cc) {
        if (cc.orbs.empty()) return;
        for (Orb& o : cc.orbs) { cc.orbOnStartOfTurn(o); cc.orbOnEndOfTurn(o); }
        if (cc.hasRelic("Cables") && cc.orbs[0].type != OrbType::Empty) { cc.orbOnStartOfTurn(cc.orbs[0]); cc.orbOnEndOfTurn(cc.orbs[0]); }
    }));
}
void frozenCore(Combat& c, int s) {                    // onPlayerEndTurn: a Frost into an empty slot
    if (!c.hasEmptyOrb()) return;
    flash(c, s); c.channelOrb(makeOrb(OrbType::Frost));
}
void inserter(Combat& c, int s) {                      // atTurnStart: an orb slot every second turn
    int& n = counter(c, s);
    n += n == -1 ? 2 : 1;
    if (n == 2) { n = 0; flash(c, s); above(c, s); c.addToBottom(increaseMaxOrbAction(1)); }
}
void runicCapacitor(Combat& c, int s) {                // atTurnStart, the first turn: 3 orb slots
    if (!state(c, s)) return;
    state(c, s) = 0; flash(c, s); above(c, s); c.addToBottom(increaseMaxOrbAction(3));
}
void nuclearBattery(Combat& c, int) { c.channelOrb(makeOrb(OrbType::Plasma)); }   // atPreBattle, no flash
void symbioticVirus(Combat& c, int) { c.channelOrb(makeOrb(OrbType::Dark)); }    // atPreBattle, no flash

// ---- the Watcher's (relics/*.java). Violet Lotus is in ChangeStanceAction, Golden Eye in ScryAction.
void damaru(Combat& c, int s) {                        // atTurnStart: 1 Mantra
    flash(c, s); above(c, s);
    c.addToBottom(applyPowerAction(c, &c.player, nullptr, makeMantra(c, &c.player, 1), 1));
}
void holyWater(Combat& c, int s) { above(c, s); c.addToBottom(makeTempCardInHandAction(findCardDef("Miracle"), 3)); }   // no flash()
void melange(Combat& c, int s) { flash(c, s); above(c, s); c.addToBottom(scryAction(3)); }
void teardropLocket(Combat& c, int s) { flash(c, s); c.addToTop(changeStanceAction(Stance::Calm)); above(c, s, true); }
void cloakClasp(Combat& c, int s) {                    // onPlayerEndTurn: 1 block for each card in hand
    if (c.hand.empty()) return;
    flash(c, s); c.addToBottom(gainBlockAction(&c.player, nullptr, (int)c.hand.size()));
}
void duality(Combat& c, int s, Card& k) {              // an Attack: 1 Dexterity this turn
    if (k.type != CardType::Attack) return;
    flash(c, s); above(c, s);
    c.addToBottom(applyPowerAction(c, &c.player, &c.player, makeDexterity(&c.player, 1), 1));
    playerPower(c, "DexLoss", 1, false);
}

// The Bottled relics' atBattleStart; Black Star's onVictory after an elite; Meat on the Bone's pulse at half HP
void bottled(Combat& c, int s) { flash(c, s); above(c, s, true); }
void blackStar(Combat& c, int s) { if (c.eliteRoom) { flash(c, s); stopPulse(c, s); } }
void meatBloodied(Combat& c, int s) { flash(c, s); pulse(c, s, "pulseon"); }

const Entry kEntries[] = {
    {"BurningBlood", nullptr, nullptr, burningBlood, nullptr},
    {"Anchor", nullptr, anchor, nullptr, nullptr},
    {"Vajra", nullptr, vajra, nullptr, nullptr},
    {"MutagenicStrength", nullptr, mutagenicStrength, nullptr, nullptr},
    {.cls = "Necronomicon", .turnStart = necronomiconTurn, .useCard = necronomicon},   // onEquip's curse: the UI's obtainRelic
    {.cls = "Enchiridion", .preBattle = enchiridion},
    {.cls = "NilrysCodex", .endTurn = nilrysCodex},
    {"RedMask", nullptr, redMask, nullptr, nullptr},
    {"NlothsGift", nullptr, nullptr, nullptr, nullptr},    // the reward screens read it (rareMul)
    {"GoldenIdol", nullptr, nullptr, nullptr, nullptr},   // the reward screen reads it (RewardItem.applyGoldBonus)
    {"BloodyIdol", nullptr, nullptr, nullptr, nullptr},   // the UI's gold gains read it (onGainGold)
    {"OddlySmoothStone", nullptr, oddlySmoothStone, nullptr, nullptr},
    {"Strawberry", nullptr, nullptr, nullptr, [](RelicRun& r) { maxHp(r, 7); }},
    {"Pear", nullptr, nullptr, nullptr, [](RelicRun& r) { maxHp(r, 10); }},
    {"Mango", nullptr, nullptr, nullptr, [](RelicRun& r) { maxHp(r, 14); }},
    {"NeowsLament", nullptr, nullptr, nullptr, nullptr},   // its counter lives in the run: src/ui/proto.cpp startFight
    {"Akabeko", nullptr, akabeko, nullptr, nullptr},
    {"AncientTeaSet", nullptr, nullptr, nullptr, nullptr, firstTurnFlag, ancientTeaSet},   // the rest site sets the counter to -2
    {"ArtOfWar", nullptr, nullptr, stopPulse, nullptr, artOfWarPre, artOfWar, artOfWarUse},
    {"BagOfMarbles", nullptr, bagOfMarbles, nullptr, nullptr},
    {"BagOfPreparation", nullptr, bagOfPreparation, nullptr, nullptr},
    {"SnakeRing", nullptr, snakeRing, nullptr, nullptr},
    {.cls = "CrackedCore", .preBattle = crackedCore},
    {.cls = "PureWater", .preDraw = pureWater},
    {.cls = "DataDisk", .battleStart = dataDisk},
    {.cls = "EmotionChip", .victory = stopPulse, .turnStart = emotionChipTurn, .hpLost = emotionChipHit},
    {.cls = "FrozenCore", .endTurn = frozenCore},
    {.cls = "GoldPlatedCables"},
    {.cls = "Inserter", .turnStart = inserter, .counter = 0},
    {.cls = "NuclearBattery", .preBattle = nuclearBattery},
    {.cls = "RunicCapacitor", .preBattle = firstTurnFlag, .turnStart = runicCapacitor},
    {.cls = "SymbioticVirus", .preBattle = symbioticVirus},
    // the Watcher's
    {.cls = "Damaru", .turnStart = damaru},
    {.cls = "GoldenEye"},
    {.cls = "HolyWater", .preDraw = holyWater},
    {.cls = "Melange", .shuffle = melange},
    {.cls = "VioletLotus"},
    {.cls = "TeardropLocket", .battleStart = teardropLocket},
    {.cls = "CloakClasp", .endTurn = cloakClasp},
    {.cls = "Duality", .useCard = duality},
    // the Silent's
    {.cls = "SneckoSkull"},           // ApplyPowerAction
    {.cls = "PaperCrane"},            // WeakPower's 0.6 (ApplyPowerAction marks it)
    {.cls = "NinjaScroll", .preDraw = ninjaScroll},
    {.cls = "Tingsha", .manualDiscard = tingsha},
    {.cls = "ToughBandages", .manualDiscard = toughBandages},
    {.cls = "HoveringKite", .turnStart = [](Combat& c, int s) { state(c, s) = 0; }, .manualDiscard = hoveringKite},
    {.cls = "TheSpecimen", .monsterDeath = theSpecimen},
    {.cls = "TwistedFunnel", .battleStart = twistedFunnel},
    {.cls = "WristBlade", .damageModify = wristBlade},
    {.cls = "RingOfTheSerpent", .turnStart = [](Combat& c, int s) { flash(c, s); }, .handSize = 1},
    {"BloodVial", nullptr, bloodVial, nullptr, nullptr},
    {"Boot", nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, boot},
    {"BronzeScales", nullptr, bronzeScales, nullptr, nullptr},
    {"CentennialPuzzle", nullptr, nullptr, stopPulse, nullptr, puzzlePre, nullptr, nullptr, nullptr, centennialPuzzle},
    {"HappyFlower", nullptr, nullptr, nullptr, nullptr, nullptr, happyFlower, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, 0},
    {"Lantern", nullptr, nullptr, nullptr, nullptr, firstTurnFlag, lantern},
    {"Nunchaku", nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nunchaku, nullptr, nullptr, nullptr, nullptr, nullptr, 0},
    {.cls = "Orichalcum", .victory = orichalcumBlock, .turnStart = orichalcumTurn, .endTurn = orichalcum, .gainedBlock = orichalcumBlock},
    {"PenNib", nullptr, penNibStart, nullptr, nullptr, nullptr, nullptr, penNib, nullptr, nullptr, nullptr, nullptr, nullptr, 0},
    {"PreservedInsect", nullptr, preservedInsect, nullptr, nullptr},
    {"ToyOrnithopter", nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, -1, toyOrnithopter},
    // run-level: their hooks are the screens' (src/ui/proto.cpp cardObtain, spendGold, enterRoom; the rest site)
    {"CeramicFish", nullptr, nullptr, nullptr, nullptr},
    {"MawBank", nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, 0},
    {"MealTicket", nullptr, nullptr, nullptr, nullptr},
    {"Omamori", nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, 2},
    {"RegalPillow", nullptr, nullptr, nullptr, nullptr},
    {"SmilingMask", nullptr, nullptr, nullptr, nullptr},
    {"TinyChest", nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, 0},
    {"WarPaint", nullptr, nullptr, nullptr, nullptr},
    {"Whetstone", nullptr, nullptr, nullptr, nullptr},
    {"JuzuBracelet", nullptr, nullptr, nullptr, nullptr},
    // the boss relics. Their drawbacks outside a fight (rest options, card rewards, potions, gold, chests, intents)
    // are in the run layer (src/ui), which looks for them by id.
    {.cls = "BlackBlood", .victory = blackBlood},
    {.cls = "RunicCube", .hpLost = runicCube},
    {.cls = "RunicPyramid"},          // DiscardAtEndOfTurnAction keeps the hand
    {.cls = "BustedCrown", .energy = 1},
    {.cls = "CoffeeDripper", .energy = 1},
    {.cls = "CursedKey", .energy = 1},
    {.cls = "Ectoplasm", .energy = 1},
    {.cls = "FusionHammer", .energy = 1},
    {.cls = "RunicDome", .energy = 1},
    {.cls = "Sozu", .energy = 1},
    {.cls = "PhilosopherStone", .battleStart = philosopherStone, .spawn = philosopherSpawn, .energy = 1},
    {.cls = "MarkOfPain", .battleStart = markOfPain, .energy = 1},
    {.cls = "VelvetChoker", .battleStart = chokerReset, .victory = chokerVictory, .turnStart = chokerReset, .canPlay = chokerCanPlay, .playCard = chokerPlay, .energy = 1},
    {.cls = "SneckoEye", .preBattle = sneckoEye, .handSize = 2},
    {.cls = "SlaversCollar", .victory = stopPulse, .preBattle = slaversCollar},
    // the uncommon and rare combat relics
    {.cls = "Kunai", .victory = counterOff, .turnStart = counterZero, .useCard = everyThird<CardType::Attack, kunaiFire>},
    {.cls = "Shuriken", .victory = counterOff, .turnStart = counterZero, .useCard = everyThird<CardType::Attack, shurikenFire>},
    {.cls = "OrnamentalFan", .victory = counterOff, .turnStart = counterZero, .useCard = everyThird<CardType::Attack, fanFire>},
    {.cls = "LetterOpener", .victory = counterOff, .turnStart = counterZero, .useCard = everyThird<CardType::Skill, letterFire>},
    {.cls = "InkBottle", .battleStart = inkBottleStart, .useCard = inkBottle, .counter = 0},
    {.cls = "MercuryHourglass", .turnStart = mercuryHourglass},
    {.cls = "HornCleat", .battleStart = cleatStart, .victory = cleatVictory, .turnStart = cleatTurn<2, 14>},
    {.cls = "CaptainsWheel", .battleStart = cleatStart, .victory = cleatVictory, .turnStart = cleatTurn<3, 18>},
    {.cls = "StoneCalendar", .battleStart = stoneCalendarStart, .victory = counterPulseOff, .turnStart = stoneCalendarTurn, .endTurn = stoneCalendarEnd},
    {.cls = "IncenseBurner", .turnStart = incenseBurner, .counter = 0},
    {.cls = "FossilizedHelix", .battleStart = fossilizedHelix},
    {.cls = "ThreadAndNeedle", .battleStart = threadAndNeedle},
    {.cls = "DuVuDoll", .battleStart = duVuDoll},
    {.cls = "Pantograph", .battleStart = pantograph},
    {.cls = "MeatOnTheBone", .bloodied = meatBloodied, .notBloodied = stopPulse},   // relicEndBattle
    {.cls = "OldCoin", .equip = [](RelicRun& r) { r.gold += 300; }},
    {.cls = "DeadBranch", .exhaust = deadBranch},
    {.cls = "Torii", .attacked = torii},
    {.cls = "TungstenRod", .loseHpLast = tungstenRod},
    {.cls = "Ginger"},                // ApplyPowerAction
    {.cls = "Turnip"},                // ApplyPowerAction
    {.cls = "Calipers"},              // startOfPlayerTurn keeps all but 15 block
    {.cls = "IceCream"},              // EnergyManager.recharge
    {.cls = "LizardTail"},            // relicSaveFromDeath
    {.cls = "Pocketwatch", .battleStart = pocketwatchStart, .victory = counterPulseOff, .playCard = pocketwatchPlay, .postDraw = pocketwatchPost},
    {.cls = "UnceasingTop", .preBattle = topPre, .turnStart = topTurn, .refreshHand = topRefresh},
    {.cls = "GremlinHorn", .monsterDeath = gremlinHorn},
    {.cls = "MummifiedHand", .useCard = mummifiedHand},
    {.cls = "StrikeDummy", .damageModify = strikeDummy},
    // shop and remaining uncommon combat relics
    {.cls = "BirdFacedUrn", .useCard = birdFacedUrn},
    {.cls = "Sundial", .counter = 0, .shuffle = sundial},
    {.cls = "Abacus", .shuffle = abacus},
    {.cls = "OrangePellets", .turnStart = pelletsTurn, .useCard = pelletsUse},
    {.cls = "HandDrill", .blockBroken = handDrill},
    {.cls = "Sling", .battleStart = sling},
    {.cls = "ClockworkSouvenir", .battleStart = clockworkSouvenir},
    {.cls = "BlueCandle", .useCard = blueCandle},     // Card::canUse lets curses be played
    {.cls = "MedicalKit", .useCard = medicalKit},     // and statuses
    {.cls = "ChemicalX"},
    // run-level, their hooks in src/ui: the shop's prices (Courier, Membership Card), card obtain (the eggs, Darkstone
    // Periapt), the rest site (Eternal Feather), card and potion rewards (Question Card, White Beast Statue)
    {.cls = "Courier"},
    // onEquip opens a pick on the deck (src/ui/proto.cpp relicPickup); the bottled card is innate (RewardCard::bottle)
    {.cls = "BottledFlame", .battleStart = bottled},
    {.cls = "BottledLightning", .battleStart = bottled},
    {.cls = "BottledTornado", .battleStart = bottled},
    {.cls = "DollysMirror"},
    {.cls = "EmptyCage"},
    {.cls = "Astrolabe"},
    {.cls = "PandorasBox"},
    // onEquip opens the reward screen (src/ui/proto.cpp serveRelicRewards)
    {.cls = "Orrery"},
    // the rest site's options (src/ui/rooms/room_rest.inl); Girya's lifts are Strength in every fight
    {.cls = "Girya", .battleStart = [](Combat& c, int s) {
        if (c.relicCounter[s] <= 0) return;
        flash(c, s); int n = c.relicCounter[s];
        c.addToTop(applyPowerAction(c, &c.player, &c.player, makeStrength(&c.player, n), n));
        c.addToTop(relicAboveAction(&c.player, s)); }, .counter = 0},
    {.cls = "PeacePipe"},
    {.cls = "GamblingChip", .preDraw = gamblingChipPre, .postDraw = gamblingChipPost},
    {.cls = "Toolbox", .preDraw = toolboxPre},
    // run-level (src/ui/proto.cpp and the rooms): Potion Belt's slots, Sacred Bark's potency, Black Star's elite
    // relic, Prayer Wheel's card reward, Singing Bowl's max HP, Frozen Eye's draw pile, Winged Greaves' flights,
    // Matryoshka's chest relics
    {.cls = "PotionBelt"}, {.cls = "SacredBark"}, {.cls = "BlackStar", .victory = blackStar}, {.cls = "PrayerWheel"},
    {.cls = "SingingBowl"}, {.cls = "FrozenEye"}, {.cls = "WingBoots", .counter = 3}, {.cls = "Matryoshka", .counter = 2},
    {.cls = "Shovel"},
    {.cls = "DreamCatcher"},
    {.cls = "Cauldron"},
    {.cls = "TinyHouse"},
    {.cls = "CallingBell"},
    {.cls = "MembershipCard"},
    {.cls = "MoltenEgg2"},
    {.cls = "ToxicEgg2"},
    {.cls = "FrozenEgg2"},
    {.cls = "DarkstonePeriapt"},
    {.cls = "EternalFeather"},
    {.cls = "QuestionCard"},
    {.cls = "WhiteBeast"},             // the X-cost cards add 2
    {.cls = "StrangeSpoon"},          // UseCardAction
    {.cls = "Waffle", .equip = [](RelicRun& r) { const bool full = blight(BL_FULL_BELLY); if (!full) r.maxHp = std::max(1, r.maxHp + modMaxHp(7)); r.hp = full ? std::min(r.maxHp, r.hp + r.maxHp / 2) : r.maxHp; }},
    // the Ironclad's
    {.cls = "Brimstone", .turnStart = brimstone},
    {.cls = "ChampionsBelt"},         // ApplyPowerAction calls its onTrigger
    {.cls = "CharonsAshes", .exhaust = charonsAshes},
    {.cls = "MagicFlower", .heal = magicFlower},
    // the events' relics
    {.cls = "FaceOfCleric", .victory = faceOfCleric},
    {.cls = "GremlinMask", .battleStart = gremlinMask},
    {.cls = "CultistMask", .battleStart = cultistMask},
    {.cls = "WarpedTongs", .postDraw = warpedTongs},
    {.cls = "MarkOfTheBloom", .heal = markOfTheBloom},
    {.cls = "OddMushroom"},           // VulnerablePower's 1.25 on the player
    {.cls = "SsserpentHead"},         // onEnterRoom (src/ui/proto.cpp): 50 gold in a ? room
    {.cls = "NlothsMask", .counter = 1},   // onChestOpenAfter (room_treasure.inl): the chest's relic is taken once
    {.cls = "SpiritPoop"}, {.cls = "Circlet", .counter = 1}, {.cls = "RedCirclet"},   // no effect
    {.cls = "PrismaticShard"},        // the card rewards (getRewardCards' anyColor) and one orb slot (Combat::start)
    {.cls = "PaperFrog"},             // VulnerablePower's 1.75
    {.cls = "SelfFormingClay", .hpLost = selfFormingClay},
    {"RedSkull", nullptr, redSkullStart, stopPulse, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, redSkullBloodied, redSkullNotBloodied},
};
// a converted mod's relic: one entry for all of them, its functions find the mod's own class (src/modding/bridge.cpp)
const Entry* modEntry(const RelicDef* r) {
    static Entry e = [] {
        const modding::RelicHooks h = modding::relicHooks(); Entry e{""};
        e.preDraw = h.preDraw; e.battleStart = h.battleStart; e.victory = h.victory; e.preBattle = h.preBattle; e.turnStart = h.turnStart; e.useCard = h.useCard; e.endTurn = h.endTurn; e.hpLost = h.hpLost;
        e.bloodied = h.bloodied; e.notBloodied = h.notBloodied; e.attackChange = h.attackChange; e.usePotion = h.usePotion; e.canPlay = h.canPlay; e.playCard = h.playCard; e.exhaust = h.exhaust; e.manualDiscard = h.manualDiscard;
        e.heal = h.heal; e.spawn = h.spawn; e.postDraw = h.postDraw; e.attacked = h.attacked; e.loseHpLast = h.loseHpLast; e.monsterDeath = h.monsterDeath; e.refreshHand = h.refreshHand; e.damageModify = h.damageModify;
        e.shuffle = h.shuffle; e.blockBroken = h.blockBroken; e.gainedBlock = h.gainedBlock; return e; }();
    e.counter = modding::relicCounterOf(r); e.energy = modding::relicEnergyOf(r); e.handSize = modding::relicHandOf(r); return &e;
}
const Entry* entry(const RelicDef* r) {
    if (r && modding::modOfRelic(r)) return modEntry(r);
    if (r) for (auto& e : kEntries) if (!std::strcmp(e.cls, r->cls)) return &e;
    return nullptr;
}
const Entry* entryAt(Combat& c, int slot) {
    if (slot < 0 || slot >= (int)c.relics.size()) return nullptr;
    if ((int)c.relicCounter.size() < (int)c.relics.size()) c.relicCounter.resize(c.relics.size(), -1);
    if ((int)c.relicState.size() < (int)c.relics.size()) c.relicState.resize(c.relics.size(), 0);
    return entry(c.relics[slot]);
}

} // namespace

bool relicPorted(const RelicDef* r) { return entry(r) != nullptr; }
void relicAtBattleStartPreDraw(Combat& c, int s) { if (auto* e = entryAt(c, s)) if (e->preDraw) e->preDraw(c, s); }
void relicAtBattleStart(Combat& c, int s) { if (auto* e = entryAt(c, s)) if (e->battleStart) e->battleStart(c, s); }
void relicOnVictory(Combat& c, int s) { if (auto* e = entryAt(c, s)) if (e->victory) e->victory(c, s); }
void relicOnEquip(const RelicDef* r, RelicRun& run) { if (auto* e = entry(r)) if (e->equip) e->equip(run); }
void relicAtPreBattle(Combat& c, int s) { if (auto* e = entryAt(c, s)) if (e->preBattle) e->preBattle(c, s); }
void relicAtTurnStart(Combat& c, int s) { if (auto* e = entryAt(c, s)) if (e->turnStart) e->turnStart(c, s); }
void relicOnUseCard(Combat& c, int s, Card& k) { if (auto* e = entryAt(c, s)) if (e->useCard) e->useCard(c, s, k); }
void relicOnPlayerEndTurn(Combat& c, int s) { if (auto* e = entryAt(c, s)) if (e->endTurn) e->endTurn(c, s); }
void relicWasHPLost(Combat& c, int s, int d) { if (auto* e = entryAt(c, s)) if (e->hpLost) e->hpLost(c, s, d); }
void relicOnBloodied(Combat& c, int s) { if (auto* e = entryAt(c, s)) if (e->bloodied) e->bloodied(c, s); }
void relicOnNotBloodied(Combat& c, int s) { if (auto* e = entryAt(c, s)) if (e->notBloodied) e->notBloodied(c, s); }
int relicOnAttackToChangeDamage(Combat& c, int s, DamageInfo& info, int d) {
    if (auto* e = entryAt(c, s)) if (e->attackChange) return e->attackChange(c, s, info, d);
    return d;
}
// usedUp(): grey for good, "This relic is used up.". The counter says so (Ancient Tea Set's -2 is only its charge)
bool relicUsedUp(const RelicDef* r, int counter) {
    if (!r) return false;
    if (!std::strcmp(r->cls, "Omamori")) return counter == 0;
    if (counter != -2) return false;
    for (const char* k : {"MawBank", "LizardTail", "Matryoshka", "WingBoots", "NlothsMask", "NeowsLament"}) if (!std::strcmp(r->cls, k)) return true;
    return false;
}
int relicInitialCounter(const RelicDef* r) { auto* e = entry(r); return e ? e->counter : -1; }
void relicOnUsePotion(Combat& c, int s) { if (auto* e = entryAt(c, s)) if (e->usePotion) e->usePotion(c, s); }
bool relicCanPlay(Combat& c, int s, const Card& k) { if (auto* e = entryAt(c, s)) if (e->canPlay) return e->canPlay(c, s, k); return true; }
void relicOnPlayCard(Combat& c, int s, Card& k) { if (auto* e = entryAt(c, s)) if (e->playCard) e->playCard(c, s, k); }
void relicOnExhaust(Combat& c, int s, Card& k) { if (auto* e = entryAt(c, s)) if (e->exhaust) e->exhaust(c, s, k); }
void relicOnManualDiscard(Combat& c, int s) { if (auto* e = entryAt(c, s)) if (e->manualDiscard) e->manualDiscard(c, s); }
int relicOnPlayerHeal(Combat& c, int s, int n) { if (auto* e = entryAt(c, s)) if (e->heal) return e->heal(c, s, n); return n; }
void relicOnSpawnMonster(Combat& c, int s, Monster& m) { if (auto* e = entryAt(c, s)) if (e->spawn) e->spawn(c, s, m); }
void relicAtTurnStartPostDraw(Combat& c, int s) { if (auto* e = entryAt(c, s)) if (e->postDraw) e->postDraw(c, s); }
int relicOnAttacked(Combat& c, int s, DamageInfo& i, int d) { if (auto* e = entryAt(c, s)) if (e->attacked) return e->attacked(c, s, i, d); return d; }
int relicOnLoseHpLast(Combat& c, int s, int d) { if (auto* e = entryAt(c, s)) if (e->loseHpLast) return e->loseHpLast(c, s, d); return d; }
void relicOnMonsterDeath(Combat& c, int s, Monster& m) { if (auto* e = entryAt(c, s)) if (e->monsterDeath) e->monsterDeath(c, s, m); }
void relicOnRefreshHand(Combat& c, int s) { if (auto* e = entryAt(c, s)) if (e->refreshHand) e->refreshHand(c, s); }
float relicAtDamageModify(Combat& c, int s, float d, const Card& k) { if (auto* e = entryAt(c, s)) if (e->damageModify) return e->damageModify(c, s, d, k); return d; }
void relicOnShuffle(Combat& c, int s) { if (auto* e = entryAt(c, s)) if (e->shuffle) e->shuffle(c, s); }
void relicOnPlayerGainedBlock(Combat& c, int s) { if (auto* e = entryAt(c, s)) if (e->gainedBlock) e->gainedBlock(c, s); }
void relicOnBlockBroken(Combat& c, int s, Monster& m) { if (auto* e = entryAt(c, s)) if (e->blockBroken) e->blockBroken(c, s, m); }
// MeatOnTheBone.onTrigger (AbstractRoom.endBattle, before onVictory): at half HP or less, heal 12
void relicEndBattle(Combat& c) {
    int s = c.relicSlot("Meat on the Bone");
    if (s < 0 || c.player.currentHealth <= 0 || c.player.currentHealth > c.player.maxHealth / 2.0f) return;
    flash(c, s); c.log(CombatEvent::RelicAbove, &c.player, s);
    int b = c.player.currentHealth; c.player.heal(c, 12); c.log(CombatEvent::Heal, &c.player, c.player.currentHealth - b);
    stopPulse(c, s);
}
// LizardTail.onTrigger: once a run (counter -2 after), heal to half max HP instead of dying
bool relicSaveFromDeath(Combat& c) {
    int s = c.relicSlot("Lizard Tail");
    if (s < 0 || (int)c.relicCounter.size() <= s || c.relicCounter[s] != -1) return false;
    c.relicCounter[s] = -2;
    flash(c, s); c.addToTop(relicAboveAction(&c.player, s));
    int h = c.player.maxHealth / 2; if (h < 1) h = 1;
    c.player.heal(c, h); c.log(CombatEvent::Heal, &c.player, c.player.currentHealth);
    return true;
}
ActionPtr gamblingChipAction() { return std::make_unique<GamblingChipAction>(true); }   // Gambler's Brew: notChip
int relicMasterEnergy(const RelicDef* r) { auto* e = entry(r); return e ? e->energy : 0; }
int relicMasterHandSize(const RelicDef* r) { auto* e = entry(r); return e ? e->handSize : 0; }

} // namespace sts
