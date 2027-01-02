// See combat.h. Comments name the original method each piece follows.
#include "core/lang.h"
#include "core/combat.h"
#include "modding/modding.h"
namespace sts { std::unique_ptr<Power> makeRegenerateMonster(Creature* owner, int amount); }   // src/content/beyond.cpp
#include "core/mods.h"
#include "core/potion.h"
#include "core/character.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace sts {
void (*powerGone)(const Power*) = nullptr;
void (*combatGone)(Combat*) = nullptr;
ModHooks modHooks;
static inline float modNum(Combat& c, Card& k, float v, Monster* m, CardNum w) { return modHooks.cardNumber ? modHooks.cardNumber(c, k, v, m, w) : v; }
static inline void modCard(Combat& c, Card& k, CardEv e, void* other = nullptr) { if (modHooks.cardEvent) modHooks.cardEvent(c, k, e, other); }

// ================================================================ powers
namespace {
void clamp999(int& a) { if (a >= 999) a = 999; if (a <= -999) a = -999; }

struct StrengthPower : Power {
    StrengthPower(Creature* o, int a) { id = "Strength"; owner = o; amount = a; clamp999(amount); canGoNegative = true; refresh(); }
    void refresh() { type = amount > 0 ? PowerType::Buff : PowerType::Debuff; }   // updateDescription
    void stackPower(Combat& c, int n) override {
        amount += n;
        if (amount == 0) c.addToTop(removeSpecificPowerAction(owner, owner, "Strength"));
        clamp999(amount); refresh();
        if (amount >= 50 && owner == &c.player) c.achieve("JAXXED");
    }
    void reducePower(Combat&, int n) override { amount -= n; clamp999(amount); refresh(); }
    float atDamageGive(float d, DamageType t, const Card*) override { return t == DamageType::Normal ? d + amount : d; }
};

struct DexterityPower : Power {
    DexterityPower(Creature* o, int a) { id = "Dexterity"; owner = o; amount = a; clamp999(amount); canGoNegative = true; refresh(); }
    void refresh() { type = amount > 0 ? PowerType::Buff : PowerType::Debuff; }
    void stackPower(Combat& c, int n) override {
        amount += n;
        if (amount == 0) c.addToTop(removeSpecificPowerAction(owner, owner, "Dexterity"));
        clamp999(amount); refresh();
    }
    void reducePower(Combat& c, int n) override {
        amount -= n;
        if (amount == 0) c.addToTop(removeSpecificPowerAction(owner, owner, "Dexterity"));
        clamp999(amount); refresh();
    }
    float modifyBlock(float b, const Card*) override { float v = b + amount; return v < 0.0f ? 0.0f : v; }
};

// Vulnerable / Weakened / Frail share the turn-based countdown (atEndOfRound).
struct TurnDebuff : Power {
    bool justApplied = false;
    void atEndOfRound(Combat& c) override {
        if (justApplied) { justApplied = false; return; }
        if (amount == 0) c.addToBottom(removeSpecificPowerAction(owner, owner, id.c_str()));
        else c.addToBottom(reducePowerAction(owner, owner, id.c_str(), 1));
    }
};

struct VulnerablePower : TurnDebuff {
    VulnerablePower(Combat& c, Creature* o, int a, bool fromMonster) {
        id = "Vulnerable"; owner = o; amount = a; type = PowerType::Debuff; isTurnBased = true;
        frog = o && !o->isPlayer && c.hasRelic("Paper Frog");
        mushroom = o && o->isPlayer && c.hasRelic("Odd Mushroom");
        if (c.turnHasEnded && fromMonster) justApplied = true;
    }
    // Paper Frog: 1.75 on monsters (Odd Mushroom's 1.25 on the player comes with that relic)
    bool frog = false, mushroom = false;
    float atDamageReceive(float d, DamageType t, const Card*) override { return t == DamageType::Normal ? d * (mushroom ? 1.25f : frog ? 1.75f : 1.5f) : d; }
};

struct WeakPower : TurnDebuff {
    WeakPower(Creature* o, int a, bool fromMonster) {
        id = "Weakened"; owner = o; amount = a; type = PowerType::Debuff; isTurnBased = true; priority = 99;
        if (fromMonster) justApplied = true;
    }
    // Paper Crane: 0.6 on monsters (set by ApplyPowerAction, which knows the relics)
    bool crane = false;
    float atDamageGive(float d, DamageType t, const Card*) override { return t == DamageType::Normal ? d * (crane ? 0.6f : 0.75f) : d; }
};

struct FrailPower : TurnDebuff {
    FrailPower(Creature* o, int a, bool fromMonster) {
        id = "Frail"; owner = o; amount = a; type = PowerType::Debuff; isTurnBased = true; priority = 10;
        if (fromMonster) justApplied = true;
    }
    float modifyBlock(float b, const Card*) override { return b * 0.75f; }
};

struct RitualPower : Power {
    bool skipFirst = true, onPlayer;
    RitualPower(Creature* o, int a, bool playerControlled) : onPlayer(playerControlled) { id = "Ritual"; owner = o; amount = a; }
    void atEndOfTurn(Combat& c, bool isPlayer) override {
        if (isPlayer) { powerFlash(c, *this); c.addToBottom(applyPowerAction(c, owner, owner, makeStrength(owner, amount), amount)); }
    }
    void atEndOfRound(Combat& c) override {
        if (onPlayer) return;
        if (!skipFirst) { powerFlash(c, *this); c.addToBottom(applyPowerAction(c, owner, owner, makeStrength(owner, amount), amount)); }
        else skipFirst = false;
    }
};
struct ArtifactPower : Power {
    ArtifactPower(Creature* o, int a) { id = "Artifact"; owner = o; amount = a; }
    void onSpecificTrigger(Combat& c) override {
        if (amount <= 0) c.addToTop(removeSpecificPowerAction(owner, owner, "Artifact"));
        else c.addToTop(reducePowerAction(owner, owner, "Artifact", 1));
    }
};

struct MetallicizePower : Power {
    MetallicizePower(Creature* o, int a) { id = "Metallicize"; owner = o; amount = a; }
    void atEndOfTurnPreEndTurnCards(Combat& c, bool) override { powerFlash(c, *this); c.addToBottom(gainBlockAction(owner, owner, amount)); }
};

struct EntanglePower : Power {     // Card::hasEnoughEnergy refuses attacks while it is on
    explicit EntanglePower(Creature* o) { id = "Entangled"; owner = o; amount = 1; isTurnBased = true; type = PowerType::Debuff; }
    void atEndOfTurn(Combat& c, bool isPlayer) override { if (isPlayer) c.addToBottom(removeSpecificPowerAction(owner, owner, "Entangled")); }
};

// CurlUpPower: the first unblocked, non-lethal normal hit curls the louse up (block once, then the power goes).
struct CurlUpPower : Power {
    bool triggered = false;
    CurlUpPower(Creature* o, int a) { id = "Curl Up"; owner = o; amount = a; }
    int onAttacked(Combat& c, DamageInfo& info, int dmg) override {
        if (!triggered && dmg < owner->currentHealth && dmg > 0 && info.owner && info.type == DamageType::Normal) {
            powerFlash(c, *this); triggered = true;
            c.addToBottom(changeStateAction(static_cast<Monster*>(owner), "CLOSED"));
            c.addToBottom(gainBlockAction(owner, owner, amount));
            c.addToBottom(removeSpecificPowerAction(owner, owner, "Curl Up"));
        }
        return dmg;
    }
};

// AngryPower (Gremlin Warrior): every unblocked normal hit gives Strength, applied on top of the queue.
struct AngryPower : Power {
    AngryPower(Creature* o, int a) { id = "Angry"; owner = o; amount = a; }
    int onAttacked(Combat& c, DamageInfo& info, int dmg) override {
        if (info.owner && dmg > 0 && info.type != DamageType::HpLoss && info.type != DamageType::Thorns) {
            c.addToTop(applyPowerAction(c, owner, owner, makeStrength(owner, amount), amount)); powerFlash(c, *this);
        }
        return dmg;
    }
};

// SporeCloudPower (Fungi Beast): on death, Vulnerable to the player unless the battle is ending (isBattleEnding).
struct SporeCloudPower : Power {
    SporeCloudPower(Creature* o, int a) { id = "Spore Cloud"; owner = o; amount = a; }
    void onDeath(Combat& c) override {
        if (c.isBattleOver || c.areMonstersBasicallyDead()) return;
        c.log(CombatEvent::Sfx, nullptr, 0, "SPORE_CLOUD_RELEASE"); powerFlash(c, *this, false);   // flashWithoutSound
        c.addToTop(applyPowerAction(c, &c.player, nullptr, makeVulnerable(c, &c.player, amount, true), amount));
    }
};

// AngerPower (Gremlin Nob, "Enrage"): every Skill the player plays gives Strength, on top of the queue.
struct AngerPower : Power {
    AngerPower(Creature* o, int a) { id = "Anger"; owner = o; amount = a; }
    void onUseCard(Combat& c, Card& card) override {
        if (card.type == CardType::Skill) { c.addToTop(applyPowerAction(c, owner, owner, makeStrength(owner, amount), amount)); powerFlash(c, *this); }
    }
};

// SharpHidePower (The Guardian's Defensive Mode): every Attack the player plays deals its amount back as THORNS.
struct SharpHidePower : Power {
    SharpHidePower(Creature* o, int a) { id = "Sharp Hide"; owner = o; amount = a; }
    void onUseCard(Combat& c, Card& card) override {
        if (card.type != CardType::Attack) return;
        powerFlash(c, *this);
        c.addToBottom(damageAction(&c.player, DamageInfo(owner, amount, DamageType::Thorns), AttackEffect::SlashHorizontal));
    }
};

// Powers with no hooks of their own (Thievery, Split): shown on the unit, the monster does the work.
struct MarkerPower : Power {
    MarkerPower(Creature* o, const char* pid, int a) { id = pid; owner = o; amount = a; }
};
} // namespace

std::unique_ptr<Power> makeAnger(Creature* o, int a) { return std::make_unique<AngerPower>(o, a); }
std::unique_ptr<Power> makeSharpHide(Creature* o, int a) { return std::make_unique<SharpHidePower>(o, a); }
std::unique_ptr<Power> makeAngry(Creature* o, int a) { return std::make_unique<AngryPower>(o, a); }
std::unique_ptr<Power> makeSporeCloud(Creature* o, int a) { return std::make_unique<SporeCloudPower>(o, a); }
std::unique_ptr<Power> makeMarkerPower(Creature* o, const char* pid, int a) { return std::make_unique<MarkerPower>(o, pid, a); }
std::unique_ptr<Power> makeCurlUp(Creature* o, int a) { return std::make_unique<CurlUpPower>(o, a); }
std::unique_ptr<Power> makeArtifact(Creature* o, int a) { return std::make_unique<ArtifactPower>(o, a); }
std::unique_ptr<Power> makeMetallicize(Creature* o, int a) { return std::make_unique<MetallicizePower>(o, a); }
std::unique_ptr<Power> makeEntangle(Creature* o) { return std::make_unique<EntanglePower>(o); }
std::unique_ptr<Power> makeStrength(Creature* o, int a) { return std::make_unique<StrengthPower>(o, a); }
std::unique_ptr<Power> makeDexterity(Creature* o, int a) { return std::make_unique<DexterityPower>(o, a); }
std::unique_ptr<Power> makeVulnerable(Combat& c, Creature* o, int a, bool m) { return std::make_unique<VulnerablePower>(c, o, a, m); }
// ConfusionPower (Snecko Eye): a drawn card with a cost gets cardRandomRng.random(3)
namespace {
struct ConfusionPower : Power {
    explicit ConfusionPower(Creature* o) { id = "Confusion"; owner = o; type = PowerType::Debuff; priority = 0; }
    void onCardDraw(Combat& c, Card& k) override {
        if (k.cost < 0) return;
        int n = c.rng->cardRandomRng.random((int32_t)3);
        if (k.cost != n) { k.cost = n; k.costForTurn = n; }
        k.freeToPlayOnce = false;
    }
};
// NextTurnBlockPower: at the start of the turn its block, then it goes (FlashAtkImgEffect SHIELD)
struct NextTurnBlockPower : Power {
    NextTurnBlockPower(Creature* o, int a) { id = "Next Turn Block"; owner = o; amount = a; }
    void atStartOfTurn(Combat& c) override {
        powerFlash(c, *this);
        c.log(CombatEvent::AttackFx, owner, (int)AttackEffect::Shield);
        c.addToBottom(gainBlockAction(owner, owner, amount));
        c.addToBottom(removeSpecificPowerAction(owner, owner, "Next Turn Block"));
    }
};
}
std::unique_ptr<Power> makeConfusion(Creature* o) { return std::make_unique<ConfusionPower>(o); }
std::unique_ptr<Power> makeNextTurnBlock(Creature* o, int a) { return std::make_unique<NextTurnBlockPower>(o, a); }
namespace {
// PoisonLoseHpAction: the POISON flash at once, 0.33 s, then HP loss of the poison's amount from its source, the
// poison one less (gone at 0), then WaitAction(0.1)
struct PoisonLoseHpAction : Action {
    bool started = false;
    PoisonLoseHpAction(Creature* t, Creature* s, int a) { target = t; source = s; amount = a; actionType = ActionType::Damage; }
    void update(Combat& c) override {
        if (!started) {
            started = true; isDone = false;
            if (target->currentHealth > 0) c.log(CombatEvent::AttackFx, target, (int)AttackEffect::Poison);
            c.addToTop(vfxAction(nullptr, Vfx::Wait, 0.33f)); return;   // the action's own 0.33 s
        }
        isDone = true;
        if (target->currentHealth > 0) {
            DamageInfo in(source, amount, DamageType::HpLoss); target->damage(c, in);
            if (target->isDying && ++c.poisonKillCount == 3 && c.cls == PlayerClass::Silent) c.achieve("PLAGUE");
        }
        for (size_t i = 0; i < target->powers.size(); i++) {
            Power& p = *target->powers[i];
            if (p.id != "Poison") continue;
            if (--p.amount == 0) { target->powers.erase(target->powers.begin() + i); c.log(CombatEvent::PowerRemoved, target, 0, "Poison"); }
            break;
        }
        if (c.areMonstersBasicallyDead()) c.clearPostCombatActions();
        c.addToTop(vfxAction(nullptr, Vfx::Wait, 0.1f));
    }
};
// PoisonPower: a turn-based debuff; at its owner's turn start (in combat, monsters not all down) a PoisonLoseHpAction
struct PoisonPower : Power {
    Creature* src;
    PoisonPower(Creature* o, Creature* s, int a) : src(s) { id = "Poison"; owner = o; amount = std::min(a, 9999); type = PowerType::Debuff; isTurnBased = true; }
    void stackPower(Combat& c, int n) override {
        Power::stackPower(c, n);
        if (amount > 98 && c.cls == PlayerClass::Silent) c.achieve("CATALYST");
    }
    void atStartOfTurn(Combat& c) override {
        if (c.isBattleOver || c.areMonstersBasicallyDead()) return;
        c.log(CombatEvent::PowerFlash, owner, 0, id, nullptr, CombatEvent::Debuff);   // flashWithoutSound
        c.addToBottom(std::make_unique<PoisonLoseHpAction>(owner, src, amount));
    }
};
// EnergizedPower: at the next recharge its energy, then it goes
struct EnergizedPower : Power {
    EnergizedPower(Creature* o, int a) { id = "Energized"; owner = o; amount = std::min(a, 999); }
    void stackPower(Combat&, int n) override { amount = std::min(amount + n, 999); }
    void onEnergyRecharge(Combat& c) override {
        c.log(CombatEvent::PowerFlash, owner, 1, id);
        c.energy += amount;                              // player.gainEnergy
        c.addToBottom(removeSpecificPowerAction(owner, owner, "Energized"));
    }
};
}
std::unique_ptr<Power> makePoison(Creature* o, Creature* s, int a) { return std::make_unique<PoisonPower>(o, s, a); }
std::unique_ptr<Power> makeEnergized(Creature* o, int a) { return std::make_unique<EnergizedPower>(o, a); }
std::unique_ptr<Power> makeWeak(Creature* o, int a, bool m) { return std::make_unique<WeakPower>(o, a, m); }
std::unique_ptr<Power> makeFrail(Creature* o, int a, bool m) { return std::make_unique<FrailPower>(o, a, m); }
std::unique_ptr<Power> makeRitual(Creature* o, int a, bool p) { return std::make_unique<RitualPower>(o, a, p); }

// ================================================================ creatures
Power* Creature::getPower(const char* pid) const {
    for (auto& p : powers) if (p->id == pid) return p.get();
    return nullptr;
}

// AbstractCreature.addBlock
void Creature::addBlock(Combat& c, int amount) {
    float tmp = (float)amount;
    if (isPlayer && tmp > 0.0f) for (size_t i = 0; i < powers.size(); i++) powers[i]->onGainedBlock(c, tmp);
    if (isPlayer && tmp > 0.0f) for (int i = 0; i < (int)c.relics.size(); i++) relicOnPlayerGainedBlock(c, i);
    currentBlock += gdxFloor(tmp);
    if (currentBlock > 999) currentBlock = 999;
}

void Creature::loseBlock(int amount) {
    if (isPlayer && modHooks.loseBlock) amount = modHooks.loseBlock(amount);
    currentBlock -= amount;
    if (currentBlock < 0) currentBlock = 0;
}

// AbstractCreature.decrementBlock
int Creature::decrementBlock(DamageInfo& info, int dmg) {
    blockedShown = 0; blockTook = 0;
    if (info.type != DamageType::HpLoss && currentBlock > 0) {
        blockedShown = dmg > currentBlock ? currentBlock : dmg < currentBlock ? dmg : 0;   // BlockedNumberEffect's number
        blockTook = dmg >= currentBlock ? CombatEvent::BlockBroke : CombatEvent::BlockHeld;
        if (dmg > currentBlock) { dmg -= currentBlock; loseBlock(); }
        else if (dmg == currentBlock) { dmg = 0; loseBlock(); }
        else { loseBlock(dmg); dmg = 0; }
    }
    return dmg;
}

void Creature::heal(Combat& c, int amount) {
    lastHeal = 0;
    if (isDying) return;
    if (isPlayer && blight(BL_FULL_BELLY)) amount = std::max(1, amount / 2);
    if (isPlayer) for (int i = 0; i < (int)c.relics.size(); i++) amount = relicOnPlayerHeal(c, i, amount);
    lastHeal = std::max(0, amount);
    if (healLog && lastHeal) healLog->push_back(lastHeal);
    currentHealth += amount;
    if (currentHealth > maxHealth) currentHealth = maxHealth;
    if (isPlayer) {                                // AbstractPlayer.heal: back over half HP
        Player& p = static_cast<Player&>(*this);
        if (currentHealth > maxHealth / 2.0f && p.isBloodied) {
            p.isBloodied = false;
            for (int i = 0; i < (int)c.relics.size(); i++) relicOnNotBloodied(c, i);
        }
    }
}

// DamageInfo.applyPowers: a monster's hit passes the player's stance as it is received (whoever the target), the
// player's own as it is given
void DamageInfo::applyPowers(Combat& c, Creature* o, Creature* t) {
    output = base;
    float tmp = (float)output;
    if (!o->isPlayer && blight(BL_DEADLY)) tmp *= deadlyMod();
    for (auto& p : o->powers) tmp = p->atDamageGive(tmp, type);
    if (o->isPlayer) tmp = c.stanceGive(tmp, type);
    for (auto& p : t->powers) tmp = p->atDamageReceive(tmp, type);
    if (!o->isPlayer) tmp = c.stanceReceive(tmp, type);
    for (auto& p : o->powers) tmp = p->atDamageFinalGive(tmp, type);
    for (auto& p : t->powers) tmp = p->atDamageFinalReceive(tmp, type);
    output = gdxFloor(tmp);
    if (output < 0) output = 0;
}

// AbstractPlayer.damage (relics, potions and card triggers come later)
void Player::damage(Combat& c, DamageInfo& info) {
    const int over = std::min(50, std::max(0, info.output - currentHealth));
    // Ironclad.damage: the hit animation when the attack gets through block
    if (info.owner && info.type != DamageType::Thorns && info.output - currentBlock > 0) c.animate(this, "Hit|Idle*", 0.6f);
    int dmg = info.output;
    if (dmg < 0) dmg = 0;
    if (dmg > 1 && hasPower("IntangiblePlayer")) dmg = 1;
    const int hadBlock = currentBlock;
    if (modHooks.damaged) dmg = std::max(0, modHooks.damaged(c, dmg, info));
    dmg = decrementBlock(info, dmg);
    if (info.owner == this) for (int i = 0; i < (int)c.relics.size(); i++) dmg = relicOnAttackToChangeDamage(c, i, info, dmg);
    if (info.owner) for (auto& p : info.owner->powers) dmg = p->onAttackToChangeDamage(c, info, dmg);
    for (auto& p : powers) dmg = p->onAttackedToChangeDamage(c, info, dmg);
    if (info.owner) for (auto& p : powers) dmg = p->onAttacked(c, info, dmg);
    if (info.owner) for (int i = 0; i < (int)c.relics.size(); i++) dmg = relicOnAttacked(c, i, info, dmg);
    for (int i = 0; i < (int)c.relics.size(); i++) dmg = relicOnLoseHpLast(c, i, dmg);
    lastDamageTaken = std::min(dmg, currentHealth);
    if (dmg > 0) {
        for (auto& p : powers) dmg = p->onLoseHp(c, dmg);
        for (auto& p : powers) p->wasHPLost(c, info, dmg);
        for (int i = 0; i < (int)c.relics.size(); i++) relicWasHPLost(c, i, dmg);
        if (info.owner) for (auto& p : info.owner->powers) p->onInflictDamage(c, info, dmg, this);
        if (info.type == DamageType::HpLoss) c.hpLossThisCombat += dmg;   // GameActionManager (Champion, Perfect)
        c.damageReceivedThisCombat += dmg;
        currentHealth -= dmg;
        if (dmg > 0 && c.inCombat) {               // updateCardsOnDamage: hand, discard, draw pile
            for (auto* pile : {&c.hand, &c.discardPile, &c.drawPile})
                for (Card* k : *pile) if (const CardHooks* h = findCardHooks(k->def->id)) if (h->tookDamage) h->tookDamage(c, *k);
            damagedThisCombat++;
        }
        c.log(CombatEvent::Damage, this, dmg, blockedShown ? std::to_string(blockedShown) : std::string(), info.owner, blockTook);
        if (currentHealth < 0) currentHealth = 0;
        if (currentHealth <= maxHealth / 2.0f && !isBloodied) {
            isBloodied = true;
            for (int i = 0; i < (int)c.relics.size(); i++) relicOnBloodied(c, i);
        }
        if (currentHealth < 1) {
            currentHealth = 0; overHit = over; c.log(CombatEvent::Downed, this, 0);
            if (c.relicSlot("Mark of the Bloom") < 0) {   // Fairy in a Bottle first, then Lizard Tail
                if (potionSaveFromDeath(c)) return;
                if (relicSaveFromDeath(c)) return;
            }
            isDead = true; if (currentBlock > 0) loseBlock(); c.log(CombatEvent::Death, this, 0);
        }
    } else {   // AbstractPlayer.damage: "Blocked" when block took it (still up, or just broken), else a 0
        c.log(CombatEvent::Damage, this, 0, blockedShown ? std::to_string(blockedShown) : std::string(), info.owner, (hadBlock > 0 ? CombatEvent::ShowBlocked : 0) | blockTook);
    }
}

// AbstractMonster.damage
void Monster::damage(Combat& c, DamageInfo& info) {
    const int over = std::min(50, std::max(0, info.output - currentHealth));
    if (info.output > 0 && hasPower("IntangiblePlayer")) info.output = 1;
    int dmg = info.output;
    if (isDying || isEscaping) return;
    if (dmg < 0) dmg = 0;
    const bool weakenedToZero = dmg == 0;
    const int hadBlock = currentBlock;
    dmg = decrementBlock(info, dmg);
    if (hadBlock > 0 && currentBlock == 0)          // AbstractCreature.brokeBlock: the relics' onBlockBroken
        for (int i = 0; i < (int)c.relics.size(); i++) relicOnBlockBroken(c, i, *this);
    if (info.owner == &c.player) for (int i = 0; i < (int)c.relics.size(); i++) dmg = relicOnAttackToChangeDamage(c, i, info, dmg);
    if (info.owner) for (auto& p : info.owner->powers) dmg = p->onAttackToChangeDamage(c, info, dmg);
    for (auto& p : powers) dmg = p->onAttackedToChangeDamage(c, info, dmg);
    for (auto& p : powers) p->wasHPLost(c, info, dmg);
    if (info.owner) for (size_t i = 0; i < info.owner->powers.size(); i++) info.owner->powers[i]->onAttack(c, info, dmg, this);
    for (auto& p : powers) dmg = p->onAttacked(c, info, dmg);
    lastDamageTaken = std::min(dmg, currentHealth);
    if (dmg > 0) {
        if (dmg >= 99) c.overkill = true;          // CardCrawlGame.overkill
        currentHealth -= dmg;
        if (currentHealth < 0) currentHealth = 0;
    }
    // AbstractMonster.damage (Blocked Damage option off): a hit block absorbed shows nothing; one weakened to 0 shows
    // "Blocked" if it took the last block, else a 0
    // (the option on: that hit shows "Blocked" too, AllBlocked)
    int shown = dmg > 0 ? 0 : weakenedToZero && currentBlock == 0 ? (hadBlock > 0 ? CombatEvent::ShowBlocked : 0) : CombatEvent::NoNumber | CombatEvent::AllBlocked;
    c.log(CombatEvent::Damage, this, dmg, blockedShown ? std::to_string(blockedShown) : std::string(), info.owner, shown | blockTook);
    if (currentHealth <= 0) {
        overHit = over; die(c);
        if (c.areMonstersBasicallyDead()) {             // cleanCardQueue
            auto& q = c.cardQueue;
            q.erase(std::remove_if(q.begin(), q.end(), [&](const CardQueueItem& i) {
                return std::find(c.hand.begin(), c.hand.end(), i.card) != c.hand.end(); }), q.end());
        }
        if (currentBlock > 0) loseBlock();
    }
}

void Monster::die(Combat& c, bool triggerRelics) {
    if (isDying) return;
    isDying = true;
    if (currentHealth <= 0 && triggerRelics) for (auto& p : powers) p->onDeath(c);
    if (triggerRelics) for (int i = 0; i < (int)c.relics.size(); i++) relicOnMonsterDeath(c, i, *this);
    if (c.areMonstersBasicallyDead()) c.limbo.clear();
    if (currentHealth < 0) currentHealth = 0;
    c.log(CombatEvent::Death, this, 0);
}

// AbstractMonster.escape (the escape timer is visual; isEscaping already counts as gone)
void Monster::escape(Combat& c) {
    isEscaping = true;
    c.log(CombatEvent::Escape, this, 0);
}

void Monster::setHp(Combat& c, int lo, int hi) {
    currentHealth = toughHp(c.rng->monsterHpRng.random(lo, hi));
    maxHealth = currentHealth;
}

void Monster::rollMove(Combat& c) { getMove(c, c.rng->aiRng.random((int32_t)99)); c.log(CombatEvent::MoveSet, this, nextMove); }

// The moves the original names in setMove(MOVES[i], ...) / SetMoveAction(this, MOVES[i], ...): monster id, move byte,
// the index into its monsters.json MOVES (the text is packed for the UI). Gremlin Nob's Skull Bash is named only as
// an Attack+Debuff; the Looter's opening Mug (getMove) has no name (Looter::getMove clears it).
namespace {
struct MoveNameRow { const char* id; int8_t move; int8_t idx; };
const MoveNameRow kMoveNames[] = {
    {"AcidSlime_L", 1, 0}, {"AcidSlime_L", 3, 1}, {"AcidSlime_L", 4, 2}, {"AcidSlime_M", 1, 0}, {"AcidSlime_M", 4, 1},
    {"Cultist", 3, 2}, {"FungiBeast", 2, 0}, {"GremlinFat", 2, 0}, {"GremlinNob", 2, 0}, {"GremlinTsundere", 1, 0},
    {"GremlinTsundere", 2, 1}, {"GremlinWizard", 1, 1}, {"GremlinWizard", 2, 0}, {"Hexaghost", 3, 0}, {"Hexaghost", 4, 1},
    {"Hexaghost", 6, 2}, {"JawWorm", 2, 0}, {"Lagavulin", 1, 0}, {"Looter", 1, 1}, {"Looter", 4, 0}, {"Mugger", 1, 1}, {"Mugger", 4, 0}, {"SnakePlant", 2, 0}, {"GremlinLeader", 2, 0}, {"Champ", 2, 0}, {"Champ", 3, 1}, {"Champ", 4, 2}, {"BronzeAutomaton", 2, 0}, {"Snecko", 1, 0}, {"Snecko", 3, 1}, {"Snecko", 2, 2},
    {"FuzzyLouseDefensive", 4, 0}, {"FuzzyLouseNormal", 4, 0}, {"SlaverBlue", 4, 0}, {"SlaverRed", 2, 1}, {"SlaverRed", 3, 0},
    {"SlimeBoss", 1, 0}, {"SlimeBoss", 2, 1}, {"SlimeBoss", 3, 2}, {"SlimeBoss", 4, 3}, {"SpikeSlime_L", 3, 1},
    {"SpikeSlime_L", 4, 0}, {"SpikeSlime_M", 4, 0}, {"TheGuardian", 1, 0}, {"TheGuardian", 2, 1}, {"TheGuardian", 4, 3},
    {"TheGuardian", 5, 4}, {"TheGuardian", 6, 5}, {"TheGuardian", 7, 6},
};
}

void Monster::setMove(int8_t next, Intent in, int baseDamage, int multiplier, bool isMulti) {
    moveName = -1;
    for (const auto& r : kMoveNames) if (r.move == next && id == r.id) moveName = r.idx;
    if (id == "GremlinNob" && next == 2 && in != Intent::AttackDebuff) moveName = -1;
    if (next != -1) moveHistory.push_back(next);
    move = {next, in, baseDamage, multiplier, isMulti};
}

void Monster::createIntent(Combat& c) {
    intentSeq++;
    intent = move.intent;
    nextMove = move.nextMove;
    intentMulti = -1;
    if (move.baseDamage > -1) {
        calculateDamage(c, move.baseDamage);
        if (move.isMultiDamage) intentMulti = move.multiplier;
    }
}

void Monster::calculateDamage(Combat& c, int dmg) {
    float tmp = (float)dmg;
    if (blight(BL_DEADLY)) tmp *= deadlyMod();
    for (auto& p : powers) tmp = p->atDamageGive(tmp, DamageType::Normal);
    for (auto& p : c.player.powers) tmp = p->atDamageReceive(tmp, DamageType::Normal);
    tmp = c.stanceReceive(tmp, DamageType::Normal);
    if (c.backAttack(*this)) tmp = (float)(int)(tmp * 1.5f);
    for (auto& p : powers) tmp = p->atDamageFinalGive(tmp, DamageType::Normal);
    for (auto& p : c.player.powers) tmp = p->atDamageFinalReceive(tmp, DamageType::Normal);
    dmg = gdxFloor(tmp);
    intentDmg = dmg < 0 ? 0 : dmg;
}

bool Combat::backAttack(const Monster& m) const {
    if (!player.hasPower("Surrounded")) return false;
    return playerFlip ? playerDrawX() < drawX(m) : playerDrawX() > drawX(m);
}

void Monster::applyPowers(Combat& c) {
    const bool back = c.backAttack(*this);
    if (back && !hasPower("BackAttack")) c.addToTop(applyPowerAction(c, this, nullptr, makeMarkerPower(this, "BackAttack", -1), -1));
    for (auto& d : damageInfos) {
        d.applyPowers(c, this, &c.player);
        if (back) d.output = (int)(d.output * 1.5f);
    }
    if (move.baseDamage > -1) calculateDamage(c, move.baseDamage);
}

// ================================================================ cards
namespace {
struct UseEntry { const char* id; CardUseFn fn; };
std::vector<UseEntry>& useTable() { static std::vector<UseEntry> t; return t; }
}
void registerCardUse(const char* id, CardUseFn fn) { useTable().push_back({id, fn}); }
CardUseFn findCardUse(const char* id) {
    for (auto& e : useTable()) if (std::strcmp(e.id, id) == 0) return e.fn;
    return nullptr;
}
namespace {
struct HookEntry { const char* id; CardHooks h; };
std::vector<HookEntry>& hookTable() { static std::vector<HookEntry> t; return t; }
}
void registerCardHooks(const char* id, CardHooks h) { hookTable().push_back({id, h}); }
const CardHooks* findCardHooks(const char* id) {
    // Asked for every card every frame, always with a CardDef's own id: remembered by its address
    static struct { const char* id = nullptr; const CardHooks* h = nullptr; size_t n = 0; } seen[256];
    auto& s = seen[((uintptr_t)id >> 2) % 256];
    if (s.id == id && s.n == hookTable().size()) return s.h;
    s.id = id; s.n = hookTable().size(); s.h = nullptr;
    for (auto& e : hookTable()) if (std::strcmp(e.id, id) == 0) { s.h = &e.h; break; }
    return s.h;
}

// AbstractCard.updateCost
void Card::updateCost(int amt) {
    if ((def && def->color == CardColor::Curse && std::strcmp(def->id, "Pride") != 0) ||
        (type == CardType::Status && (!def || std::strcmp(def->id, "Slimed") != 0))) return;
    int tmp = cost, diff = cost - costForTurn;
    tmp += amt; if (tmp < 0) tmp = 0;
    if (tmp != cost) { cost = tmp; costForTurn = cost - diff; if (costForTurn < 0) costForTurn = 0; }
}

void Card::upgrade() {
    if (!def) return;
    if (!std::strcmp(def->id, "Searing Blow")) {   // SearingBlow.upgrade: +4 + timesUpgraded, any number of times
        baseDamage += 4 + timesUpgraded; timesUpgraded++; upgraded = true; return;
    }
    if (upgraded) return;
    upgraded = true; timesUpgraded++;
    if (!std::strcmp(def->id, "Blood for Blood")) {   // BloodForBlood.upgrade: one cheaper than now (3 at most), +4
        int diff = costForTurn - cost; cost = cost < 4 ? cost - 1 : 3;   // upgradeBaseCost, then cost < 0 -> 0
        if (costForTurn > 0) costForTurn = cost + diff; if (costForTurn < 0) costForTurn = 0; if (cost < 0) cost = 0;
        baseDamage += 4; return;
    }
    for (int i = 0; i < def->upCount; i++) {
        const UpgradeOp& op = kUpgradeOps[def->upFirst + i];
        switch (op.kind) {
        case UpgradeKind::Damage: baseDamage += op.arg; break;
        case UpgradeKind::Block: baseBlock += op.arg; break;
        case UpgradeKind::Magic: baseMagicNumber += op.arg; magicNumber = baseMagicNumber; break;
        case UpgradeKind::BaseCost: {             // upgradeBaseCost: keep a combat cost change relative to the base
            int diff = costForTurn - cost; cost = op.arg; if (costForTurn > 0) costForTurn = cost + diff; if (costForTurn < 0) costForTurn = 0;
            break; }
        case UpgradeKind::SetFlag: flags |= (uint16_t)op.arg; break;
        case UpgradeKind::ClearFlag: flags &= (uint16_t)~op.arg; break;
        case UpgradeKind::SetTarget: target = (CardTarget)op.arg; break;
        case UpgradeKind::Description: break;
        }
    }
}

// AbstractCard.applyPowersToBlock
void Card::applyPowersToBlock(Combat& c) {
    float tmp = modNum(c, *this, (float)baseBlock, nullptr, CardNum::BaseBlock);
    if (modHooks.cardNumber) tmp = modNum(c, *this, (float)(int)tmp, nullptr, CardNum::Block);
    for (auto& p : c.player.powers) tmp = p->modifyBlock(tmp, this);
    for (auto& p : c.player.powers) tmp = p->modifyBlockLast(tmp);
    tmp = modNum(c, *this, tmp, nullptr, CardNum::BlockFinal);
    if (tmp < 0.0f) tmp = 0.0f;
    block = gdxFloor(tmp);
}

// AbstractCard.applyPowers (no target: what the hand shows)
void Card::applyPowers(Combat& c) {
    const CardHooks* h = def ? findCardHooks(def->id) : nullptr;
    if (h && h->applyInstead) { h->applyInstead(c, *this); return; }
    if (h && h->preCalc) h->preCalc(c, *this);
    applyPowersBase(c);
    if (h && h->postCalc) h->postCalc(c, *this);
}
static void modMagic(Combat& c, Card& k) { if (modHooks.cardNumber) if (const int n = (int)modNum(c, k, (float)k.baseMagicNumber, nullptr, CardNum::BaseMagic); n != k.baseMagicNumber) k.magicNumber = n; }
static float modBase(Combat& c, Card& k, Monster* m) { return modHooks.cardNumber ? (float)(int)modNum(c, k, (float)k.baseDamage, m, CardNum::BaseDamage) : (float)k.baseDamage; }
void Card::applyPowersBase(Combat& c) {
    struct Done { Combat& c; Card& k; ~Done() { modCard(c, k, CardEv::Applied); } } done{c, *this};
    modMagic(c, *this);
    applyPowersToBlock(c);
    auto give = [&](float tmp) {
        for (int i = 0; i < (int)c.relics.size(); i++) tmp = relicAtDamageModify(c, i, tmp, *this);
        tmp = modNum(c, *this, tmp, nullptr, CardNum::Damage);
        for (auto& p : c.player.powers) tmp = p->atDamageGive(tmp, damageTypeForTurn, this);
        tmp = c.stanceGive(tmp, damageTypeForTurn);
        tmp = modNum(c, *this, tmp, nullptr, CardNum::DamageFinal);
        for (auto& p : c.player.powers) tmp = p->atDamageFinalGive(tmp, damageTypeForTurn, this);
        return tmp < 0.0f ? 0.0f : tmp;
    };
    if (!isMultiDamage()) { damage = gdxFloor(give(modBase(c, *this, nullptr))); return; }
    multiDamage.assign(c.monsters.size(), 0);
    for (size_t i = 0; i < c.monsters.size(); i++) multiDamage[i] = gdxFloor(give(modBase(c, *this, nullptr)));
    damage = multiDamage.empty() ? 0 : multiDamage[0];
}

// AbstractCard.calculateCardDamage
void Card::calculateCardDamage(Combat& c, Monster* mo) {
    const CardHooks* h = def ? findCardHooks(def->id) : nullptr;
    if (h && h->calcInstead) { h->calcInstead(c, *this, mo); return; }
    if (h && h->preCalc) h->preCalc(c, *this);
    calculateCardDamageBase(c, mo);
    if (h && h->postCalc) h->postCalc(c, *this);
}
void Card::calculateCardDamageBase(Combat& c, Monster* mo) {
    struct Done { Combat& c; Card& k; Monster* m; ~Done() { modCard(c, k, CardEv::Calculated, m); } } done{c, *this, mo};
    modMagic(c, *this);
    applyPowersToBlock(c);
    auto& pp = c.player.powers;
    if (!isMultiDamage() && mo) {
        float tmp = modBase(c, *this, mo);
        for (int i = 0; i < (int)c.relics.size(); i++) tmp = relicAtDamageModify(c, i, tmp, *this);
        tmp = modNum(c, *this, tmp, mo, CardNum::Damage);
        for (auto& p : pp) tmp = p->atDamageGive(tmp, damageTypeForTurn, this);
        tmp = c.stanceGive(tmp, damageTypeForTurn);
        for (auto& p : mo->powers) tmp = p->atDamageReceive(tmp, damageTypeForTurn, this);
        tmp = modNum(c, *this, tmp, mo, CardNum::DamageFinal);
        for (auto& p : pp) tmp = p->atDamageFinalGive(tmp, damageTypeForTurn, this);
        for (auto& p : mo->powers) tmp = p->atDamageFinalReceive(tmp, damageTypeForTurn, this);
        if (tmp < 0.0f) tmp = 0.0f;
        damage = gdxFloor(tmp);
        return;
    }
    size_t n = c.monsters.size();
    std::vector<float> tmp(n, modBase(c, *this, mo));
    for (size_t i = 0; i < n; i++) for (int r = 0; r < (int)c.relics.size(); r++) tmp[i] = relicAtDamageModify(c, r, tmp[i], *this);
    if (modHooks.cardNumber) for (size_t i = 0; i < n; i++) tmp[i] = modNum(c, *this, tmp[i], c.monsters[i].get(), CardNum::Damage);
    for (size_t i = 0; i < n; i++) for (auto& p : pp) tmp[i] = p->atDamageGive(tmp[i], damageTypeForTurn, this);
    for (size_t i = 0; i < n; i++) tmp[i] = c.stanceGive(tmp[i], damageTypeForTurn);
    for (size_t i = 0; i < n; i++) { Monster* m = c.monsters[i].get();
        if (!m->isDying && !m->isEscaping) for (auto& p : m->powers) tmp[i] = p->atDamageReceive(tmp[i], damageTypeForTurn, this); }
    if (modHooks.cardNumber) for (size_t i = 0; i < n; i++) tmp[i] = modNum(c, *this, tmp[i], c.monsters[i].get(), CardNum::DamageFinal);
    for (size_t i = 0; i < n; i++) for (auto& p : pp) tmp[i] = p->atDamageFinalGive(tmp[i], damageTypeForTurn, this);
    for (size_t i = 0; i < n; i++) { Monster* m = c.monsters[i].get();
        if (!m->isDying && !m->isEscaping) for (auto& p : m->powers) tmp[i] = p->atDamageFinalReceive(tmp[i], damageTypeForTurn, this); }
    multiDamage.assign(n, 0);
    for (size_t i = 0; i < n; i++) multiDamage[i] = gdxFloor(tmp[i] < 0.0f ? 0.0f : tmp[i]);
    damage = n ? multiDamage[0] : 0;
}

bool Card::canUpgrade() const {
    if (def && !std::strcmp(def->id, "Searing Blow")) return true;
    if (type == CardType::Curse || type == CardType::Status) return false;
    return !upgraded;
}
void Card::setCostForTurn(int amt) {
    if (costForTurn >= 0) { costForTurn = amt; if (costForTurn < 0) costForTurn = 0; }
}
void Card::resetAttributes() {
    block = baseBlock; damage = baseDamage; magicNumber = baseMagicNumber;
    damageTypeForTurn = DamageType::Normal; costForTurn = cost;
}

bool Card::freeToPlay(const Combat& c) const {
    return freeToPlayOnce || (type == CardType::Attack && c.inCombat && c.player.hasPower("FreeAttackPower"));
}
bool Card::hasEnoughEnergy(Combat& c) const {
    if (modHooks.cardPlayable && !modHooks.cardPlayable(c, *this)) return false;
    if (c.turnHasEnded) return false;
    for (auto& p : c.player.powers) if (!p->canPlayCard(*this)) return false;
    if (c.player.hasPower("Entangled") && type == CardType::Attack) return false;
    for (int i = 0; i < (int)c.relics.size(); i++) if (!relicCanPlay(c, i, *this)) return false;
    if (type != CardType::Curse && blightN(BL_MAZE) >= kMazeCards) return false;   // Time Maze: canPlay
    // AbstractCard.hasEnoughEnergy asks every card in hand: Normality.canPlay (no more than 3 cards a turn)
    if (c.cardsPlayedThisTurn.size() >= 3) for (Card* h : c.hand) if (!std::strcmp(h->def->id, "Normality")) return false;
    return !(c.energy < costForTurn && !freeToPlay(c) && !isInAutoplay);
}

bool Card::canUse(Combat& c, Monster* m) const {
    const CardHooks* h = def ? findCardHooks(def->id) : nullptr;
    if (h && h->canUseInstead) return h->canUseInstead(c, *this, m);
    return canUseBase(c, m) && (!(h && h->canUse) || h->canUse(c, *this));
}
bool Card::canUseBase(Combat& c, Monster* m) const {
    if (type == CardType::Status && costForTurn < -1 && !c.hasRelic("Medical Kit")) return false;
    if (type == CardType::Curse && costForTurn < -1 && !c.hasRelic("Blue Candle")) return false;
    bool playable = (!(target == CardTarget::Enemy || target == CardTarget::SelfAndEnemy) || !m || !m->isDying) && !c.areMonstersBasicallyDead();
    return playable && hasEnoughEnergy(c);
}

// ================================================================ actions
namespace {
struct DamageAction : Action {
    DamageInfo info; DamageInfo* ref;            // monsters pass their own DamageInfo, read when the action runs
    int goldAmount = 0;                          // Looter / Mugger: stolen before the hit lands
    AttackEffect fx = AttackEffect::None;
    DamageAction(Creature* t, DamageInfo i, DamageInfo* r) : info(i), ref(r) {
        target = t; source = i.owner; amount = i.output; actionType = ActionType::Damage; }
    void update(Combat& c) override {
        DamageInfo& in = ref ? *ref : info;
        isDone = true;
        bool cancel = !target || (source && source->isDying) || target->isDeadOrEscaped();
        if (cancel && in.type != DamageType::Thorns) return;
        if (in.type != DamageType::Thorns && in.owner && (in.owner->isDying || in.owner->halfDead)) return;
        c.log(CombatEvent::AttackFx, target, (int)fx, {}, source);   // FlashAtkImgEffect, before the gold and the hit
        if (goldAmount != 0 && target->gold != 0) {            // stealGold
            if (target->gold < goldAmount) goldAmount = target->gold;
            target->gold -= goldAmount;
            c.log(CombatEvent::GoldLost, target, goldAmount, {}, source);
        }
        target->damage(c, in);
        if (c.areMonstersBasicallyDead()) c.clearPostCombatActions();
    }
};

struct GainBlockAction : Action {
    GainBlockAction(Creature* t, Creature* s, int a) { target = t; source = s; amount = a; actionType = ActionType::Block; }
    void update(Combat& c) override {
        isDone = true;
        if (target->isDying || target->isDead) return;
        target->addBlock(c, amount);
        c.log(CombatEvent::Block, target, amount);
        c.handApplyPowers();
    }
};

struct ApplyPowerAction : Action {
    std::unique_ptr<Power> p;
    ApplyPowerAction(Combat& c, Creature* t, Creature* s, std::unique_ptr<Power> pw, int stack) : p(std::move(pw)) {
        target = t; source = s; amount = stack; actionType = ActionType::Power;
        if (c.areMonstersBasicallyDead()) isDone = true;           // checked in the constructor in the original
        // Snake Skull: the player's Poison on another creature is one more (flashes in the constructor)
        if (int sk = c.relicSlot("Snake Skull"); sk >= 0 && s && s->isPlayer && t != s && p && p->id == "Poison") {
            c.log(CombatEvent::RelicFlash, &c.player, sk); p->amount++; amount++;
        }
        if (p && p->id == "Weakened" && t && !t->isPlayer && c.hasRelic("Paper Crane")) static_cast<WeakPower*>(p.get())->crane = true;
    }
    void update(Combat& c) override {
        if (isDone) return;
        isDone = true;
        if (!target || target->isDeadOrEscaped()) return;
        if (modHooks.powerApplied) modHooks.powerApplied(c, *p, target, source);
        // Ginger and Turnip: the player is immune to Weak and Frail ("Immune" over them, the relic flashes)
        for (auto [rid, pid] : {std::pair<const char*, const char*>{"Ginger", "Weakened"}, {"Turnip", "Frail"}}) {
            int s = c.relicSlot(rid);
            if (s >= 0 && target->isPlayer && p->id == pid) { c.log(CombatEvent::RelicFlash, &c.player, s); c.log(CombatEvent::PowerApplied, target, 0, "Immune"); return; }
        }
        if (source) for (auto& pw : std::vector<Power*>([&] { std::vector<Power*> v; for (auto& x : source->powers) v.push_back(x.get()); return v; }()))
            pw->onApplyPower(c, *p, target, source);                 // source.powers' onApplyPower (Sadistic Nature)
        // Champion Belt.onTrigger: Weak with the Vulnerable the player applies (not through Artifact)
        if (source && source->isPlayer && target != source && p->id == "Vulnerable" && !target->hasPower("Artifact"))
            for (int i = 0; i < (int)c.relics.size(); i++) if (!std::strcmp(c.relics[i]->id, "Champion Belt")) {
                c.addToBottom(relicAboveAction(&c.player, i));
                c.addToBottom(applyPowerAction(c, target, &c.player, makeWeak(target, 1, false), 1));
            }
        if (Power* art = target->getPower("Artifact"); art && p->type == PowerType::Debuff) {
            c.log(CombatEvent::PowerApplied, target, 0, "Negated");
            art->onSpecificTrigger(c);
            return;
        }
        const int deb = p->type == PowerType::Debuff ? CombatEvent::Debuff : 0;
        if (Power* have = target->getPower(p->id.c_str())) {
            have->stackPower(c, amount);
            c.log(CombatEvent::PowerApplied, target, amount, p->id, nullptr, CombatEvent::Stacked | deb);
            c.onModifyPower();
            return;
        }
        Power* raw = p.get();
        target->powers.push_back(std::move(p));
        std::stable_sort(target->powers.begin(), target->powers.end(),
                         [](const std::unique_ptr<Power>& a, const std::unique_ptr<Power>& b) { return a->priority < b->priority; });
        raw->onInitialApplication(c);
        c.log(CombatEvent::PowerApplied, target, amount, raw->id, nullptr, deb);
        c.onModifyPower();
    }
};

struct RemoveSpecificPowerAction : Action {
    std::string pid; Power* inst;
    RemoveSpecificPowerAction(Creature* t, Creature* s, std::string id, Power* i) : pid(std::move(id)), inst(i) {
        target = t; source = s; actionType = ActionType::Debuff; }
    void update(Combat& c) override {
        isDone = true;
        if (target->isDeadOrEscaped()) return;
        auto& v = target->powers;
        auto it = std::find_if(v.begin(), v.end(), [&](const std::unique_ptr<Power>& p) { return inst ? p.get() == inst : p->id == pid; });
        if (it == v.end()) return;
        std::unique_ptr<Power> gone = std::move(*it);
        v.erase(it);
        gone->onRemove(c);
        c.log(CombatEvent::PowerRemoved, target, 0, gone->id);
        c.onModifyPower();
        c.orbsUpdateDescription();
    }
};

struct ReducePowerAction : Action {
    std::string pid;
    ReducePowerAction(Creature* t, Creature* s, std::string id, int a) : pid(std::move(id)) {
        target = t; source = s; amount = a; actionType = ActionType::ReducePower; }
    void update(Combat& c) override {
        isDone = true;
        Power* p = target->getPower(pid.c_str());
        if (!p) return;
        if (amount < p->amount) { p->reducePower(c, amount); c.onModifyPower(); }
        else c.addToTop(std::make_unique<RemoveSpecificPowerAction>(target, source, pid, p));
    }
};

struct EmptyDeckShuffleAction : Action {
    EmptyDeckShuffleAction() { actionType = ActionType::Shuffle; }   // relics' onShuffle run here in the original
    void update(Combat& c) override {
        c.shufflePile(c.discardPile, c.rng->shuffleRng);
        for (Card* card : c.discardPile) c.drawPile.push_back(card);   // Soul.shuffle: addToTop in discard order
        c.discardPile.clear();
        c.log(CombatEvent::Shuffle, &c.player, (int)c.drawPile.size());
        for (int i = 0; i < (int)c.relics.size(); i++) relicOnShuffle(c, i);
        isDone = true;
    }
};

struct DrawCardAction : Action {
    bool started = false;               // the shuffle check ran (shuffleCheck in the original)
    bool clearHistory = true;           // clearDrawHistory: drawnCards starts afresh on the first update
    ActionPtr followUp;                 // followUpAction: on top once the draw ends, however it ends (Scrape)
    void end(Combat& c) { isDone = true; if (followUp) c.addToTop(std::move(followUp)); }
    DrawCardAction(Combat& c, int a, bool endTurnDraw) {
        target = &c.player; amount = a; actionType = ActionType::Draw;
        if (endTurnDraw) {                       // PlayerTurnEffect's constructor: energy and intents
            // EnergyManager.recharge: Ice Cream keeps what is left (Conserve is not an Ironclad power)
            int ic = c.relicSlot("Ice Cream");
            if (ic >= 0) {
                if (c.energy > 0) { c.log(CombatEvent::RelicFlash, &c.player, ic); c.addToTop(relicAboveAction(&c.player, ic)); }
                c.energy += c.player.energyMaster;
            } else c.energy = c.player.energyMaster;
            if (modHooks.recharged) modHooks.recharged(c);
            for (size_t i = 0; i < c.player.powers.size(); i++) c.player.powers[i]->onEnergyRecharge(c);   // PlayerTurnEffect
            for (auto& m : c.monsters) m->createIntent(c);
        }
    }
    void update(Combat& c) override {
        isDone = true;
        if (clearHistory) { clearHistory = false; c.drawnCards.clear(); }
        if (c.player.hasPower("No Draw") || amount <= 0) { end(c); return; }
        int deck = (int)c.drawPile.size(), disc = (int)c.discardPile.size(), hand = (int)c.hand.size();
        if (deck + disc == 0 || hand == 10) { end(c); return; }
        if (!started && amount + hand > 10) amount += 10 - (amount + hand);
        if (!started && amount > deck) {
            int rest = amount - deck;
            auto restDraw = std::make_unique<DrawCardAction>(c, rest, false);
            restDraw->clearHistory = false; restDraw->followUp = std::move(followUp);
            c.addToTop(std::move(restDraw));
            c.addToTop(std::make_unique<EmptyDeckShuffleAction>());
            if (deck != 0) { auto d = std::make_unique<DrawCardAction>(c, deck, false); d->clearHistory = false; c.addToTop(std::move(d)); }
            return;
        }
        // One card per update, as the original draws one per duration tick; the action stays current until done.
        if (c.drawPile.empty()) { end(c); return; }
        c.drawnCards.push_back(c.drawPile.back());
        c.drawOne();
        if (--amount > 0) { isDone = false; started = true; } else end(c);
    }
};

struct DiscardAtEndOfTurnAction : Action {
    void update(Combat& c) override {
        // Retain, Runic Pyramid, Equilibrium and triggerOnEndOfPlayerTurn (Burn, Decay...) come with those cards.
        // Each DiscardAction(endTurn) moves the top of the hand: the hand ends up in the pile in reverse order.
        // One card per update (the original queues one DiscardAction per card).
        // triggerOnEndOfPlayerTurn queues ExhaustSpecificCardAction on top of the discards, so ethereal cards
        // (Dazed...) leave first. The original shuffles the hand with an unseeded Random first; this port goes
        // from the top of the hand, which only changes the order inside the exhaust pile.
        // Runic Pyramid: no discards (the ethereal cards still exhaust).
        // Retained cards (retain, or the card's own Retain) sit out in limbo, then RestoreRetainedCardsAction gives
        // them back with retain cleared.
        const bool keep = c.hasRelic("Runic Pyramid");
        auto kept = [](const Card* k) { return k->retain || (k->flags & CF_RETAIN); };
        auto finish = [&] {
            isDone = true;
            for (Card* k : c.hand) if (kept(k)) {
                if (const CardHooks* h = findCardHooks(k->def->id); h && h->onRetained) h->onRetained(c, *k);
                modCard(c, *k, CardEv::Retained);
                k->retain = false;
            }
        };
        for (int i = (int)c.hand.size() - 1; i >= 0; i--)
            if ((c.hand[i]->flags & CF_ETHEREAL) && !kept(c.hand[i])) { c.moveToExhaustPile(c.hand[i]); return; }
        if (keep) { finish(); return; }
        for (int i = (int)c.hand.size() - 1; i >= 0; i--)
            if (!kept(c.hand[i])) { c.moveToDiscardPile(c.hand[i]); return; }
        finish();
    }
};

struct UseCardAction : Action {
    Card* card;
    UseCardAction(Card* cd) : card(cd) { actionType = card->exhaust() || card->exhaustOnUseOnce ? ActionType::Exhaust : ActionType::Use; }
    void update(Combat& c) override {
        isDone = true;
        c.reboundCard = false;                              // this action's reboundCard (Rebound sets it)
        if (!card->dontTriggerOnUseCard) {                  // onAfterUseCard: the player's powers, then each monster's
            for (size_t i = 0; i < c.player.powers.size(); i++) c.player.powers[i]->onAfterUseCard(c, *card);
            for (size_t m = 0; m < c.monsters.size(); m++)
                for (size_t i = 0; i < c.monsters[m]->powers.size(); i++) c.monsters[m]->powers[i]->onAfterUseCard(c, *card);
        }
        card->freeToPlayOnce = false;
        auto it = std::find(c.limbo.begin(), c.limbo.end(), card); if (it != c.limbo.end()) c.limbo.erase(it);
        if (card->flags & CF_PURGE_ON_USE) { c.log(CombatEvent::CardGone, &c.player, (int)card->uuid, {}, nullptr, 1); return; }   // ShowCardAndPoofAction
        if (card->type == CardType::Power) {                // the card is gone for the combat: ShowCardAction (0.2 s) on
            c.addToTop(vfxAction(nullptr, Vfx::Wait, 0.2f));   // top, then WaitAction(0.7F) over it, so 0.7 s and 0.2 s
            const int id = (int)card->uuid;                    // ShowCardAction's first frame: out of limbo, off the screen
            c.addToTop(lambdaAction([id](Combat& cc) { cc.log(CombatEvent::CardGone, &cc.player, id, {}, nullptr, 0); }));
            c.addToTop(vfxAction(nullptr, Vfx::Wait, 0.7f));
            c.handApplyPowers(); return;
        }
        bool ex = card->exhaust() || card->exhaustOnUseOnce, spoon = false;
        if (ex && c.hasRelic("Strange Spoon")) {   // half the time the card is not exhausted
            spoon = c.rng->cardRandomRng.randomBoolean();
            if (spoon) c.log(CombatEvent::RelicFlash, &c.player, c.relicSlot("Strange Spoon"));
        }
        if (ex && !spoon) c.moveToExhaustPile(card);
        else if (c.reboundCard) {          // hand.moveToDeck(card, false): on top of the draw pile
            c.drawPile.push_back(card);
            c.log(CombatEvent::ToDrawPile, &c.player, (int)card->uuid);
        }
        else if (card->flags & CF_SHUFFLE_BACK) {   // hand.moveToDeck(card, true): a random spot (Tantrum)
            if (c.drawPile.empty()) c.drawPile.push_back(card);
            else c.drawPile.insert(c.drawPile.begin() + c.rng->cardRandomRng.random((int32_t)c.drawPile.size() - 1), card);
            c.log(CombatEvent::ToDrawPile, &c.player, (int)card->uuid);
        }
        else c.moveToDiscardPile(card);
        c.reboundCard = false;
        card->exhaustOnUseOnce = false;
        card->dontTriggerOnUseCard = false;
    }
};

struct RollMoveAction : Action {
    Monster* m;
    explicit RollMoveAction(Monster* mm) : m(mm) {}
    void update(Combat& c) override { m->rollMove(c); isDone = true; }
};

struct MonsterStartTurnAction : Action {
    void update(Combat& c) override {         // MonsterGroup.applyPreTurnLogic
        for (auto& m : c.monsters) if (!m->isDying && !m->isEscaping) {
            if (!m->hasPower("Barricade")) m->loseBlock();
            for (auto& p : m->powers) p->atStartOfTurn(c);
        }
        isDone = true;
    }
};

struct GainEnergyAndEnableControlsAction : Action {
    // The energy comes at once; the action then runs out its 0.5 s, and the draw after it ticks 0.2 s before its
    // first card. The UI waits that out from this display-only event.
    void update(Combat& c) override {
        c.energy += c.player.energyMaster; c.turnHasEnded = false; isDone = true;
        c.log(CombatEvent::Vfx, nullptr, packVfx(Vfx::Wait, 0.7f));
    }
};

struct EndTurnAction : Action {
    void update(Combat& c) override { c.turnHasEnded = true; c.log(CombatEvent::EnemyTurn, nullptr, 0); isDone = true; }
};

// The anonymous action AbstractRoom.endTurn queues last.
struct EndTurnFollowUp : Action {
    void update(Combat& c) override {
        c.addToBottom(std::make_unique<EndTurnAction>());
        if (!c.skipMonsterTurn) c.addToBottom(std::make_unique<MonsterStartTurnAction>());
        c.monsterAttacksQueued = false;
        isDone = true;
    }
};

struct SetMoveAction : Action {
    Monster* m; EnemyMoveInfo mv;
    SetMoveAction(Monster* mm, EnemyMoveInfo v) : m(mm), mv(v) {}
    void update(Combat& c) override { m->setMove(mv.nextMove, mv.intent, mv.baseDamage, mv.multiplier, mv.isMultiDamage); c.log(CombatEvent::MoveSet, m, mv.nextMove); isDone = true; }
};

struct ChangeStateAction : Action {
    Monster* m; std::string st;
    ChangeStateAction(Monster* mm, const char* s) : m(mm), st(s) {}
    void update(Combat& c) override { isDone = true; if (!m->isDying) m->changeState(c, st.c_str()); }   // ChangeStateAction checks isDying
};

struct EscapeAction : Action {
    Monster* m;
    explicit EscapeAction(Monster* mm) : m(mm) { source = mm; actionType = ActionType::Text; }
    void update(Combat& c) override { isDone = true; m->escape(c); }
};

struct LoseBlockAction : Action {
    LoseBlockAction(Creature* t, int a) { target = t; amount = a; actionType = ActionType::Block; }
    void update(Combat&) override { isDone = true; if (target->currentBlock != 0) target->loseBlock(amount); }
};

struct MakeTempCardInDiscardAction : Action {
    const CardDef* def; bool up;
    MakeTempCardInDiscardAction(const CardDef* d, int n, bool u) : def(d), up(u) { amount = n; actionType = ActionType::CardManipulation; }
    void update(Combat& c) override {
        // The original adds each copy when its ShowCardAndAddToDiscardEffect ends (more than 5 are added at once);
        // here they land immediately, one per update.
        if (amount > 0) {
            Card* card = masterReality(c, c.makeCard(def, up));
            c.discardPile.push_back(card);
            c.log(CombatEvent::CardCreated, &c.player, (int)card->uuid, def->id);
            amount--;
        }
        isDone = amount <= 0;
    }
};

struct SpawnMonsterAction : Action {
    std::unique_ptr<Monster> m; bool minion;
    explicit SpawnMonsterAction(std::unique_ptr<Monster> mm, bool mi = false) : m(std::move(mm)), minion(mi) {}
    void update(Combat& c) override {
        isDone = true;
        Monster* raw = m.get();
        raw->init(c);
        size_t pos = 0;                                     // useSmartPositioning: after every monster further left
        for (auto& mo : c.monsters) if (raw->posX > mo->posX) pos++;
        c.monsters.insert(c.monsters.begin() + (std::ptrdiff_t)pos, std::move(m));
        c.log(CombatEvent::Spawn, raw, raw->currentHealth);
        for (int i = 0; i < (int)c.relics.size(); i++) relicOnSpawnMonster(c, i, *raw);   // onSpawnMonster
        modsOnSpawn(c, raw);
        if (minion) c.addToTop(applyPowerAction(c, raw, raw, makeMarkerPower(raw, "Minion", -1), -1));
    }
};

struct SuicideAction : Action {
    Monster* m; bool relics;
    SuicideAction(Monster* mm, bool r) : m(mm), relics(r) { actionType = ActionType::Damage; }
    void update(Combat& c) override { isDone = true; m->gold = 0; m->currentHealth = 0; m->die(c, relics); }
};

struct GainBlockRandomMonsterAction : Action {
    GainBlockRandomMonsterAction(Monster* s, int a) { source = s; amount = a; actionType = ActionType::Block; }
    void update(Combat& c) override {
        isDone = true;
        std::vector<Monster*> valid;
        for (auto& m : c.monsters) if (m.get() != source && m->intent != Intent::Escape && !m->isDying) valid.push_back(m.get());
        Creature* t = valid.empty() ? source : valid[(size_t)c.rng->aiRng.random((int32_t)valid.size() - 1)];
        if (t) { t->addBlock(c, amount); c.log(CombatEvent::Block, t, amount); }
    }
};

struct BurnIncreaseAction : Action {
    BurnIncreaseAction() { actionType = ActionType::Wait; }
    void update(Combat& c) override {
        isDone = true;
        for (Card* card : c.discardPile) if (std::strcmp(card->def->id, "Burn") == 0) card->upgrade();
        for (Card* card : c.drawPile) if (std::strcmp(card->def->id, "Burn") == 0) card->upgrade();
        c.addToTop(std::make_unique<MakeTempCardInDiscardAction>(findCardDef("Burn"), 3, true));
    }
};

struct ClearCardQueueAction : Action {
    void update(Combat& c) override {                    // only the queued cards leave limbo (a Stasis card stays)
        for (auto& q : c.cardQueue) {
            auto it = std::find(c.limbo.begin(), c.limbo.end(), q.card); if (it != c.limbo.end()) c.limbo.erase(it);
        }
        c.cardQueue.clear(); isDone = true;
    }
};
} // namespace

ActionPtr damageAction(Creature* t, DamageInfo i, AttackEffect fx) { auto a = std::make_unique<DamageAction>(t, i, nullptr); a->fx = fx; return a; }
struct AnimateAction : Action {                 // display only: the UI plays the motion and paces the queue
    Motion m; float dur;
    AnimateAction(Creature* w, Motion mm, float d) : m(mm), dur(d) { source = w; }
    void update(Combat& c) override { isDone = true; c.log(CombatEvent::Motion, source, (int)m | ((int)(dur * 100 + 0.5f) << 4)); }
};
ActionPtr animateAction(Creature* w, Motion m, float shakeDur) { return std::make_unique<AnimateAction>(w, m, shakeDur); }
struct VfxAction : Action {                     // display only: packVfx
    Vfx v; float dur; int extra;
    VfxAction(Creature* w, Vfx vv, float d, int x) : v(vv), dur(d), extra(x) { source = w; }
    void update(Combat& c) override { isDone = true; c.log(CombatEvent::Vfx, source, packVfx(v, dur), {}, nullptr, extra); }
};
ActionPtr vfxAction(Creature* w, Vfx v, float d, int x) { return std::make_unique<VfxAction>(w, v, d, x); }
struct SfxAction : Action {
    std::string key; float var; bool adjust;
    SfxAction(const char* k, float v, bool a = false) : key(k), var(v), adjust(a) {}
    void update(Combat& c) override { isDone = true; c.log(CombatEvent::Sfx, nullptr, (int)(var * 100 + 0.5f), key, nullptr, adjust ? 1 : 0); }
};
ActionPtr sfxAction(const char* key, float pitchVar) { return std::make_unique<SfxAction>(key, pitchVar); }
ActionPtr sfxActionAdjust(const char* key, float pitchAdjust) { return std::make_unique<SfxAction>(key, pitchAdjust, true); }
struct TalkAction : Action {
    int line; float dur, bubble; int flags = 0;
    std::string owner;                                  // whose DIALOG the line is, when not the speaker's (the event's text)
    TalkAction(Creature* m, int l, float d, float b, int f = 0) : line(l), dur(d), bubble(b), flags(f) { source = m; actionType = ActionType::Text; }
    void update(Combat& c) override {
        isDone = true;
        c.log(CombatEvent::Talk, source, (line & 0xFF) | ((int)(dur * 100 + 0.5f) << 8) | ((int)(bubble * 100 + 0.5f) << 20), owner, nullptr, flags);
    }
};
struct RelicAboveAction : Action {
    int slot;
    RelicAboveAction(Creature* w, int s) : slot(s) { source = w; actionType = ActionType::Text; }
    void update(Combat& c) override { isDone = true; c.log(CombatEvent::RelicAbove, source, slot); }
};
ActionPtr relicAboveAction(Creature* w, int s) { return std::make_unique<RelicAboveAction>(w, s); }
ActionPtr talkAction(Monster* m, int l, float d, float b) { return std::make_unique<TalkAction>(m, l, d, b); }
ActionPtr shoutAction(Monster* m, int l, float d, float b) { return std::make_unique<TalkAction>(m, l, d, b, CombatEvent::Shout); }
ActionPtr shoutLineAction(Monster* m, const char* owner, int l, float d, float b) {
    auto a = std::make_unique<TalkAction>(m, l, d, b, CombatEvent::Shout); a->owner = owner; return a; }
ActionPtr textAboveAction(Creature* w, int l, bool ct) {
    return std::make_unique<TalkAction>(w, l, 0.2f, 0, CombatEvent::TextAbove | (ct ? CombatEvent::CreatureText : 0)); }
ActionPtr gainBlockAction(Creature* t, Creature* s, int a) { return std::make_unique<GainBlockAction>(t, s, a); }
ActionPtr applyPowerAction(Combat& c, Creature* t, Creature* s, std::unique_ptr<Power> p, int n) { return std::make_unique<ApplyPowerAction>(c, t, s, std::move(p), n); }
ActionPtr reducePowerAction(Creature* t, Creature* s, const char* pid, int a) { return std::make_unique<ReducePowerAction>(t, s, pid, a); }
ActionPtr removeSpecificPowerAction(Creature* t, Creature* s, const char* pid) { return std::make_unique<RemoveSpecificPowerAction>(t, s, pid, nullptr); }
ActionPtr drawCardAction(Combat& c, int a, bool e) { return std::make_unique<DrawCardAction>(c, a, e); }
ActionPtr rollMoveAction(Monster* m) { return std::make_unique<RollMoveAction>(m); }
ActionPtr monsterDamageAction(Creature* t, DamageInfo& ref, AttackEffect fx) { auto a = std::make_unique<DamageAction>(t, ref, &ref); a->fx = fx; return a; }
ActionPtr monsterDamageAction(Creature* t, DamageInfo& ref, int gold) {
    auto a = std::make_unique<DamageAction>(t, ref, &ref); a->goldAmount = gold; a->fx = AttackEffect::SlashDiagonal; return a; }
ActionPtr setMoveAction(Monster* m, int8_t n, Intent in, int d, int mul, bool multi) {
    return std::make_unique<SetMoveAction>(m, EnemyMoveInfo{n, in, d, mul, multi}); }
ActionPtr changeStateAction(Monster* m, const char* st) { return std::make_unique<ChangeStateAction>(m, st); }
namespace {
struct SetAnimationAction : Action {
    Creature* who; std::string spec;
    SetAnimationAction(Creature* w, const char* s) : who(w), spec(s) {}
    void update(Combat& c) override { isDone = true; c.animate(who, spec.c_str()); }
};
}
ActionPtr drawCardFollowUpAction(Combat& c, int amount, ActionPtr followUp) {
    auto d = std::make_unique<DrawCardAction>(c, amount, false); d->followUp = std::move(followUp); return d;
}
ActionPtr setAnimationAction(Creature* who, const char* spec) { return std::make_unique<SetAnimationAction>(who, spec); }
ActionPtr escapeAction(Monster* m) { return std::make_unique<EscapeAction>(m); }
ActionPtr loseBlockAction(Creature* t, int a) { return std::make_unique<LoseBlockAction>(t, a); }
ActionPtr makeTempCardInDiscardAction(const CardDef* d, int n, bool up) { return std::make_unique<MakeTempCardInDiscardAction>(d, n, up); }
ActionPtr spawnMonsterAction(std::unique_ptr<Monster> m, bool minion) { return std::make_unique<SpawnMonsterAction>(std::move(m), minion); }
ActionPtr suicideAction(Monster* m, bool r) { return std::make_unique<SuicideAction>(m, r); }
ActionPtr gainBlockRandomMonsterAction(Monster* s, int a) { return std::make_unique<GainBlockRandomMonsterAction>(s, a); }
ActionPtr burnIncreaseAction() { return std::make_unique<BurnIncreaseAction>(); }

// ---- the cards' actions ----------------------------------------------------------------------------------------
namespace {
// DamageAllEnemiesAction / VampireDamageAllEnemiesAction: the card's multiDamage, one entry per monster slot. The
// Vampire version (Reaper) heals the source by all the HP its hits took, through a HealAction at the bottom.
struct DamageAllEnemiesAction : Action {
    std::vector<int> dmg; DamageType type; AttackEffect fx; bool vampire;
    DamageAllEnemiesAction(Creature* s, std::vector<int> d, DamageType t, AttackEffect f, bool v)
        : dmg(std::move(d)), type(t), fx(f), vampire(v) { source = s; actionType = ActionType::Damage; amount = dmg.empty() ? 0 : dmg[0]; }
    void update(Combat& c) override {
        isDone = true;
        bool played = false;             // the first frame's FlashAtkImgEffects, on the living; only the first one sounds
        for (auto& m : c.monsters)
            if (!m->isDying && m->currentHealth > 0 && !m->isEscaping) { c.log(CombatEvent::AttackFx, m.get(), (int)fx, {}, source, played ? 1 : 0); played = true; }
        int heal = 0;
        for (size_t i = 0; i < c.monsters.size() && i < dmg.size(); i++) {
            Monster* m = c.monsters[i].get();
            bool hit = vampire ? !m->isDying && m->currentHealth > 0 && !m->isEscaping : !m->isDeadOrEscaped();
            if (!hit) continue;
            DamageInfo info(source, dmg[i], type);
            m->damage(c, info);
            if (vampire && m->lastDamageTaken > 0) {
                heal += m->lastDamageTaken;   // a FlyingOrbEffect to the player for every 2 HP it lost, at most 10
                for (int j = 0; j < m->lastDamageTaken / 2 && j < 10; j++) c.addToBottom(vfxAction(m, Vfx::FlyingOrb, 0));
            }
        }
        if (heal > 0) c.addToBottom(vfxAction(nullptr, Vfx::Wait, 0.3f));   // WaitAction(0.3F), then the heal
        if (heal > 0) c.addToBottom(lambdaAction([s = source, heal](Combat& cc) {   // HealAction(source, source, heal)
            int b = s->currentHealth; s->heal(cc, heal); cc.log(CombatEvent::Heal, s, s->lastHeal); }, ActionType::Heal));
        if (c.areMonstersBasicallyDead()) c.clearPostCombatActions();
    }
};

struct DiscardPileToTopOfDeckAction : Action {   // Headbutt
    bool opened = false;
    DiscardPileToTopOfDeckAction() { actionType = ActionType::CardManipulation; }
    void update(Combat& c) override {
        if (c.areMonstersBasicallyDead()) { isDone = true; return; }   // isBattleEnding
        if (!opened) {
            if (c.discardPile.empty()) { isDone = true; return; }
            if (c.discardPile.size() == 1) {      // the only card: no screen
                Card* k = c.discardPile.back(); c.discardPile.pop_back(); c.drawPile.push_back(k);
                c.log(CombatEvent::ToDrawPile, &c.player, (int)k->uuid);
                isDone = true; return;
            }
            // gridSelectScreen.open(discardPile, 1, TEXT[0], false, false, false, false): no cancel
            c.choice = Combat::Choice(); c.choice.open = true; c.choice.from = c.discardPile; c.choice.need = 1;
            c.choice.tip = tr("Choose a Card to Put on Top of Your Draw Pile.");
            opened = true; return;
        }
        if (!c.choice.answered) return;
        for (Card* k : c.choice.picked) {
            auto it = std::find(c.discardPile.begin(), c.discardPile.end(), k);
            if (it != c.discardPile.end()) c.discardPile.erase(it);
            c.drawPile.push_back(k);
            c.log(CombatEvent::ToDrawPile, &c.player, (int)k->uuid);
        }
        c.choice = Combat::Choice();
        isDone = true;
    }
};
}

ActionPtr damageAllEnemiesAction(Creature* source, const std::vector<int>& dmg, DamageType t, AttackEffect fx, bool vampire) {
    return std::make_unique<DamageAllEnemiesAction>(source, dmg, t, fx, vampire);
}
// LoseHPAction: HP_LOSS damage (ignores block)
ActionPtr loseHpAction(Creature* target, Creature* source, int amount) {
    auto a = lambdaAction([target, source, amount](Combat& c) {
        DamageInfo info(source, amount, DamageType::HpLoss);
        target->damage(c, info);
        if (c.areMonstersBasicallyDead()) c.clearPostCombatActions();
    }, ActionType::Damage);
    a->target = target; a->source = source; a->amount = amount; return a;
}
ActionPtr gainEnergyAction(int amount) {
    return lambdaAction([amount](Combat& c) { c.energy += amount; }, ActionType::Energy);
}
// MakeTempCardInDrawPileAction(card, n, randomSpot, autoPosition): ShowCardAndAddToDrawPileEffect puts each copy in
// at a random spot (cardRandomRng) when it ends, 1.5 s on; here they go in when the action runs.
ActionPtr makeTempCardInDrawPileAction(const CardDef* def, int count, bool randomSpot) {
    return lambdaAction([def, count, randomSpot](Combat& c) {
        for (int i = 0; i < count; i++) {
            Card* k = masterReality(c, c.makeCard(def));
            if (!randomSpot || c.drawPile.empty()) c.drawPile.push_back(k);
            else c.drawPile.insert(c.drawPile.begin() + c.rng->cardRandomRng.random((int32_t)c.drawPile.size() - 1), k);
            c.log(CombatEvent::CardCreated, &c.player, (int)k->uuid, def->id, nullptr, 1);   // flags 1: the draw pile
        }
    }, ActionType::CardManipulation);
}
ActionPtr makeCopyInDrawPileAction(const Card& card) {
    return lambdaAction([snap = card](Combat& c) {
        Card* k = masterReality(c, c.makeStatEquivalentCopy(snap));
        if (c.drawPile.empty()) c.drawPile.push_back(k);
        else c.drawPile.insert(c.drawPile.begin() + c.rng->cardRandomRng.random((int32_t)c.drawPile.size() - 1), k);
        c.log(CombatEvent::CardCreated, &c.player, (int)k->uuid, k->def->id, nullptr, 1);
    }, ActionType::CardManipulation);
}
ActionPtr makeCopyInDiscardAction(const Card& card) {
    return lambdaAction([snap = card](Combat& c) {
        Card* k = masterReality(c, c.makeStatEquivalentCopy(snap));
        c.discardPile.push_back(k);
        c.log(CombatEvent::CardCreated, &c.player, (int)k->uuid, k->def->id);
    }, ActionType::CardManipulation);
}
ActionPtr exhaustSpecificCardAction(Card* card) {
    return lambdaAction([card](Combat& c) {
        if (std::find(c.hand.begin(), c.hand.end(), card) == c.hand.end()) return;
        c.moveToExhaustPile(card); card->exhaustOnUseOnce = false; card->freeToPlayOnce = false;
    }, ActionType::Exhaust);
}
ActionPtr exhaustRandomCardAction() {
    return lambdaAction([](Combat& c) {
        if (c.hand.empty()) return;
        c.moveToExhaustPile(c.hand[c.rng->cardRandomRng.random((int32_t)c.hand.size() - 1)]);
    }, ActionType::Exhaust);
}
ActionPtr discardPileToTopOfDeckAction() { return std::make_unique<DiscardPileToTopOfDeckAction>(); }

// ---- The Ironclad skills' actions -----------------------------------------------------------------------------
namespace {
} // namespace (the hand-pick helpers are shared: combat.h)
void openHandPick(Combat& c, const std::vector<Card*>& from, int need, const char* msg) {
    // HandCardSelectScreen.open(msg, amount, ...): "Choose a Card to <msg>" / "Choose <n> Cards to <msg>"
    c.choice = Combat::Choice(); c.choice.open = true; c.choice.fromHand = true; c.choice.from = from; c.choice.need = need;
    c.choice.tip = need == 1 ? std::string(tr("Choose a Card to ")) + msg : tr("Choose ") + std::to_string(need) + tr(" Cards to ") + msg;
}
bool takePicks(Combat& c, std::vector<Card*>& out) {
    if (!c.choice.answered) return false;
    out = c.choice.picked;
    if (c.choice.need > 0 && (int)out.size() > c.choice.need) out.resize(c.choice.need);   // numCardsToSelect: the most there can be
    c.choice = Combat::Choice(); return true;
}
// MakeTempCardIn*Action's constructor and its ShowCardAndAddTo*Effect each upgrade the card (the second does nothing but
// to Searing Blow)
Card* masterReality(Combat& c, Card* k) {
    if (k->type != CardType::Curse && k->type != CardType::Status && c.player.hasPower("MasterRealityPower")) { k->upgrade(); k->upgrade(); }
    return k;
}
void modifyCostForCombat(Card& k, int amt) {
    if (k.costForTurn > 0) { k.costForTurn = std::max(0, k.costForTurn + amt); k.cost = k.costForTurn; }
    else if (k.cost >= 0) { k.cost = std::max(0, k.cost + amt); k.costForTurn = 0; }
}
void gainGold(Combat& c, int amount, const Creature* from) {
    if (c.hasRelic("Ectoplasm")) return;
    c.player.gold += amount; c.log(CombatEvent::GoldGained, &c.player, amount, {}, from);
    if (c.hasRelic("Bloody Idol")) {                       // BloodyIdol.onGainGold: heal(5, true)
        c.player.heal(c, 5);
        c.log(CombatEvent::Heal, &c.player, c.player.lastHeal);
    }
}
void removeFromHand(Combat& c, Card* k) { auto it = std::find(c.hand.begin(), c.hand.end(), k); if (it != c.hand.end()) c.hand.erase(it); }
void upgradeInCombat(Combat& c, Card* k) { k->upgrade(); k->applyPowers(c); c.log(CombatEvent::Upgraded, &c.player, (int)k->uuid); }
// ShowCardAndAddToHandEffect: into the hand (Corruption makes a Skill free), or the discard pile when the hand is full
void addCardToHand(Combat& c, Card* k) {
    c.hand.push_back(k);
    k->applyPowers(c);
    if (c.player.hasPower("Corruption") && k->type == CardType::Skill) k->setCostForTurn(-9);
    c.log(CombatEvent::ToHand, &c.player, (int)k->uuid);
}
namespace {

struct ExhaustAction : Action {
    bool isRandom, opened = false, any = false;
    ExhaustAction(int n, bool r, bool anyNumber = false) : isRandom(r), any(anyNumber) { amount = n; actionType = ActionType::Exhaust; }
    void update(Combat& c) override {
        if (opened) {
            std::vector<Card*> picks; if (!takePicks(c, picks)) return;
            for (Card* k : picks) c.moveToExhaustPile(k);
            isDone = true; return;
        }
        isDone = true;
        if (c.hand.empty()) return;
        if (any) { openHandPick(c, c.hand, amount, tr("Exhaust")); c.choice.anyNumber = true;   // TEXT[4] past one card
                   if (amount != 1) c.choice.tip = std::string(tr("Choose Any Number of Cards to ")) + tr("Exhaust");
                   opened = true; isDone = false; return; }
        if ((int)c.hand.size() <= amount) {                 // !anyNumber: the whole hand, from the top
            int n = (int)c.hand.size();
            for (int i = 0; i < n; i++) c.moveToExhaustPile(c.hand.back());
            return;
        }
        if (!isRandom) { openHandPick(c, c.hand, amount, tr("Exhaust")); opened = true; isDone = false; return; }
        for (int i = 0; i < amount; i++) c.moveToExhaustPile(c.hand[c.rng->cardRandomRng.random((int32_t)c.hand.size() - 1)]);
    }
};

// DiscardAction(p, p, amount, isRandom): the whole hand from the top when it holds no more than `amount`; else a hand
// pick ("Choose a Card to Discard"), or random picks on cardRandomRng. Each card: moveToDiscardPile, its
// triggerOnManualDiscard, then incrementDiscard.
void manualDiscard(Combat& c, Card* k) {
    c.moveToDiscardPile(k);
    if (const CardHooks* h = findCardHooks(k->def->id); h && h->triggerOnManualDiscard) h->triggerOnManualDiscard(c, *k);
    incrementDiscard(c, false);
}
struct DiscardAction : Action {
    bool isRandom, opened = false;
    DiscardAction(int n, bool r) : isRandom(r) { amount = n; actionType = ActionType::Discard; }
    void update(Combat& c) override {
        if (opened) {
            std::vector<Card*> picks; if (!takePicks(c, picks)) return;
            for (Card* k : picks) manualDiscard(c, k);
            isDone = true; return;
        }
        isDone = true;
        if (c.areMonstersBasicallyDead()) return;
        if ((int)c.hand.size() <= amount) {
            const int n = (int)c.hand.size();
            for (int i = 0; i < n; i++) manualDiscard(c, c.hand.back());
            for (Card* k : c.hand) k->applyPowers(c);
            return;
        }
        if (!isRandom) { openHandPick(c, c.hand, amount, tr("Discard")); opened = true; isDone = false; return; }
        for (int i = 0; i < amount; i++) manualDiscard(c, c.hand[c.rng->cardRandomRng.random((int32_t)c.hand.size() - 1)]);
    }
};

struct PutOnDeckAction : Action {
    bool opened = false;
    explicit PutOnDeckAction(int n) { amount = n; actionType = ActionType::CardManipulation; }
    static void toDeck(Combat& c, Card* k) {                // CardGroup.moveToDeck(c, false): the top of the draw pile
        removeFromHand(c, k); c.drawPile.push_back(k); c.log(CombatEvent::ToDrawPile, &c.player, (int)k->uuid, {}, nullptr, 1);
    }
    void update(Combat& c) override {
        if (opened) {
            std::vector<Card*> picks; if (!takePicks(c, picks)) return;
            for (Card* k : picks) toDeck(c, k);
            isDone = true; return;
        }
        isDone = true;
        if ((int)c.hand.size() < amount) amount = (int)c.hand.size();
        if ((int)c.hand.size() > amount) { openHandPick(c, c.hand, amount, tr("put on top of your draw pile")); opened = true; isDone = false; return; }
        for (int i = 0; i < (int)c.hand.size(); i++)        // as written: the loop's bound shrinks with the hand
            toDeck(c, c.hand[c.rng->cardRandomRng.random((int32_t)c.hand.size() - 1)]);
    }
};

struct ArmamentsAction : Action {
    bool upgraded, opened = false; std::vector<Card*> cannot;
    explicit ArmamentsAction(bool u) : upgraded(u) { actionType = ActionType::CardManipulation; }
    void update(Combat& c) override {
        if (opened) {
            std::vector<Card*> picks; if (!takePicks(c, picks)) return;
            for (Card* k : picks) { removeFromHand(c, k); upgradeInCombat(c, k); c.hand.push_back(k); }
            for (Card* k : cannot) c.hand.push_back(k);
            isDone = true; return;
        }
        isDone = true;
        if (upgraded) { for (Card* k : c.hand) if (k->canUpgrade()) upgradeInCombat(c, k); return; }
        for (Card* k : c.hand) if (!k->canUpgrade()) cannot.push_back(k);
        if (cannot.size() == c.hand.size()) return;
        if (c.hand.size() - cannot.size() == 1) { for (Card* k : c.hand) if (k->canUpgrade()) { upgradeInCombat(c, k); return; } }
        for (Card* k : cannot) removeFromHand(c, k);        // hand.group.removeAll(cannotUpgrade)
        if (c.hand.size() > 1) { openHandPick(c, c.hand, 1, tr("Upgrade")); opened = true; isDone = false; return; }
        if (c.hand.size() == 1) { upgradeInCombat(c, c.hand.back()); for (Card* k : cannot) c.hand.push_back(k); }
    }
};

struct DualWieldAction : Action {
    int dupe; bool opened = false; std::vector<Card*> cannot;
    explicit DualWieldAction(int n) : dupe(n) { actionType = ActionType::CardManipulation; }
    static bool ok(const Card* k) { return k->type == CardType::Attack || k->type == CardType::Power; }
    void update(Combat& c) override {
        if (opened) {
            std::vector<Card*> picks; if (!takePicks(c, picks)) return;
            for (Card* k : picks) {                          // the pick leaves the hand: copies come back in its place
                removeFromHand(c, k);
                c.addToTop(makeTempCopyInHandAction(*k));
                for (int i = 0; i < dupe; i++) c.addToTop(makeTempCopyInHandAction(*k));
            }
            for (Card* k : cannot) c.hand.push_back(k);
            isDone = true; return;
        }
        isDone = true;
        for (Card* k : c.hand) if (!ok(k)) cannot.push_back(k);
        if (cannot.size() == c.hand.size()) return;
        if (c.hand.size() - cannot.size() == 1) {
            for (Card* k : c.hand) if (ok(k)) { for (int i = 0; i < dupe; i++) c.addToTop(makeTempCopyInHandAction(*k)); return; }
        }
        for (Card* k : cannot) removeFromHand(c, k);
        if (c.hand.size() > 1) { openHandPick(c, c.hand, 1, tr("Duplicate")); opened = true; isDone = false; return; }
        if (c.hand.size() == 1) {
            for (int i = 0; i < dupe; i++) c.addToTop(makeTempCopyInHandAction(*c.hand.back()));
            for (Card* k : cannot) c.hand.push_back(k);
        }
    }
};

struct ExhumeAction : Action {
    bool upgrade, opened = false; std::vector<Card*> exhumes;
    explicit ExhumeAction(bool u) : upgrade(u) { actionType = ActionType::CardManipulation; }
    void back(Combat& c, Card* k) {
        auto it = std::find(c.exhaustPile.begin(), c.exhaustPile.end(), k); if (it != c.exhaustPile.end()) c.exhaustPile.erase(it);
        addCardToHand(c, k);
        if (upgrade && k->canUpgrade()) k->upgrade();
    }
    void update(Combat& c) override {
        if (opened) {
            std::vector<Card*> picks; if (!takePicks(c, picks)) return;
            for (Card* k : picks) back(c, k);
            for (Card* k : exhumes) c.exhaustPile.push_back(k);
            isDone = true; return;
        }
        isDone = true;
        if (c.hand.size() == 10) { c.log(CombatEvent::Thought, &c.player, 102); return; }
        if (c.exhaustPile.empty()) return;
        if (c.exhaustPile.size() == 1) {
            if (!std::strcmp(c.exhaustPile[0]->def->id, "Exhume")) return;
            back(c, c.exhaustPile.back()); return;
        }
        for (auto it = c.exhaustPile.begin(); it != c.exhaustPile.end();)
            if (!std::strcmp((*it)->def->id, "Exhume")) { exhumes.push_back(*it); it = c.exhaustPile.erase(it); } else ++it;
        if (c.exhaustPile.empty()) { c.exhaustPile = exhumes; exhumes.clear(); return; }
        // gridSelectScreen.open(exhaustPile, 1, TEXT[0], false)
        c.choice = Combat::Choice(); c.choice.open = true; c.choice.from = c.exhaustPile; c.choice.need = 1;
        c.choice.tip = tr("Select a Card to Return to Your Hand");
        opened = true; isDone = false;
    }
};

struct PlayTopCardAction : Action {
    Monster* tgt; bool exhaustCards;
    PlayTopCardAction(Monster* t, bool e) : tgt(t), exhaustCards(e) { actionType = ActionType::Wait; }
    void update(Combat& c) override;
};
}

void PlayTopCardAction::update(Combat& c) {
    isDone = true;
    if (c.drawPile.size() + c.discardPile.size() == 0) return;
    if (c.drawPile.empty()) {
        c.addToTop(std::make_unique<PlayTopCardAction>(tgt, exhaustCards));
        c.addToTop(std::make_unique<EmptyDeckShuffleAction>());
        return;
    }
    Card* k = c.drawPile.back(); c.drawPile.pop_back();
    k->exhaustOnUseOnce = exhaustCards;
    c.limbo.push_back(k);
    k->applyPowers(c);
    Monster* t = tgt; bool front = false;
    c.addToTop(lambdaAction([k, t, front](Combat& cc) {      // NewQueueCardAction(card, target, false, true)
        for (auto& q : cc.cardQueue) if (q.card == k) return;
        cc.addCardQueueItem({k, t, cc.energy, true}, front);
    }, ActionType::Use));
    c.addToTop(lambdaAction([k](Combat& cc) {                // UnlimboAction
        auto it = std::find(cc.limbo.begin(), cc.limbo.end(), k); if (it != cc.limbo.end()) cc.limbo.erase(it);
    }));
    c.addToTop(vfxAction(nullptr, Vfx::Wait, 0.5f));         // WaitAction(ACTION_DUR_MED): 0.5 s
    c.log(CombatEvent::ToHand, &c.player, (int)k->uuid, {}, nullptr, 1);   // flags 1: shown in play, not the hand
}

ActionPtr exhaustAction(int amount, bool isRandom) { return std::make_unique<ExhaustAction>(amount, isRandom); }
void powerFlash(Combat& c, const Power& p, bool sound) {
    c.log(CombatEvent::PowerFlash, p.owner, sound ? 1 : 0, p.id, nullptr, p.type == PowerType::Debuff ? CombatEvent::Debuff : 0);
}
ActionPtr exhaustAnyAction() { return std::make_unique<ExhaustAction>(99, false, true); }
// ExhaustAction(n, false, anyNumber, canPickZero): up to n from the hand, none allowed (Purity)
ActionPtr discardAction(int amount, bool isRandom) { return std::make_unique<DiscardAction>(amount, isRandom); }
// GameActionManager.incrementDiscard: the turn's count; outside the end of turn the cards' didDiscard (Eviscerate's
// cost) and the relics' onManualDiscard
void incrementDiscard(Combat& c, bool endOfTurn) {
    c.totalDiscardedThisTurn++;
    if (!c.turnHasEnded && !endOfTurn) {
        for (auto* g : {&c.hand, &c.discardPile})
            for (size_t i = 0; i < g->size(); i++)
                if (const CardHooks* h = findCardHooks((*g)[i]->def->id); h && h->didDiscard) h->didDiscard(c, *(*g)[i]);
        for (int i = 0; i < (int)c.relics.size(); i++) relicOnManualDiscard(c, i);
    }
}
ActionPtr exhaustUpToAction(int n) { return std::make_unique<ExhaustAction>(n, false, true); }
ActionPtr emptyDeckShuffleAction() { return std::make_unique<EmptyDeckShuffleAction>(); }
ActionPtr putOnDeckAction(int amount) { return std::make_unique<PutOnDeckAction>(amount); }
ActionPtr armamentsAction(bool upgraded) { return std::make_unique<ArmamentsAction>(upgraded); }
ActionPtr dualWieldAction(int dupe) { return std::make_unique<DualWieldAction>(dupe); }
ActionPtr exhumeAction(bool upgrade) { return std::make_unique<ExhumeAction>(upgrade); }
ActionPtr playTopCardAction(Monster* t, bool exhaust) { return std::make_unique<PlayTopCardAction>(t, exhaust); }
ActionPtr limitBreakAction() {
    return lambdaAction([](Combat& c) {
        if (Power* s = c.player.getPower("Strength")) { int n = s->amount; c.addToTop(applyPowerAction(c, &c.player, &c.player, makeStrength(&c.player, n), n)); }
    });
}
ActionPtr spotWeaknessAction(int amount, Monster* m) {
    return lambdaAction([amount, m](Combat& c) {
        if (m && m->move.baseDamage >= 0) c.addToBottom(applyPowerAction(c, &c.player, &c.player, makeStrength(&c.player, amount), amount));
        else c.log(CombatEvent::Thought, &c.player, 0, tr("That enemy does not intend to attack!"));
    });
}
ActionPtr blockPerNonAttackAction(int block) {
    return lambdaAction([block](Combat& c) {
        std::vector<Card*> v; for (Card* k : c.hand) if (k->type != CardType::Attack) v.push_back(k);
        for (size_t i = 0; i < v.size(); i++) c.addToTop(gainBlockAction(&c.player, &c.player, block));
        for (Card* k : v) c.addToTop(exhaustSpecificCardAction(k));
    }, ActionType::Block);
}
ActionPtr doubleYourBlockAction(Creature* t) {
    return lambdaAction([t](Combat& c) {
        if (!t || t->currentBlock <= 0) return;
        int had = t->currentBlock; t->addBlock(c, had); c.log(CombatEvent::Block, t, t->currentBlock - had);
    }, ActionType::Block);
}
ActionPtr makeTempCardInHandAction(const CardDef* def, int count, bool up) {
    return lambdaAction([def, count, up](Combat& c) {
        if (count == 0) return;
        int toDiscard = count + (int)c.hand.size() > 10 ? count + (int)c.hand.size() - 10 : 0;
        if (toDiscard) c.log(CombatEvent::Thought, &c.player, 102);
        for (int i = 0; i < std::min(2, count - toDiscard); i++) c.log(CombatEvent::Sfx, nullptr, 0, "CARD_OBTAIN");   // playCardObtainSfx: the first two
        for (int i = 0; i < count - toDiscard; i++) addCardToHand(c, masterReality(c, c.makeCard(def, up)));
        for (int i = 0; i < toDiscard; i++) { Card* k = masterReality(c, c.makeCard(def, up)); c.discardPile.push_back(k); c.log(CombatEvent::CardCreated, &c.player, (int)k->uuid, def->id, nullptr, 2); }
        c.addToTop(vfxAction(nullptr, Vfx::Wait, 0.8f));
    }, ActionType::CardManipulation);
}
ActionPtr makeTempCopyInHandAction(const Card& card) {
    return lambdaAction([snap = card](Combat& c) {
        Card* k = masterReality(c, c.makeStatEquivalentCopy(snap));
        if (c.hand.size() >= 10) { c.log(CombatEvent::Thought, &c.player, 102); c.discardPile.push_back(k); c.log(CombatEvent::CardCreated, &c.player, (int)k->uuid, k->def->id, nullptr, 2); }
        else { c.log(CombatEvent::Sfx, nullptr, 0, "CARD_OBTAIN"); addCardToHand(c, k); }
        c.addToTop(vfxAction(nullptr, Vfx::Wait, 0.8f));
    }, ActionType::CardManipulation);
}
ActionPtr damageRandomEnemyAction(DamageInfo info, AttackEffect fx) {
    return lambdaAction([info, fx](Combat& c) {
        if (Monster* t = c.randomMonster(c.rng->cardRandomRng)) c.addToTop(damageAction(t, info, fx));
    }, ActionType::Damage);
}

// ================================================================ combat
Card* Combat::makeCard(const CardDef* def, int upgrades) {
    auto c = std::make_unique<Card>();
    c->def = def; c->uuid = nextUuid++;
    c->type = def->type; c->target = def->target; c->cost = c->costForTurn = def->cost;
    c->baseDamage = c->damage = def->baseDamage; c->baseBlock = c->block = def->baseBlock;
    c->baseMagicNumber = c->magicNumber = def->baseMagic; c->flags = def->flags;
    // BloodForBlood.makeCopy: cheaper by every hit taken this combat
    if (!std::strcmp(def->id, "Blood for Blood") && player.damagedThisCombat > 0) c->updateCost(-player.damagedThisCombat);
    if (!std::strcmp(def->id, "RitualDagger")) { c->misc = 15; c->baseDamage = c->damage = 15; }   // RitualDagger(): misc 15, baseDamage = misc
    if (!std::strcmp(def->id, "Genetic Algorithm")) { c->misc = 1; c->baseBlock = c->block = 1; }   // misc 1, baseBlock = misc
    for (int i = 0; i < upgrades; i++) c->upgrade();
    if (const CardHooks* hk = findCardHooks(def->id); hk && hk->onMake) hk->onMake(*this, *c);
    Card* r = c.get(); cardPool.push_back(std::move(c)); return r;
}

// AbstractCard.makeStatEquivalentCopy
Card* Combat::makeStatEquivalentCopy(const Card& s) {
    Card* k = makeCard(s.def, s.timesUpgraded);
    k->target = s.target; k->upgraded = s.upgraded; k->timesUpgraded = s.timesUpgraded;
    k->baseDamage = s.baseDamage; k->baseBlock = s.baseBlock; k->baseMagicNumber = s.baseMagicNumber;
    k->cost = s.cost; k->costForTurn = s.costForTurn; k->freeToPlayOnce = s.freeToPlayOnce; k->misc = s.misc;
    if (!std::strcmp(s.def->id, "Expunger")) k->magicNumber = s.magicNumber;   // Expunger.makeStatEquivalentCopy: its X
    if (modHooks.cardCopied) modHooks.cardCopied(*this, s, *k);
    return k;
}

Monster* Combat::randomMonster(StsRandom& r) {
    if (areMonstersBasicallyDead()) return nullptr;
    std::vector<Monster*> tmp;
    for (auto& m : monsters) if (!m->halfDead && !m->isDying && !m->isEscaping) tmp.push_back(m.get());
    return tmp.empty() ? nullptr : tmp[r.random(0, (int)tmp.size() - 1)];
}

void Combat::addCardQueueItem(CardQueueItem q, bool inFront) {
    if (inFront && !cardQueue.empty()) cardQueue.insert(cardQueue.begin() + 1, q);
    else cardQueue.push_back(q);
}

bool Combat::areMonstersBasicallyDead() const {
    for (auto& m : monsters) if (!m->isDying && !m->isEscaping) return false;
    return true;
}

void Combat::onModifyPower() {
    handApplyPowers();
    if (player.hasPower("Focus")) orbsUpdateDescription();
    for (auto& m : monsters) m->applyPowers(*this);
    if (modHooks.powersModified) modHooks.powersModified(*this);
}
void raiseMaxHp(int& maxHp, int& hp, int n) { maxHp = std::max(1, maxHp + n); hp = std::min(maxHp, hp + std::max(0, n)); }
void gainMaxHp(Combat& c, int n) {
    n = modMaxHp(n);
    if (n <= 0) { raiseMaxHp(c.player.maxHealth, c.player.currentHealth, n); return; }
    c.player.maxHealth += n; const int b = c.player.currentHealth; c.player.heal(c, n);
    c.log(CombatEvent::Heal, &c.player, c.player.currentHealth - b);
}

void Combat::clearPostCombatActions() {   // keeps heals, block, card use and damage
    for (auto it = actions.begin(); it != actions.end();) {
        ActionType t = (*it)->actionType;
        bool keep = t == ActionType::Damage || t == ActionType::Block || t == ActionType::Heal || t == ActionType::Use || t == ActionType::Exhaust;
        it = keep ? it + 1 : actions.erase(it);
    }
}

void Combat::drawOne() {
    if (hand.size() == 10) return;
    Card* c = drawPile.back(); drawPile.pop_back();
    hand.push_back(c); lastDrawn = c;
    if (const CardHooks* h = findCardHooks(c->def->id); h && h->triggerWhenDrawn) h->triggerWhenDrawn(*this, *c);
    modCard(*this, *c, CardEv::Drawn);
    for (auto& p : player.powers) p->onCardDraw(*this, *c);
    if (modHooks.drawn) modHooks.drawn(*this, *c);
    log(CombatEvent::Draw, &player, (int)c->uuid);
}

void Combat::moveToDiscardPile(Card* c) {
    auto it = std::find(hand.begin(), hand.end(), c); if (it != hand.end()) hand.erase(it);
    discardPile.push_back(c); c->textCount = -1;   // onMoveToDiscard: the plain text again
    if (const CardHooks* h = findCardHooks(c->def->id); h && h->onMoveToDiscard) h->onMoveToDiscard(*this, *c);
    log(CombatEvent::Discard, &player, (int)c->uuid);
}

void Combat::moveToExhaustPile(Card* c) {
    for (int i = 0; i < (int)relics.size(); i++) relicOnExhaust(*this, i, *c);
    for (size_t i = 0; i < player.powers.size(); i++) player.powers[i]->onExhaust(*this, *c);
    if (modHooks.exhausted) modHooks.exhausted(*this, *c);
    modCard(*this, *c, CardEv::Exhausted);
    if (const CardHooks* h = findCardHooks(c->def->id)) if (h->triggerOnExhaust) h->triggerOnExhaust(*this, *c);
    auto it = std::find(hand.begin(), hand.end(), c); if (it != hand.end()) hand.erase(it);
    exhaustPile.push_back(c);
    modCard(*this, *c, CardEv::Reset);                    // ExhaustCardEffect: resetAttributes
    log(CombatEvent::Exhaust, &player, (int)c->uuid);
}

void modsOnSpawn(Combat& c, Monster* m) {
    if (modOn(MOD_LETHALITY)) c.addToBottom(applyPowerAction(c, m, m, makeStrength(m, 3), 3));
    if (modOn(MOD_TIME_DILATION)) c.addToBottom(applyPowerAction(c, m, m, makeSlow(m, 0), 0));
}
// AbstractMonster.useUniversalPreBattleAction: Lethality, the blights' onCreateEnemy, Time Dilation
static void universalPreBattle(Combat& c, Monster* m) {
    if (modOn(MOD_LETHALITY)) c.addToBottom(applyPowerAction(c, m, m, makeStrength(m, 3), 3));
    for (auto& b : g_rules.blights) {
        const int n = b.counter;
        if (b.id == BL_SHADOWS) c.addToBottom(applyPowerAction(c, m, m, makeRedPower("IntangiblePlayer", m, n), n));
        if (b.id == BL_REBIRTH) {
            c.addToBottom(applyPowerAction(c, m, m, makeArtifact(m, n), n));
            c.addToBottom(applyPowerAction(c, m, m, makeRedPower("Plated Armor", m, n * 10), n * 10));
            c.addToBottom(applyPowerAction(c, m, m, makeRegenerateMonster(m, n * 10), n * 10));
        }
    }
    if (modOn(MOD_TIME_DILATION) && m->id != "GiantHead") c.addToBottom(applyPowerAction(c, m, m, makeSlow(m, 0), 0));
}
// ControlledChaos.modAction: MakeTempCardAtBottomOfDeckAction(10)
static void controlledChaos(Combat& c) {
    c.addToBottom(lambdaAction([](Combat& cc) {
        for (int i = 0; i < 10; i++) {
            const CardDef* d = trulyRandomCardInCombat(cc, CardType::Attack, true); if (!d) return;
            Card* k = cc.makeCard(d);
            if (k->type != CardType::Curse && k->type != CardType::Status && cc.player.hasPower("MasterRealityPower")) k->upgrade();
            cc.drawPile.insert(cc.drawPile.begin(), k);
        }
    }));
}

// AbstractPlayer.preBattlePrep + MonsterGroup.init + the combat-start block of AbstractRoom.update.
void Combat::start() {
    inCombat = true; modding::startCombat(*this);
    for (auto* r : relics) { player.energyMaster += relicMasterEnergy(r); player.masterHandSize += relicMasterHandSize(r); }
    player.energyMaster = std::max(0, player.energyMaster - blightN(BL_VOID)); player.masterHandSize = std::max(0, player.masterHandSize - blightN(BL_SCATTER));
    actions.clear(); preTurnActions.clear(); cardQueue.clear(); monsterQueue.clear(); currentAction.reset();
    turn = 1; turnHasEnded = false; phase = Phase::WaitingOnUser; monsterAttacksQueued = true;
    for (auto& m : monsters) m->rollMove(*this);          // MonsterGroup.init (the room does this on entry)
    // CardGroup.initializeDeck: shuffle a copy of the master deck, innate cards end on top.
    drawPile = masterDeck;
    shufflePile(drawPile, rng->shuffleRng);
    std::vector<Card*> rest, top;
    for (Card* c : drawPile) ((c->flags & CF_INNATE) ? top : rest).push_back(c);
    drawPile = rest; drawPile.insert(drawPile.end(), top.begin(), top.end());
    if ((int)top.size() > player.masterHandSize) addToTurnStart(drawCardAction(*this, (int)top.size() - player.masterHandSize));
    hand.clear(); discardPile.clear(); exhaustPile.clear(); limbo.clear();
    energy = 0; player.powers.clear(); player.gameHandSize = player.masterHandSize; player.endTurnQueued = player.isEndingTurn = false;
    player.isBloodied = player.currentHealth <= player.maxHealth / 2;
    deckUpgrades.clear(); deckUpgraded.clear();
    for (Card* k : masterDeck) deckUpgraded.push_back(k->upgraded);
    relicCounter.resize(relics.size(), -1); relicState.assign(relics.size(), 0);
    // preBattlePrep: no orbs, then the class's slots (Prismatic Shard gives the others one: its onEquip)
    masterMaxOrbs = characterDef(cls).orbSlots;
    if (masterMaxOrbs == 0 && (hasRelic("PrismaticShard") || modOn(MOD_DIVERSE) || modOn(MOD_CHIMERA) || modOn(MOD_BLUE))) masterMaxOrbs = 1;
    maxOrbs = 0; orbs.clear(); orbsChanneledThisCombat.clear(); orbsChanneledThisTurn.clear();
    increaseMaxOrbSlots(masterMaxOrbs, false);
    for (int i = 0; i < (int)relics.size(); i++) relicAtPreBattle(*this, i);              // applyPreCombatLogic
    if (modOn(MOD_LETHALITY)) addToBottom(applyPowerAction(*this, &player, &player, makeStrength(&player, 3), 3));
    if (modOn(MOD_TERMINAL)) addToBottom(applyPowerAction(*this, &player, &player, makeRedPower("Plated Armor", &player, 5), 5));
    for (auto& m : monsters) { m->usePreBattleAction(*this); universalPreBattle(*this, m.get()); }
    if (emeraldBuff >= 0) for (auto& mp : monsters) {     // applyEmeraldEliteBuff
        Monster* m = mp.get(); const int str = actNum + 1, metal = actNum * 2 + 2, regen = 1 + actNum * 2;
        switch (emeraldBuff) {
        case 0: addToBottom(applyPowerAction(*this, m, m, makeStrength(m, str), str)); break;
        case 1: addToBottom(lambdaAction([m](Combat& c) {                          // IncreaseMaxHpAction(m, 0.25, true)
                    const int n = (int)std::floor(m->maxHealth * 0.25f + 0.5f), b = m->currentHealth;
                    m->maxHealth += n; m->heal(c, n);
                    c.log(CombatEvent::Heal, m, m->lastHeal);
                })); break;
        case 2: addToBottom(applyPowerAction(*this, m, m, makeMetallicize(m, metal), metal)); break;
        default: addToBottom(applyPowerAction(*this, m, m, makeRegenerateMonster(m, regen), regen));
        }
    }
    // The room's wait timer runs out:
    turnHasEnded = true;
    for (auto& m : monsters) m->createIntent(*this);      // BattleStartEffect.showIntent
    addToBottom(std::make_unique<GainEnergyAndEnableControlsAction>());
    if (modHooks.battleStart) modHooks.battleStart(*this);
    if (modHooks.cardEvent) for (auto* g : {&drawPile, &hand, &discardPile, &exhaustPile}) for (size_t i = 0; i < g->size(); i++) modCard(*this, *(*g)[i], CardEv::BattleStart);
    for (int i = 0; i < (int)relics.size(); i++) relicAtBattleStartPreDraw(*this, i);   // applyStartOfCombatPreDrawLogic
    addToBottom(drawCardAction(*this, player.gameHandSize));
    for (int i = 0; i < (int)relics.size(); i++) relicAtBattleStart(*this, i);          // applyStartOfCombatLogic
    if (BlightState* z = blight(BL_MAZE)) z->counter = 0;                              // atBattleStart, atTurnStart
    if (modOn(MOD_CHAOS)) controlledChaos(*this);
    if (modHooks.turnStart) modHooks.turnStart(*this);
    stanceAtStartOfTurn();                                                              // applyStartOfTurnRelics
    for (int i = 0; i < (int)relics.size(); i++) relicAtTurnStart(*this, i);
    if (modHooks.turnStartPostDraw) modHooks.turnStartPostDraw(*this);
    for (int i = 0; i < (int)relics.size(); i++) relicAtTurnStartPostDraw(*this, i);    // applyStartOfTurnPostDrawRelics
    for (auto& p : player.powers) p->atStartOfTurn(*this);
    applyStartOfTurnOrbs();
    log(CombatEvent::TurnStart, &player, turn);
    if (autoSettle) settle();
}

bool Combat::play(int handIndex, Monster* target) {
    if (handIndex < 0 || handIndex >= (int)hand.size() || player.endTurnQueued || player.isEscaping) return false;
    Card* c = hand[handIndex];
    bool needsTarget = c->target == CardTarget::Enemy || c->target == CardTarget::SelfAndEnemy;
    if (needsTarget && (!target || target->isDeadOrEscaped())) return false;
    if (!c->canUse(*this, needsTarget ? target : nullptr)) return false;
    for (auto& q : cardQueue) if (q.card == c) return false;
    if (needsTarget && player.hasPower("Surrounded")) facePlayer(target);
    // new CardQueueItem(card, monster): energyOnUse = EnergyPanel.getCurrentEnergy() (X costs: Whirlwind)
    cardQueue.push_back({c, needsTarget ? target : nullptr, energy, false});
    if (autoSettle) settle();
    return true;
}

void Combat::endTurn() {
    if (!queueEndTurn()) return;
    if (autoSettle) settle();
}
// GameActionManager.callEndTurnEarlySequence (Time Warp): the autoplayed cards in the queue are used without their
// onUseCard triggers, the queue and limbo emptied, then the turn ends as the End Turn button would end it
void Combat::endTurnEarly() {
    for (auto& q : cardQueue) if (q.card && q.autoplay) { q.card->dontTriggerOnUseCard = true; addToBottom(std::make_unique<UseCardAction>(q.card)); }
    cardQueue.clear();
    limbo.clear();
    queueEndTurn();
}
bool Combat::queueEndTurn() {
    if (player.endTurnQueued || turnHasEnded || player.isEscaping) return false;   // EndTurnButton.disable (Smoke Bomb)
    // EndTurnButton.disable(true): NewQueueCardAction adds the end-of-turn marker (a null card) to the card queue.
    struct NewQueueEndTurn : Action {
        void update(Combat& c) override {
            bool has = false; for (auto& q : c.cardQueue) if (!q.card) has = true;
            if (!has) c.cardQueue.push_back({});
            isDone = true;
        }
    };
    addToBottom(std::make_unique<NewQueueEndTurn>());
    player.endTurnQueued = true;
    return true;
}

Combat::Outcome Combat::outcome() const {
    if (player.isDead) return Outcome::Defeat;
    if (smoked && !player.isEscaping) return Outcome::Victory;   // escapeTimer ran out: AbstractRoom.endBattle
    if (areMonstersBasicallyDead() && !cannotLose) return Outcome::Victory;
    return Outcome::Ongoing;
}

bool Combat::advance() {
    if (player.isDead) return false;
    if (choice.open && !choice.answered) return false;   // an action waits on a card pick
    if (step()) return true;
    // AbstractPlayer.updateInput: an end turn waits until the card queue is empty and the manager is idle.
    if (player.endTurnQueued && cardQueue.empty() && !hasControl) { player.endTurnQueued = false; roomEndTurn(); return true; }
    return false;
}

void Combat::settle(int maxSteps) {
    for (int i = 0; i < maxSteps && advance(); i++) {}
}

// One GameActionManager.update(), with the current action always run to completion.
bool Combat::step() {
    if (currentAction && !currentAction->isDone) { currentAction->update(*this); return true; }
    bool wasExecuting = phase == Phase::ExecutingActions;
    currentAction.reset();
    bool progressed = getNextAction();
    if (wasExecuting && !currentAction && inCombat && !usingCard) {
        phase = Phase::WaitingOnUser;
        if (player.hasPower("Surrounded") && !areMonstersBasicallyDead())            // hand.refreshHandLayout
            for (auto& m : monsters) {
                m->applyPowers(*this);
                if (!backAttack(*m) && m->hasPower("BackAttack")) addToTop(removeSpecificPowerAction(m.get(), nullptr, "BackAttack"));
            }
        for (int i = 0; i < (int)relics.size(); i++) relicOnRefreshHand(*this, i);
        hasControl = false;
        if (!actions.empty()) progressed = true;      // Unceasing Top queued a draw: the next update runs it
    }
    usingCard = false;
    checkAchievements();
    return progressed;
}

void Combat::achieve(const char* key) {
    for (const char* k : achieved) if (!std::strcmp(k, key)) return;
    achieved.push_back(key);
}
// The checks the original makes where the state changes, made here after each step: Powerful (ApplyPowerAction /
// addPower: 10 buffs on the player), Impervious and Barricaded (addBlock: 99 on the player, 999 on anyone), Adrenaline
// (EnergyPanel.addEnergy: 9), The Pact (an exhaust: 20 in the pile), Purity (refreshHandLayout: 3 cards or fewer in
// hand, draw and discard, past floor 3, the fight on)
void Combat::checkAchievements() {
    if (!inCombat) return;
    int buffs = 0; for (auto& p : player.powers) if (p->type == PowerType::Buff) buffs++;
    if (buffs >= 10) achieve("POWERFUL");
    if (player.currentBlock >= 99) achieve("IMPERVIOUS");
    if (player.currentBlock == 999) achieve("BARRICADED");
    for (auto& m : monsters) if (m->currentBlock == 999) achieve("BARRICADED");
    if (energy >= 9) achieve("ADRENALINE");
    if (exhaustPile.size() >= 20) achieve("THE_PACT");
    if (hand.size() + drawPile.size() + discardPile.size() <= 3 && floorNum > 3 && !areMonstersBasicallyDead()) achieve("PURITY");
}

// Returns whether any branch did something (a queue-size comparison misses a monster turn that queues one action).
bool Combat::getNextAction() {
    if (!actions.empty()) {
        currentAction = std::move(actions.front()); actions.pop_front();
        phase = Phase::ExecutingActions; hasControl = true;
        return true;
    } else if (!preTurnActions.empty()) {
        currentAction = std::move(preTurnActions.front()); preTurnActions.pop_front();
        phase = Phase::ExecutingActions; hasControl = true;
        return true;
    } else if (!cardQueue.empty()) {
        usingCard = true;
        CardQueueItem q = cardQueue.front();
        Card* c = q.card;
        if (!c) callEndOfTurnActions();
        if (c) c->isInAutoplay = q.autoplay;
        if (c && q.randomTarget) q.monster = randomMonster(rng->cardRandomRng);
        bool canPlayCard = false;
        if (!c || (!c->canUse(*this, q.monster) && !c->dontTriggerOnUseCard)) {
            auto it = std::find(limbo.begin(), limbo.end(), c); if (it != limbo.end()) limbo.erase(it);
        } else {
            canPlayCard = true;
            if (c->freeToPlay(*this)) c->freeToPlayOnce = true;
            c->energyOnUse = q.energyOnUse;
            if (!c->dontTriggerOnUseCard) {
                // onPlayCard: the relics' (Velvet Choker); powers, stance and cards have none yet
                for (int i = 0; i < (int)relics.size(); i++) relicOnPlayCard(*this, i, *c);
                if (BlightState* z = blight(BL_MAZE)) if (z->counter < kMazeCards && c->type != CardType::Curse && ++z->counter >= kMazeCards) z->flash = 2;
                player.cardsPlayedThisTurn++;
                cardsPlayedThisTurn.push_back(c); cardsPlayedThisCombat.push_back(c);
                if (modHooks.cardUsed) modHooks.cardUsed(*this, *c);
                if (cardsPlayedThisTurn.size() == 25) achieve("INFINITY");
                if (cardsPlayedThisTurn.size() >= 20) combo = true;   // CardCrawlGame.combo
                if (!std::strcmp(c->def->id, "Shiv")) {
                    int shivs = 0; for (Card* k : cardsPlayedThisTurn) if (!std::strcmp(k->def->id, "Shiv")) shivs++;
                    if (shivs == 10) achieve("NINJA");
                }
            }
            bool needsTarget = c->target == CardTarget::Enemy;
            if (needsTarget && (!q.monster || q.monster->isDeadOrEscaped())) {
                auto it = std::find(limbo.begin(), limbo.end(), c); if (it != limbo.end()) limbo.erase(it);
            } else {
                useCard(c, q.monster, q.energyOnUse);
            }
        }
        cardQueue.erase(cardQueue.begin());
        // an autoplayed card that can't be played still goes through UseCardAction (Havoc's Wound: exhausted)
        if (!canPlayCard && c && c->isInAutoplay) { c->dontTriggerOnUseCard = true; addToBottom(std::make_unique<UseCardAction>(c)); }
        return true;
    } else if (!monsterAttacksQueued) {
        monsterAttacksQueued = true;
        if (!skipMonsterTurn) for (auto& m : monsters) if (!m->isDeadOrEscaped() || m->halfDead) monsterQueue.push_back(m.get());
        return true;
    } else if (!monsterQueue.empty()) {
        Monster* m = monsterQueue.front();
        if (!m->isDeadOrEscaped() || m->halfDead) {
            // ShowMoveNameAction (when the intent isn't NONE): the move's name, then cleared. flags = MOVES index + 1
            int nm = m->intent != Intent::None ? m->moveName + 1 : 0;
            if (m->intent != Intent::None) m->moveName = -1;
            log(CombatEvent::MonsterMove, m, m->nextMove, {}, m, nm);
            if (!modHooks.monsterTurn || modHooks.monsterTurn(*this, *m)) m->takeTurn(*this);
            for (auto& p : m->powers) p->duringTurn(*this);   // applyTurnPowers
        }
        monsterQueue.erase(monsterQueue.begin());
        if (monsterQueue.empty()) addToBottom(vfxAction(nullptr, Vfx::Wait, 1.5f));   // WaitAction(1.5F)
        return true;
    } else if (turnHasEnded && !areMonstersBasicallyDead()) {
        startOfPlayerTurn();
        return true;
    }
    return false;
}

// AbstractPlayer.useCard
void Combat::useCard(Card* c, Monster* m, int energyOnUse) {
    c->calculateCardDamage(*this, m);
    if (c->cost == -1 && energy < energyOnUse) c->energyOnUse = energy;   // ignoreEnergyOnUse: autoplay keeps it
    if (c->cost == -1 && c->isInAutoplay) c->freeToPlayOnce = true;
    useTarget = m;
    log(CombatEvent::CardPlayed, &player, (int)c->uuid, c->def->id, m);
    if (CardUseFn fn = findCardUse(c->def->id)) fn(*this, *c, m);
    // UseCardAction's constructor: player powers, (relics, other cards), then every monster's powers
    if (!c->dontTriggerOnUseCard) {
        for (size_t i = 0; i < player.powers.size(); i++) player.powers[i]->onUseCard(*this, *c);
        for (int i = 0; i < (int)relics.size(); i++) relicOnUseCard(*this, i, *c);
    }
    if (modHooks.cardEvent) {                               // onUse, then each other card's onOtherCardPlayed, then those that last one play
        modCard(*this, *c, CardEv::Use, m);
        for (auto* g : {&hand, &discardPile, &drawPile}) for (size_t i = 0; i < g->size(); i++) if ((*g)[i] != c) modCard(*this, *(*g)[i], CardEv::OtherPlayed, c);
        modCard(*this, *c, CardEv::Played);
    }
    if (!c->dontTriggerOnUseCard) {
        for (auto* g : {&hand, &discardPile, &drawPile})    // c.triggerOnCardPlayed(card) over each pile
            for (size_t i = 0; i < g->size(); i++)
                if (const CardHooks* hk = findCardHooks((*g)[i]->def->id); hk && hk->triggerOnCardPlayed) hk->triggerOnCardPlayed(*this, *(*g)[i], *c);
        for (size_t k = 0; k < monsters.size(); k++)
            for (size_t i = 0; i < monsters[k]->powers.size(); i++) monsters[k]->powers[i]->onUseCard(*this, *c);
    }
    addToBottom(std::make_unique<UseCardAction>(c));
    // hand.triggerOnOtherCardPlayed (after UseCardAction is queued, before the card leaves the hand): Pain
    if (!c->dontTriggerOnUseCard)
        for (Card* o : hand) if (o != c && !std::strcmp(o->def->id, "Pain")) addToTop(loseHpAction(&player, &player, 1));
    if (!c->dontTriggerOnUseCard)
        for (size_t i = 0; i < player.powers.size(); i++) player.powers[i]->onAfterCardPlayed(*this, *c);
    auto it = std::find(hand.begin(), hand.end(), c); if (it != hand.end()) hand.erase(it);
    limbo.push_back(c);   // the original keeps it as cardInUse; limbo is where this port parks it until UseCardAction
    if (c->costForTurn > 0 && !c->freeToPlay(*this) && !c->isInAutoplay && !(player.hasPower("Corruption") && c->type == CardType::Skill))
        energy -= c->costForTurn;
}

void Combat::callEndOfTurnActions() {
    // end-of-turn relics, atEndOfTurnPreEndTurnCards powers, orbs, cards' end-of-turn triggers, stance
    for (int i = 0; i < (int)relics.size(); i++) relicOnPlayerEndTurn(*this, i);
    if (BlightState* t = blight(BL_TWISTING)) {                   // TwistingMind.onPlayerEndTurn: one of five (MathUtils: unseeded), on top
        static const char* const k[5] = {"Slimed", "Void", "Burn", "Dazed", "Wound"};
        t->flash = 2; addToBottom(makeTempCardInDrawPileAction(findCardDef(k[std::rand() % 5]), t->counter, false));
    }
    for (auto& p : player.powers) p->atEndOfTurnPreEndTurnCards(*this, true);
    addToBottom(triggerEndOfTurnOrbsAction());
    // hand.triggerOnEndOfTurnForPlayingCard: Burn, Decay, Regret (its magic number: the hand's size), Doubt and
    // Shame autoplay through the card queue
    for (Card* card : hand) {
        const char* id = card->def->id;
        bool regret = !std::strcmp(id, "Regret");
        if (!std::strcmp(id, "Burn") || !std::strcmp(id, "Decay") || regret || !std::strcmp(id, "Doubt") || !std::strcmp(id, "Shame")) {
            if (regret) card->magicNumber = card->baseMagicNumber = (int)hand.size();
            card->dontTriggerOnUseCard = true;
            cardQueue.push_back({card, nullptr, 0, true});
        }
    }
}

// AbstractRoom.endTurn
void Combat::roomEndTurn() {
    for (auto& p : player.powers) p->atEndOfTurn(*this, true);   // applyEndOfTurnTriggers
    if (modHooks.cardEvent) for (auto* g : {&drawPile, &discardPile, &hand}) for (size_t i = 0; i < g->size(); i++) modCard(*this, *(*g)[i], CardEv::TurnEnd, g);
    addToBottom(std::make_unique<ClearCardQueueAction>());
    addToBottom(std::make_unique<DiscardAtEndOfTurnAction>());
    for (auto* g : {&drawPile, &discardPile, &hand}) for (Card* k : *g) { modCard(*this, *k, CardEv::Reset); k->resetAttributes(); }
    addToBottom(std::make_unique<EndTurnFollowUp>());
    player.isEndingTurn = false;
}

// The last branch of GameActionManager.getNextAction: the monsters have acted, the player's turn begins.
void Combat::startOfPlayerTurn() {
    if (!skipMonsterTurn) {                       // MonsterGroup.applyEndOfTurnPowers
        for (auto& m : monsters) if (!m->isDying && !m->isEscaping)
            for (auto& p : m->powers) { p->atEndOfTurnPreEndTurnCards(*this, false); p->atEndOfTurn(*this, false); }
        for (auto& p : player.powers) p->atEndOfRound(*this);
        for (auto& m : monsters) if (!m->isDying && !m->isEscaping) for (auto& p : m->powers) p->atEndOfRound(*this);
    }
    player.cardsPlayedThisTurn = 0;
    orbsChanneledThisTurn.clear();
    if (modOn(MOD_CHAOS)) { controlledChaos(*this); for (Card* k : hand) k->applyPowers(*this); }
    if (modHooks.turnStart) modHooks.turnStart(*this);
    stanceAtStartOfTurn();                                                     // applyStartOfTurnRelics
    if (BlightState* z = blight(BL_MAZE)) z->counter = 0;
    for (int i = 0; i < (int)relics.size(); i++) relicAtTurnStart(*this, i);
    for (auto& p : player.powers) p->atStartOfTurn(*this);   // applyStartOfTurnPowers (cards later)
    applyStartOfTurnOrbs();
    turn++;
    skipMonsterTurn = false;
    turnHasEnded = false;
    totalDiscardedThisTurn = 0;
    cardsPlayedThisTurn.clear();
    if (!player.hasPower("Barricade") && !player.hasPower("Blur")) {
        if (hasRelic("Calipers")) player.loseBlock(15); else player.loseBlock();
    }
    if (!isBattleOver) {
        addToBottom(drawCardAction(*this, player.gameHandSize, true));
        if (modHooks.turnStartPostDraw) modHooks.turnStartPostDraw(*this);
        for (int i = 0; i < (int)relics.size(); i++) relicAtTurnStartPostDraw(*this, i);   // applyStartOfTurnPostDrawRelics
        for (auto& p : player.powers) p->atStartOfTurnPostDraw(*this);
    }
    log(CombatEvent::TurnStart, &player, turn);
}

} // namespace sts
