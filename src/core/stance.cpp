// The Watcher's stances: stances/* (Neutral, Wrath, Calm, Divinity) as Combat::stance, ChangeStanceAction, ScryAction,
// MantraPower and MarkPower. The rules only; the UI draws the aura, the particles and the border flash, and plays the
// stance sounds, from the StanceChange event.
#include "core/combat.h"
#include "core/card.h"
#include <algorithm>
#include <cstring>

namespace sts {

const char* stanceId(Stance s) {
    switch (s) {
        case Stance::Wrath: return "Wrath";
        case Stance::Calm: return "Calm";
        case Stance::Divinity: return "Divinity";
        default: return "Neutral";
    }
}

// WrathStance: NORMAL damage x2 both ways; DivinityStance: x3 given
float Combat::stanceGive(float d, DamageType t) const {
    if (t != DamageType::Normal) return d;
    return stance == Stance::Wrath ? d * 2.0f : stance == Stance::Divinity ? d * 3.0f : d;
}
float Combat::stanceReceive(float d, DamageType t) const {
    return t == DamageType::Normal && stance == Stance::Wrath ? d * 2.0f : d;
}
// DivinityStance.atStartOfTurn
void Combat::stanceAtStartOfTurn() {
    if (stance == Stance::Divinity) addToBottom(changeStanceAction(Stance::Neutral));
}

namespace {
void logWait(Combat& c, float sec) { c.log(CombatEvent::Vfx, nullptr, packVfx(Vfx::Wait, sec)); }

struct ChangeStanceAction : Action {
    Stance to;
    explicit ChangeStanceAction(Stance s) : to(s) {}
    void update(Combat& c) override {
        isDone = true;
        if (c.player.hasPower("CannotChangeStancePower")) return;
        const Stance old = c.stance;
        if (old != to) {
            for (size_t i = 0; i < c.player.powers.size(); i++) c.player.powers[i]->onChangeStance(c, old, to);
            if (int vl = c.relicSlot("VioletLotus"); vl >= 0 && old == Stance::Calm) {   // VioletLotus.onChangeStance
                c.log(CombatEvent::RelicFlash, &c.player, vl); c.addToBottom(gainEnergyAction(1));
            }
            if (old == Stance::Calm) c.addToBottom(gainEnergyAction(2));          // CalmStance.onExitStance
            c.stance = to;
            c.log(CombatEvent::StanceChange, &c.player, (int)to, stanceId(to), nullptr, (int)old);   // onEnterStance's sound and effects
            if (to == Stance::Divinity) c.addToBottom(gainEnergyAction(3));       // DivinityStance.onEnterStance
            c.uniqueStances[(int)to]++;
            // player.switchedStance (the cards' switchedStance: none of the Watcher's use it), then the discard pile's
            // triggerExhaustedCardsOnStanceChange (Flurry of Blows)
            std::vector<Card*> pile = c.discardPile;
            for (Card* k : pile) if (const CardHooks* h = findCardHooks(k->def->id)) if (h->onStanceChange) h->onStanceChange(c, *k);
        }
        c.onModifyPower();
        logWait(c, 0.1f);                                     // Settings.ACTION_DUR_FAST
    }
};

struct ScryAction : Action {
    bool opened = false;
    explicit ScryAction(int n) { amount = n; actionType = ActionType::CardManipulation; }
    static void scried(Combat& c) {                           // the discard pile's triggerOnScry (Weave)
        std::vector<Card*> pile = c.discardPile;
        for (Card* k : pile) if (const CardHooks* h = findCardHooks(k->def->id)) if (h->triggerOnScry) h->triggerOnScry(c, *k);
    }
    void update(Combat& c) override {
        if (opened) {
            std::vector<Card*> picks; if (!takePicks(c, picks)) return;
            for (Card* k : picks) {                           // drawPile.moveToDiscardPile
                auto it = std::find(c.drawPile.begin(), c.drawPile.end(), k);
                if (it != c.drawPile.end()) { c.drawPile.erase(it); c.moveToDiscardPile(k); }
            }
            scried(c);
            isDone = true; return;
        }
        isDone = true;
        if (int ge = c.relicSlot("GoldenEye"); ge >= 0) { c.log(CombatEvent::RelicFlash, &c.player, ge); amount += 2; }   // Golden Eye
        if (c.areMonstersBasicallyDead()) return;
        for (size_t i = 0; i < c.player.powers.size(); i++) c.player.powers[i]->onScry(c);
        if (c.drawPile.empty()) return;
        std::vector<Card*> tmp;                               // the pile from the top
        const int n = amount == -1 ? (int)c.drawPile.size() : std::min(amount, (int)c.drawPile.size());
        if (amount == -1) tmp.assign(c.drawPile.begin(), c.drawPile.end());
        else for (int i = 0; i < n; i++) tmp.push_back(c.drawPile[c.drawPile.size() - 1 - i]);
        c.choice = Combat::Choice(); c.choice.open = true; c.choice.from = tmp; c.choice.need = amount;
        c.choice.anyNumber = true; c.choice.tip = "@Scry";
        scried(c);
        opened = true; isDone = false;
    }
};

// MantraPower: each application counts toward mantraGained; at 10, Divinity, and 10 off
struct MantraPower : Power {
    MantraPower(Combat& c, Creature* o, int a) { id = "Mantra"; owner = o; amount = a; c.mantraGained += a; }
    void stackPower(Combat& c, int n) override {
        amount += n;
        if (amount >= 10) {
            c.addToTop(changeStanceAction(Stance::Divinity));
            amount -= 10;
            if (amount <= 0) c.addToTop(removeSpecificPowerAction(owner, owner, "Mantra"));
        }
    }
};
// MarkPower (Pressure Points): HP loss when a Pressure Points triggers the marks
struct MarkPower : Power {
    MarkPower(Creature* o, int a) { id = "PathToVictoryPower"; owner = o; amount = a; type = PowerType::Debuff; }
    void triggerMarks(Combat& c, Card& card) override {
        if (!std::strcmp(card.def->id, "PathToVictory")) c.addToBottom(loseHpAction(owner, nullptr, amount));
    }
};
}

ActionPtr changeStanceAction(Stance s) { return std::make_unique<ChangeStanceAction>(s); }
ActionPtr scryAction(int amount) { return std::make_unique<ScryAction>(amount); }
ActionPtr discardToHandAction(Card* card) {
    return lambdaAction([card](Combat& c) {
        auto it = std::find(c.discardPile.begin(), c.discardPile.end(), card);
        if (it != c.discardPile.end() && c.hand.size() < 10) {
            c.discardPile.erase(it);
            c.hand.push_back(card);
            card->applyPowers(c);
            c.log(CombatEvent::ToHand, &c.player, (int)card->uuid);
        }
        logWait(c, 0.1f);
    }, ActionType::CardManipulation);
}
std::unique_ptr<Power> makeMantra(Combat& c, Creature* owner, int amount) { return std::make_unique<MantraPower>(c, owner, amount); }
std::unique_ptr<Power> makeMark(Creature* owner, int amount) { return std::make_unique<MarkPower>(owner, amount); }

} // namespace sts
