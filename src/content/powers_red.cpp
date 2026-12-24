// The Ironclad's powers, following powers/*Power.java: hooks, the actions they queue and where (addToBot / addToTop).
// flash() is the UI's: a RelicFlash-like PowerApplied is not logged for it; the power's icon pulses from the event log.
#include "core/combat.h"
#include <cstring>
#include <algorithm>
#include <string>

namespace sts {

namespace {
struct RedPower : Power {
    RedPower(const char* pid, Creature* o, int a, PowerType t = PowerType::Buff) { id = pid; owner = o; amount = a; type = t; }
};
std::vector<int> matrix(Combat& c, int n) { return std::vector<int>(c.monsters.size(), n); }   // DamageInfo.createDamageMatrix(n, true)

struct Barricade : RedPower { explicit Barricade(Creature* o) : RedPower("Barricade", o, -1) {} };   // startOfPlayerTurn keeps the block

struct NoDraw : RedPower {
    explicit NoDraw(Creature* o) : RedPower("No Draw", o, -1, PowerType::Debuff) {}
    void atEndOfTurn(Combat& c, bool isPlayer) override { if (isPlayer) c.addToBottom(removeSpecificPowerAction(owner, owner, "No Draw")); }
};

struct Berserk : RedPower {
    Berserk(Creature* o, int a) : RedPower("Berserk", o, a) {}
    void atStartOfTurn(Combat& c) override { c.addToBottom(gainEnergyAction(amount)); powerFlash(c, *this); }
};

struct Brutality : RedPower {
    Brutality(Creature* o, int a) : RedPower("Brutality", o, a) {}
    void atStartOfTurnPostDraw(Combat& c) override {
        powerFlash(c, *this);
        c.addToBottom(drawCardAction(c, amount));
        c.addToBottom(loseHpAction(owner, owner, amount));
    }
};

struct Combust : RedPower {           // misc: hpLoss
    Combust(Creature* o, int a, int hp) : RedPower("Combust", o, a) { misc = hp; }
    void stackPower(Combat&, int n) override { amount += n; misc++; }
    void atEndOfTurn(Combat& c, bool) override {
        if (c.areMonstersBasicallyDead()) return;
        powerFlash(c, *this);
        c.addToBottom(loseHpAction(owner, owner, misc));      // LoseHPAction(.., FIRE)
        c.addToBottom(damageAllEnemiesAction(nullptr, matrix(c, amount), DamageType::Thorns, AttackEffect::Fire));
    }
};

struct Corruption : RedPower {
    explicit Corruption(Creature* o) : RedPower("Corruption", o, -1) {}
    void onCardDraw(Combat&, Card& k) override { if (k.type == CardType::Skill) k.setCostForTurn(-9); }
    void onUseCard(Combat& c, Card& k) override { if (k.type == CardType::Skill) { powerFlash(c, *this); k.exhaustOnUseOnce = true; } }   // action.exhaustCard
};

struct DarkEmbrace : RedPower {
    DarkEmbrace(Creature* o, int a) : RedPower("Dark Embrace", o, a) {}
    void onExhaust(Combat& c, Card&) override { if (!c.areMonstersBasicallyDead()) { powerFlash(c, *this); c.addToBottom(drawCardAction(c, amount)); } }
};

struct DemonForm : RedPower {
    DemonForm(Creature* o, int a) : RedPower("Demon Form", o, a) {}
    void atStartOfTurnPostDraw(Combat& c) override { powerFlash(c, *this); c.addToBottom(applyPowerAction(c, owner, owner, makeStrength(owner, amount), amount)); }
};

struct DoubleTap : RedPower {
    DoubleTap(Creature* o, int a) : RedPower("Double Tap", o, a) {}
    void onUseCard(Combat& c, Card& k) override {
        if ((k.flags & CF_PURGE_ON_USE) || k.type != CardType::Attack || amount <= 0) return;
        powerFlash(c, *this);
        Monster* m = c.useTarget;
        Card* tmp = c.makeStatEquivalentCopy(k);              // makeSameInstanceOf, purged once used
        c.limbo.push_back(tmp);
        if (m) tmp->calculateCardDamage(c, m);
        tmp->flags |= CF_PURGE_ON_USE;
        c.addCardQueueItem({tmp, m, k.energyOnUse, true}, true);
        if (--amount == 0) c.addToBottom(removeSpecificPowerAction(owner, owner, "Double Tap"));
    }
    void atEndOfTurn(Combat& c, bool isPlayer) override { if (isPlayer) c.addToBottom(removeSpecificPowerAction(owner, owner, "Double Tap")); }
};

struct Evolve : RedPower {
    Evolve(Creature* o, int a) : RedPower("Evolve", o, a) {}
    void onCardDraw(Combat& c, Card& k) override {
        if (k.type == CardType::Status && !owner->hasPower("No Draw")) { powerFlash(c, *this); c.addToBottom(drawCardAction(c, amount)); }
    }
};

struct FeelNoPain : RedPower {
    FeelNoPain(Creature* o, int a) : RedPower("Feel No Pain", o, a) {}
    void onExhaust(Combat& c, Card&) override { powerFlash(c, *this); c.addToBottom(gainBlockAction(owner, owner, amount)); }
};

struct FireBreathing : RedPower {
    FireBreathing(Creature* o, int a) : RedPower("Fire Breathing", o, a) {}
    void onCardDraw(Combat& c, Card& k) override {
        if (k.type != CardType::Status && k.type != CardType::Curse) return;
        powerFlash(c, *this);
        c.addToBottom(damageAllEnemiesAction(nullptr, matrix(c, amount), DamageType::Thorns, AttackEffect::Fire));
    }
};

struct FlameBarrier : RedPower {
    FlameBarrier(Creature* o, int a) : RedPower("Flame Barrier", o, a) {}
    int onAttacked(Combat& c, DamageInfo& info, int dmg) override {
        if (info.owner && info.type != DamageType::Thorns && info.type != DamageType::HpLoss && info.owner != owner) {
            powerFlash(c, *this);
            c.addToTop(damageAction(info.owner, DamageInfo(owner, amount, DamageType::Thorns), AttackEffect::Fire));
        }
        return dmg;
    }
    void atStartOfTurn(Combat& c) override { c.addToBottom(removeSpecificPowerAction(&c.player, &c.player, "Flame Barrier")); }
};

struct LoseStrength : RedPower {     // Flex
    LoseStrength(Creature* o, int a) : RedPower("Flex", o, a, PowerType::Debuff) {}
    void atEndOfTurn(Combat& c, bool) override {
        powerFlash(c, *this);
        c.addToBottom(applyPowerAction(c, owner, owner, makeStrength(owner, -amount), -amount));
        c.addToBottom(removeSpecificPowerAction(owner, owner, "Flex"));
    }
};

// ---- the potions' powers
struct LoseDexterity : RedPower {   // Speed Potion
    LoseDexterity(Creature* o, int a) : RedPower("DexLoss", o, a, PowerType::Debuff) {}
    void atEndOfTurn(Combat& c, bool) override {
        powerFlash(c, *this);
        c.addToBottom(applyPowerAction(c, owner, owner, makeDexterity(owner, -amount), -amount));
        c.addToBottom(removeSpecificPowerAction(owner, owner, "DexLoss"));
    }
};
struct Regen : RedPower {           // RegenPower: RegenAction heals, then the power counts down
    Regen(Creature* o, int a) : RedPower("Regeneration", o, a) {}
    void atEndOfTurn(Combat& c, bool) override {
        powerFlash(c, *this, false);                               // flashWithoutSound
        Creature* t = owner; int n = amount;                       // RegenAction(owner, amount)
        c.addToTop(lambdaAction([t, n](Combat& cc) {
            if (t->currentHealth > 0) { int b = t->currentHealth; t->heal(cc, n); cc.log(CombatEvent::Heal, t, t->currentHealth - b, {}, nullptr, CombatEvent::RegenTint); }
            for (size_t i = 0; i < t->powers.size(); i++) if (t->powers[i]->id == std::string("Regeneration")) {
                if (--t->powers[i]->amount == 0) { t->powers.erase(t->powers.begin() + i); cc.log(CombatEvent::PowerRemoved, t, 0, "Regeneration"); }
                break;
            }
        }, ActionType::Heal));
    }
};
struct Duplication : RedPower {     // DuplicationPower: the next card (any kind) is played twice
    Duplication(Creature* o, int a) : RedPower("DuplicationPower", o, a) {}
    void onUseCard(Combat& c, Card& k) override {
        if ((k.flags & CF_PURGE_ON_USE) || amount <= 0) return;
        powerFlash(c, *this);
        Monster* m = c.useTarget;
        Card* tmp = c.makeStatEquivalentCopy(k);
        c.limbo.push_back(tmp);
        if (m) tmp->calculateCardDamage(c, m);
        tmp->flags |= CF_PURGE_ON_USE;
        c.addCardQueueItem({tmp, m, k.energyOnUse, true}, true);
        if (--amount == 0) c.addToBottom(removeSpecificPowerAction(owner, owner, "DuplicationPower"));
    }
    void atEndOfRound(Combat& c) override {
        if (amount == 0) c.addToBottom(removeSpecificPowerAction(owner, owner, "DuplicationPower"));
        else c.addToBottom(reducePowerAction(owner, owner, "DuplicationPower", 1));
    }
};

struct Juggernaut : RedPower {
    Juggernaut(Creature* o, int a) : RedPower("Juggernaut", o, a) {}
    void onGainedBlock(Combat& c, float b) override {
        if (b <= 0.0f) return;
        powerFlash(c, *this);
        c.addToBottom(damageRandomEnemyAction(DamageInfo(owner, amount, DamageType::Thorns), AttackEffect::SlashHorizontal));
    }
};

struct Rage : RedPower {
    Rage(Creature* o, int a) : RedPower("Rage", o, a) {}
    void onUseCard(Combat& c, Card& k) override { if (k.type == CardType::Attack) { c.addToBottom(gainBlockAction(&c.player, &c.player, amount)); powerFlash(c, *this); } }
    void atEndOfTurn(Combat& c, bool) override { c.addToBottom(removeSpecificPowerAction(owner, owner, "Rage")); }
};

struct Rupture : RedPower {
    Rupture(Creature* o, int a) : RedPower("Rupture", o, a) {}
    void wasHPLost(Combat& c, DamageInfo& info, int dmg) override {
        if (dmg > 0 && info.owner == owner) { powerFlash(c, *this); c.addToTop(applyPowerAction(c, owner, owner, makeStrength(owner, amount), amount)); }
    }
};

// ---- the relics' powers
struct Vigor : RedPower {            // watcher/VigorPower (Akabeko)
    Vigor(Creature* o, int a) : RedPower("Vigor", o, a) {}
    float atDamageGive(float d, DamageType t, const Card*) override { return t == DamageType::Normal ? d + amount : d; }
    void onUseCard(Combat& c, Card& k) override { if (k.type == CardType::Attack) { powerFlash(c, *this); c.addToBottom(removeSpecificPowerAction(owner, owner, "Vigor")); } }
};
struct PenNib : RedPower {
    PenNib(Creature* o, int a) : RedPower("Pen Nib", o, a) { isTurnBased = true; priority = 6; }
    float atDamageGive(float d, DamageType t, const Card*) override { return t == DamageType::Normal ? d * 2.0f : d; }
    void onUseCard(Combat& c, Card& k) override { if (k.type == CardType::Attack) c.addToBottom(removeSpecificPowerAction(owner, owner, "Pen Nib")); }
};
struct Thorns : RedPower {
    Thorns(Creature* o, int a) : RedPower("Thorns", o, a) {}
    int onAttacked(Combat& c, DamageInfo& info, int dmg) override {
        if (info.type != DamageType::Thorns && info.type != DamageType::HpLoss && info.owner && info.owner != owner) {
            powerFlash(c, *this);
            c.addToTop(damageAction(info.owner, DamageInfo(owner, amount, DamageType::Thorns), AttackEffect::SlashHorizontal));
        }
        return dmg;
    }
};
// The relics' powers: BufferPower (Fossilized Helix), PlatedArmorPower (Thread and Needle), IntangiblePlayerPower
// (Incense Burner; AbstractPlayer.damage's cap to 1 is in Player::damage)
struct Buffer : RedPower {
    Buffer(Creature* o, int a) : RedPower("Buffer", o, a) {}
    int onAttackedToChangeDamage(Combat& c, DamageInfo&, int dmg) override {
        if (dmg > 0) c.addToTop(reducePowerAction(owner, owner, "Buffer", 1));
        return 0;
    }
};
struct PlatedArmor : RedPower {
    PlatedArmor(Creature* o, int a) : RedPower("Plated Armor", o, a) {}
    void stackPower(Combat&, int n) override { amount += n; if (amount > 999) amount = 999; }
    void wasHPLost(Combat& c, DamageInfo& info, int dmg) override {
        if (info.owner && info.owner != owner && info.type != DamageType::HpLoss && info.type != DamageType::Thorns && dmg > 0) {
            powerFlash(c, *this);
            c.addToBottom(reducePowerAction(owner, owner, "Plated Armor", 1));
        }
    }
    void atEndOfTurnPreEndTurnCards(Combat& c, bool) override { powerFlash(c, *this); c.addToBottom(gainBlockAction(owner, owner, amount)); }
    void onRemove(Combat& c) override { if (!owner->isPlayer) c.addToBottom(changeStateAction(static_cast<Monster*>(owner), "ARMOR_BREAK")); }
};
struct IntangiblePlayer : RedPower {
    IntangiblePlayer(Creature* o, int a) : RedPower("IntangiblePlayer", o, a) { priority = 75; }
    float atDamageFinalReceive(float d, DamageType, const Card*) override { return d > 1.0f ? 1.0f : d; }
    void atEndOfRound(Combat& c) override {
        powerFlash(c, *this);
        if (amount == 0) c.addToBottom(removeSpecificPowerAction(owner, owner, "IntangiblePlayer"));
        else c.addToBottom(reducePowerAction(owner, owner, "IntangiblePlayer", 1));
    }
};
}

// ---- the colorless cards' powers
struct Magnetism : RedPower {
    Magnetism(Creature* o, int a) : RedPower("Magnetism", o, a) {}
    void atStartOfTurn(Combat& c) override {
        if (c.areMonstersBasicallyDead()) return;
        powerFlash(c, *this);
        for (int i = 0; i < amount; i++) c.addToBottom(makeTempCardInHandAction(trulyRandomColorlessCardInCombat(c), 1));
    }
};
struct Mayhem : RedPower {
    Mayhem(Creature* o, int a) : RedPower("Mayhem", o, a) {}
    void atStartOfTurn(Combat& c) override {
        powerFlash(c, *this);
        for (int i = 0; i < amount; i++)                     // the target is drawn when the inner action runs
            c.addToBottom(lambdaAction([](Combat& cc) { cc.addToBottom(playTopCardAction(cc.randomMonster(cc.rng->cardRandomRng), false)); }));
    }
};
struct Panache : RedPower {          // amount: cards left this turn (5); misc: the damage
    Panache(Creature* o, int dmg) : RedPower("Panache", o, 5) { misc = dmg; }
    void stackPower(Combat&, int n) override { misc += n; }
    void onUseCard(Combat& c, Card&) override {
        if (--amount == 0) {
            powerFlash(c, *this);
            amount = 5;
            c.addToBottom(damageAllEnemiesAction(&c.player, matrix(c, misc), DamageType::Thorns, AttackEffect::SlashDiagonal));
        }
    }
    void atStartOfTurn(Combat&) override { amount = 5; }
};
struct Sadistic : RedPower {
    Sadistic(Creature* o, int a) : RedPower("Sadistic", o, a) {}
    void onApplyPower(Combat& c, const Power& pw, Creature* target, Creature* source) override {
        if (pw.type == PowerType::Debuff && pw.id != "Shackled" && source == owner && target != owner && !target->hasPower("Artifact")) {
            powerFlash(c, *this);
            c.addToBottom(damageAction(target, DamageInfo(owner, amount, DamageType::Thorns), AttackEffect::Fire));
        }
    }
};
int g_bombIdOffset = 0;              // TheBombPower.bombIdOffset (static: never reset)
struct TheBomb : RedPower {          // amount: turns; misc: the damage
    TheBomb(Creature* o, int turns, int dmg) : RedPower("TheBomb", o, turns) { id = "TheBomb" + std::to_string(g_bombIdOffset++); misc = dmg; }
    void atEndOfTurn(Combat& c, bool) override {
        if (c.areMonstersBasicallyDead()) return;
        c.addToBottom(reducePowerAction(owner, owner, id.c_str(), 1));
        if (amount == 1) c.addToBottom(damageAllEnemiesAction(nullptr, matrix(c, misc), DamageType::Thorns, AttackEffect::Fire));
    }
};
struct NoBlock : RedPower {          // Panic Button
    bool justApplied = false;
    NoBlock(Combat& c, Creature* o, int a, bool fromMonster) : RedPower("NoBlockPower", o, a, PowerType::Debuff) {
        isTurnBased = true; if (c.turnHasEnded && fromMonster) justApplied = true; }
    void atEndOfRound(Combat& c) override {
        if (justApplied) { justApplied = false; return; }
        if (amount == 0) c.addToBottom(removeSpecificPowerAction(owner, owner, "NoBlockPower"));
        else c.addToBottom(reducePowerAction(owner, owner, "NoBlockPower", 1));
    }
    float modifyBlockLast(float) override { return 0.0f; }
};
struct Shackled : RedPower {         // GainStrengthPower (Dark Shackles)
    Shackled(Creature* o, int a) : RedPower("Shackled", o, std::clamp(a, -999, 999), PowerType::Debuff) {}
    void stackPower(Combat& c, int n) override {
        amount = std::clamp(amount + n, -999, 999);
        if (amount == 0) c.addToTop(removeSpecificPowerAction(owner, owner, "Shackled"));
    }
    void reducePower(Combat& c, int n) override {
        amount = std::clamp(amount - n, -999, 999);
        if (amount == 0) c.addToTop(removeSpecificPowerAction(owner, owner, "Shackled"));
    }
    void atEndOfTurn(Combat& c, bool) override {
        powerFlash(c, *this);
        c.addToBottom(applyPowerAction(c, owner, owner, makeStrength(owner, amount), amount));
        c.addToBottom(removeSpecificPowerAction(owner, owner, "Shackled"));
    }
};

std::unique_ptr<Power> makeNoBlock(Combat& c, Creature* o, int a, bool fromMonster) { return std::make_unique<NoBlock>(c, o, a, fromMonster); }
std::unique_ptr<Power> makeRedPower(const char* pid, Creature* o, int a, int extra) {
    if (!std::strcmp(pid, "Magnetism")) return std::make_unique<Magnetism>(o, a);
    if (!std::strcmp(pid, "Mayhem")) return std::make_unique<Mayhem>(o, a);
    if (!std::strcmp(pid, "Panache")) return std::make_unique<Panache>(o, a);
    if (!std::strcmp(pid, "Sadistic")) return std::make_unique<Sadistic>(o, a);
    if (!std::strcmp(pid, "TheBomb")) return std::make_unique<TheBomb>(o, a, extra);
    if (!std::strcmp(pid, "Shackled")) return std::make_unique<Shackled>(o, a);
    auto is = [pid](const char* s) { return std::strcmp(pid, s) == 0; };
    if (is("Barricade")) return std::make_unique<Barricade>(o);
    if (is("No Draw")) return std::make_unique<NoDraw>(o);
    if (is("Berserk")) return std::make_unique<Berserk>(o, a);
    if (is("Brutality")) return std::make_unique<Brutality>(o, a);
    if (is("Combust")) return std::make_unique<Combust>(o, a, extra);
    if (is("Corruption")) return std::make_unique<Corruption>(o);
    if (is("Dark Embrace")) return std::make_unique<DarkEmbrace>(o, a);
    if (is("Demon Form")) return std::make_unique<DemonForm>(o, a);
    if (is("Double Tap")) return std::make_unique<DoubleTap>(o, a);
    if (is("DexLoss")) return std::make_unique<LoseDexterity>(o, a);
    if (is("Regeneration")) return std::make_unique<Regen>(o, a);
    if (is("DuplicationPower")) return std::make_unique<Duplication>(o, a);
    if (is("Evolve")) return std::make_unique<Evolve>(o, a);
    if (is("Feel No Pain")) return std::make_unique<FeelNoPain>(o, a);
    if (is("Fire Breathing")) return std::make_unique<FireBreathing>(o, a);
    if (is("Flame Barrier")) return std::make_unique<FlameBarrier>(o, a);
    if (is("Flex")) return std::make_unique<LoseStrength>(o, a);
    if (is("Juggernaut")) return std::make_unique<Juggernaut>(o, a);
    if (is("Rage")) return std::make_unique<Rage>(o, a);
    if (is("Rupture")) return std::make_unique<Rupture>(o, a);
    if (is("Vigor")) return std::make_unique<Vigor>(o, a);
    if (is("Pen Nib")) return std::make_unique<PenNib>(o, a);
    if (is("Thorns")) return std::make_unique<Thorns>(o, a);
    if (is("Buffer")) return std::make_unique<Buffer>(o, a);
    if (is("Plated Armor")) return std::make_unique<PlatedArmor>(o, a);
    if (is("IntangiblePlayer")) return std::make_unique<IntangiblePlayer>(o, a);
    return nullptr;
}

} // namespace sts
