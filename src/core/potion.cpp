#include "core/lang.h"
#include "core/potion.h"
#include "core/mods.h"
#include <algorithm>
#include <cstring>
#include "core/combat.h"
#include "core/card.h"
#include "core/relic.h"
#include "core/rewards.h"
#include "core/character.h"

namespace sts {

// The Ironclad's pool, PotionHelper.getPotions(IRONCLAD, false), in its order: getRandomPotion picks by index, so the
// list is whole and ordered for potionRng to give the original's potions.
static const PotionDef kOwnPotions[] = {
    {"BloodPotion",        PotionRarity::Common,   false, false, 20},
    {"ElixirPotion",       PotionRarity::Uncommon, false, false, 0},
    {"HeartOfIron",        PotionRarity::Rare,     false, false, 6},
    {"Block Potion",       PotionRarity::Common,   false, false, 12},
    {"Dexterity Potion",   PotionRarity::Common,   false, false, 2},
    {"Energy Potion",      PotionRarity::Common,   false, false, 2},
    {"Explosive Potion",   PotionRarity::Common,   false, true,  10},
    {"Fire Potion",        PotionRarity::Common,   true,  true,  20},
    {"Strength Potion",    PotionRarity::Common,   false, false, 2},
    {"Swift Potion",       PotionRarity::Common,   false, false, 3},
    {"Weak Potion",        PotionRarity::Common,   true,  true,  3},
    {"FearPotion",         PotionRarity::Common,   true,  true,  3},
    {"AttackPotion",       PotionRarity::Common,   false, false, 1},
    {"SkillPotion",        PotionRarity::Common,   false, false, 1},
    {"PowerPotion",        PotionRarity::Common,   false, false, 1},
    {"ColorlessPotion",    PotionRarity::Common,   false, false, 1},
    {"SteroidPotion",      PotionRarity::Common,   false, false, 5},
    {"SpeedPotion",        PotionRarity::Common,   false, false, 5},
    {"BlessingOfTheForge", PotionRarity::Common,   false, false, 0},
    {"Regen Potion",       PotionRarity::Uncommon, false, false, 5},
    {"Ancient Potion",     PotionRarity::Uncommon, false, false, 1},
    {"LiquidBronze",       PotionRarity::Uncommon, false, false, 3},
    {"GamblersBrew",       PotionRarity::Uncommon, false, false, 0},
    {"EssenceOfSteel",     PotionRarity::Uncommon, false, false, 4},
    {"DuplicationPotion",  PotionRarity::Uncommon, false, false, 1},
    {"DistilledChaos",     PotionRarity::Uncommon, false, false, 3},
    {"LiquidMemories",     PotionRarity::Uncommon, false, false, 1},
    {"CultistPotion",      PotionRarity::Rare,     false, false, 1},
    {"Fruit Juice",        PotionRarity::Rare,     false, false, 5},
    {"SneckoOil",          PotionRarity::Rare,     false, false, 5},
    {"FairyPotion",        PotionRarity::Rare,     false, false, 30},
    {"SmokeBomb",          PotionRarity::Rare,     false, true,  0},
    {"EntropicBrew",       PotionRarity::Rare,     false, false, 3},   // potionSlots
    // the Silent's three (PotionHelper.getPotions(THE_SILENT) puts them first: characterDef's potions)
    {"Poison Potion",      PotionRarity::Common,   true,  true,  6},
    {"CunningPotion",      PotionRarity::Uncommon, false, false, 3},
    {"GhostInAJar",        PotionRarity::Rare,     false, false, 1},
    // the Defect's and the Watcher's
    {"FocusPotion",        PotionRarity::Common,   false, false, 2},
    {"PotionOfCapacity",   PotionRarity::Uncommon, false, false, 2},
    {"EssenceOfDarkness",  PotionRarity::Rare,     false, false, 1},
    {"BottledMiracle",     PotionRarity::Common,   false, false, 2},
    {"StancePotion",       PotionRarity::Uncommon, false, false, 0},
    {"Ambrosia",           PotionRarity::Rare,     false, false, 2},
};
const PotionDef* kPotions = kOwnPotions; int kPotionCount = sizeof kOwnPotions / sizeof kOwnPotions[0];
bool (*potionAllowed)(const PotionDef*, PlayerClass) = nullptr;

namespace {
std::vector<const PotionDef*> g_potionList;
void buildPotionList(PlayerClass cls) {
    g_potionList.clear();
    for (const char* id : characterDef(cls).potions) if (const PotionDef* p = findPotion(id)) g_potionList.push_back(p);
    for (int i = 0; i < kPotionCount; i++) {             // the shared ones: not any class's own
        const PotionDef& p = kPotions[i]; if (potionAllowed && !potionAllowed(&p, cls)) continue;
        bool own = false;
        for (int k = 0; k < kClassCount && !own; k++)
            for (const char* id : characterDef((PlayerClass)k).potions) if (!std::strcmp(id, p.id)) own = true;
        if (!own) g_potionList.push_back(&p);
    }
}
}
void setPotionClass(PlayerClass c) { buildPotionList(c); }
int potionListSize() { if (g_potionList.empty()) buildPotionList(PlayerClass::Ironclad); return (int)g_potionList.size(); }
const PotionDef* potionAt(int i) { potionListSize(); return g_potionList[i]; }
const PotionDef* getRandomPotion(StsRandom& rng) { return potionAt(rng.random((int32_t)(potionListSize() - 1))); }

const PotionDef* findPotion(const char* id) {
    for (int i = 0; i < kPotionCount; i++) if (!std::strcmp(kPotions[i].id, id)) return &kPotions[i];
    return nullptr;
}

bool canUsePotion(const Combat& c) {
    return c.inCombat && !c.isBattleOver && !c.turnHasEnded && c.phase == Combat::Phase::WaitingOnUser && c.outcome() == Combat::Outcome::Ongoing &&
           !c.player.isEscaping;
}
// The potions' own canUse overrides on top of AbstractPotion.canUse
bool canUsePotion(const Combat& c, const PotionDef& p) { return canUsePotion(c) && canQueuePotion(c, p); }
bool canQueuePotion(const Combat& c, const PotionDef& p) {
    if (!std::strcmp(p.id, "FairyPotion")) return false;                       // only on death
    if (!c.inCombat || c.isBattleOver || c.turnHasEnded || c.outcome() != Combat::Outcome::Ongoing || c.player.isEscaping) return false;
    if (modHooks.potionUsable) if (const int u = modHooks.potionUsable(c, p, false); u >= 0) return u;
    if (!std::strcmp(p.id, "SmokeBomb"))                                         // not from a boss or a Back Attack
        for (auto& m : c.monsters) if (m->hasPower("BackAttack") || m->type == EnemyType::Boss) return false;
    return true;
}

namespace {
bool cardHasHealingTag(const CardDef* d) { return (d->flags & CF_TAG_HEALING) != 0; }
// AbstractDungeon.returnTrulyRandomCardInCombat(type): the class's common, uncommon and rare pools in order, no
// HEALING cards; returnTrulyRandomColorlessCardInCombat: the colorless pool (built with addToTop: the library order
// reversed), the same filter
std::vector<const CardDef*> discoveryList(const Combat& c, bool colorless, CardType type, bool anyType = false) {
    std::vector<const CardDef*> list;
    if (colorless) {
        for (int i = kCardLibraryOrderCount - 1; i >= 0; i--) {
            const CardDef& d = kCardDefs[kCardLibraryOrder[i]];
            if (d.color == CardColor::Colorless && d.rarity != CardRarity::Basic && d.rarity != CardRarity::Special &&
                d.type != CardType::Status && !cardHasHealingTag(&d)) list.push_back(&d);
        }
        return list;
    }
    const CardPools& pools = sourceCardPools(characterDef(c.cls).color);
    for (auto* v : {&pools.common, &pools.uncommon, &pools.rare})
        for (const CardDef* d : *v) if ((anyType || d->type == type) && !cardHasHealingTag(d)) list.push_back(d);
    return list;
}
// DiscoveryAction: three different cards on cardRandomRng, CardRewardScreen.customCombatOpen; the pick (two copies
// with Sacred Bark) costs 0 this turn, into the hand, or the discard pile past 10
struct DiscoveryAction : Action {
    bool colorless; CardType type; bool anyType; bool opened = false; std::vector<Card*> offer;
    DiscoveryAction(bool cl, CardType t, int n, bool any = false) : colorless(cl), type(t), anyType(any) { amount = n; actionType = ActionType::CardManipulation; }
    void update(Combat& c) override {
        if (!opened) {
            opened = true;
            std::vector<const CardDef*> list = discoveryList(c, colorless, type, anyType);
            if (list.size() < 3) { isDone = true; return; }
            std::vector<const CardDef*> got;
            while (got.size() != 3) {
                const CardDef* d = list[c.rng->cardRandomRng.random((int32_t)list.size() - 1)];
                if (std::find(got.begin(), got.end(), d) == got.end()) got.push_back(d);
            }
            for (const CardDef* d : got) offer.push_back(c.makeCard(d));
            c.choice = Combat::Choice(); c.choice.open = true; c.choice.from = offer; c.choice.need = 1;
            c.choice.tip = tr("Choose a Card");                                       // CardRewardScreen.TEXT[1]
            c.choice.canCancel = !colorless && !anyType;                          // customCombatOpen(.., skippable: a type)
            return;
        }
        if (!c.choice.answered) return;
        std::vector<Card*> picked = c.choice.picked; c.choice = Combat::Choice();
        isDone = true;
        if (picked.empty()) return;
        Card* d1 = c.makeStatEquivalentCopy(*picked[0]); d1->setCostForTurn(0);
        if (amount == 1) { c.addToTop(makeTempCopyInHandAction(*d1)); return; }
        Card* d2 = c.makeStatEquivalentCopy(*picked[0]); d2->setCostForTurn(0);
        c.addToTop(makeTempCopyInHandAction(*d2));                                 // addToTop: d1 lands first
        c.addToTop(makeTempCopyInHandAction(*d1));
    }
};
// BetterDiscardPileToHandAction(n, 0): the discard pile whole when it fits, else a grid pick; cost 0 this turn
struct DiscardToHandAction : Action {
    bool opened = false;
    explicit DiscardToHandAction(int n) { amount = n; actionType = ActionType::CardManipulation; }
    static void take(Combat& c, Card* k) {
        if (c.hand.size() >= 10) return;
        auto it = std::find(c.discardPile.begin(), c.discardPile.end(), k); if (it == c.discardPile.end()) return;
        c.discardPile.erase(it);
        c.hand.push_back(k); k->setCostForTurn(0); k->applyPowers(c);
        c.log(CombatEvent::ToHand, &c.player, (int)k->uuid);
    }
    void update(Combat& c) override {
        if (opened) {
            if (!c.choice.answered) return;
            std::vector<Card*> picks = c.choice.picked; c.choice = Combat::Choice();
            for (Card* k : picks) take(c, k);
            for (Card* k : c.hand) k->applyPowers(c);
            isDone = true; return;
        }
        isDone = true;
        if (c.discardPile.empty() || amount <= 0) return;
        if ((int)c.discardPile.size() <= amount) { std::vector<Card*> all = c.discardPile; for (Card* k : all) take(c, k); return; }
        c.choice = Combat::Choice(); c.choice.open = true; c.choice.from = c.discardPile; c.choice.need = amount;
        // BetterToHandAction's TEXT: "Choose a Card to Put into Your Hand." / "Choose " n " Cards to Put into Your Hand."
        c.choice.tip = amount == 1 ? std::string(tr("Choose a Card to Put into Your Hand.")) : tr("Choose ") + std::to_string(amount) + tr(" Cards to Put into Your Hand.");
        opened = true; isDone = false;
    }
};
} // namespace
// ObtainPotionAction: player.obtainPotion, the first empty slot (Sozu flashes and refuses)
void obtainPotion(Combat& c, const PotionDef* p) {
    if (!p || !c.belt) return;
    int sozu = c.relicSlot("Sozu");
    if (sozu >= 0) { c.log(CombatEvent::RelicFlash, &c.player, sozu); return; }
    for (int i = 0; i < c.beltSlots; i++) if (!c.belt[i]) { c.belt[i] = p; c.log(CombatEvent::PotionObtained, &c.player, i, p->id); if (modHooks.potionGot) modHooks.potionGot(c, p); return; }
}

const PotionDef* returnRandomPotion(StsRandom& rng, bool limited);

// AbstractDungeon.returnTrulyRandomCardInCombat(type) / () and returnTrulyRandomColorlessCardInCombat(): cardRandomRng
const CardDef* trulyRandomCardInCombat(Combat& c, CardType type, bool anyType) {
    std::vector<const CardDef*> l = discoveryList(c, false, type, anyType);
    return l.empty() ? nullptr : l[c.rng->cardRandomRng.random((int32_t)l.size() - 1)];
}
const CardDef* trulyRandomColorlessCardInCombat(Combat& c) {
    std::vector<const CardDef*> l = discoveryList(c, true, CardType::Skill);
    return l.empty() ? nullptr : l[c.rng->cardRandomRng.random((int32_t)l.size() - 1)];
}
// The Discovery card: DiscoveryAction(), three of any Ironclad card, not skippable
ActionPtr discoveryCardAction() { return std::make_unique<DiscoveryAction>(false, CardType::Attack, 1, true); }

bool canUsePotionOutside(const PotionDef& p, bool weMeetAgain) {
    if (weMeetAgain) return false;
    if (modHooks.potionUsable) { static Combat none; if (const int u = modHooks.potionUsable(none, p, true); u >= 0) return u; }
    return !std::strcmp(p.id, "BloodPotion") || !std::strcmp(p.id, "Fruit Juice") || !std::strcmp(p.id, "EntropicBrew");
}
bool usePotionOutside(Combat& c, const PotionDef& p) {
    if (modHooks.potion) modHooks.potion(c, &p, false);
    struct Done { Combat& c; const PotionDef& p; bool ok = false; ~Done() { if (ok && modHooks.potion) modHooks.potion(c, &p, true); } } done{c, p};
    Player& pl = c.player; const int n = p.potency * (c.relicSlot("SacredBark") >= 0 ? 2 : 1);
    auto heal = [&](int amt) { int b = pl.currentHealth; pl.heal(c, amt); c.log(CombatEvent::Heal, &pl, pl.lastHeal); };
    if (modHooks.potionUse && modHooks.potionUse(c, p, nullptr)) c.settle();
    else if (!std::strcmp(p.id, "BloodPotion")) heal((int)(pl.maxHealth * (n / 100.0f)));        // player.heal(maxHealth * pct)
    else if (!std::strcmp(p.id, "Fruit Juice")) { if (!blight(BL_FULL_BELLY)) { const int g = modMaxHp(n); pl.maxHealth = std::max(1, pl.maxHealth + g); if (g > 0) heal(g); else pl.currentHealth = std::min(pl.currentHealth, pl.maxHealth); } }               // increaseMaxHp(n, true)
    else if (!std::strcmp(p.id, "EntropicBrew")) {
        int sozu = c.relicSlot("Sozu");
        if (sozu >= 0) c.log(CombatEvent::RelicFlash, &pl, sozu);                              // Sozu flashes, nothing comes
        else {
            std::vector<const PotionDef*> got;                                                 // every roll made in use()
            for (int i = 0; i < c.beltSlots; i++) got.push_back(c.potionRng ? returnRandomPotion(*c.potionRng, false) : nullptr);
            for (const PotionDef* np : got) obtainPotion(c, np);                               // ObtainPotionEffect: obtainPotion
        }
    }
    else return false;
    int toy = c.relicSlot("Toy Ornithopter");                                                  // onUsePotion out of combat
    if (toy >= 0) { c.log(CombatEvent::RelicFlash, &pl, toy); heal(5); }
    done.ok = true; return true;
}

bool usePotion(Combat& c, const PotionDef& p, Monster* m) {
    if (!canUsePotion(c, p)) return false;
    if (p.targetRequired && (!m || m->isDeadOrEscaped())) return false;
    if (p.targetRequired && c.player.hasPower("Surrounded")) c.facePlayer(m);      // PotionPopUp.updateTargetMode
    Player& pl = c.player; const int n = p.potency * (c.relicSlot("SacredBark") >= 0 ? 2 : 1);   // AbstractPotion.getPotency: Sacred Bark doubles
    if (modHooks.potion) modHooks.potion(c, &p, false);
    c.log(CombatEvent::PotionUsed, m ? (Creature*)m : &pl, 0, p.id);
    const char* id = p.id;
    if (modHooks.potionUse && modHooks.potionUse(c, p, m)) {}
    else if (!std::strcmp(id, "Fire Potion")) c.addToBottom(damageAction(m, DamageInfo(&pl, n, DamageType::Thorns), AttackEffect::Fire));
    else if (!std::strcmp(id, "Explosive Potion")) {
        for (auto& mo : c.monsters) if (!mo->isDeadOrEscaped()) c.addToBottom(vfxAction(mo.get(), Vfx::ExplosionSmall, 0.1f));
        c.addToBottom(vfxAction(nullptr, Vfx::Wait, 0.5f));
        // DamageAllEnemiesAction with a pure damage matrix: the same number on each, no powers applied
        for (auto& mo : c.monsters) if (!mo->isDeadOrEscaped()) c.addToBottom(damageAction(mo.get(), DamageInfo(&pl, n, DamageType::Thorns)));
    }
    else if (!std::strcmp(id, "Block Potion")) c.addToBottom(gainBlockAction(&pl, &pl, n));
    else if (!std::strcmp(id, "Strength Potion")) c.addToBottom(applyPowerAction(c, &pl, &pl, makeStrength(&pl, n), n));
    else if (!std::strcmp(id, "Dexterity Potion")) c.addToBottom(applyPowerAction(c, &pl, &pl, makeDexterity(&pl, n), n));
    else if (!std::strcmp(id, "Energy Potion")) c.addToBottom(lambdaAction([n](Combat& cc) { cc.energy += n; }, ActionType::Energy));
    else if (!std::strcmp(id, "Swift Potion")) c.addToBottom(drawCardAction(c, n));
    else if (!std::strcmp(id, "Weak Potion")) c.addToBottom(applyPowerAction(c, m, &pl, makeWeak(m, n, false), n));
    else if (!std::strcmp(id, "FearPotion")) c.addToBottom(applyPowerAction(c, m, &pl, makeVulnerable(c, m, n, false), n));
    else if (!std::strcmp(id, "BloodPotion")) {
        int amt = (int)(pl.maxHealth * (n / 100.0f));
        c.addToBottom(lambdaAction([amt](Combat& cc) { int b = cc.player.currentHealth; cc.player.heal(cc, amt);
                                                        cc.log(CombatEvent::Heal, &cc.player, cc.player.lastHeal); }, ActionType::Heal));
    }
    else if (!std::strcmp(id, "Ancient Potion")) c.addToBottom(applyPowerAction(c, &pl, &pl, makeArtifact(&pl, n), n));
    else if (!std::strcmp(id, "CultistPotion")) {        // playSfx, TalkAction(true, Byrd.DIALOG[0], 1.2, 1.2)
        static const char* const kVo[] = {"VO_CULTIST_1A", "VO_CULTIST_1B", "VO_CULTIST_1C"};
        c.addToBottom(sfxAction(kVo[std::rand() % 3]));
        c.addToBottom(lambdaAction([](Combat& cc) { cc.log(CombatEvent::Talk, &cc.player, 0 | (120 << 8) | (120 << 20), "Byrd"); }));
        c.addToBottom(applyPowerAction(c, &pl, &pl, makeRitual(&pl, n, true), n));
    }
    else if (!std::strcmp(id, "HeartOfIron")) c.addToBottom(applyPowerAction(c, &pl, &pl, makeMetallicize(&pl, n), n));
    else if (!std::strcmp(id, "AttackPotion")) c.addToBottom(std::make_unique<DiscoveryAction>(false, CardType::Attack, n));
    else if (!std::strcmp(id, "SkillPotion")) c.addToBottom(std::make_unique<DiscoveryAction>(false, CardType::Skill, n));
    else if (!std::strcmp(id, "PowerPotion")) c.addToBottom(std::make_unique<DiscoveryAction>(false, CardType::Power, n));
    else if (!std::strcmp(id, "ColorlessPotion")) c.addToBottom(std::make_unique<DiscoveryAction>(true, CardType::Skill, n));
    else if (!std::strcmp(id, "SteroidPotion")) {
        c.addToBottom(applyPowerAction(c, &pl, &pl, makeStrength(&pl, n), n));
        c.addToBottom(applyPowerAction(c, &pl, &pl, makeRedPower("Flex", &pl, n), n));     // LoseStrengthPower
    }
    else if (!std::strcmp(id, "SpeedPotion")) {
        c.addToBottom(applyPowerAction(c, &pl, &pl, makeDexterity(&pl, n), n));
        c.addToBottom(applyPowerAction(c, &pl, &pl, makeRedPower("DexLoss", &pl, n), n));
    }
    else if (!std::strcmp(id, "BlessingOfTheForge")) c.addToBottom(armamentsAction(true));
    else if (!std::strcmp(id, "Regen Potion")) c.addToBottom(applyPowerAction(c, &pl, &pl, makeRedPower("Regeneration", &pl, n), n));
    else if (!std::strcmp(id, "LiquidBronze")) c.addToBottom(applyPowerAction(c, &pl, &pl, makeRedPower("Thorns", &pl, n), n));
    else if (!std::strcmp(id, "EssenceOfSteel")) c.addToBottom(applyPowerAction(c, &pl, &pl, makeRedPower("Plated Armor", &pl, n), n));
    else if (!std::strcmp(id, "DuplicationPotion")) c.addToBottom(applyPowerAction(c, &pl, &pl, makeRedPower("DuplicationPower", &pl, n), n));
    else if (!std::strcmp(id, "GamblersBrew")) { if (!c.hand.empty()) c.addToBottom(gamblingChipAction()); }
    else if (!std::strcmp(id, "ElixirPotion")) c.addToBottom(exhaustAnyAction());
    else if (!std::strcmp(id, "Poison Potion")) c.addToBottom(applyPowerAction(c, m, &pl, makePoison(m, &pl, n), n));
    else if (!std::strcmp(id, "CunningPotion")) {           // n upgraded Shivs
        const CardDef* d = findCardDef("Shiv");
        c.addToBottom(lambdaAction([d, n](Combat& cc) {
            Card* k = cc.makeCard(d, 1);
            for (int i = 0; i < n; i++) cc.addToTop(makeTempCopyInHandAction(*k));
        }));
    }
    else if (!std::strcmp(id, "FocusPotion")) c.addToBottom(applyPowerAction(c, &pl, &pl, makeFocus(&pl, n), n));
    else if (!std::strcmp(id, "PotionOfCapacity")) c.addToBottom(increaseMaxOrbAction(n));
    else if (!std::strcmp(id, "EssenceOfDarkness"))         // EssenceOfDarknessAction: n Darks for every orb slot
        c.addToBottom(lambdaAction([n](Combat& cc) {
            for (int i = 0; i < (int)cc.orbs.size(); i++) for (int j = 0; j < n; j++) cc.channelOrb(makeOrb(OrbType::Dark));
        }));
    else if (!std::strcmp(id, "BottledMiracle")) c.addToBottom(makeTempCardInHandAction(findCardDef("Miracle"), n));
    else if (!std::strcmp(id, "StancePotion")) c.addToBottom(chooseOneAction({"Wrath", "Calm"}));
    else if (!std::strcmp(id, "Ambrosia")) c.addToBottom(changeStanceAction(Stance::Divinity));
    else if (!std::strcmp(id, "GhostInAJar")) c.addToBottom(applyPowerAction(c, &pl, &pl, makeRedPower("IntangiblePlayer", &pl, n), n));
    else if (!std::strcmp(id, "DistilledChaos"))
        for (int i = 0; i < n; i++) c.addToBottom(playTopCardAction(c.randomMonster(c.rng->cardRandomRng), false));
    else if (!std::strcmp(id, "LiquidMemories")) c.addToBottom(std::make_unique<DiscardToHandAction>(n));
    else if (!std::strcmp(id, "SneckoOil")) {
        c.addToBottom(drawCardAction(c, n));
        c.addToBottom(lambdaAction([](Combat& cc) {                              // RandomizeHandCostAction
            for (Card* k : cc.hand) if (k->cost >= 0) {
                int nc = cc.rng->cardRandomRng.random((int32_t)3);
                if (k->cost != nc) { k->cost = nc; k->costForTurn = nc; }
            }
        }, ActionType::CardManipulation));
    }
    else if (!std::strcmp(id, "SmokeBomb")) {                                    // AbstractRoom.smoked: the player runs
        c.smoked = true;
        c.addToBottom(vfxAction(&pl, Vfx::SmokeBomb, 0));
        pl.isEscaping = true;
        c.log(CombatEvent::Escape, &pl, 0);
    }
    else if (!std::strcmp(id, "EntropicBrew")) {                                // potionSlots ObtainPotionActions
        int slots = c.beltSlots > 0 ? c.beltSlots : 3;
        for (int i = 0; i < slots; i++) {
            const PotionDef* np = c.potionRng ? returnRandomPotion(*c.potionRng, true) : nullptr;
            c.addToBottom(lambdaAction([np](Combat& cc) { obtainPotion(cc, np); }));
        }
    }
    else if (!std::strcmp(id, "Fruit Juice")) {
        // AbstractCreature.increaseMaxHp(amount, true): max HP up, then heal the same
        if (!blight(BL_FULL_BELLY)) { const int g = modMaxHp(n); pl.maxHealth = std::max(1, pl.maxHealth + g); if (g > 0) { pl.heal(c, g); c.log(CombatEvent::Heal, &pl, pl.lastHeal); } else pl.currentHealth = std::min(pl.currentHealth, pl.maxHealth); }
    }
    else return false;
    for (int i = 0; i < (int)c.relics.size(); i++) relicOnUsePotion(c, i);   // PotionPopUp: the relics' onUsePotion
    if (modHooks.potion) modHooks.potion(c, &p, true);
    if (c.autoSettle) c.settle();
    return true;
}

const PotionDef* rollPotionDrop(StsRandom& rng, int& mod, bool escaped, bool whiteBeast) {
    int chance = escaped ? 0 : 40 + mod;
    if (whiteBeast) chance = 100;
    if (rng.random(0, 99) >= chance) { mod += 10; return nullptr; }
    mod -= 10;
    return returnRandomPotion(rng);
}

const PotionDef* returnRandomPotion(StsRandom& rng) { return returnRandomPotion(rng, false); }
// returnRandomPotion(limited): the rarity, then getRandomPotion until it matches; limited (Entropic Brew) draws at
// least twice and never keeps Fruit Juice (the original's spamCheck loop, as written)
const PotionDef* returnRandomPotion(StsRandom& rng, bool limited) {
    int roll = rng.random(0, 99);
    PotionRarity r = roll < 65 ? PotionRarity::Common : roll < 90 ? PotionRarity::Uncommon : PotionRarity::Rare;
    const PotionDef* t = getRandomPotion(rng);
    bool spam = limited;
    while (t->rarity != r || spam) {
        spam = limited;
        t = getRandomPotion(rng);
        if (std::strcmp(t->id, "Fruit Juice")) spam = false;
    }
    return t;
}
// AbstractPlayer.damage at 0 HP: a Fairy in a Bottle heals potency% of max HP (at least 1) and is used up
bool potionSaveFromDeath(Combat& c) {
    if (!c.belt) return false;
    for (int i = 0; i < c.beltSlots; i++) {
        const PotionDef* p = c.belt[i];
        if (!p || std::strcmp(p->id, "FairyPotion")) continue;
        int pct = p->potency * (c.relicSlot("SacredBark") >= 0 ? 2 : 1);
        int amt = std::max(1, (int)(c.player.maxHealth * (pct / 100.0f)));
        c.player.currentHealth = 0;
        c.player.heal(c, amt); c.log(CombatEvent::Heal, &c.player, c.player.currentHealth);
        c.belt[i] = nullptr; c.log(CombatEvent::PotionUsed, &c.player, i, p->id, nullptr, CombatEvent::NoNumber);
        return true;
    }
    return false;
}

} // namespace sts
